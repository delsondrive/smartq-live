#pragma once

#include <vector>

#include "tune/Scales.h"

namespace sqlive::tune {

struct PitchEstimate {
    double hz = 0.0;
    double confidence = 0.0;   // 0 to 1; how clean the period is
    bool voiced = false;
};

// Finds the pitch of a mono voice, YIN style: the difference function over a window of one period of the range's
// lowest note, searched over lags out to one more period (so two periods of input are in play), kept up to date
// one sample at a time. A new estimate is made every kHop samples counted from reset(), so the answer depends on
// the samples alone and never on how they were split into blocks. `voiced` means the YIN minimum is under 0.15 and
// the input is above -50 dBFS. prepare() allocates; nothing else does.
class PitchDetector {
public:
    static constexpr int kHop = 64;

    void prepare(double sampleRate, Voice voice);
    void reset() noexcept;
    void push(const float* in, int frames) noexcept;
    PitchEstimate current() const noexcept { return estimate_; }

private:
    void estimate() noexcept;

    double sampleRate_ = 48000.0;
    int window_ = 0;        // samples summed in each difference
    int maxLag_ = 0;
    int minLag_ = 0;
    int size_ = 0;          // the history's length; it is stored twice so any stretch of it is contiguous
    int position_ = 0;
    int sinceEstimate_ = 0;
    double energy_ = 0.0;   // sum of squares over the window
    std::vector<float> history_;
    std::vector<double> difference_;
    std::vector<double> normalised_;
    PitchEstimate estimate_;
};

}  // namespace sqlive::tune
