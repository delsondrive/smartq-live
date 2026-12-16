#include "tune/PitchDetector.h"

#include <algorithm>
#include <cmath>

namespace sqlive::tune {

namespace {

constexpr double kVoicedBelow = 0.15;       // YIN minimum under this: periodic enough to be a voice
constexpr double kPickBelow = 0.10;         // the first dip under this is the period (avoids octave-down picks)
constexpr double kQuietMeanSquare = 1.0e-5; // -50 dBFS RMS, as a mean square

}  // namespace

void PitchDetector::prepare(double sampleRate, Voice voice) {
    sampleRate_ = sampleRate;
    const VoiceRange range = rangeOf(voice);
    window_ = static_cast<int>(std::ceil(sampleRate / range.lowHz));
    maxLag_ = window_ + 2;
    minLag_ = std::max(2, static_cast<int>(std::floor(sampleRate / range.highHz)));
    size_ = window_ + maxLag_ + 2;
    history_.assign(static_cast<std::size_t>(size_) * 2, 0.0f);
    difference_.assign(static_cast<std::size_t>(maxLag_) + 1, 0.0);
    normalised_.assign(static_cast<std::size_t>(maxLag_) + 1, 1.0);
    reset();
}

void PitchDetector::reset() noexcept {
    std::fill(history_.begin(), history_.end(), 0.0f);
    std::fill(difference_.begin(), difference_.end(), 0.0);
    std::fill(normalised_.begin(), normalised_.end(), 1.0);
    position_ = 0;
    sinceEstimate_ = 0;
    energy_ = 0.0;
    estimate_ = {};
}

void PitchDetector::push(const float* in, int frames) noexcept {
    if (size_ == 0) return;
    double* const d = difference_.data();
    for (int i = 0; i < frames; ++i) {
        float* const h = history_.data();
        h[position_] = in[i];
        h[position_ + size_] = in[i];
        const float* const now = h + position_ + size_;      // now[-k] is the sample k ago
        const double x = static_cast<double>(now[0]);
        const double old = static_cast<double>(now[-window_]);
        const float* const oldBase = now - window_;
        // Each lag's sum gains the newest squared difference and loses the one that left the window.
        for (int lag = 1; lag <= maxLag_; ++lag) {
            const double a = x - static_cast<double>(now[-lag]);
            const double b = old - static_cast<double>(oldBase[-lag]);
            d[lag] += a * a - b * b;
        }
        energy_ += x * x - old * old;
        if (++position_ == size_) position_ = 0;
        if (++sinceEstimate_ == kHop) {
            sinceEstimate_ = 0;
            estimate();
        }
    }
}

void PitchDetector::estimate() noexcept {
    estimate_ = {};
    if (energy_ / static_cast<double>(window_) < kQuietMeanSquare) return;

    // The cumulative mean normalised difference: 1 where nothing repeats, near 0 at the period.
    double running = 0.0;
    normalised_[0] = 1.0;
    for (int lag = 1; lag <= maxLag_; ++lag) {
        running += std::max(0.0, difference_[static_cast<std::size_t>(lag)]);
        normalised_[static_cast<std::size_t>(lag)] =
            running > 0.0 ? std::max(0.0, difference_[static_cast<std::size_t>(lag)]) * lag / running : 1.0;
    }

    int pick = -1;
    for (int lag = minLag_; lag < maxLag_; ++lag) {
        if (normalised_[static_cast<std::size_t>(lag)] < kPickBelow) {
            pick = lag;
            while (pick + 1 < maxLag_ && normalised_[static_cast<std::size_t>(pick) + 1] < normalised_[static_cast<std::size_t>(pick)]) ++pick;
            break;
        }
    }
    if (pick < 0) {
        double best = 2.0;
        for (int lag = minLag_; lag < maxLag_; ++lag) {
            if (normalised_[static_cast<std::size_t>(lag)] < best) {
                best = normalised_[static_cast<std::size_t>(lag)];
                pick = lag;
            }
        }
    }
    if (pick < 0) return;
    const double minimum = normalised_[static_cast<std::size_t>(pick)];
    if (minimum >= kVoicedBelow) return;

    // A parabola through the minimum and its neighbours gives the period between whole samples.
    double period = pick;
    const double a = normalised_[static_cast<std::size_t>(pick) - 1];
    const double b = minimum;
    const double c = normalised_[static_cast<std::size_t>(pick) + 1];
    const double denominator = a - 2.0 * b + c;
    if (denominator > 1.0e-12) period += std::clamp(0.5 * (a - c) / denominator, -1.0, 1.0);

    estimate_.hz = sampleRate_ / period;
    estimate_.confidence = std::clamp(1.0 - minimum, 0.0, 1.0);
    estimate_.voiced = true;
}

}  // namespace sqlive::tune
