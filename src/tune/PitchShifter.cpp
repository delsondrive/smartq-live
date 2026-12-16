#include "tune/PitchShifter.h"

#include <algorithm>
#include <cmath>

namespace sqlive::tune {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kSmoothRead = 2;          // a read at least this far back has all four of the cubic's samples in hand
constexpr double kLowestHz = 60.0;      // the longest period the shifter is sized for: under every voice's range
constexpr double kHighestHz = 1500.0;
constexpr double kLowestRatio = 0.5;
constexpr double kHighestRatio = 2.0;
constexpr int kSearchMost = 64;         // the period search looks at most this many samples either side of the detector's

// `value` brought into [0, length).
double wrapped(double value, double length) noexcept {
    double r = std::fmod(value, length);
    if (r < 0.0) r += length;
    return r >= length ? 0.0 : r;
}

}  // namespace

int delayFor(Voice voice, double sampleRate) noexcept {
    const double longestPeriod = sampleRate / rangeOf(voice).lowHz;
    const int needed = static_cast<int>(std::ceil(longestPeriod * 0.5)) + kSmoothRead;
    const double mostMs = voice == Voice::Low ? 8.0 : 5.0;
    const int most = static_cast<int>(std::floor(sampleRate * mostMs / 1000.0));
    return std::min(needed, most);
}

void PitchShifter::prepare(double sampleRate, int delaySamples) {
    delay_ = std::max(0, delaySamples);
    shortestPeriod_ = std::max(4.0, sampleRate / kHighestHz);
    longestPeriod_ = sampleRate / kLowestHz;
    // The deepest read: an offset of up to the delay and two periods, a resampled grain's sweep of up to a period, and
    // the period search's window and lags past that.
    const int deepest = delay_ + static_cast<int>(std::ceil(5.0 * longestPeriod_)) + kSearchMost + 16;
    int size = 1;
    while (size < deepest) size <<= 1;
    ring_.assign(static_cast<std::size_t>(size), 0.0f);
    mask_ = size - 1;
    reset();
}

void PitchShifter::reset() noexcept {
    std::fill(ring_.begin(), ring_.end(), 0.0f);
    write_ = 0;
    count_ = 0;
    newestAge_ = 1.0e9;   // long ago, so the first grain starts at once
    newestOffset_ = static_cast<double>(delay_);
}

float PitchShifter::process(float x, double ratio, double periodSamples, bool keepFormants) noexcept {
    if (ring_.empty()) return x;
    write_ = (write_ + 1) & mask_;
    ring_[static_cast<std::size_t>(write_)] = x;

    if (!std::isfinite(ratio)) ratio = 1.0;
    ratio = std::clamp(ratio, kLowestRatio, kHighestRatio);
    const double period = std::isfinite(periodSamples) ? std::clamp(periodSamples, shortestPeriod_, longestPeriod_)
                                                       : 0.5 * longestPeriod_;
    const double spacing = period / ratio;
    const bool resample = !keepFormants && ratio != 1.0;
    // Kept formants want grains two input periods long, widened when grains are far apart so that neighbours overlap.
    const double halfLength = resample ? spacing : std::max(period, 0.6 * spacing);
    if (newestAge_ >= spacing - halfLength) startGrain(ratio, period, spacing, halfLength, resample);

    const bool allExact = std::all_of(grains_.begin(), grains_.begin() + count_, [](const Grain& g) { return g.exact; });
    float out = sampleAgo(delay_);
    if (!allExact) {
        double sum = 0.0, weight = 0.0;
        for (int i = 0; i < count_; ++i) {
            const Grain& g = grains_[static_cast<std::size_t>(i)];
            const double w = 0.5 + 0.5 * std::cos(kPi * g.age / g.halfLength);
            sum += w * read(g.offset - g.age * (g.speed - 1.0));
            weight += w;
        }
        if (weight > 1.0e-9) out = static_cast<float>(sum / weight);
    }

    for (int i = 0; i < count_;) {
        Grain& g = grains_[static_cast<std::size_t>(i)];
        g.age += 1.0;
        if (g.age >= g.halfLength) g = grains_[static_cast<std::size_t>(--count_)];
        else ++i;
    }
    newestAge_ += 1.0;
    return out;
}

