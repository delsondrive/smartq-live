#include "tune/Autotune.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace sqlive::tune {

namespace {

constexpr int kHop = PitchDetector::kHop;
constexpr double kCrossfadeSeconds = 0.020;
constexpr double kAverageSeconds = 0.075;    // each of the average's two smoothings: about 150 ms in all
constexpr double kSettleSeconds = 0.020;     // after an onset or a new note the average is the voice itself for this long
constexpr double kLetGoSeconds = 0.010;
constexpr double kHumanizeSeconds = 0.300;
constexpr double kHumanizeMost = 4.0;
constexpr double kNewNoteMargin = 0.3;       // semitones nearer another note before the voice is taken to be on it
constexpr double kLandedBelow = 0.0005;      // semitones (0.05 cents): letting go, this close is as sung
constexpr double kGlideRate = 2.0;           // semitones a second: the voice moving at least this fast one way is gliding

double semitonesOf(double hz) noexcept { return 69.0 + 12.0 * std::log2(hz / 440.0); }

std::uint64_t packed(float sungHz, float correctedHz) noexcept {
    return (static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(sungHz)) << 32) | std::bit_cast<std::uint32_t>(correctedHz);
}

TuneReading unpacked(std::uint64_t value) noexcept {
    TuneReading r;
    r.sungHz = std::bit_cast<float>(static_cast<std::uint32_t>(value >> 32));
    r.correctedHz = std::bit_cast<float>(static_cast<std::uint32_t>(value & 0xFFFFFFFFu));
    r.voiced = r.sungHz > 0.0f;
    return r;
}

}  // namespace

Autotune::Autotune() = default;
Autotune::~Autotune() = default;

void Autotune::prepare(double sampleRate, int delaySamples, int maxBlockFrames) {
    (void) maxBlockFrames;
    rate_ = sampleRate;
    const int delay = std::max(0, delaySamples);
    delay_.store(delay, std::memory_order_relaxed);
    shifter_.prepare(sampleRate, delay);
    for (std::size_t v = 0; v < detectors_.size(); ++v) detectors_[v].prepare(sampleRate, static_cast<Voice>(v));
    detector_ = nullptr;

    int size = 1;
    while (size <= delay) size <<= 1;
    dry_.assign(static_cast<std::size_t>(size), 0.0f);
    dryMask_ = size - 1;
    dryWrite_ = 0;

    if (!history_) history_ = std::make_unique<std::atomic<std::uint64_t>[]>(kHistory);
    for (int i = 0; i < kHistory; ++i) history_[static_cast<std::size_t>(i)].store(0, std::memory_order_relaxed);
    written_.store(0, std::memory_order_release);
    reading_.store(0, std::memory_order_relaxed);

    gainStep_ = 1.0 / (kCrossfadeSeconds * sampleRate);
    averageStep_ = 1.0 - std::exp(-kHop / (kAverageSeconds * sampleRate));
    AutotuneSettings latest = settings_;
    pending_.readIfNew(latest);
    take(latest);
    active_ = wantActive_.load(std::memory_order_relaxed);
    gain_ = active_ ? 1.0 : 0.0;
    target_ = wantTarget_.load(std::memory_order_relaxed);
    phase_ = 0;
    voiced_ = false;
    haveNote_ = false;
    period_ = sampleRate / 200.0;
    slow_ = slowGoal_ = fast_ = 0.0;
    slowGlide_ = 1.0;
    lettingGo_ = true;
    keepInside_ = false;
    gliding_ = false;
    followedVoice_ = false;
    glideWay_ = 0;
    recentAt_ = 0;
    lastCorrection_ = 0.0;
    ratio_ = 1.0;
}

void Autotune::setSettings(const AutotuneSettings& settings) noexcept { pending_.write(settings); }

void Autotune::setActive(bool active) noexcept { wantActive_.store(active, std::memory_order_relaxed); }

void Autotune::setTarget(int midiNote) noexcept { wantTarget_.store(std::clamp(midiNote, 0, 127), std::memory_order_relaxed); }

void Autotune::clearTarget() noexcept { wantTarget_.store(-1, std::memory_order_relaxed); }

TuneReading Autotune::reading() const noexcept { return unpacked(reading_.load(std::memory_order_relaxed)); }

void Autotune::process(float* inOut, int frames) noexcept {
    if (dry_.empty() || detector_ == nullptr) return;
    while (frames > 0) {
        if (phase_ == 0) hop();
        const int n = std::min(frames, kHop - phase_);
        runSegment(inOut, n);
        inOut += n;
        frames -= n;
        phase_ += n;
        if (phase_ == kHop) phase_ = 0;
    }
}

