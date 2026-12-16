#pragma once

#include <type_traits>

#include "dsp/BandProcessor.h"
#include "dsp/Module.h"
#include "dsp/ModuleSupport.h"
#include "dsp/ReductionMeter.h"
#include "dsp/Types.h"

namespace smartq::dsp {

// The one module whose neutral settings do something: a gate at 0 dB of range would do nothing until two controls were set, so a
// fresh one shuts only below -80 dBFS, which is below anything in a track.
struct GateSettings {
    double thresholdDb = -80.0, rangeDb = -80.0, attackMs = 1.0, holdMs = 50.0, releaseMs = 100.0, hysteresisDb = 3.0;
    ListenTo listen = ListenTo::ThisTrack;
    bool bypassed = false;

    bool operator==(const GateSettings&) const = default;  // so that a test can compare all of it, and a new field is compared too
};

// The gate, as a module of a chain: the larger of the source's two channels through a peak follower, a state that opens at the
// threshold and closes once the level has stayed below it less the hysteresis for the hold time, and one gain on both channels
// that a one-pole in dB moves between 0 and the range. Every sample's work is the same whatever the block, and new settings are
// taken up at the next chunk, wherever that falls.
//
// A fresh gate, and one that has just been reset, is open: audio that begins loud is not chopped, and a gate that has heard
// nothing has nothing to shut. With Sidechain chosen and nothing routed it stays open as well, so that the module can't mute a
// track whose sidechain was never connected.
//
// The detector always runs, and the audio always goes through the gain, so like Dynamic it never says it's idle.
class GateModule final : public Module {
public:
    void setSettings(const GateSettings& settings) noexcept;  // at the start of a block
    bool isOpen() const noexcept { return openAtBlockEnd_.load() != 0.0; }  // any thread, as the latest block ended

    // The delay these settings ask for at a rate, in samples. A gate has none; the one place it is said, as Dynamic's is.
    static constexpr int latencyFor(const GateSettings&, double) noexcept { return 0; }

    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process(double* left, double* right, int numSamples) noexcept override;

    // Takes on everything of the other's, part-way through a chunk, a hold or a fade. The compiler's own assignment does the
    // work, so a new member can't be missed, and nothing here allocates.
    void copyStateFrom(const Module& sameTypeOfModule) noexcept override { *this = static_cast<const GateModule&>(sameTypeOfModule); }

    void hearSidechain(SidechainView side) noexcept override { side_ = side; }
    ReductionMeter* reductionMeter() noexcept override { return &meter_; }  // how far it's shut, and the level it detects

private:
    void applyBallistics() noexcept;
    void beginChunk() noexcept;
    double measure(double first, double second) noexcept;
    void decide(double levelDb, bool sourceHeard) noexcept;
    void playSegment(double* left, double* right, SidechainView side, int numSamples) noexcept;

    double sampleRate_ = 48000.0;
    BypassFade fade_;
    double levelDecay_ = 0.0;  // The follower's fall for one sample.

    // What's been asked for, and what the chunk now playing is using.
    GateSettings wanted_{}, applied_{};
    int chunkSamplesLeft_ = 0;

    double attack_ = 1.0, release_ = 1.0;
    int holdSamples_ = 0;

    double peak_ = 0.0;  // The follower, in amplitude: it rises at once, and falls to nothing by a one-pole.

    bool open_ = true;
    int belowSamples_ = 0;  // How long the level has been under the lower edge while open.
    double gainDb_ = 0.0;   // 0 or below, in dB: the audio's gain.

    double wetMix_ = 1.0;

    SidechainView side_;

    double largestThisBlockDb_ = 0.0, loudestThisBlockDb_ = 0.0, lastLevelDb_ = 0.0;

    // The audio thread is the one writer. Each one taken while a block publishes can miss that block at most, and only
    // if what's already there is larger.
    ReductionMeter meter_;
    SharedDouble openAtBlockEnd_;
};

// What makes a copy complete is that the compiler writes it, and what makes it safe on the audio thread is that this holds.
static_assert(std::is_nothrow_copy_assignable_v<GateModule>);

}  // namespace smartq::dsp
