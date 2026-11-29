#pragma once

#include <functional>
#include <utility>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Session.h"
#include "ui/Widgets.h"

namespace sqlive::ui {

// What the PART card shows for a part of a song (the song-parts mockup's #part), in its words.
struct PartCardState {
    juce::String title;                                           // "PART · SYNTH"
    juce::String name, roleId;
    juce::String fileName;                                        // the part's file in the song's folder: "Synth.wav"
    juce::String fileFacts;                                       // "Stereo · 3:42 · 48 kHz", read from the file's header;
                                                                  // "The audio file is missing", "The audio file couldn't be read"
    bool missing = false;                                         // the file isn't there
    bool editable = false;                                        // Edit mode: the fields edit and the buttons show
    bool visible = false;                                         // the song has that part
    bool operator==(const PartCardState&) const = default;
};

// Reads the part's file header every time: the card itself does that only when the part or its file changes.
PartCardState makePartCardState(const app::Session&, const juce::String& songId, const juce::String& partId);

// The right-hand column's PART card, at the top while a part's track is selected: "PART · <NAME>", Name (typed: part.set,
// as Rename does), Role (a Choice of the band's part roles: part.set), the file as it is in the song's folder (its name,
// then "Stereo"/"Mono", its length and its rate), "Replace audio…" and "Remove" (onReplace, onRemove: the page asks), then
// in dim "Or drop a new file on its track. It keeps its level, pan, effects and automation." (or, after a replace that
// made the song longer, that warning in caution). In Show mode it has no buttons and no note, and nothing on it edits.
class PartCard : public juce::Component {
public:
    explicit PartCard(app::Session&);

    void show(const juce::String& songId, const juce::String& partId, bool editable);
    const PartCardState& state() const { return state_; }
    const juce::String& partId() const { return partId_; }
    int idealHeight() const;
    const juce::String& warning() const { return warning_; }     // for tests
    void setWarning(const juce::String&);                         // "" for the usual dim note
    // What the page last found on disk (missingParts): when it differs from what the card read, the header is read again.
    void setMissing(bool);
    bool buttonsShown() const { return replace_.isVisible(); }

    std::function<void()> onReplace, onRemove;
    PillButton& replaceButton() { return replace_; }              // for tests
    PillButton& removeButton() { return remove_; }

    void setName(const juce::String&);
    void setRole(int index);                                      // into the Role choice's items (the band's part roles)

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    bool run(const juce::var& params);
    void finishName(bool keep);
    int noteHeight(int width) const;
    juce::String note() const;

    app::Session& session_;
    juce::String songId_, partId_;
    PartCardState state_;
    juce::String warning_;
    bool editable_ = false;                                       // as show() was last given it
    juce::StringArray roleIds_;                                   // what each item of role_ sets
    juce::String factsKey_;                                       // the song, part and file state_'s facts were read for
    CapsLabel label_;
    juce::TextEditor name_;
    Choice role_;
    PillButton replace_, remove_{"Remove", PillButton::Style::Danger};
    juce::ScopedMessageBox message_;

    // Laid out by resized(), drawn by paint().
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> rowLabels_;
    juce::Rectangle<int> fileBox_, note_;
};

}  // namespace sqlive::ui
