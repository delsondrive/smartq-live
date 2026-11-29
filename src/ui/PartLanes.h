#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Session.h"
#include "engine/Click.h"
#include "ui/AutomationOverlay.h"
#include "ui/Timeline.h"

namespace sqlive::ui {

// A part's lane (the mockup's 44 px rows): its name and role colour in the header, and its waveform in the role's colour.
// The waveform is drawn from the part's WaveSummary, which the cache's loader made: once per scale each pixel's column is
// the min and max of the summary's points under it, drawn to the part's own peak so a quiet part still shows its shape, as
// a bar every 2 px reaching through the centre line, at the level its automation gives there (the mockup's Gtr FX lane).
// The part's AutomationOverlay lies over the waveform's area; with automation the header's subtitle is "automation", in
// mint. While the song loads it says how far; a file that is missing (as the page found on disk, setMissing) or couldn't
// be read says so in caution. A press on the header selects the part's track (EditorSelection::Kind::Part, marked by the
// Timeline); a right-click, or a press on the track already selected, opens its menu (menu()): Rename… and Role ▸ are
// commands, Replace audio… and Remove part… the page's, in Edit mode only. After a replace the subtitle is "NEW AUDIO".
// While files are held over the tracks (setDrop), the lane is dimmed (the mockup's .part.dimmed), or, as the one a drop
// would replace, outlined in mint over a faint waveform with "Drop to replace <part>'s audio with “<file>”" (.replace).
class PartLane : public Lane {
public:
    static constexpr int height = 44, waveInset = 4;
    enum class Drop { None, Dimmed, Replace };

    PartLane(app::Session&, juce::String songId, juce::String partId);

    juce::String title() const override { return name_; }
    juce::String subtitle() const override;
    bool subtitleInMint() const override { return newAudio_ || automation_.hasPoints(); }
    bool dimmed() const override { return drop_ == Drop::Dimmed; }
    juce::Colour dot() const override { return colour_; }
    int laneHeight() const override { return height; }
    bool removeSelected() override { return automation_.removeSelected(); }
    void refresh() override;
    void headerPressed(const juce::MouseEvent&) override;
    void setMissing(bool);
    void setNewAudio(bool);                                       // the header says "NEW AUDIO", in mint, after a replace
    void setDrop(Drop, const juce::String& fileName = {});        // fileName: the held file's, for Replace
    Drop drop() const { return drop_; }
    juce::String dropWords() const;                               // what the Replace look says; "" otherwise
    // The part's menu: Rename…, Role ▸, Replace audio… and Remove part… ("Del"), between separators; disabled outside
    // Edit mode. Replace audio… and Remove part… are the page's (onReplaceAudio, onRemove), which ask first.
    juce::PopupMenu menu() const;
    std::function<void(const juce::String& partId)> onReplaceAudio, onRemove;
    juce::String partId() const override { return partId_; }
    AutomationOverlay& automation() { return automation_; }

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;             // the Replace look, over the automation
    void resized() override;

private:
    void scaleChanged() override { built_ = false; }
    void contextChanged() override;
    void build();
    void readAutomation();                                        // the waveform is drawn again when its level changed

    app::Session& session_;
    const juce::String songId_, partId_;
    juce::String name_;
    juce::Colour colour_;
    Drop drop_ = Drop::None;
    juce::String dropFile_;
    bool missing_ = false, loading_ = false, newAudio_ = false;
    double progress_ = 0.0, barOne_ = 0.0;
    std::shared_ptr<const app::LoadedSong> loaded_;
    bool built_ = false;
    std::vector<float> lo_, hi_;                                  // one a pixel; NaN where there is no audio
    std::vector<float> gain_;                                     // one a pixel: the automation's level there
    std::vector<engine::AutoPoint> curve_;                        // the automation as last drawn
    float peak_ = 0.0f;
    bool hasWave_ = false;                                        // the loaded audio has this part
    AutomationOverlay automation_;
};

// The Click lane (36 px): a tick at every beat (24 px on a bar, 12 on a beat, 6 on a subdivision) in ember. With the click
// off only the count-in's ticks, in [-count-in, 0), stay bright: the click still sounds there. The click's
// AutomationOverlay lies over it, 4 px in from the top and the foot; with automation the subtitle is "automation", in mint.
class ClickLane : public Lane {
public:
    static constexpr int height = 36, inset = 4;

    ClickLane(app::Session&, juce::String songId);

    juce::String title() const override { return "Click"; }
    juce::String subtitle() const override;
    bool subtitleInMint() const override { return automation_.hasPoints(); }
    juce::Colour dot() const override;
    int laneHeight() const override { return height; }
    bool removeSelected() override { return automation_.removeSelected(); }
    void refresh() override;
    AutomationOverlay& automation() { return automation_; }

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Tick {
        float x = 0.0f;
        engine::ClickKind kind = engine::ClickKind::Beat;
        bool countIn = false;
    };

    void scaleChanged() override { built_ = false; }
    void contextChanged() override;
    void build();

    app::Session& session_;
    const juce::String songId_;
    bool on_ = true, built_ = false;
    int subdivision_ = 0, countInBars_ = 0;
    std::vector<Tick> ticks_;
    AutomationOverlay automation_;
};

// The "+ Add parts" row under the last part's track (the mockup's .addlane): across the headers' column too, a dashed mint
// outline 40 px tall, 8 px below the track and 10 px in from each side, with "+ Add parts" in bold mint and "Drop audio files
// here, or click to choose them. Each one starts with the song." in dim. A click is onClick (the page's file chooser).
// While files are held over the tracks: one that would replace a part's audio leaves it as it is, saying "Or drop it here to
// add it as a new part."; files that would be added make it a drop zone (.addlane.hot) up to 120 px tall (less when the
// tracks have less room, setRoom), "Drop to add N parts to <song>" over "You choose their roles before anything is added.".
// Hidden (no height) in Show mode: nothing can be added there.
class AddPartsLane : public Lane {
public:
    static constexpr int height = 56, hotHeight = 136, margin = 8, sideMargin = 10;
    static constexpr int hotMinimum = 72;                          // a drop zone never shrinks below this, whatever the room

    AddPartsLane() { setMouseCursor(juce::MouseCursor::PointingHandCursor); }

    juce::String title() const override { return {}; }
    int laneHeight() const override;
    bool fullWidth() const override { return true; }

    void setShown(bool);                                          // Edit mode, with a song open
    void setRoom(int tracksHeight);                               // the scrolling tracks' height, for the drop zone's
    // The rest look ({} {}), or what files held over the tracks make it say; hot: a drop zone.
    void setWords(bool hot, const juce::String& headline, const juce::String& line);
    bool hot() const { return hot_; }
    juce::String headline() const { return headline_.isNotEmpty() ? headline_ : kAddParts; }
    juce::String line() const { return line_.isNotEmpty() ? line_ : kRestLine; }
    std::function<void()> onClick;

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override {}           // not the cursor's: a click here chooses files
    void mouseDrag(const juce::MouseEvent&) override {}
    void mouseUp(const juce::MouseEvent&) override;

    static inline const juce::String kAddParts = "+ Add parts";
    static inline const juce::String kRestLine = "Drop audio files here, or click to choose them. Each one starts with the song.";

private:
    bool shown_ = true, hot_ = false;
    int room_ = hotHeight;
    juce::String headline_, line_;
};

// "automation" while the overlay has points: a part's or the click's lane subtitle.
inline const juce::String kAutomationWord = "automation";

}  // namespace sqlive::ui
