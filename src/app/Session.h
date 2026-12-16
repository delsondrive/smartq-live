#pragma once

#include <atomic>
#include <bitset>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include <juce_events/juce_events.h>

#include "app/CueLibrary.h"
#include "app/EffectsPreparer.h"
#include "app/FolderWatch.h"
#include "app/LiveEffects.h"
#include "app/MeterReader.h"
#include "app/MidiEcho.h"
#include "app/OutsideChanges.h"
#include "app/PreparedStore.h"
#include "app/Settings.h"
#include "app/SongCache.h"
#include "app/Tonight.h"
#include "app/VoiceMaker.h"
#include "engine/Engine.h"
#include "engine/LiveMics.h"
#include "model/Autosaver.h"
#include "model/BandFolder.h"
#include "model/BandModel.h"
#include "model/CloudFiles.h"
#include "model/CommandLayer.h"
#include "model/Snapshots.h"
#include "model/SongImport.h"

namespace sqlive::app {

class AudioHost;
class LevelChecker;
class MidiPorts;
class ShowArrangement;
struct ArrangementNow;

enum class Mode { Edit, Show };
// In model::actionInfos()'s order. What the section actions and GoToNextSongNow do: ShowArrangement and Session::perform.
enum class Action { Start, Stop, NextSongLater, NextSongEarlier, NextSectionLater, NextSectionEarlier,
                    Section1, Section2, Section3, Section4, Section5, Section6, Section7, Section8, Section9, Section10,
                    LoopSection, CancelSection, GoToNextSongNow, ToggleView,
                    TuneOff1, TuneOff2, TuneOff3, TuneOff4 };   // appended: the mic at that place in the rig's inputs, Show mode
enum class Readiness { None, Loading, Ready, Failed };
enum class SaveState { Saved, Saving, Waiting, Failed };          // Waiting: an edit is held back for the user's answer

struct NowPlaying {
    bool playing = false, stopping = false, inGap = false, interrupted = false;
    int playingIndex = -1, nextIndex = -1, entryCount = 0;       // places in the setlist; -1 = none
    int lastPlayedIndex = -1;                                    // the setlist entry that last ended or was stopped; -1 = none, or
                                                                 // removed. A song played alone (playSong) doesn't count
    juce::String playingSongId, nextSongId;                      // playingSongId is also set for Edit-mode playback
    std::uint64_t playingSerial = 0;                             // the engine's serial of the song playing: a new one for each
                                                                 // song started, even the same entry again; 0 = none. It only
                                                                 // goes up, whatever the song time does (loops, jumps)
    bool inStep = false;                                         // a step of it plays: not its count-in, a count-off or lead-in,
                                                                 // a gap, its stop fade, or what follows its last step
    bool canGoOn = false;                                        // inStep, and the next song is cued in the engine: "go to the next
                                                                 // song now" can act (nothing cued, or the next still loading: no)
    Readiness nextReadiness = Readiness::None;  double nextProgress = 0.0;  juce::StringArray nextProblems;
    bool countIn = false;  int bar = 1;  double beat = 1.0;
    double seconds = 0.0, lengthSeconds = 0.0;                   // from bar 1; negative during the count-in
    double bpm = 120.0;  int numerator = 4, denominator = 4;
    // countIn is also true during startAtStep's bar of click (EngineStatus::countOff).
    double arrangedSeconds = 0.0;           // along the arrangement as played: from the first step's start (negative in the
                                            // lead-in); a repeated step counts each time round
    double arrangedLengthSeconds = 0.0;     // what has played plus the playing step's rest plus the steps still to come; with
                                            // nothing playing, the next entry's arrangement (model::arrangementSeconds).
                                            // `seconds`/`lengthSeconds` stay the song-time ones (the bar and beat come from them)
};

// One step of an arrangement, as the views show it.
struct StepView {
    juce::String name, typeId;
    juce::Colour colour;                    // the section type's; transparent for none (the views colour that `mid`, in one place)
    int bars = 0;
    double startSeconds = 0.0, endSeconds = 0.0;   // its section in song time (seconds from bar 1), as the engine plays it
};
struct ArrangementView {                    // the song that is playing, or the next one when nothing plays
    std::vector<StepView> steps;
    int current = -1, pending = -1;         // steps; pending is what will play next when it isn't simply current + 1
    int lead = -1;                          // in a lead-in, count-in or count-off: the step it leads into; else -1
    bool looping = false;
    int barsLeft = 0;                       // in the playing section, counting the bar that is playing
    juce::String then;                      // "then → Verse 2", "then → Chorus again", "then → the end", "" when nothing plays
};

// A live mic input of the rig chosen now, as the views show it (Session::mics).
struct MicNow {
    juce::String roleId, name;
    juce::Colour colour;
    int channel = 1;                        // the device input, 1-based
    float gainDb = 0.0f, levelDb = 0.0f;    // levelDb as heard: tonight's change included
    bool muted = false;
    bool tuneOffTonight = false;            // Show mode's "autotune off"
    bool hasTune = false;                   // the song playing, else the next entry's, has autotune switched on for it
    int delaySamples = 0;                   // the mic's whole delay (model::micDelaySamples): 0 with no autotune in any song
};

// The hub on the message thread: it owns the band (model, command layer, autosaver), the song cache and the engine, keeps
// the chosen rig and setlist, which entry plays and which is next, and turns actions into engine calls. Everything here
// runs on the message thread; the engine's events come back through a 30 Hz timer (or advanceWithoutDevice in tests).
//
// The playing and next entries are kept as entry ids, never as indices, so the setlist can change under them.
//
// In Show mode the band folder is never written: a level changed there is kept in Tonight, which lives in the settings'
// show memory, and the engine plays the documents with it applied (songAsHeard, rigAsHeard). Leaving Show mode keeps
// Tonight until the user keeps or drops it. Opening a band whose show memory says it was in a show goes back into it.
class Session : private juce::Timer, private juce::AsyncUpdater {
public:
    Session(Settings&, juce::File bandRoot, std::int64_t cacheBudgetBytes = SongCache::defaultBudgetBytes());
    ~Session() override;                                         // flushForClose, and saves the settings

