#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Session.h"
#include "ui/ArrangementRow.h"
#include "ui/EditorInspector.h"
#include "ui/EditorMixerDock.h"
#include "ui/TapTempo.h"
#include "ui/TempoLane.h"
#include "ui/Timeline.h"
#include "ui/Widgets.h"

namespace sqlive::ui {

class AddPartsDialog;
class AddPartsRow;
class PartLane;
class Veil;

// What the Song editor shows (the mockup's screen 9, as far as stage 1 goes), in its words.
struct SongEditorState {
    juce::String songId, title;  juce::StringArray chips;         // {"128 BPM", "4/4", "Key E", "Count-in 1 bar"}
    struct PartRow {
        juce::String partId, name, role;  juce::Colour colour;  bool missing = false;   // missing: app::partFileProblems, not in the cloud
        bool operator==(const PartRow&) const = default;
    };
    std::vector<PartRow> parts;
    juce::String footerBar, footerTime;                           // "33.1", "2:14": where the cursor is
    juce::StringArray songs;  int selectedSong = -1;              // the list on the left, by title
    juce::StringArray songIds;                                    // the same songs' ids, in the same order
    bool loading = false;  double progress = 0.0;                 // the song's audio is still loading (SongCache)
    bool playing = false;                                         // this song plays, from the editor
    bool anyPlaying = false;                                      // a song plays (this one or another): Play would stop it
    double barOneSeconds = 0.0;                                   // "Bar 1 starts at": where bar 1 falls in the audio
    bool clickOn = true, accentFirstBeat = true;                  // the CLICK panel
    juce::String clickSound = "wood";                             // as song.setClick takes it: "wood", "beep", "rim", "clicks/<name>.wav"
    int subdivision = 0;                                          // 0..3 None, 8ths, Triplets, 16ths
    juce::String saved;  bool saveFailed = false;                 // "Saved ✓", "Saving…", or Session::saveError() (in danger)
    juce::String solo;                                            // "Solo: Guitar, Keys" while any part of it is soloed; "" none
    bool operator==(const SongEditorState&) const = default;
};

// The song's parts whose audio file is missing (app::partFileProblems, which looks at the disk): by part id.
std::set<juce::String> missingParts(const app::Session&, const juce::String& songId);

// An unknown song id gives the empty state: no songId, no parts, the list with nothing selected. The parts' missing files are
// looked for on disk unless missing is given (what missingParts said, kept while the song and its audio stay the same).
SongEditorState makeSongEditorState(const app::Session&, const juce::String& songId, double cursorSeconds,
                                    const std::set<juce::String>* missing = nullptr);

// The mockup's screen 9. Left (200 px):
// every song by title, the open one outlined in mint, and "+ New song". Under the top bar: the title (a click: Rename…,
// Import a MIDI file…), the chips edited in place (BPM typed or tapped, the time signature, the key and the count-in from
// menus), the tools "Select · Draw · Automation" and the snap "Bar · Beat · 1/8", and "▶ Play" / "■ Stop" (a right-click:
// "▶ Play from the cursor", "▶ Play as arranged") (the tools go to a second row when the window is too narrow for one).
// Under that, the ArrangementRow. The Timeline: the Tempo lane, the SectionsLane, the CuesLane, a MidiLane per device
// (midiLaneDevices: the band's, then any the song still has changes for), one PartLane per part (a click on its name
// selects its track; a right-click: Rename…, Role, Replace audio…, Remove part…) and the ClickLane, the parts and the click each with its
// AutomationOverlay, under the BARS ruler, with the white cursor line (moved by a click or drag on the ruler or a lane's
// empty space, snapped as the snap says; Alt for no snap), which follows the playhead while the song plays. Under the
// tracks, always in sight, the "+ Add parts" row (AddPartsRow: a click chooses files to add; it lights up while files are
// held over the tracks; Edit mode only). Under that, the EditorMixerDock: the mixer on This song, its selection linked
// with the tracks'. Right (290 px): the
// EditorInspector (the change inspector, or TEMPO, SECTION or CUE, then SONG and CLICK; QUICK ACTIONS; and WHEN A SECTION
// IS CHOSEN LIVE). Footer (EditorFooter): where the cursor is, the key hints (the mixer's while it has the keyboard),
// the soloed parts in caution and how the save went; after a replace or an add, the status line's message, with Undo, in
// place of the key hints. With no song open: "Choose a song on the left, or add one." and
// "+ New song".
//
// Every edit is a command (Session::commands()), and only in Edit mode. Space (Edit mode) plays from the cursor or stops;
// Delete removes what is selected (a part's track, while the tracks hold the keys: asked first).
// The page refreshes on Session::changes() while it is visible, and when it is shown again.
class SongEditorPage : public juce::Component,
                       public juce::DragAndDropContainer,
                       public juce::FileDragAndDropTarget,
                       private juce::ChangeListener {
public:
    explicit SongEditorPage(app::Session&);
    ~SongEditorPage() override;

    void openSong(const juce::String& songId);                    // also Session::setEditFocus; the cursor goes to the song's start
    juce::String songId() const;
    double cursorSeconds() const;                                 // song time: seconds from bar 1, negative in the count-in
    void setCursorSeconds(double);
    std::function<void()> onNewSong;                              // "+ New song"
    void importMidiFile(const juce::File&);                       // the title menu's "Import a MIDI file…", once a file is chosen:
                                                                  // the MidiImportDialog for it over the app, on a Veil

    // The gestures the controls make, each one command (one undo step), and nothing in Show mode or with no song open.
    void setBpm(double);                                          // the first tempo point; later points are left alone
    void setSignature(int numerator, int denominator);           // likewise
    void setKey(const juce::String&);                             // "" = no key ("–")
    void setCountIn(int bars);
    void tap(double nowSeconds);                                  // "Tap": sets the BPM, to the nearest whole one, from the third tap on
    void setBarOneSeconds(double);
    void setBarOneAtCursor();                                     // the audio under the cursor becomes bar 1, and the cursor goes there
    void setClick(bool on, const juce::String& sound, int subdivision, bool accentFirstBeat);
    void togglePlay();                                            // plays this song from the cursor, or stops
    void playAsArranged();                                        // from the start, as the arrangement row shows it

    // The song's parts (the song-parts mockup), in Edit mode only (SongEditorParts.cpp). The windows open over the app on a
    // Veil, one at a time; nothing else can be changed while one is open.
    void replaceAudio(const juce::String& partId, const juce::File&);   // the Replacing window, converting that file
    void chooseReplacement(const juce::String& partId);           // a FileChooser for one audio file, then replaceAudio
    void askRemovePart(const juce::String& partId);               // "Remove <part> from <song>?" "Undo brings it back."
    void addParts(const juce::Array<juce::File>&);                // the Add parts window for those files
    void chooseFilesToAdd();                                      // a FileChooser for audio files, then addParts
    // The footer's sentence after a replace or an add (or why a replace couldn't be done); "" when none. It stays until
    // the open song changes again, or another song is opened.
    juce::String statusMessage() const { return status_.words; }
    bool newAudioShown(const juce::String& partId) const;         // its track says "NEW AUDIO": replaced, until another song
    bool statusUndoShown() const;                                 // the status line offers "Undo": its step is still the last
    void undoFromStatus();                                        // the status line's "Undo"
    AddPartsDialog* addPartsDialog() const;                       // for tests: the Add parts window while it is open
    AddPartsRow& addRow() { return *addRow_; }                    // for tests and the screenshots: "+ Add parts"

    // Files dropped on the tracks (the ruler, the lanes and their names) or on the "+ Add parts" row, in Edit mode with a
    // song open and no window open. Exactly one audio file over a part's track (its name or its lane) replaces that part's
    // audio (Replace); audio on the add row or anywhere else on the tracks, several audio files, or a folder with audio in
    // it are added (Add). Audio is what inspectFiles reads (model::hasAudioExtension); MIDI and other files don't count, and
    // with nothing that is audio it is None. While they are held the part tracks dim, the one a drop would replace lights
    // up, and the add row says what a drop does; nothing moves or scrolls, so the target under a still pointer stays.
    enum class DropTarget { None, Add, Replace };
    DropTarget dropTargetAt(const juce::StringArray& files, juce::Point<int>) const;
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void fileDragEnter(const juce::StringArray&, int x, int y) override;
    void fileDragMove(const juce::StringArray&, int x, int y) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int x, int y) override;

