# Song parts: add, replace, remove — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In the Song editor, add parts to an existing song, replace a part's audio, and remove a part, each one undo step.

**Architecture:** Two new commands (`part.add`, `part.setFile`) change the model; a model-level pipeline converts files into
the song's `audio/` folder off the message thread and then commits through those commands (as the New song import does).
The UI adds an Add parts window and a Replacing window (both on a `Veil`, as the MIDI import dialog is), a Part card in
the editor's inspector, menu items, the Del key, a "+ Add parts" row and file drop targets on the tracks.

**Tech Stack:** C++20, JUCE 9, Catch2 v3, CMake (sources are globbed: new files need no CMake edit). Windows first.

**Spec:** `docs/superpowers/specs/2026-11-28-song-parts-design.md` (mockup `docs/mockups/song-parts.html`).

## Global Constraints

- Build and test: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Test "<filter>"`; the app:
  `-Target SmartQLive`; the whole suite: `build/tests/Release/sqlive_tests.exe "~[benchmark]"` (run one test process at a
  time; a test name with a comma can't be given to `-Test`, use a wildcard on the exe instead).
- No Node or Python on this PC. Tests never open windows (`[.window]` is for those that must).
- Every change to the band folder goes through a command, in Edit mode only.
- Slow work (reading and converting audio) never runs on the message thread.
- Conversion is `model::convertToBandWav` (24-bit WAV at the band's rate, through `<target>.part`). Files go in the song's
  `audio/` folder, named `uniqueChild(audioDir, safeFileName(partName), ".wav")`; a replace never writes over the old file.
- Old audio files are never deleted by add, replace or remove (Undo and Snapshots need them). Only a failed or cancelled
  conversion deletes what it wrote.
- Words, verbatim from the spec: "+ Add parts", "Drop audio files here, or click to choose them. Each one starts with the
  song.", "Drop to replace <part>'s audio with “<file>”", "Or drop it here to add it as a new part.", "Drop to add N parts
  to <song>", "You choose their roles before anything is added.", "Add parts to “<song>”", "Each file becomes a part that
  starts with the song, like its other parts.", "Choose a role", "Add N parts" ("Add 1 part"), "Undo takes the new parts
  back.", "Replace audio…", "Remove part…", "Replacing <part>'s audio…", "<part> now plays “<file>”. Its level, pan,
  effects and automation stay.", "Or drop a new file on its track. It keeps its level, pan, effects and automation.",
  "It's N s longer than the song's other parts: the song now ends N s later."
- Commit each task by path (`git add <files>`), never `-A`; push to origin main after each task. End commit messages with
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

- A conversion cancelled or failing halfway (bad file, full disk): nothing is left in `audio/`, the model is unchanged.
- The song or the part removed while a replace converts (another computer's change through the band folder): the written
  file is deleted and nothing is committed.
- Show mode, and a song that is playing: no drop is taken and no button changes anything in Show mode; a replace of the
  playing song in Edit mode reloads as any changed file does, without a crash.
- Adding past `engine::kMaxParts` (128): refused before anything is converted, in plain words.
- A drop of non-audio files (a MIDI file, a .txt, a folder of them): nothing lights up as a target; a MIDI file in a mixed
  drop is left out of Add parts with a note.

---

### Task 1: The `part.add` and `part.setFile` commands

**Files:**
- Modify: `src/model/CoreCommands.cpp` (the `--- parts` block), `src/ui/TopBar.cpp` (`undoWords`)
- Test: `tests/model/PartCommandsTest.cpp` (new)

**Interfaces:**
- Produces: command `"part.add"` with params `songId, name, roleId, file, channels (1..2), seconds (>= 0)`; returns
  `CommandResult::success(newPartId)`. Command `"part.setFile"` with `songId, partId, file, channels, seconds`.
  `"part.remove"` also erases `song.automation[partId]`. Undo words: `part.add` → "add parts", `part.setFile` →
  "replace a part's audio", `part.remove` → "remove a part" (before the general `part.` → "change a part").

- [ ] **Step 1: Write the failing tests** (`[core][parts]`)
  - "part.add adds a part at the end, with its file, and makes the song longer when it is": add to the demo's first
    song `{name "Shaker", roleId <a Part role>, file "audio/Shaker.wav", channels 1, seconds lengthSeconds + 7}`; CHECK the
    result's value is the new part's id; the last part has those values, gain 0, not muted, pan 0, no effects;
    `lengthSeconds` grew by 7. A shorter `seconds` leaves `lengthSeconds` as it was.
  - "part.add refuses what part.set refuses, a file outside the song, and a 129th part": a Click role id → refused with
    the same sentence `part.set` gives; `file "../x.wav"` → refused ("The audio file must be in the song's folder.");
    a song with 128 parts → refused "A song can have up to 128 parts."; each leaves the model unchanged.
  - "part.setFile keeps everything else about the part": give a part gain -3, mute, pan 20, an EQ effect and an automation
    lane; `part.setFile` to `"audio/Keys 2.wav"`, channels 1, seconds 10; CHECK file and channels changed and every other
    field and the automation lane are as before; undo brings back the old file.
  - "part.remove takes the part's automation with it, and undo brings both back".
  - "the undo tip names part changes": `makeTopBarState(...).undoTip` after each command contains "add parts", "replace a
    part's audio", "remove a part".
- [ ] **Step 2: Run** `scripts/build.ps1 -Test "[parts]"` — Expected: FAIL (unknown command).
- [ ] **Step 3: Implement** the two commands next to `part.set`, using `songOf`, `partOf`, `roleOf`, `Params::text/whole/
  number`, `isPathInsideFolder` (FileNames.h) for `file`, `newId()` for the part id; the length rule
  `lengthSeconds = max(lengthSeconds, seconds)`. `part.remove` erases `song.automation[id]`. Add the three undo words.
- [ ] **Step 4: Run** `-Test "[parts],[core]"` — Expected: PASS.
- [ ] **Step 5: Commit** `git add src/model/CoreCommands.cpp src/ui/TopBar.cpp tests/model/PartCommandsTest.cpp`,
  message "feat: part.add and part.setFile commands; part.remove takes its automation", push.

### Task 2: Converting and committing added and replacing files

**Files:**
- Create: `src/model/PartImport.h`, `src/model/PartImport.cpp`
- Test: `tests/model/PartImportTest.cpp`

**Interfaces:**
- Consumes: `model::inspectFiles`, `model::ImportPlan/ImportFile`, `convertToBandWav`, `uniqueChild`, `safeFileName`
  (SongImport.h, FileNames.h); Task 1's commands.
- Produces (namespace `sqlive::model`):
  ```cpp
  struct ConvertedParts { juce::Result result = juce::Result::ok(); std::vector<PartDoc> parts;
                          std::vector<double> seconds; std::vector<juce::File> written; };
  // Each kept file of the plan into songFolder/audio/ at bandRate. Any thread; touches no model. On failure or cancel
  // everything it wrote is deleted and result says why. parts carry id "", name, roleId, file "audio/<name>.wav", channels.
  ConvertedParts convertPartFiles(const ImportPlan&, const juce::File& songFolder, double bandRate,
                                  const std::function<bool(double)>& keepGoing);
  // Message thread: "part.add" for each, under one new coalesce key (one undo step). If one is refused, the ones added
  // are undone and every written file deleted; the result says why.
  juce::Result commitAddedParts(const ConvertedParts&, const juce::String& songId, CommandLayer&);

  struct ConvertedFile { juce::Result result = juce::Result::ok(); juce::String file; int channels = 0;
                         double seconds = 0.0; juce::File written; };
  // One file for a replace, named from partName. Any thread; on failure or cancel nothing is left.
  ConvertedFile convertReplacement(const juce::File& source, const juce::String& partName, const juce::File& songFolder,
                                   double bandRate, const std::function<bool(double)>& keepGoing);
  // Message thread: "part.setFile". If the song or part is gone (or the command is refused), the written file is deleted
  // and the result says "That part no longer exists." (or the refusal).
  juce::Result commitReplacement(const ConvertedFile&, const juce::String& songId, const juce::String& partId, CommandLayer&);
  // The plan for an Add parts drop: inspectFiles, then MIDI files and folders' MIDI files dropped from it, with a note.
  ImportPlan inspectPartFiles(const juce::Array<juce::File>&, const BandDoc&, juce::String& midiNote);
  ```
  `midiNote` is "MIDI files go with a new song: <name> was left out." (or "" with none).

- [ ] **Step 1: Write the failing tests** (`[import][parts]`), using `tests/support/Signals.h` to write short WAVs into a
  temp folder (as `SongImportTest.cpp` does):
  - "added parts are converted into the song's audio folder and added as one undo step": two files → two `.wav` in
    `audio/` named after the parts; commit → two new parts at the end with those files; one `undo()` removes both; the
    files are still on disk.
  - "a cancelled or failing add leaves nothing behind": `keepGoing` returning false after the first file → result failed,
    no new file in `audio/`; an unreadable file in the plan → same.
  - "an add past 128 parts is undone whole and its files deleted": a song with 127 parts, two files → commit fails with
    "A song can have up to 128 parts.", the song still has 127 parts, both written files are gone.
  - "a replacement is written beside the old file, never over it": part "Synth" with `audio/Synth.wav` existing →
    the new file is `audio/Synth 2.wav`; commit → the part's file is it; the old file is still there.
  - "a replacement for a part that went away is deleted": remove the part before `commitReplacement` → result fails
    "That part no longer exists.", the written file is gone, the model unchanged.
  - "MIDI files are left out of an Add parts plan, with a note".
- [ ] **Step 2: Run** `-Test "[import]"` — Expected: FAIL (no such functions).
- [ ] **Step 3: Implement** in `PartImport.cpp`, sharing what `convertSongFiles` does per file (factor its per-file loop
  into a helper in SongImport.cpp if that keeps one copy).
- [ ] **Step 4: Run** `-Test "[import]"` — Expected: PASS.
- [ ] **Step 5: Commit** the new files (and SongImport.* if touched), push.

### Task 3: The Add parts window

**Files:**
- Create: `src/ui/AddPartsDialog.h`, `src/ui/AddPartsDialog.cpp`
- Test: `tests/ui/AddPartsDialogTest.cpp`

**Interfaces:**
- Consumes: Task 2's `inspectPartFiles`, `convertPartFiles`, `commitAddedParts`; `Session::folder().songFolder(id)`,
  `Session::sampleRate()`, `Session::commands()`; the New song window's row look (`NewSongDialog.cpp` RowsBody,
  `PillButton`, `Choice`, `Toggle` in Widgets.h).
- Produces:
  ```cpp
  struct AddPartsState {
      struct Row { juce::String file, name, role, length, note; bool needsRole = false, leftOut = false, hasProblem = false;
                   bool operator==(const Row&) const = default; };
      juce::String title;                                  // Add parts to “First Light”
      std::vector<Row> rows;
      juce::String waiting;                                // "Pad needs a role.", "2 files need a role.", "" when ready
      juce::String midiNote, tooBig, refused;              // tooBig as NewSongState's; refused: past 128 parts
      int adding = 0;                                      // how many will be added; the button is "Add N parts"
      bool canAdd = false;
      bool operator==(const AddPartsState&) const = default;
  };
  AddPartsState makeAddPartsState(const model::ImportPlan&, const app::Session&, const juce::String& songId,
                                  const juce::String& midiNote);
  class AddPartsDialog : public juce::Component, public juce::FileDragAndDropTarget, private juce::AsyncUpdater {
  public:
      AddPartsDialog(app::Session&, juce::String songId, juce::Array<juce::File> files);
      const AddPartsState& state() const;
      void setName(int row, const juce::String&);  void setRole(int row, const juce::String& roleId);
      void setLeftOut(int row, bool);  void addFiles(const juce::Array<juce::File>&);
      void add();                                          // converts on its own thread with a progress bar, then commits
      void cancel();  bool adding() const;
      std::function<void(int added)> onAdded;  std::function<void()> onCancelled;
      int idealHeight() const;  static constexpr int width = 820;
  };
  ```
  A row's `length` is "3:42"; a click-looking file is left out with the note "<file> looks like a click: left out, since
  the app makes its own. Switch it on to add it anyway."; an unreadable one has the note "This file couldn't be read as
  audio." and its switch off. The footer: `waiting` (amber) or "Undo takes the new parts back.", then Cancel, "Add N parts".
- [ ] **Step 1: Write the failing tests** (`[addparts]`): the state for three files (one guessed role, one unguessed,
  one click) has `title "Add parts to “First Light”"`, rows as in the mockup, `waiting "Pad needs a role."`, `canAdd`
  false, `adding 2`; after `setRole(1, <perc id>)` `canAdd` true and `waiting ""`; `add()` then pumping the message loop
  until `onAdded` → the song has two more parts and `onAdded(2)` fired; `cancel()` during `add()` → nothing added, no
  new files; in Show mode `add()` does nothing; 127 parts + 2 files → `refused` "A song can have up to 128 parts." and
  `canAdd` false. Snapshot the dialog at `width` x `idealHeight()` and `CHECK(childrenInside(...))`.
- [ ] **Step 2: Run** `-Test "[addparts]"` — Expected: FAIL.
- [ ] **Step 3: Implement**, the conversion on a `juce::Thread` as `NewSongDialog::Converter` does, Esc cancels.
- [ ] **Step 4: Run** `-Test "[addparts],[newsong]"` — Expected: PASS.
- [ ] **Step 5: Commit**, push.

### Task 4: The Replacing window

**Files:**
- Create: `src/ui/ReplaceAudioDialog.h`, `src/ui/ReplaceAudioDialog.cpp`
- Test: `tests/ui/ReplaceAudioDialogTest.cpp`

**Interfaces:**
- Consumes: Task 2's `convertReplacement`, `commitReplacement`.
- Produces:
  ```cpp
  // A small window, "Replacing <part>'s audio…", a progress bar and Cancel (Esc too). It starts converting when made.
  class ReplaceAudioDialog : public juce::Component, private juce::AsyncUpdater {
  public:
      ReplaceAudioDialog(app::Session&, juce::String songId, juce::String partId, juce::File source);
      void cancel();
      // done: the status line's sentence ("Synth now plays “Synth v2.wav”. Its level, pan, effects and automation
      // stay." plus, when longer, " It's 7 s longer than the song's other parts: the song now ends 7 s later."), or why
      // it couldn't; ok says which.
      std::function<void(bool ok, juce::String sentence)> onDone;
      std::function<void()> onCancelled;
      static constexpr int width = 420, height = 140;
  };
  ```
- [ ] **Step 1: Write the failing tests** (`[replaceaudio]`): replacing the demo's Keys with a 10 s longer file → after
  pumping, `onDone(true, ...)` with the sentence including "It's 10 s longer"; the part's file is the new one; one undo
  brings the old file back. Cancel → `onCancelled`, nothing written. An unreadable source → `onDone(false,
  "This file couldn't be read as audio.")`. In Show mode the window converts nothing and says "Replacing audio is for
  Edit mode." through `onDone(false, ...)`.
- [ ] **Step 2: Run** `-Test "[replaceaudio]"` — Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `-Test "[replaceaudio]"` — Expected: PASS.
- [ ] **Step 5: Commit**, push.

### Task 5: The Part card, the menu, Del, and the status line

**Files:**
- Create: `src/ui/PartCard.h`, `src/ui/PartCard.cpp`
- Modify: `src/ui/EditorInspector.{h,cpp}` (the Part card at the top when a part's track is selected), `src/ui/PartLanes.cpp`
  (the menu: Rename…, Role ▸, separator, "Replace audio…", separator, "Remove part…" with "Del"), `src/ui/SongEditorPage.{h,cpp}`
  (Del, opening the two windows on a `Veil` over the shell as `midiImport_` is, the status line's message with Undo,
  the "NEW AUDIO" label), the editor footer painter if the message lives there
- Test: `tests/ui/SongPartsTest.cpp`

**Interfaces:**
- Consumes: Tasks 1, 3 and 4.
- Produces:
  ```cpp
  struct PartCardState { juce::String title /* "PART · SYNTH" */, name, roleId, fileName, fileFacts /* "Stereo · 3:42 · 48 kHz" */;
                         bool missing = false, editable = false; bool operator==(const PartCardState&) const = default; };
  PartCardState makePartCardState(const app::Session&, const juce::String& songId, const juce::String& partId);
  // on SongEditorPage, for tests and the inspector's buttons:
  void replaceAudio(const juce::String& partId, const juce::File&);   // opens ReplaceAudioDialog on a Veil
  void chooseReplacement(const juce::String& partId);                 // a FileChooser for one audio file, then replaceAudio
  void askRemovePart(const juce::String& partId);                     // the confirmation part lanes use today
  void addParts(const juce::Array<juce::File>&);                      // opens AddPartsDialog on a Veil
  void chooseFilesToAdd();
  juce::String statusMessage() const;                                 // the footer's sentence; "" when none
  bool newAudioShown(const juce::String& partId) const;               // the "NEW AUDIO" label
  ```
  The card reads the file's header (`juce::AudioFormatManager`, registered basic formats) only when the selection or the
  part's file changes, never per refresh. "missing" shows "The audio file is missing". The status message stays until
  another change or another song is opened; its "Undo" runs `commands().undo()`. In Show mode the card has no buttons.
- [ ] **Step 1: Write the failing tests** (`[songparts]`): selecting Keys' track shows the card with `title "PART ·
  KEYS"`, `fileFacts` matching `"Stereo · " + length + " · 48 kHz"`; the lane's menu (from `PartLane::menuFor` or the
  page's equivalent, made testable without opening it) lists "Rename…", "Role", "Replace audio…", "Remove part…";
  Del with Keys selected asks (the confirmation's text "Undo brings it back."), and answering yes removes it;
  `replaceAudio` then pumping → `statusMessage()` starts "Keys now plays “"; `newAudioShown(keysId)`; opening another song
  clears both; in Show mode Del does nothing and the card has no buttons. Snapshot the page at 1280 x 698 with Keys
  selected and `CHECK(childrenInside(page))`.
- [ ] **Step 2: Run** `-Test "[songparts]"` — Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `-Test "[songparts],[editor]"` and the inspector's tests — Expected: PASS.
- [ ] **Step 5: Commit**, push.

### Task 6: "+ Add parts" and dropping files on the tracks, then the screens and the acceptance list

**Files:**
- Modify: `src/ui/SongEditorPage.{h,cpp}` (becomes a `juce::FileDragAndDropTarget`; the add row under the last part lane,
  in the Timeline's scrolled area or just under it; the drop highlights), `src/ui/PartLanes.{h,cpp}` (a lane's
  "replace" highlight), `src/ui/Screens.{h,cpp}` (a `song-parts` screen: the editor with Synth selected and its card,
  as the mockup's `#part`; and `add-parts`: the Add parts window as `#add`), `tests/ui/ScreensTest.cpp` (the count 19 → 21),
  `docs/acceptance.md` (a section "34. A song's parts"), `README.md` (one status line)
- Test: `tests/ui/SongPartsTest.cpp`

**Interfaces:**
- Consumes: Task 5's `addParts`, `replaceAudio`, `chooseFilesToAdd`.
- Produces: on SongEditorPage, for tests: `enum class DropTarget { None, Add, Replace };`
  `DropTarget dropTargetAt(const juce::StringArray& files, juce::Point<int>) const;` and the drag callbacks
  (`isInterestedInFileDrag`, `fileDragEnter/Move/Exit`, `filesDropped`). Exactly one audio file over a part lane →
  Replace (that lane); any audio elsewhere on the tracks or several files → Add; nothing audio, Show mode, or no song →
  None. Audio means `.wav .aif .aiff .flac .mp3 .ogg` (what `inspectFiles` reads); folders count as Add.
- [ ] **Step 1: Write the failing tests** (`[songparts]`): `dropTargetAt({one.wav}, <Keys lane centre>) == Replace`;
  `({a.wav, b.wav}, <Keys lane>) == Add`; `({one.wav}, <the add row>) == Add`; `({song.mid}, ...) == None`; in Show mode
  `None`; `filesDropped` of one file on a lane opens the Replacing window (its `onDone` reached after pumping);
  `filesDropped` of two files opens the Add parts window with two rows; the add row's bounds sit under the last part lane
  and inside the page at 1100 x 618, 1280 x 698 and 1920 x 1018 with `childrenInside`. ScreensTest: 21 screens, none blank.
- [ ] **Step 2: Run** `-Test "[songparts]"` — Expected: FAIL.
- [ ] **Step 3: Implement**, then the two screens and the docs. The acceptance section lists: add two stems by dropping
  them and by "+ Add parts"; a guessed and an unguessed role; a click file left out; replace by dropping on a track and
  by "Replace audio…"; a longer replacement (the song gets longer); Undo for each; remove with Del; **(by ear)** a
  replaced stem plays in time with the others from bar 1 to the end, in Edit and Show mode.
- [ ] **Step 4: Run** the whole suite (`sqlive_tests.exe "~[benchmark]"`) — Expected: All tests passed.
- [ ] **Step 5: Commit** by path, push.