void PitchShifter::startGrain(double ratio, double period, double spacing, double halfLength, bool resample) noexcept {
    const double age = std::min(newestAge_ - spacing, 0.0);
    const double step = newestAge_ - age;   // the spacing, or more after a gap
    const bool exact = ratio == 1.0;
    double offset = static_cast<double>(delay_);
    if (!exact) {
        // On from the last offset by the step, less whole periods of the stretch being played, so the wave carries on.
        const double local = periodNear(period, newestOffset_);
        const double sweep = resample ? std::abs(period - spacing) : 0.0;
        const double lowest = std::max(kSmoothRead + sweep, static_cast<double>(delay_) - 0.5 * local);
        offset = lowest + wrapped(newestOffset_ + step - lowest, local);
    }
    if (count_ == kMaxGrains) {   // never at ratios of 0.5 to 2; the oldest goes if it ever is
        int oldest = 0;
        for (int i = 1; i < count_; ++i)
            if (grains_[static_cast<std::size_t>(i)].age > grains_[static_cast<std::size_t>(oldest)].age) oldest = i;
        grains_[static_cast<std::size_t>(oldest)] = grains_[static_cast<std::size_t>(--count_)];
    }
    grains_[static_cast<std::size_t>(count_++)] = {age, halfLength, offset, resample ? ratio : 1.0, exact};
    newestAge_ = age;
    newestOffset_ = offset;
}

// The period of the input around `offset` samples ago: the lag within a few percent of the detector's that best repeats
// a period's worth of it, between whole samples by a parabola. With nothing to go on (silence) it is the detector's.
double PitchShifter::periodNear(double approx, double offset) const noexcept {
    const int window = std::clamp(static_cast<int>(approx), 16, 512);
    const int reach = std::min(kSearchMost, static_cast<int>(std::ceil(approx * 0.04)) + 2);
    const int centre = static_cast<int>(std::lround(approx));
    const int firstLag = std::max(2, centre - reach);
    const int lastLag = centre + reach;
    const int start = std::max(0, static_cast<int>(std::lround(offset)) - window / 2);

    std::array<double, 2 * kSearchMost + 3> score{};
    int best = centre;
    for (int lag = firstLag; lag <= lastLag; ++lag) {
        double s = 0.0;
        for (int ago = start; ago < start + window; ++ago) {
            const double d = static_cast<double>(sampleAgo(ago)) - static_cast<double>(sampleAgo(ago + lag));
            s += d * d;
        }
        score[static_cast<std::size_t>(lag - firstLag)] = s;
    }
    for (int lag = firstLag; lag <= lastLag; ++lag)
        if (score[static_cast<std::size_t>(lag - firstLag)] < score[static_cast<std::size_t>(best - firstLag)]) best = lag;
    if (best == centre && score[static_cast<std::size_t>(best - firstLag)] == 0.0) return approx;

    double refined = best;
    if (best > firstLag && best < lastLag) {
        const double a = score[static_cast<std::size_t>(best - 1 - firstLag)];
        const double b = score[static_cast<std::size_t>(best - firstLag)];
        const double c = score[static_cast<std::size_t>(best + 1 - firstLag)];
        const double denominator = a - 2.0 * b + c;
        if (denominator > 0.0) refined += std::clamp(0.5 * (a - c) / denominator, -0.5, 0.5);
    }
    return refined;
}

// The input `ago` samples back, between samples by a Catmull-Rom cubic. At a whole number of samples it is that sample
// exactly.
float PitchShifter::read(double ago) const noexcept {
    const double back = std::ceil(ago);
    const int whole = static_cast<int>(back);
    const double t = back - ago;
    const double y0 = sampleAgo(whole + 1), y1 = sampleAgo(whole), y2 = sampleAgo(whole - 1), y3 = sampleAgo(whole - 2);
    const double c1 = 0.5 * (y2 - y0);
    const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
    const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return static_cast<float>(((c3 * t + c2) * t + c1) * t + y1);
}

}  // namespace sqlive::tune
