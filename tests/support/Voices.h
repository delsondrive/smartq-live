#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

// Made-up voices for the autotune's tests: a sung note, noise, and an independent way to measure a pitch.
namespace sqlive::test {

constexpr double kTwoPi = 6.283185307179586;

// A note of harmonics 1 to 8 at 1/k amplitude (peak about 0.5). Vibrato swings +/- vibratoCents at vibratoHz; with
// glideFromCents the note starts that far off `hz` and slides to it over the first glideSeconds (100 ms by default).
inline std::vector<float> sungNote(double sampleRate, double hz, double seconds, double vibratoCents = 0.0,
                                   double vibratoHz = 5.5, double glideFromCents = 0.0, double glideSeconds = 0.1) {
    const int frames = static_cast<int>(std::llround(seconds * sampleRate));
    std::vector<float> out(static_cast<std::size_t>(frames));
    double phase = 0.0;
    for (int i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / sampleRate;
        double cents = vibratoCents * std::sin(kTwoPi * vibratoHz * t);
        if (glideFromCents != 0.0 && t < glideSeconds) cents += glideFromCents * (1.0 - t / glideSeconds);
        const double f = hz * std::pow(2.0, cents / 1200.0);
        phase += kTwoPi * f / sampleRate;
        if (phase > kTwoPi) phase -= kTwoPi;
        double v = 0.0;
        for (int k = 1; k <= 8; ++k) {
            if (f * k >= sampleRate * 0.5) break;
            v += std::sin(phase * k) / k;
        }
        out[static_cast<std::size_t>(i)] = static_cast<float>(0.2 * v);
    }
    return out;
}

// White noise, uniform in +/- 0.1732 (an RMS of 0.1, which is -20 dBFS). The same seed gives the same noise.
inline std::vector<float> whiteNoise(int frames, std::uint32_t seed) {
    std::vector<float> out(static_cast<std::size_t>(frames));
    std::uint32_t s = seed == 0 ? 1u : seed;
    for (float& v : out) {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        v = static_cast<float>((static_cast<double>(s) / 4294967296.0 * 2.0 - 1.0) * 0.1732);
    }
    return out;
}

// The pitch of a steady sound by normalised autocorrelation over lags for 50 Hz to 2 kHz: the shortest lag that
// is nearly as good as the best, refined by a parabola. Shares nothing with PitchDetector.
inline double measureHz(std::span<const float> x, double sampleRate) {
    const int minLag = std::max(2, static_cast<int>(sampleRate / 2000.0));
    const int maxLag = static_cast<int>(sampleRate / 50.0);
    const int n = static_cast<int>(x.size()) - maxLag - 2;
    if (n <= 0) return 0.0;
    std::vector<double> r(static_cast<std::size_t>(maxLag) + 2, 0.0);
    double best = -2.0;
    for (int lag = minLag; lag <= maxLag + 1; ++lag) {
        double xy = 0.0, xx = 0.0, yy = 0.0;
        for (int i = 0; i < n; ++i) {
            const double a = x[static_cast<std::size_t>(i)];
            const double b = x[static_cast<std::size_t>(i + lag)];
            xy += a * b;
            xx += a * a;
            yy += b * b;
        }
        r[static_cast<std::size_t>(lag)] = xx > 0.0 && yy > 0.0 ? xy / std::sqrt(xx * yy) : 0.0;
        best = std::max(best, r[static_cast<std::size_t>(lag)]);
    }
    for (int lag = minLag + 1; lag <= maxLag; ++lag) {
        const double v = r[static_cast<std::size_t>(lag)];
        if (v >= 0.98 * best && v >= r[static_cast<std::size_t>(lag) - 1] && v >= r[static_cast<std::size_t>(lag) + 1]) {
            const double a = r[static_cast<std::size_t>(lag) - 1], c = r[static_cast<std::size_t>(lag) + 1];
            const double den = a - 2.0 * v + c;
            const double shift = den < -1.0e-12 ? 0.5 * (a - c) / den : 0.0;
            return sampleRate / (lag + shift);
        }
    }
    return 0.0;
}

// How far `hz` is above `refHz`, in cents.
inline double centsBetween(double hz, double refHz) { return 1200.0 * std::log2(hz / refHz); }

}  // namespace sqlive::test