    const model::BandModel& model() const;
    model::CommandLayer& commands();        const model::CommandLayer& commands() const;    // const: canUndo, undoName
    model::BandFolder& folder();            const model::BandFolder& folder() const;        // const: audioFile, root
    SongCache& cache();                     const SongCache& cache() const;                 // const: state, progress, loaded, budgetBytes
    Settings& settings();                   const Settings& settings() const;               // const: computerName, showMemory
    engine::Engine& engine();
    MeterHub& meters();                                         // the engine's live meters: each view makes its own MeterReader on it
    // The part's index in what the engine plays (MeterReader::part), while that song is the one playing; else -1, as for a
    // part the engine left out.
    int playingPartIndex(const juce::String& songId, const juce::String& partId) const;
    const model::LoadReport& loadReport() const;
    // The band's snapshots. One named "Opened the folder" is made, automatically, when the band opens in Edit mode; when it
    // opens straight into a show, at the first leaveShow instead, as Show mode never writes the band folder. The command
    // "snapshot.apply" (SnapshotStore::restore runs it) is refused in Show mode, and views offer no snapshots there.
    model::SnapshotStore& snapshots();      const model::SnapshotStore& snapshots() const;
    // Saving while the autosaver has changes pending; Waiting while one of them is held back for the user's answer to an
    // outside change; Failed after a flush that failed.
    SaveState saveState() const;
    juce::String saveError() const;         // the failed flush's message; "" otherwise
    juce::ChangeBroadcaster& changes();                          // fires when anything a view shows has changed

    juce::String rigId() const;        void chooseRig(const juce::String& rigId);       // remembered in Settings
    // This computer's binding in the chosen rig (its interface, its MIDI ports); nullptr when the rig has none for it.
    const model::ComputerBinding* thisComputer() const;
    juce::String setlistId() const;    void chooseSetlist(const juce::String& setlistId);
    // From AudioHost (or tests), once the device has prepared the engine: loads songs again at a new rate, and sends the
    // follow-on, the mix and the next entry's cue again, as prepare dropped what was queued. Never prepares the engine.
    // 0 channels = no device.
    void setDevice(double sampleRate, int outputChannels);
    double sampleRate() const;  int outputChannels() const;
    // AudioHost: true while a real device is open, false when none is. While it is false nothing starts, as no block would
    // play it. Until AudioHost says either, as in tests, advanceWithoutDevice drives the engine and counts as a device.
    void setDeviceRunning(bool);
    // The device went away: stops at once, lets go of whatever was asked of the engine and not yet heard, and makes the
    // entry that was playing the next one again. When something was playing, now() is interrupted, at the bar it reached.
    void audioInterrupted();
    // Any thread (it only sets a flag): the device stopped by itself, as AudioHost's audioDeviceStopped says. A song the
    // engine lets go of before audioInterrupted comes was cut off by it, and is taken as interrupted all the same.
    void deviceStopping();
    void clearInterrupted();                                     // called by the next Start or song choice

    NowPlaying now() const;
    ArrangementView arrangement() const;    // the playing song's (ShowArrangement), or the next entry's steps once it is ready
    void chooseNext(int index);                                  // clamped to the setlist; never interrupts
    // Start, Stop, the next song, ToggleView; and, with a song playing, the section actions (ShowArrangement) and
    // GoToNextSongNow (Engine::goToNext, at once: the hold or the two taps are ShowController's). Stopped, Section1 is a
    // plain Start and Section2 … Section10 start the next entry from that step, after a bar of count-off (startAtStep).
    void perform(Action);
    bool stageView() const;                                      // toggled by Action::ToggleView
    // Edit mode: play one song from a place, as that arrangement plays it ("" = the sections in order): from the first step
    // whose section holds the place (Engine::startAt).
    void playSong(const juce::String& songId, double fromSeconds, const juce::String& arrangementId = {});
    void setEditFocus(const juce::String& songId);               // the song open in an Edit page: kept loaded first
    const juce::String& editFocus() const { return edit_focus_; }   // "" for none

    // This computer's MIDI ports (App makes them), so views can reach them; nullptr detaches. Each song the engine takes from
    // here on is noted with them (MidiPorts::noteSong), and attaching notes the playing and cued songs the session holds.
    void attachMidi(MidiPorts*);
    MidiPorts* midi() const;                                     // nullptr when none is attached: tests, screenshots
    MidiEcho& midiEcho();                                        // what MidiPorts sent lately, for ControlInput (any thread)

    // The cue clips, at the device's rate. Clips arriving build the prepared songs again, once for a burst of them (the
    // refresh waits for the message loop, so the arrivals one look at the loader delivers are taken together).
    CueLibrary& cues();                     const CueLibrary& cues() const;
    // Stopped: says the clip through the cues' outputs at the band's cue level (Engine::previewCue). False while a song plays
    // (a gap included), and until the clip has loaded (asking for it starts the load, so pressing again works).
    bool hearCue(const juce::String& pathInBandFolder);
    std::uint64_t preparedBuilds() const;                        // for tests: how many songs have been built for the engine

