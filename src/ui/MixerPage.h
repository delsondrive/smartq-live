#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Session.h"
#include "ui/MixerPanel.h"
#include "ui/Widgets.h"

namespace sqlive::ui {

// The Outputs tab: each output's own mix (how much of each role that output gets, and where it sits, in every song). This
// song's mix is the Song editor's, under its tracks. A header row (the top bar has no room for a page's controls at the
// smallest window, so they sit in a row of their own just under it): "Levels for" and a switch of the chosen rig's outputs
// (a dropdown of the same when the switch doesn't fit), then the output's line: its label as the label pill, its channels
// ("OUT 1/2") and the sentence from the state ("What the headphones hears: no bvs. This mix is the same in every song."),
// shortened to what is left of the row. Below, the MixerPanel on that output, the whole width: the roles' strips, then the
// output's own strip with its trim, its meter and in Edit mode its Effects box. With no output in the rig, a sentence
// saying where to add one instead of the panel.
//
// The output shown is the one chosen, else the rig's first; one that leaves the rig gives the first. Nothing on it depends
// on a song: the meters show whatever plays. It changes nothing itself: levels go through Session::setLevel and setMute,
// which decide (a command in Edit mode, tonight's level in Show mode). It refreshes on Session::changes() while visible,
// and when it is shown again.
class MixerPage : public juce::Component, private juce::ChangeListener {
public:
    static const juce::String noOutputs;                         // "No outputs yet. Add one in Setup."

    explicit MixerPage(app::Session&);
    ~MixerPage() override;

    void chooseOutput(const juce::String& outputId);              // what the "Levels for" switch does; "" = the rig's first
    juce::String outputId() const { return outputId_; }           // the output shown; "" with none in the rig
    MixerPanel& panel() { return panel_; }

    juce::Rectangle<int> headerBounds() const { return header_; }   // for tests
    juce::String headerLine() const;                              // for tests: "In-ears · OUT 1/2 · What the…"
    int layoutsDone() const { return layouts_done_; }             // for tests: how many times the page was laid out
    void tickMeters(double nowMs);                                // a frame of the strips' meters (the screenshots)

    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void refresh(bool force = false);
    void applyPanelState();                                       // the panel's state changed: the switch and the header line
    void layOutAgain();

    app::Session& session_;
    juce::String outputId_;
    juce::StringArray outputIds_, options_;                       // the rig's outputs, as last given to the switch
    int shownChosen_ = -1;                                        // the switch's choice as last set
    MixerState shownLine_;                                        // its panel* fields as last laid out
    bool fresh_ = false;
    int layouts_done_ = 0;

    MixerPanel panel_;
    Segmented levelsFor_;
    Choice levelsForList_;

    // Laid out by resized(), drawn by paint().
    juce::Rectangle<int> header_, levelsForLabel_, line_, empty_;
};

}  // namespace sqlive::ui
