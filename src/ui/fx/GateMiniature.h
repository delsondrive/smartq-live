#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/GateModule.h"
#include "ui/fx/params/Parameters.h"
#include "ui/fx/ModuleMiniature.h"

namespace smartq {

// A Gate's miniature: the history's level as an area, the threshold as a dashed line in its accent, and the gate's gain as a line,
// high while it's open and low while it's shut. It draws at the column's rate at most, and repaints only when the history has moved
// or the threshold or the range has changed. A sample is drawn from a built-in passage of phrases and gaps, and never moves.
class GateMiniature final : public ModuleMiniature {
public:
    GateMiniature(ChainHost&, int slot, MiniatureData = MiniatureData::Stored);

    bool update(double dtSeconds) override;
    bool isSample() const override { return sample_; }

    void paint(juce::Graphics&) override;

private:
    GateParams params_;
    dsp::GateSettings settings_;
    bool sample_ = false;
    unsigned seenVersion_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GateMiniature)
};

}  // namespace smartq