    // The cue voice and the band's own clips (SessionVoice.cpp): the file work, so no view writes the band folder. Each is
    // refused in Show mode, which never writes the band folder.
    //
    // Makes the built-in clips (VoiceMaker::makeBuiltIns) on a background thread of its own, each through a temporary file
    // outside the band folder that is moved in once whole; then, on the message thread, forgets them in the CueLibrary and
    // calls onDone. onProgress (0 to 1) comes on the message thread too. Fails at once in Show mode or while a voice is
    // already being made. evenIfPresent replaces the built-in clips already there (a bandmate's included): the page asks
    // first. Entering Show mode stops it and waits for its thread before the show begins: the voice being said is killed
    // (the runner watches VoiceCommand::stop), nothing more is put in place, and onDone then says it stopped. Closing the band
    // does the same, and onDone is never called once the session has gone.
    juce::Result makeVoice(bool evenIfPresent, std::function<void(double)> onProgress, std::function<void(juce::Result)> onDone);
    bool makingVoice() const;
    void setVoiceRunner(VoiceMaker::Runner);                     // tests: how the voice is made (default: the system's speech)
    // Copies an audio file into cues/ (or clicks/), converted like a stem (24-bit WAV at the band's rate), under a free name:
    // its own, else "<name> 2", "<name> 3", …; never over a file already there (a bandmate's). The path inside the band
    // folder; "" when it couldn't be read or written, or in Show mode.
    juce::String importCueClip(const juce::File&);
    juce::String importClickSound(const juce::File&);

    Mode mode() const;
    void enterShow();                                            // views run the pre-show check first (Task 18). Stops a
                                                                 // song played on its own, and saves what is waiting
    bool leaveShow();                                            // false while a song is playing; keeps tonight's changes
    std::optional<float> level(const LevelTarget&) const;        // as it is now, tonight's changes included; nullopt = not sent,
                                                                 // or no such thing
    bool muted(const juce::String& songId, const juce::String& partId) const;
    // Edit mode: a command, coalesced by gestureId, so one drag is one undo step. Show mode: for tonight only (a Mix send
    // that model::mayRoute forbids is ignored). Either way it is heard at once.
    void setLevel(const LevelTarget&, std::optional<float> db, const juce::String& gestureId);
    void setMute(const juce::String& songId, const juce::String& partId, bool);
    bool changedTonight(const LevelTarget&) const;               // for a Part target, its mute counts too
    // Pan (SessionPan.cpp), -100 (left) to 100 (right). A Part target is the song's pan for that part, for every output; a
    // Mix target is a role's own pan on that output, which is used in every song instead of the song's pan; a role without
    // one follows the song (is linked). Other kinds have no pan.
    //
    // pan: as heard now, tonight's changes included. Part: the song's pan (nullopt only when there is no such part). Mix:
    // the role's own pan, or nullopt while it follows the song (or the output is gone).
    std::optional<int> pan(const LevelTarget&) const;
    // Part: sets the song's pan (nullopt is ignored). Mix: a value gives the role its own pan there (unlinking it); nullopt
    // links it again. Limited to -100..100. Edit mode: a command, coalesced by gestureId so one drag is one undo step, named
    // "pan Keys", "pan Keys on Headphones" or "link Keys on Headphones". Show mode: for tonight only (linking is ignored
    // there; a value on a linked role is a tonight own pan, which keeping tonight's changes turns into an unlink and a pan).
    // Either way it is heard at once.
    void setPan(const LevelTarget&, std::optional<int> pan, const juce::String& gestureId);
    bool panChangedTonight(const LevelTarget&) const;
    // Solo (SessionSolo.cpp): Edit mode only, ignored in Show mode. A solo belongs to the song it was set on: a set of that
    // song's parts, kept here and never saved, cleared on entering Show mode and when the band closes (with the session).
    // While a song with solos plays, its parts not soloed are silent; the click and the cue voice never are. It is heard
    // whenever that song plays, from its first sample (sent with its cue), and at once when changed while it plays.
    void setSolo(const juce::String& songId, const juce::String& partId, bool);
    bool soloed(const juce::String& songId, const juce::String& partId) const;
    juce::StringArray soloedParts(const juce::String& songId) const;   // in the song's order; only parts it still has
    // Effects (SessionEffects.cpp; LiveEffects): a chain on a part of a song or on an output of a rig. Each change is a
    // command (model/EffectCommands.h) named in the user's words ("add EQ on Keys", "EQ on Keys", "switch off EQ on Keys"),
    // a setting's coalesced by gestureId so one drag is one undo step; in Show mode each is refused (false) or ignored, and
    // nothing runs. In Edit mode the song played (and its cue) plays its parts through live chains, a setting heard at once
    // in the chain that plays; in Show mode the parts play the cache's prepared audio, and no part chain plays. The rig's
    // output chains play in both, sent again whenever their effects or the mix's buses change and after a device starts.
    std::vector<model::EffectDoc> effects(const EffectsTarget&) const;   // in playing order; none for a place that isn't
    bool addEffect(const EffectsTarget&, const juce::String& kind);
    bool removeEffect(const EffectsTarget&, int index);
    bool moveEffect(const EffectsTarget&, int from, int to);
    bool switchEffect(const EffectsTarget&, int index, bool on);
    void setEffect(const EffectsTarget&, int index, const model::EffectDoc&, const juce::String& gestureId);
    // While held, that chain plays its input at the loudness its effects would give (EffectChain::setHeldWithoutEffects): a
    // part of the song playing in Edit mode, or an output of the rig chosen now; a mic of it plays its dry voice, without its
    // chain or its autotune (LiveMics::setHeldDry). Ignored otherwise. Entering Show mode lets go of every hold.
    void holdWithoutEffects(const EffectsTarget&, bool held);
    // How many dB that effect is turning the audio down now, from the chain that plays: a part of the song playing in Edit
    // mode, or an output's in either mode. 0 otherwise, and for an effect that turns nothing down.
    float effectReductionDb(const EffectsTarget&, int index) const;
    int outputEffectsDelaySamples() const;                      // how late every output leaves for its effects (and MIDI with it)
    const engine::EffectChain* liveChain(const EffectsTarget&) const;   // for tests: the chain playing there now; nullptr for none
    // The chain playing there now, as liveChain, shared, and each effect's slot in it: for the effects window (ui/fx/ChainHost),
    // which taps it for its pages and reads its meters. A null chain for none.
    LiveEffects::Playing playingChain(const EffectsTarget&) const;
    std::uint64_t partEffectsSent() const;                       // for tests: how many PartEffects the engine has taken
    std::uint64_t outputEffectsSent() const;                     // for tests: and OutputEffects

