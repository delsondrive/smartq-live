#pragma once

#include <array>
#include <vector>

#include "tune/Scales.h"

namespace sqlive::tune {

// The autotune's delay for a voice type, in samples: half the longest period the voice's range holds, plus the two
// samples a smooth read needs, but never more than 5 ms for Mid and High or 8 ms for Low.
int delayFor(Voice voice, double sampleRate) noexcept;

// Moves a voice's pitch in the time domain, one sample in and one out, with a fixed delay.
//
// The output is a run of grains, each a stretch of the input held back by its own offset and shaped by a raised cosine.
// Grains start one output period (the input's period divided by the ratio) apart, so the output repeats at the new
// pitch. Each grain's offset is the last one's moved on by that spacing less a whole number of input periods, chosen to
// stay within half a period of the delay; the period used for that is measured afresh on the stretch being played, so
// the splices fall where the wave repeats. Keeping formants, a grain plays its stretch at the speed it was sung, which
// keeps the voice's character; not keeping them, it plays the stretch faster or slower by the ratio, so the character
// moves with the pitch.
//
// A ratio of exactly 1 gives grains at exactly the delay, and once every grain playing is one of them the output is the
// input from exactly `delaySamples` ago, sample for sample. Otherwise the sound arrives within half a period of the delay
// (a little later for a low note moved far without keeping formants, whose grains need more of the past).
// prepare() allocates; nothing else does.
class PitchShifter {
public:
    void prepare(double sampleRate, int delaySamples);
    void reset() noexcept;

    // `ratio` is the pitch's multiplier (held to 0.5 to 2); `periodSamples` is the input's period, from the detector.
    float process(float x, double ratio, double periodSamples, bool keepFormants = true) noexcept;

    int delaySamples() const noexcept { return delay_; }

private:
    struct Grain {
        double age = 0.0;          // how far now is past the grain's centre, in samples (negative before it)
        double halfLength = 1.0;   // the raised cosine's half width
        double offset = 0.0;       // how far behind now the grain reads, at its centre
        double speed = 1.0;        // how fast it plays its stretch: 1 keeping formants, else the ratio
        bool exact = false;        // made at a ratio of exactly 1: reads the input at exactly the delay
    };
    static constexpr int kMaxGrains = 8;

    void startGrain(double ratio, double period, double spacing, double halfLength, bool resample) noexcept;
    double periodNear(double approx, double offset) const noexcept;
    float sampleAgo(int ago) const noexcept { return ring_[static_cast<std::size_t>((write_ - ago) & mask_)]; }
    float read(double ago) const noexcept;

    int delay_ = 0;
    double shortestPeriod_ = 4.0;
    double longestPeriod_ = 800.0;
    std::vector<float> ring_;
    int mask_ = 0;
    int write_ = 0;                 // where the newest sample is
    std::array<Grain, kMaxGrains> grains_{};
    int count_ = 0;
    double newestAge_ = 0.0;        // the newest grain's age, still counted after it ends
    double newestOffset_ = 0.0;     // the newest grain's offset
};

}  // namespace sqlive::tune
