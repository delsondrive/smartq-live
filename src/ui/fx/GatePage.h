#pragma once

#include "ui/fx/params/Parameters.h"
#include "ui/fx/HistoryPage.h"

namespace smartq {

class ChainHost;

// One Gate's page: the reading of how far it's turning the track down now, and whether it's open or shut, over the last six seconds:
// the level as a soft area, the threshold as a dashed line in the accent that can be dragged, the level it closes below
// (threshold - hysteresis) as a fainter one, and the gate's gain as a line, high while it's open and low while it's shut. Its
// controls are a row under them.
class GatePage final : public HistoryPage {
public:
    GatePage(ChainHost&, int slot);
    ~GatePage() override;

    // Where the threshold and the closing level are drawn in the history view, and where its gain line runs for a reduction.
    float thresholdLineY() const noexcept;
    float closingLineY() const noexcept;
    float gainLineY(double reductionDb) const noexcept;

    // "Open" or "Shut", and where that is written, in the page. Open while it's bypassed, or no audio is arriving, as nothing is shut.
    juce::String stateText() const { return readings_.value(state_); }
    juce::Rectangle<float> stateArea() const { return readings_.area(state_) + readings_.getPosition().toFloat(); }

private:
    class GateHistory;

    GateHistory& gateHistory() const noexcept;
    void followParameters(double dtSeconds) override;
    void followReadings(double dtSeconds) override;

    GateParams params_;
    int state_ = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GatePage)
};

}  // namespace smartq