    // Live mics (SessionMics.cpp). The rig's mic inputs play through a LiveMics made here (each input's chain from
    // LiveEffects, its delay from model::micDelaySamples), made again when the device starts, the rig or an input changes
    // (its channel, gain or row), a chain's kinds change, or a song's autotune voice changes a mic's delay; a setting goes
    // into the chain or the autotune that plays. Each song the engine holds gets its SongTunes (every mic's autotune in it,
    // by its place in the rig's inputs) with its cue, and again on every edit of them, in both modes.
    //
    // Changes are commands ("add mic", "Autotune on Lead vox", …), refused in Show mode (false, or ignored). A mic's level
    // is a LevelTarget::Kind::Mic (setLevel: Edit mode input.set, Show mode tonight only, kept like the others). A mic's
    // mute and "autotune off" are the session's own, never saved; "autotune off" is a show's switch (ignored in Edit mode),
    // cleared on leaving the show. A mic's effects are the EffectsTarget with micRoleId.
    std::vector<MicNow> mics() const;                            // the chosen rig's inputs, in order
    // Edit mode: the band's mic role existingRoleIdOrEmpty, or a new one named newName, on the rig's next free input, as
    // one undo step ("add mic"). false when refused (Show mode, a full rig, a name taken, a mic already on the rig).
    bool addMic(const juce::String& existingRoleIdOrEmpty, const juce::String& newName);
    bool removeMic(const juce::String& roleId);                  // the input only: the role and its songs' autotune stay
    void setMicInput(const juce::String& roleId, int channel);   // 1-based
    void setMicGain(const juce::String& roleId, float db, const juce::String& gestureId);
    void setMute(const LevelTarget&, bool);                      // a Part target, as above, or a Mic target
    bool muted(const LevelTarget&) const;
    void setTuneOffTonight(const juce::String& roleId, bool);    // Show mode only; never kept, never written
    bool tuneOffTonight(const juce::String& roleId) const;
    // A song's autotune for a mic. add starts from the settings that mic had in the song whose autotune was edited last
    // here (add, set, switch), with this song's own key and scale. Words: "add Autotune on Lead vox", "Autotune on Lead vox"
    // (a setting, coalesced by gestureId), "switch off Autotune on Lead vox", "remove Autotune on Lead vox", "apply Autotune
    // on Lead vox to every song".
    std::optional<model::AutotuneDoc> autotune(const juce::String& songId, const juce::String& roleId) const;
    bool addAutotune(const juce::String& songId, const juce::String& roleId);
    bool removeAutotune(const juce::String& songId, const juce::String& roleId);
    void setAutotune(const juce::String& songId, const juce::String& roleId, const model::AutotuneDoc&,
                     const juce::String& gestureId);
    bool switchAutotune(const juce::String& songId, const juce::String& roleId, bool on);
    bool applyAutotuneToAll(const juce::String& songId, const juce::String& roleId);
    // Edit mode: the autotune page open for the mic, so it tunes while stopped with the settings of the song open in the
    // Edit page (setEditFocus), when that song has autotune switched on for it. Entering Show mode lets go.
    void holdTuneOpen(const juce::String& roleId, bool open);
    bool tuneHeldOpen(const juce::String& roleId) const { return tune_open_.count(roleId) > 0; }
    tune::TuneReading tuneReading(const juce::String& roleId) const;   // nothing voiced for a mic with no autotune
    int readTuneHistory(const juce::String& roleId, std::uint64_t& position, tune::TuneReading* out, int max);
    // Mouth to ear through the app, in ms: the device's round trip (deviceRoundTripSamples), the largest mic delay and the
    // slowest chain of an output that gets a mic. 0 with no mics, or while the attached AudioHost has no device open.
    double micToEarsMs() const;
    // The device's share of mic to ears, in samples. The buffers are counted in the driver's latencies: JUCE passes ASIO's
    // ASIOGetLatencies on as they are, and those already hold the buffer (the input's is the age of a block's first
    // sample, the output's the time it takes to be heard). So each way is its latency, or one buffer when the driver says
    // less (0: none given, as with no device).
    static int deviceRoundTripSamples(int bufferSize, int inputLatency, int outputLatency) noexcept;
    double audioLoad() const;                                    // 0 to 1, the attached AudioHost's; 0 without one
    int dropouts() const;                                        // since the host's last reset; -1 when the driver can't tell
    std::uint64_t micsBuilt() const { return mics_built_; }      // for tests: how many LiveMics have been made
    // AudioHost, as it is made and goes (nullptr): where the device's numbers come from. Not owned.
    void attachAudioHost(const AudioHost*);
    // Preparing for the show (SessionPrepare.cpp; EffectsPreparer): each part with an effect on, played through its effects
    // once and kept in preparedStore(), so the show finds it there. In Edit mode, 2 s after the last change to a song's
    // effects (or its parts' files), that song is prepared in the background; on opening the band, choosing a setlist and
    // leaving Show mode, the setlist's songs are. Never while a show's song plays or between two; in Show mode, nothing.
    // effectsState: the song as the model has it now (Changed: a part with an effect on isn't prepared, nor waiting to be).
    EffectsPreparer::State effectsState(const juce::String& songId) const;
    // Whether that song isn't prepared only because the store couldn't be written (a full disk): Show mode prepares it as it
    // loads, so the pre-show check warns rather than blocks (EffectsPreparer::couldntStore).
    bool effectsCouldntBeStored(const juce::String& songId) const;
    // The setlist's prepared audio in the store now, and the store's limit: the store keeps the setlist's whole even over it.
    std::int64_t setlistPreparedBytes() const;
    std::int64_t preparedLimitBytes() const;
    double effectsProgress(const juce::String& songId) const;   // 0..1 while it is being prepared
    // The pre-show check's "Prepare now": every song of the setlist, first. Edit mode only.
    void prepareForShow();
    bool preparingForShow() const;                               // until it is done
    double prepareForShowProgress() const;                       // 0..1 over the setlist's songs
    EffectsPreparer& preparer();                                 // for tests: setPaused, waitUntilIdle
    // A new one each time something that effectsState or effectsProgress reads may have changed: an edit (any command), a
    // song handed to the preparer, the preparer beginning, moving on or finishing, "Prepare now" moving on. So a view can keep
    // what effectsState said (it looks at every part's file) until this changes.
    std::uint64_t effectsRevision() const { return effects_revision_; }
    PreparedStore& preparedStore();                              // where prepared parts are kept on this computer
    // Setup's Clear: deletes every prepared file (Edit mode only; false in Show mode), then hands the setlist's songs to the preparer
    // again and bumps effectsRevision, so the cards read Changed and the songs are prepared in the background again.
    bool clearPreparedAudio();
    bool hasTonightChanges() const;
    int tonightChangeCount() const;                             // how many levels and pans were changed tonight (Tonight::count)
    // Makes them permanent, as one undoable step; Edit mode only. What can't be kept (its song or output is gone) is dropped,
    // and the answer says how many, in plain words ("2 changes couldn't be kept: …"); "" when all of it was kept.
    juce::String keepTonightChanges();
    void dropTonightChanges();
    model::SongDoc songAsHeard(const juce::String& songId) const;    // the document with tonight's changes applied
    model::RigDoc rigAsHeard() const;                            // the chosen rig, with tonight's changes applied
    model::BandDoc bandAsHeard() const;                          // the band, with tonight's changes applied
    std::uint64_t tonightRevision() const;                       // a new one each time tonight's changes change