    // A yes-or-no question (the part's removal). Unset, it is a message box over the page; a test answers it here.
    struct Question { juce::String title, message, yes; };
    std::function<void(const Question&, std::function<void(bool yes)> answer)> askHook;

    const SongEditorState& state() const { return state_; }
    ArrangementRow& arrangementRow() { return arrangementRow_; }  // for tests and the screenshots
    EditorInspector& inspector() { return inspector_; }           // for tests: the right-hand column
    const juce::Viewport& lanesViewport() const;                  // for tests: the timeline's scrolling lanes
    Timeline& timeline() { return timeline_; }                    // for tests
    EditorMixerDock& mixerDock() { return dock_; }                // for tests and the screenshots: the mixer under the tracks
    bool mixerKeyHints() const { return dock_.mixer().hasKeys(); }   // the footer's: the mixer really has the keyboard
    const juce::Viewport& songsViewport() const;                  // for tests: the scrolling list of songs
    juce::String drawnTitle() const;                              // for tests: the title as laid out, shortened with "…" to fit

    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    bool keyPressed(const juce::KeyPress&) override;
    void mouseDown(const juce::MouseEvent&) override;            // the status line's "Undo"
    void mouseMove(const juce::MouseEvent&) override;            // a pointing hand over it
    void mouseExit(const juce::MouseEvent&) override;

private:
    class SongsBody;
    class EditChip;
    class TitleLabel;

    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void refresh(bool force = false);
    void updateControls();
    void buildLanes();                                            // the open song's lanes, when it or its parts changed
    void showInspector();                                         // the cards, or the change inspector, for the selection