// The settings take effect: a new voice type starts its detector afresh (at a hop, so its count stays in step), and a
// new set of notes has the note chosen afresh.
void Autotune::take(const AutotuneSettings& settings) noexcept {
    AutotuneSettings s = settings;
    s.speedMs = std::max(0.0, s.speedMs);
    s.humanize = std::clamp(s.humanize, 0.0, 1.0);
    s.toleranceCents = std::max(0.0, s.toleranceCents);
    s.vibrato = std::clamp(s.vibrato, 0.0, 1.0);
    const auto voice = std::min<std::size_t>(static_cast<std::size_t>(s.voice), detectors_.size() - 1);
    if (detector_ != &detectors_[voice]) {
        detector_ = &detectors_[voice];
        detector_->reset();
    }
    const std::uint16_t notes = scaleNotes(s);
    if (notes != notes_) haveNote_ = false;
    notes_ = notes;
    settings_ = s;
}

void Autotune::hop() noexcept {
    AutotuneSettings latest;
    if (pending_.readIfNew(latest)) take(latest);
    active_ = wantActive_.load(std::memory_order_relaxed);
    const int target = wantTarget_.load(std::memory_order_relaxed);
    if (target != target_) {
        target_ = target;
        haveNote_ = false;
    }

    const PitchEstimate estimate = detector_->current();
    if (!estimate.voiced || !(estimate.hz > 0.0)) {
        // Nothing pitched: let go, and once let go pass the voice through as it is.
        voiced_ = false;
        haveNote_ = false;
        slowGoal_ = 0.0;
        fast_ = 0.0;
        slowGlide_ = stepFor(kLetGoSeconds);
        lettingGo_ = true;
        publish(0.0f, 0.0f);
        return;
    }

    const double hopSeconds = kHop / rate_;
    const double sung = semitonesOf(estimate.hz);
    period_ = rate_ / estimate.hz;
    const bool onset = !voiced_;
    if (onset) {
        voiced_ = true;
        sinceSettle_ = 0.0;
        held_ = 0.0;
        recent_.fill(sung);
    } else {
        sinceSettle_ += hopSeconds;
        held_ += hopSeconds;
    }
    // How far the voice has moved over the last kGlideHops hops.
    const double moved = sung - recent_[static_cast<std::size_t>(recentAt_)];
    recent_[static_cast<std::size_t>(recentAt_)] = sung;
    recentAt_ = (recentAt_ + 1) % kGlideHops;

    double note;
    bool voiceMoved = false;
    if (target_ >= 0) {
        note = target_;
    } else {
        const double nearest = nearestNote(sung, notes_);
        if (haveNote_ && std::abs(sung - note_) - std::abs(sung - nearest) <= kNewNoteMargin) {
            note = note_;
        } else {
            note = nearest;
            voiceMoved = haveNote_ && note != note_;
        }
    }
    if (voiceMoved) {
        // The singer has gone to a new note: as at an onset, his average starts afresh from where he is and the pull
        // starts from as sung, so the speed glides the new note in from where he put it (the old note's correction is
        // not carried over onto it, nor its average).
        slow_ = 0.0;
        sinceSettle_ = 0.0;
    }
    const bool noteMoved = !haveNote_ || note != note_;
    if (noteMoved) held_ = 0.0;
    note_ = note;
    haveNote_ = true;

    // A scoop or a slide into the note is not vibrato: from an onset or a new note, the average is the voice itself for
    // the settle time and then for as long as the voice keeps moving steadily the same way. A vibrato's swing turns
    // within about 90 ms; once the voice stops or turns, the average smooths on from where the voice then is (on the
    // note, after a scoop that lands on it), so nothing of the scoop is left over to be kept as swing.
    if (onset || voiceMoved) {
        gliding_ = true;
        glideWay_ = 0;
    }
    const double glideSpan = kGlideHops * hopSeconds;
    const int way = moved >= kGlideRate * glideSpan ? 1 : moved <= -kGlideRate * glideSpan ? -1 : 0;
    if (gliding_) {
        if (sinceSettle_ < kSettleSeconds) {
            if (way != 0) glideWay_ = way;
        } else if (way == 0 || way != glideWay_) {
            gliding_ = false;
        }
    }
    const bool followsVoice = sinceSettle_ < kSettleSeconds || gliding_;
    const bool keepToGap = followsVoice || followedVoice_;
    followedVoice_ = followsVoice;
    if (followsVoice) {
        averageA_ = averageB_ = sung;
    } else {
        averageA_ += averageStep_ * (sung - averageA_);
        averageB_ += averageStep_ * (averageA_ - averageB_);
    }

    // While it glides, the detector's answer is the pitch of a stretch older than the one being moved (its window and
    // lags, and a hop, against the delay), so the voice is taken where it has got to by now: else a fast scoop would
    // be moved past the note by the ground it covered in between.
    double average = averageB_;
    if (gliding_ && way != 0 && way == glideWay_) {
        const double window = std::ceil(rate_ / rangeOf(settings_.voice).lowHz);
        const double behind = std::max(0.0, (window + period_) * 0.5 + kHop - delay_.load(std::memory_order_relaxed));
        average += moved / glideSpan * (behind / rate_);
    }
    const double stretch = 1.0 + (kHumanizeMost - 1.0) * settings_.humanize * std::min(1.0, held_ / kHumanizeSeconds);
    slowGlide_ = stepFor(settings_.speedMs / 1000.0 * stretch);
    if (std::abs(average - note) * 100.0 <= settings_.toleranceCents) {
        slowGoal_ = 0.0;
        fast_ = 0.0;
        lettingGo_ = true;
    } else {
        slowGoal_ = note - average;
        fast_ = (settings_.vibrato - 1.0) * (sung - averageB_);
        lettingGo_ = false;
    }

    // The pull never takes the voice past the note while the voice is itself heading there: while the average is the
    // voice itself (and the hop after), once the slow part is between none and its goal it is kept there, so as the gap
    // closes the correction closes with it instead of lagging by the speed (which would carry the voice past the note).
    // It glides over freely from a note changed for it (a new target or new notes: the correction is still the old
    // note's) until it is back inside, and while letting go. Once the average smooths, its goal moves too slowly for
    // the speed to lag it, and a vibrato's small swings of the goal around none are left alone.
    const double least = std::min(0.0, slowGoal_), most = std::max(0.0, slowGoal_);
    const bool inside = slow_ >= least && slow_ <= most;
    if (lettingGo_ || !keepToGap) keepInside_ = false;
    else if (noteMoved || !keepInside_) keepInside_ = inside;
    else slow_ = std::clamp(slow_, least, most);
    publish(static_cast<float>(estimate.hz), static_cast<float>(estimate.hz * std::exp2((slow_ + fast_) / 12.0)));
}