    // The level check (LevelChecker): each setlist song's loudest moment per output, measured in the background. The
    // session asks it to look again 2 s after the last change to anything that affects levels (LevelChecker::noteChanges),
    // and never waits for it. In Show mode it measures only what the cache holds, and nothing while a song or the gap
    // between two plays (tellLevelChecker).
    LevelChecker& levelChecker();           const LevelChecker& levelChecker() const;

    void advanceWithoutDevice(int frames);                       // runs the engine with no device, then processes its events;
                                                                 // never while a real device runs
    void flushNow();                                             // autosave and save the settings immediately
    void noteSettingsChanged();                                  // a view changed settings(): written by the next flush, as the band
    // The last flush, when the band closes or the app quits (the destructor does it too): an edit still held back for the
    // user's answer is written as a conflict copy next to its original, "<name> (<computer name>).json", so "Check files"
    // offers both versions next time.
    void flushForClose();

    // The steps of an import that touch the band folder, on the message thread, so no view reaches into it. The slow
    // step between them, model::convertSongFiles, runs on the view's own thread and touches only files.
    juce::File reserveImportFolder(const model::ImportPlan&);    // BandFolder::reserveSongFolder(importTitle(plan)); {} if it can't be made
    void releaseImportFolder(const juce::File&);                 // an import that never started: deletes the reserved folder if it
                                                                 // is still empty
    model::ImportResult commitImport(model::ConvertedSong,       // model::commitImportedSong(c, folder(), commands(), choice):
                                     const model::MidiImportChoice* = nullptr);   // with a choice, the MIDI file comes in too

