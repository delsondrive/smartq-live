#include "dsp/GateModule.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "dsp/ModuleSupport.h"

namespace smartq::dsp {
namespace {

constexpr double kDbToLog = std::numbers::ln10 / 20.0;

// The detector's fall, fixed: a level that has to be read at the peak of a tone, whatever the release.
constexpr double kLevelFallMs = 10.0;

GateSettings limitedSettings(const GateSettings& s) noexcept {
    GateSettings out = s;
    out.thresholdDb = limited(s.thresholdDb, -120.0, 24.0);
    out.rangeDb = limited(s.rangeDb, -120.0, 0.0);
    out.attackMs = limited(s.attackMs, 0.01, 60000.0);
    out.holdMs = limited(s.holdMs, 0.0, 60000.0);
    out.releaseMs = limited(s.releaseMs, 0.01, 60000.0);
    out.hysteresisDb = limited(s.hysteresisDb, 0.0, 60.0);
    return out;
}

}  // namespace

void GateModule::prepare(double sampleRate, int) {
    sampleRate_ = sampleRate;
    fade_.prepare(sampleRate);
    levelDecay_ = std::exp(-1000.0 / (kLevelFallMs * sampleRate));
    reset();
}

void GateModule::reset() noexcept {
    applied_ = wanted_;
    applyBallistics();

    peak_ = 0.0;
    open_ = true;
    belowSamples_ = 0;
    gainDb_ = 0.0;

    wetMix_ = wanted_.bypassed ? 0.0 : 1.0;
    chunkSamplesLeft_ = 0;

    side_ = {};

    lastLevelDb_ = kLevelFloorDb;
    meter_.reset();
    openAtBlockEnd_.store(1.0);
}

void GateModule::setSettings(const GateSettings& settings) noexcept { wanted_ = limitedSettings(settings); }

void GateModule::applyBallistics() noexcept {
    attack_ = coefficientFor(applied_.attackMs, sampleRate_);
    release_ = coefficientFor(applied_.releaseMs, sampleRate_);
    holdSamples_ = static_cast<int>(std::lround(applied_.holdMs * 0.001 * sampleRate_));
}

void GateModule::beginChunk() noexcept {
    const bool ballisticsChanged = wanted_.attackMs != applied_.attackMs || wanted_.releaseMs != applied_.releaseMs || wanted_.holdMs != applied_.holdMs;
    const bool sourceChanged = wanted_.listen != applied_.listen;
    applied_ = wanted_;
    if (ballisticsChanged) applyBallistics();

    // What the follower remembers is of the source it was hearing. Left to the new one it reads as level for a few
    // ms. The gain itself is not touched, so it moves by its own attack and release.
    if (sourceChanged) peak_ = 0.0;
}

double GateModule::measure(double first, double second) noexcept {
    const double input = std::max(std::abs(first), std::abs(second));
    peak_ = std::max(input, peak_ * levelDecay_);
    if (peak_ < kInaudibleState) peak_ = 0.0;  // Otherwise silence leaves it decaying through denormals.
    return peak_ > kLevelFloor ? 20.0 * std::log10(peak_) : kLevelFloorDb;
}

void GateModule::decide(double levelDb, bool sourceHeard) noexcept {
    if (!sourceHeard) {
        open_ = true;
        belowSamples_ = 0;
        return;
    }

    const double lowerEdgeDb = applied_.thresholdDb - applied_.hysteresisDb;
    if (levelDb >= applied_.thresholdDb) {
        open_ = true;
        belowSamples_ = 0;
    } else if (levelDb >= lowerEdgeDb) {
        belowSamples_ = 0;  // Back above the hysteresis, so the hold starts again.
    } else if (open_ && ++belowSamples_ >= holdSamples_) {
        open_ = false;
    }
}

void GateModule::playSegment(double* left, double* right, SidechainView side, int numSamples) noexcept {
    const bool mono = right == nullptr;
    const double* const sideLeft = side.left;
    const double* const sideRight = side.right;
    const bool hearsSide = applied_.listen == ListenTo::Sidechain;
    const bool sourceHeard = !hearsSide || side.routed();

    for (int n = 0; n < numSamples; ++n) {
        const double dryLeft = zeroIfNotFinite(left[n]);
        const double dryRight = mono ? 0.0 : zeroIfNotFinite(right[n]);

        // Nothing routed reads as silence, and keeps the gate open in decide().
        double first = 0.0;
        double second = 0.0;
        if (!hearsSide) {
            first = forDetector(dryLeft);
            second = mono ? first : forDetector(dryRight);
        } else if (sourceHeard) {
            first = forDetector(sideLeft[n]);
            second = sideRight == nullptr ? first : forDetector(sideRight[n]);
        }

        const double levelDb = measure(first, second);
        decide(levelDb, sourceHeard);

        // Opening is the attack and closing the release, so a range moved while shut goes the way it moves.
        gainDb_ = moved(gainDb_, open_ ? 0.0 : applied_.rangeDb, attack_, release_);

        lastLevelDb_ = levelDb;
        loudestThisBlockDb_ = std::max(loudestThisBlockDb_, levelDb);
        largestThisBlockDb_ = std::max(largestThisBlockDb_, 0.0 - gainDb_);  // Not -gainDb_, which would be -0 for none.

        const double gain = gainDb_ == 0.0 ? 1.0 : std::exp(kDbToLog * gainDb_);
        const double wetLeft = dryLeft * gain;
        const double wetRight = dryRight * gain;

        wetMix_ = fadeStepped(wetMix_, applied_.bypassed, fade_.step);
        left[n] = crossfadedFinite(dryLeft, wetLeft, wetMix_);  // The fade can overflow on inputs near the limit of a double.
        if (!mono) right[n] = crossfadedFinite(dryRight, wetRight, wetMix_);
    }
}

void GateModule::process(double* left, double* right, int numSamples) noexcept {
    if (left == nullptr || numSamples <= 0) return;

    const bool mono = right == nullptr;
    largestThisBlockDb_ = 0.0;
    loudestThisBlockDb_ = kLevelFloorDb;

    const SidechainView side = side_.slice(0, numSamples);
    runInChunks(numSamples, chunkSamplesLeft_, [&] { beginChunk(); }, [&](int done, int n) {
        playSegment(left + done, mono ? nullptr : right + done, side.slice(done, n), n);
    });

    // The sidechain is only good for these samples.
    side_ = {};

    openAtBlockEnd_.store(open_ ? 1.0 : 0.0);
    meter_.publish(0.0 - gainDb_, largestThisBlockDb_, loudestThisBlockDb_, lastLevelDb_);
}

}  // namespace smartq::dsp