void Autotune::runSegment(float* inOut, int frames) noexcept {
    std::array<float, kHop> clean;
    for (int i = 0; i < frames; ++i) {
        const float v = inOut[i];
        clean[static_cast<std::size_t>(i)] = std::isfinite(v) ? v : 0.0f;
    }
    detector_->push(clean.data(), frames);

    const int delay = delay_.load(std::memory_order_relaxed);
    for (int i = 0; i < frames; ++i) {
        const float x = clean[static_cast<std::size_t>(i)];
        dryWrite_ = (dryWrite_ + 1) & dryMask_;
        dry_[static_cast<std::size_t>(dryWrite_)] = x;
        const float dry = dry_[static_cast<std::size_t>((dryWrite_ - delay) & dryMask_)];

        slow_ += slowGlide_ * (slowGoal_ - slow_);
        if (lettingGo_ && std::abs(slow_) < kLandedBelow) slow_ = 0.0;
        const double correction = slow_ + fast_;
        if (correction != lastCorrection_) {
            lastCorrection_ = correction;
            ratio_ = correction == 0.0 ? 1.0 : std::exp2(correction / 12.0);
        }
        const float tuned = shifter_.process(x, ratio_, period_, settings_.formant);

        gain_ = active_ ? std::min(1.0, gain_ + gainStep_) : std::max(0.0, gain_ - gainStep_);
        inOut[i] = gain_ == 0.0 ? dry : gain_ == 1.0 ? tuned : static_cast<float>(dry + gain_ * (tuned - dry));
    }
}

void Autotune::publish(float sungHz, float correctedHz) noexcept {
    const std::uint64_t value = packed(sungHz, correctedHz);
    reading_.store(value, std::memory_order_relaxed);
    const std::uint64_t at = written_.load(std::memory_order_relaxed);
    history_[static_cast<std::size_t>(at % kHistory)].store(value, std::memory_order_relaxed);
    written_.store(at + 1, std::memory_order_release);
}

int Autotune::readHistory(std::uint64_t& position, TuneReading* out, int max) noexcept {
    if (!history_ || max <= 0) return 0;
    const std::uint64_t written = written_.load(std::memory_order_acquire);
    if (position > written) position = written;
    if (written - position > static_cast<std::uint64_t>(kHistory)) position = written - kHistory;
    int count = static_cast<int>(std::min<std::uint64_t>(written - position, static_cast<std::uint64_t>(max)));
    for (int i = 0; i < count; ++i)
        out[i] = unpacked(history_[static_cast<std::size_t>((position + static_cast<std::uint64_t>(i)) % kHistory)].load(std::memory_order_relaxed));

    // Entries the writer may have reached while they were copied (and the one it may be writing) are dropped.
    const std::uint64_t after = written_.load(std::memory_order_acquire);
    if (after + 1 > static_cast<std::uint64_t>(kHistory)) {
        const std::uint64_t oldestSafe = after + 1 - kHistory;
        if (position < oldestSafe) {
            const std::uint64_t lost = oldestSafe - position;
            if (lost >= static_cast<std::uint64_t>(count)) {
                position = oldestSafe;
                return 0;
            }
            std::copy(out + lost, out + count, out);
            count -= static_cast<int>(lost);
            position += lost;
        }
    }
    position += static_cast<std::uint64_t>(count);
    return count;
}

double Autotune::stepFor(double seconds) const noexcept {
    return seconds <= 0.0 ? 1.0 : 1.0 - std::exp(-1.0 / (seconds * rate_));
}

}  // namespace sqlive::tune