    // Files another computer changed. In Edit mode the band folder is looked at every 2 s (and on each advanceWithoutDevice),
    // never in Show mode, so a show goes on with the documents it started with; leaving Show mode looks at once. What
    // changed waits for the user's answer; nothing is taken silently, and nothing of theirs is written over silently: just
    // before each autosave, a document whose file changed on disk since the app last saw it, or that is waiting here, is
    // held back (kept pending, unwritten) and offered, until "Load the changes" (the edit made here is dropped) or "Keep
    // mine" (it is written). All three do nothing in Show mode.
    std::vector<OutsideChange> outsideChanges() const;           // waiting for the user's answer, in key order
    // Loads them from disk as one undoable step, the command "folder.reload". What was loaded is not written back, and the
    // songs among them are loaded again into the cache. A file that can't be read stays waiting, and is noted in
    // loadReport() until it loads or goes. Undoing it stops using here a document that came in (its file stays), and keeps
    // the other computer's version of a changed one in trash/ before this app's is written back. When the command fails,
    // everything stays waiting and the result says why.
    juce::Result takeOutsideChanges();
    void keepMine();                                             // writes this app's version over them at once. One that came
                                                                 // in (Added) is left on disk, and offered again if it changes
    // Conflict copies, as of the last look at the band folder (or resolveConflict); never a fresh scan.
    std::vector<model::ConflictCopy> conflictCopies() const;
    // Keeps one of the two: the loser goes to trash/, and a copy kept takes the original's place and is loaded as one undoable
    // step. Refreshes the list. Fails in Show mode, or when a file is gone or can't be read.
    juce::Result resolveConflict(const model::ConflictCopy&, bool keepTheCopy);

private:
    // A song as the engine plays it, with what it was built from, so a change to any of it builds it again.
    struct Prepared {
        std::shared_ptr<const engine::PreparedSong> song;
        std::map<juce::String, int> partIndex;                   // the engine's index of each part; a part left out has none
        model::SongDoc doc;                                      // as heard: tonight's changes applied
        juce::String arrangementId;                              // "" = the sections in order
        // Each cue clip it asked for, as CueLibrary gave it (nullptr: not loaded then): one that is otherwise now builds it
        // again, and a clip only other songs use doesn't.
        std::map<juce::String, std::shared_ptr<const engine::PartAudio>> clips;
        float clickDb = 0.0f;                                    // the band's click level plus the song's offset, as built
        float cuesDb = 0.0f;                                     // the band's cue level, as built
        std::shared_ptr<const LoadedSong> loaded;
        std::vector<StepView> steps;                             // ShowArrangement::stepsOf the song
    };
    using PreparedKey = std::pair<juce::String, juce::String>;   // a song id and an arrangement id
    // A cue the engine took: the entry it is for ("" for Edit-mode playback) and its serial.
    struct Cue {
        juce::String entryId;
        std::shared_ptr<const Prepared> prepared;
        std::uint64_t serial = 0;                                // 0 = nothing cued
    };
    // The song the engine plays, or was just asked to start.
    struct Playing {
        juce::String entryId, songId;                            // entryId "" for Edit-mode playback
        bool single = false;                                     // Edit-mode playback: one song, outside the setlist
        std::shared_ptr<const Prepared> prepared;
        std::uint64_t serial = 0;                                // 0 = nothing plays
        engine::SamplePos songTime = 0;                          // the last place the engine reported, or where it was asked to start
        bool started = false;                                    // its Started event has come
        std::int64_t askedAt = 0;                                // the engine's stream time just after the start was pushed
        std::int64_t firstSeen = -1;                             // the first stream time seen beyond askedAt; -1 = none yet
        std::int64_t startedAt = 0;                              // the Started event's stream time
        bool active() const { return serial != 0; }
    };

    void timerCallback() override;
    void handleAsyncUpdate() override;                           // cue clips arrived: one refresh for a burst of them

    bool deviceMayPlay() const;                                  // a device runs, or none was ever spoken of (tests)

    const model::SetlistDoc* setlist() const;
    int indexOf(const juce::String& entryId) const;              // -1 when it isn't in the setlist
    juce::String entryIdAt(int index) const;                     // "" when out of range
    juce::String songIdOf(const juce::String& entryId) const;
    juce::String arrangementIdOf(const juce::String& entryId) const;   // the entry's arrangement; "" = the sections in order
    void setNext(const juce::String& entryId);
    Readiness readinessOf(const juce::String& songId, const juce::String& arrangementId) const;
    // Start, or (step > 0) startAtStep: the next entry, once its cue is in the engine. A step it doesn't have: nothing.
    void startNext(int step);
    ArrangementNow playingNow() const;                           // the playing song, for ShowArrangement

    void refresh();                                              // after anything changed: works everything out again
    void tellLevelChecker();                                     // Show mode, and whether a show's song or gap runs (holdBack)
    bool ensureChoices();                                        // a rig and a setlist that exist; true when either changed
    void rememberChoices();                                      // writes them to Settings and saves it
    bool saveSettings();                                         // settings_.save(), noting a failure for saveState; true when saved
    void resolveNext();                                          // a removed next entry: the one now in its place
    std::shared_ptr<const Prepared> preparedFor(const juce::String& songId, const juce::String& arrangementId);
    bool sameClips(const Prepared&) const;                       // every clip it asked for is still what CueLibrary has
    juce::StringArray computerNames() const;                     // this one and every rig's, by name
    void refreshPrepared();
    void refreshWanted();
    void refreshMix(bool force);
    void refreshPlayingLevels();                                 // the playing song's levels and pans, as heard, to the engine
    // The solos (assertSolos), the follow-on and the cue. A cue goes at most once per tick (a fader dragged on the next song
    // changes it on every move), unless forced, as a Start needs it now. What the engine's full queue drops is sent again on
    // the next tick.
    void refreshTransport(bool force = false);
    engine::FollowOn followOn() const;
    bool handleEngineEvents();                                   // true when anything changed
    // The engine never plays a song the session doesn't know: whatever it plays, the session holds, or has seen end.
    bool knowsWhatPlays(const engine::EngineStatus&) const;
    void noteMidi(std::uint64_t serial, const std::shared_ptr<const Prepared>&);   // the ports, if any, are told its devices
    // A song the engine started that the session didn't: a follow-on of a cue it remembers, or one nothing here knows, which
    // is still reported as playing (title unknown) so every stop gesture stops it.
    void adoptPlaying(std::uint64_t serial, std::int64_t streamTime, const Cue* known);
    void handleEvent(const engine::EngineEvent&);
    bool notePlayed(std::uint64_t serial);                       // the fading entry ended or stopped: true when it was that
    bool engineLetGo(const engine::EngineStatus&);               // the playing song isn't playing, and no event will say so
    void forgetDeadCues(const engine::EngineStatus&);
    void noteSaveState();
    void changed();
    void pollFolder();                                           // Edit mode: outside changes, conflict copies, cue clips