    bool editable() const;                                        // Edit mode, with a song open
    bool run(const juce::String& command, const juce::var& params, const juce::String& coalesceKey = {});
    void setFirstTempoPoint(std::optional<double> bpm, int numerator, int denominator, const juce::String& coalesceKey = {});

    // From the controls.
    void showTitleMenu();                                         // "Rename…" and "Import a MIDI file…"
    void renameSong();
    void chooseMidiFile();
    void editBpm();
    void finishBpm(bool keep);
    void showSignatureMenu();
    void showKeyMenu();
    void showCountInMenu();
    void showPlayMenu();                                          // "▶ Play from the cursor" and "▶ Play as arranged"

    // The parts' (SongEditorParts.cpp).
    void ask(const Question&, std::function<void(bool yes)>);
    void setStatus(const juce::String& words, bool ok, bool undo);
    void clearParts();                                            // another song: no message, no "NEW AUDIO"
    void closePartsWindow();                                      // hidden now, deleted once the call that asked has returned
    void openPartsWindow(std::unique_ptr<juce::Component> dialog, int width, std::function<int()> height);
    // Files held over the tracks: how many audio files they would add (a folder's own audio files counted), and the one
    // audio file held alone (not from a folder), which a drop on a part's track would replace it with.
    struct HeldFiles { int audio = 0; juce::File single; };
    HeldFiles held(const juce::StringArray&) const;               // counted once for each set of files held
    PartLane* partLaneAt(juce::Point<int>) const;                 // the part's track (name or lane) shown under that point
    void showDrop(const juce::StringArray&, juce::Point<int>);    // the tracks' look for files held there
    void clearDrop();

    app::Session& session_;
    SongEditorState state_;
    juce::String songId_;
    std::optional<model::SongDoc> doc_;                           // the open song as last shown
    std::shared_ptr<const app::LoadedSong> loaded_;               // its audio, as last shown
    std::set<juce::String> missing_;                              // missingParts for doc_ and loaded_, so a refresh
                                                                  // looks at the disk only when either changes
    bool missingKnown_ = false;
    bool fresh_ = false, shownEditable_ = true;
    TapTempo tapTempo_;
    int tapRun_ = 0;                                              // one undo step for each run of taps

    std::unique_ptr<SongsBody> songs_;
    juce::Viewport songsView_;
    Timeline timeline_;
    juce::String laneSong_;                                       // the song and parts the lanes were built for
    std::vector<juce::String> laneParts_, laneDevices_;
    TempoLane* tempoLane_ = nullptr;                              // the timeline's, while it has them
    std::vector<PartLane*> partLanes_;
    EditorInspector inspector_;                                   // the right-hand column
    EditorMixerDock dock_;                                        // under the tracks
    ArrangementRow arrangementRow_;
    std::vector<model::SectionTypeDoc> typesShown_;               // the band's section types, as last shown
    model::CueLead cueLeadShown_ = model::CueLead::OneBar;        // and how early its cues come
    std::vector<model::MidiDeviceDoc> devicesShown_;              // the band's devices, and their ports' states, as last shown
    std::vector<int> portsShown_;
    std::unique_ptr<TitleLabel> title_;
    std::array<std::unique_ptr<EditChip>, 4> chips_;             // BPM, signature, key, count-in
    PillButton tap_, play_, emptyNew_;                            // a right-click on ▶ Play: showPlayMenu
    juce::TextEditor bpmEditor_;
    CapsLabel songsLabel_{"ALL SONGS"};
    Segmented tools_, snapTo_;                                    // "Select · Draw", "Bar · Beat · 1/8"

    // Laid out by resized(), drawn by paint().
    juce::Rectangle<int> songsColumn_, bar_, footer_, emptyCard_;
    juce::ScopedMessageBox dialog_;
    std::unique_ptr<juce::FileChooser> chooser_;
    std::unique_ptr<Veil> midiImport_;                            // the MIDI import dialog while it is open

    // The parts'.
    struct Status {
        juce::String words, songId;
        bool ok = true, undo = false;
        std::uint64_t mark = 0;                                   // commands().changeCount() then: Undo only while it is the same
        std::optional<model::SongDoc> after;                      // the song as it was when it was said: it goes when that changes
    } status_;
    struct NewAudio { juce::String file, warning; };              // the part's file after the replace; "It's 7 s longer…"
    std::map<juce::String, NewAudio> newAudio_;                   // by part id
    juce::Rectangle<int> statusUndo_;                             // where the footer drew "Undo"
    std::unique_ptr<Veil> partsWindow_, closedWindow_;            // the Add parts or Replacing window; one just closed
    std::unique_ptr<AddPartsRow> addRow_;                         // "+ Add parts", under the tracks
    mutable juce::StringArray heldFiles_;                         // the files last counted, and what held() made of them
    mutable HeldFiles heldCount_;
};

}  // namespace sqlive::ui
