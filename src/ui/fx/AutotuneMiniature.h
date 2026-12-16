#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "ui/fx/ModuleMiniature.h"

namespace sqlive::ui::fx {

// The Autotune card's picture (the live-mics mockup's #autotune .mcard.tn): a phrase as sung (ember, wavering) and as
// corrected (a violet staircase on its notes). A drawing, the same whatever the settings, faint while it is switched off.
class AutotuneMiniature final : public smartq::ModuleMiniature {
public:
    AutotuneMiniature() = default;

    bool update(double) override { return false; }   // it never moves
    bool isSample() const override { return true; }

    void paint(juce::Graphics&) override;
};

}  // namespace sqlive::ui::fx