    void restoreShow();                                         // from the show memory, when opening
    void rememberShow();                                         // in Show mode: the show memory, when it differs
    void writeShowMemory();                                      // the show memory as it is now; the file is saved by the flush
    void tonightChanged();
    // The song's solo, by part index in what the engine plays, and whether one is on (a part soloed that the engine
    // doesn't play still silences the others), to the engine for the song with this serial (playing or cued); none in Show
    // mode. false: the engine's full queue dropped it, and assertSolos sends it again. sendSolos: to every song the engine
    // plays or has cued of songId.
    struct SoloSent {
        std::bitset<engine::kMaxParts> parts;
        bool on = false;
        bool operator==(const SoloSent&) const = default;
    };
    SoloSent wantedSolo(const Prepared&) const;
    bool sendSolo(std::uint64_t serial, const Prepared&);
    void sendSolos(const juce::String& songId);
    // Each tick (refreshTransport): the playing and the cued song's solo sent again wherever what the engine took last isn't
    // what it should be, so a dropped command can never leave a solo on. force: sent whatever was taken (entering Show
    // mode); and once at each song's start.
    void assertSolos(bool force);
    // "Keys on Headphones" for a Mix target, from the band's role and the chosen rig's output; "" when either is gone.
    juce::String roleOnOutputWords(const LevelTarget&) const;
    // Effects (SessionEffects.cpp). refreshEffects: every live chain brought up to the documents (refresh). cueEffects: a
    // song just given to the engine in Edit mode gets fresh chains, sent with it. runEffects: an effects command on that
    // place with these parameters too, unless in Show mode.
    void refreshEffects();
    void cueEffects(std::uint64_t serial, const Prepared&);
    bool runEffects(const juce::String& command, const EffectsTarget&, std::initializer_list<std::pair<const char*, juce::var>>,
                    const juce::String& verb, int index, const juce::String& gestureId = {});
    // Live mics (SessionMics.cpp). refreshMics: the LiveMics brought up to the rig (made again, or settings into it), each
    // mic's level, mute and switches, and the tunes of the songs the engine holds. cueTunes: a song just given to the
    // engine gets its SongTunes, sent with it. micsDeviceStarted: the engine was prepared, which dropped them all.
    // runMics: a mic command, unless in Show mode.
    void refreshMics();
    void cueTunes(std::uint64_t serial, const Prepared&);
    bool sendTunes(std::uint64_t serial, const juce::String& songId);   // false: the engine's queue was full
    void resendMics();                                           // what the engine's full queue refused, and tunes out of date
    void micsDeviceStarted();
    void micsShowChanged();                                      // entering or leaving Show mode
    bool runMics(const juce::String& command, juce::var params, const juce::String& words, const juce::String& gestureId = {});
    int micIndex(const juce::String& roleId) const;              // its place in the LiveMics; -1 for none
    std::shared_ptr<const engine::SongTunes> tunesOf(const juce::String& songId) const;   // null: no mic tuned in it
    void snapshotOnOpening();                                   // Edit mode: the automatic "Opened the folder" snapshot
    // Preparing for the show (SessionPrepare.cpp). startPreparing: made as the band opens, wanting the setlist's songs.
    // noteEffectsEdits: the commands' changed documents; a song whose effects or part files changed is prepared 2 s after
    // the last such change (tellPreparer hands it over, on the timer). tellPreparer also says whether a show runs or plays.
    void startPreparing();
    void noteEffectsEdits(const std::vector<model::DocKey>&);
    void tellPreparer(bool showPlays);
    void prepareSetlist();                                      // the setlist's songs, after the songs edited since opening
    WantedSong songToPrepare(const juce::String& songId) const;   // a copy of the song and its part files
    juce::StringArray setlistSongIds() const;                    // each once, in setlist order

    // The voice being made (SessionVoice.cpp): its thread, what it may write, and its callbacks.
    struct VoiceJob;
    void finishVoice(const std::shared_ptr<VoiceJob>&, juce::Result);   // message thread, once the thread has finished
    void forgetVoiceClipsAfterShow();                            // leaveShow: what a voice stopped by the show may have made
    void stopVoice(bool closing);                                // stops it and joins its thread; closing: onDone is dropped
    juce::String importAudio(const juce::File&, const juce::String& folderName);

    Settings& settings_;
    model::BandFolder folder_;
    model::BandModel model_;
    model::CommandLayer commands_{model_};
    model::Autosaver autosaver_{folder_, model_};
    model::LoadReport load_report_;
    model::SnapshotStore snapshots_{folder_};
    bool snapshot_owed_ = false;                                 // opened straight into a show: made when it ends
    engine::Engine engine_;
    MeterHub meters_{engine_};                                   // after the engine, so gone before it; the views' readers go first
    juce::ChangeBroadcaster changes_;

    Mode mode_ = Mode::Edit;
    bool stage_view_ = true;
    juce::String rig_id_, setlist_id_, edit_focus_;
    double sample_rate_ = 48000.0;
    int output_channels_ = 0;
    std::optional<bool> device_running_;                         // what AudioHost last said; nullopt = it hasn't
    bool interrupted_ = false;                                   // the device went away while something played
    int interrupted_bar_ = 1;                                    // where it was then
    double interrupted_beat_ = 1.0;

