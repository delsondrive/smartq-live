#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace sqlive::ui {

// What the Song editor's footer says (the mockup's .foot).
struct EditorFooterWords {
    juce::String bar, time;                                       // "33.1", "2:14": where the cursor is
    juce::String solo;                                            // "Solo: Guitar, Keys", or ""
    juce::String saved;                                           // "Saved ✓", "Saving…", or why it couldn't be saved
    bool saveFailed = false;
    bool mixerKeys = false;                                       // the mixer under the tracks has the keyboard (a strip selected)
    juce::String message;                                         // the status line: "Synth now plays “Synth v2.wav”. …", or ""
    bool messageOk = true;                                        // done (a mint ✓) or why it couldn't (in danger)
    bool undo = false;                                            // an "Undo" link after the message
};

// The footer, in its 12 px gutters: "Bar 33.1" (the bar in mint), the time, then the key hints (the tracks': Space play
// from the cursor, Del delete, Ctrl+Z undo; or, while the mixer has the keyboard, the mixer's as the mockup's #editor:
// Space play, ↑ ↓ level, ← → pan, Tab next strip, S solo); on the right how the save went (mint once saved, danger when it
// failed), and before it the soloed parts in caution while any is soloed. A hairline along its top. While there is a
// message (the mockup song-parts #replaced's .status), it stands in place of the key hints: a mint ✓ and the sentence in
// dim (or the sentence in danger), shortened to fit, then "Undo" in mint semibold when asked for. Returns where "Undo" is
// drawn, for the page's clicks; empty when it isn't.
juce::Rectangle<int> paintEditorFooter(juce::Graphics&, juce::Rectangle<int> footer, const EditorFooterWords&);

}  // namespace sqlive::ui