    juce::String next_entry_id_;                                 // "" = none
    juce::String last_played_entry_id_;                          // the setlist entry that last ended or was stopped; "" = none
    int next_hint_ = -1;                                         // where the next entry was, for when it is removed
    Playing playing_;
    // The entry that was playing when the next one started before it ended (a crossfade, goToNext): its Ended or Stopped
    // comes after that Started, and it counts as played then.
    std::uint64_t fading_serial_ = 0;
    juce::String fading_entry_id_;
    bool stop_requested_ = false;
    Cue cue_;                                                    // what the engine has cued, as far as the session knows
    std::map<std::uint64_t, Cue> recent_cues_;                   // by serial, so a follow-on's Started can be matched; only
                                                                 // those that could still start, as they hold songs' audio
    std::uint64_t last_started_serial_ = 0;
    std::uint64_t last_finished_serial_ = 0;                     // the last song that ended or stopped, or that a lost device let go
    bool cue_sent_this_tick_ = false;                            // refreshTransport's budget: one cue per tick
    engine::EngineStatus last_status_;                           // what handleEngineEvents last read
    std::atomic<bool> device_stopped_{false};                    // deviceStopping, until audioInterrupted or setDevice
    engine::FollowOn follow_on_;                                 // the last one sent

    std::map<PreparedKey, std::shared_ptr<const Prepared>> prepared_;   // by song id and arrangement id
    model::BandDoc prepared_band_;                               // the band the prepared songs were built with
    model::RigDoc prepared_rig_;                                 // and the rig: only its MIDI channels are built into them
    std::vector<WantedSong> wanted_;                             // the last list handed to the cache
    std::uint64_t prepared_builds_ = 0;                          // preparedBuilds()

    bool mix_built_ = false;
    std::shared_ptr<const engine::MixSetup> mix_;                // the last mix sent: the output effects follow its buses
    LiveEffects live_effects_;
    model::BandDoc mix_band_;
    model::RigDoc mix_rig_;
    int mix_channels_ = 0;

    // Live mics (SessionMics.cpp).
    struct MicShape {                                            // what a LiveMics is made from, its chains' kinds aside
        juce::String roleId;
        int role = -1, channel = 1, delaySamples = 0;
        bool operator==(const MicShape&) const = default;
    };
    std::shared_ptr<engine::LiveMics> live_mics_;                // the one sent to the engine; null with no inputs
    std::vector<MicShape> mic_shapes_;                           // by its place in it
    bool mics_fresh_ = true;                                     // the next refreshMics makes it again (the device started)
    bool mics_unsent_ = false;                                   // the engine's full queue refused it: sent again
    std::uint64_t mics_built_ = 0;
    std::vector<std::optional<tune::AutotuneSettings>> page_sent_;   // by mic: what setTuneSettings was last given
    std::map<std::uint64_t, std::shared_ptr<const engine::SongTunes>> tunes_sent_;   // by serial: what the engine took
    std::set<juce::String> mic_muted_, tune_off_, tune_open_, mic_held_;   // by mic role id; never saved
    std::map<juce::String, juce::String> tune_last_song_;        // by mic role id: the song whose autotune was edited last
    const AudioHost* host_ = nullptr;                            // attachAudioHost's; not owned

    std::map<juce::String, juce::StringArray> solos_;           // by song id: its soloed part ids (setSolo); never saved
    std::map<std::uint64_t, SoloSent> solo_sent_;               // what the engine took last, by serial (playing, cued)
    std::uint64_t solo_started_ = 0;                             // the playing serial whose start asserted its solo
    Tonight tonight_;
    std::uint64_t tonight_revision_ = 0;                         // tonightRevision()
    std::uint64_t effects_revision_ = 0;                         // effectsRevision()
    // The playing song's levels as last sent to the engine, for the song with this serial.
    std::uint64_t levels_serial_ = 0;
    model::SongDoc levels_doc_;
    float levels_click_db_ = 0.0f;
    float levels_cues_db_ = 0.0f;

    double last_change_ms_ = 0.0;                                // the last change to the band or to tonight's levels
    bool settings_pending_ = false;                              // the settings changed and the file isn't written yet
    bool save_failed_ = false;
    juce::String save_error_;
    juce::String settings_error_;                                // why the settings file couldn't be written; "" once it is
    SaveState last_save_state_ = SaveState::Saved;

    std::unique_ptr<OutsideChanges> outside_;                    // made once the band is loaded
    MidiPorts* midi_ = nullptr;                                  // attachMidi's; not owned

    std::vector<std::vector<float>> scratch_;                    // advanceWithoutDevice's output channels
    std::vector<float*> scratch_channels_;

    std::unique_ptr<ShowArrangement> arrangement_;               // the playing song's steps, choices and time along them
    MidiEcho midi_echo_;
    VoiceMaker::Runner voice_runner_;                            // setVoiceRunner's; empty = the system's speech
    std::shared_ptr<VoiceJob> voice_job_;                        // the voice being made; nullptr when none is
    juce::StringArray voice_clips_after_show_;                   // clips a voice stopped by the show may have made: forgotten after it

    // The parts prepared for a show, next to the settings file (this computer's own folder); the cache reads and writes it.
    PreparedStore prepared_store_;
    // Last: their loader threads stop first, and their onChanged reach into the members above.
    CueLibrary cues_{folder_, sample_rate_};
    SongCache cache_;
    // After them, so it goes first: its thread works only from copies, but its timer and callbacks reach the session.
    std::unique_ptr<LevelChecker> level_checker_;
    // The same for the preparer, which writes to prepared_store_. What it was told, and the edits waiting for their 2 s.
    std::unique_ptr<EffectsPreparer> preparer_;
    std::map<juce::String, juce::String> effects_seen_;          // by song id: its parts' files and effects, as last seen
    juce::StringArray effects_edited_;                           // songs whose effects changed since opening, latest first
    juce::StringArray effects_pending_;                          // changed less than 2 s ago
    double effects_due_ms_ = 0.0;
    bool preparer_show_ = false;
    std::optional<double> show_prepare_;                         // prepareForShow's progress while it runs
};

}  // namespace sqlive::app
