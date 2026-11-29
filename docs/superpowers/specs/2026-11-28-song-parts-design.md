# Adding, replacing and removing a song's parts: design

Date: 2026-11-28
Status: approved by the user on 2026-11-28 ("I like it, build it")

The mockup is `docs/mockups/song-parts.html`, with five frames: `#part`, `#drop-add`, `#add`, `#drop-replace` and
`#replaced`. Where this document and the mockup differ, this document wins.

## Why

The user wants to add, remove or replace the parts (stems) of a song that already exists, and wants it to be easy and
intuitive. Today a song's parts are fixed once the New song window has made it:
- you can rename a part, change its role or remove it;
- you can't add a stem that arrived later, or swap one stem for a new version of it (a new mix of the keys, say).

The only way round that today is to make the song again, which loses its sections, cues, pedal changes, levels and
effects.

## What the user decided

- **Approach: everything on the tracks** (the mockup), not a separate Parts window and not reopening the New song window.
- **Select a part** and the Song editor's right panel shows a **Part** card: its name, its role, its audio file (name,
  stereo or mono, length, rate) and two buttons, **Replace audio…** and **Remove**. A part's right-click menu offers the
  same: Rename…, Role ▸, **Replace audio…**, Remove part…. The **Del** key removes the selected part.
- **Add parts:** under the part tracks there is a **+ Add parts** row. Drop audio files on it (or anywhere on the tracks),
  or click it to choose files. A small **Add parts** window opens first: one row per file, with its file name, the part's
  name, its role and its length, and a switch to leave it out. It guesses names and roles as the New song window does,
  leaves out a file that looks like a click, and asks for a role it can't guess. The button says how many will be added
  ("Add 2 parts") and is greyed out until every kept file has a role.
- **Replace:** drop one audio file on a part's track. While it is held there, the track lights up and says "Drop to replace
  Synth's audio with “Synth v2.wav”". The part keeps its name, role, level, pan, mute, effects and automation. When it is
  done, the status line says "Synth now plays “Synth v2.wav”. Its level, pan, effects and automation stay.", with
  **Undo**.
- **Every change is one undo step:** adding several parts, one replace, one remove.
- **A new or replacing file starts with the song,** like every other part (sample 0 is the song's audio start). If it is
  longer than the song, the song gets longer, and the app says so ("It's 7 s longer than the song's other parts: the song
  now ends 7 s later.").
- **Old audio files are kept.** A replaced or removed part's file stays in the song's folder, so Undo and the Snapshots
  can bring it back.

## Approaches considered

1. **Everything on the tracks (chosen).** The Part card, the right-click menu, drop targets on the tracks and a
   "+ Add parts" row. Adding goes through a small window to confirm names and roles; replacing needs none. Direct, and
   it builds on what the editor already shows.
2. **A separate "Parts" window** listing every part, with Add, Replace and Remove buttons. All in one place, but one step
   more every time, and away from the tracks you are looking at.
3. **Reopening the New song window** for an existing song. A familiar window, but heavy for swapping one stem, and it mixes
   "make a song" with "change a song".

## Goals

- Add one or more parts to an open song in the Song editor, by dropping files or choosing them.
- Replace one part's audio by dropping a file on its track, or with **Replace audio…** (card or menu), which opens a file
  chooser for one audio file.
- Remove a part from its card, its menu or the Del key, with the confirmation it has today ("Undo brings it back.").
- Each of these is one undo step, done through commands, in Edit mode only.

## Non-goals

- Per-part start offsets (moving a stem in time). Every part starts with the song, as today.
- Editing audio (trimming, fading, normalising).
- Adding parts from the Setlists page, the Outputs tab or a phone.
- MIDI files in Add parts: a dropped MIDI file is left out of the Add parts window, with a note that MIDI files go with a
  new song. Importing MIDI into an existing song is a separate feature.
- Deleting old audio files. A later "tidy up unused audio" can do that; this design keeps them.

## Anti-goals (what would make this a failure even if it works)

- A replace that quietly loses the part's level, pan, mute, effects or automation.
- A stem that ends up out of time with the others.
- Anything changing the band folder in Show mode.
- A half-done change: files half-written, a part pointing at a file that isn't there, or a model changed when the
  conversion failed or was cancelled.
- The message thread stalling while files convert (a long stem takes seconds).

## How it works

### The files

- **Conversion is the New song window's.** Each added or replacing file goes through `model::convertToBandWav`: a 24-bit
  WAV at the band's rate, written through `<target>.part` and moved into place, on a background thread, with progress and
  cancel.
- **Where:** the song's own `audio/` folder, named from the part's name and made unique (`uniqueChild`, `safeFileName`),
  as the New song window names them. A replace of "Synth" writes "Synth 2.wav" (or the next free name), never over the
  old file.
- **Nothing in the model changes until the files are written.** A failed or cancelled conversion deletes what it wrote and
  leaves the song as it was, and says why (in the Add parts window, or in the status line for a replace).

### The commands

- **`part.add`** (new): adds one part to a song, at the end of its parts: `songId`, `name`, `roleId` (a Part role, as
  `part.set` checks), `file` (relative to the song folder; it must stay inside it), `channels`, and `seconds`. Gain 0 dB,
  not muted, centred, no effects. It refuses past `engine::kMaxParts` parts, with a sentence that says so. Adding several
  parts runs it once per file under one coalesce key, so they are one undo step (as an import's `song.add` and
  `song.importMidi` are).
- **`part.setFile`** (new): points a part at another file: `songId`, `partId`, `file`, `channels`, `seconds`. Everything
  else about the part stays.
- **The song's length:** both commands set `song.lengthSeconds` to the larger of what it was and `seconds`. A shorter
  replacement leaves the length as it was: the engine already ends a song at its longest part's audio, so the stored
  length is only an estimate for memory (`bytesInMemory`) and must not be too small.
- **`part.remove`** (as today) also drops the part's automation lane (`song.automation[partId]`); undo brings both back.
- **Undo words** (the top bar's tip): "add parts" for `part.add`, "replace a part's audio" for `part.setFile`, "remove a
  part" for `part.remove`.

### The Song editor

- **Part card:** a new card at the top of the right panel when a part's track is selected (today a selected part shows
  the song's cards, as if nothing were picked; those stay under it). Name (typed, as Rename does), Role (a dropdown),
  the file as it is in the song's folder (its name, "Stereo"/"Mono", its length "3:42" and its rate "48 kHz", read from
  the file's header; "The audio file is missing" when it isn't there), **Replace audio…** and **Remove**. *(My call,
  after the builder check: nothing new is stored about the file a part came from, so the mockup's "converted from
  44.1 kHz" is dropped. The dropped file's own name shows in the status line after a replace.)* Under the buttons, in dim: "Or drop a new file on its track. It
  keeps its level, pan, effects and automation." In Show mode the card is shown without the buttons, and nothing on it
  changes anything.
- **Right-click menu:** Rename…, Role ▸, a separator, **Replace audio…**, a separator, **Remove part…** (with "Del" shown
  as its key).
- **Del:** with a part's track selected and the tracks holding the keys, Del asks to remove it (the same confirmation).
- **+ Add parts row:** under the last part track, a dashed mint row: "**+ Add parts** Drop audio files here, or click to
  choose them. Each one starts with the song." A click opens a file chooser for audio files (several at once), then the
  Add parts window.
- **Dropping files on the tracks:**
  - while files are held over the tracks, the tracks dim;
  - exactly one audio file held over a part's track: that track lights up mint with "Drop to replace <part>'s audio with
    “<file>”", and the add row says "Or drop it here to add it as a new part.";
  - anywhere else on the tracks, or several files: the add row grows into a drop zone, "Drop to add N parts to <song>",
    "You choose their roles before anything is added.";
  - files that aren't audio (and MIDI files) don't count; when nothing held is audio, nothing lights up;
  - nothing lights up and nothing is taken in Show mode, or with no song open.
- **During a replace:** a small window over the editor, as the New song and Add parts windows are, says "Replacing
  Synth's audio…" with its progress and **Cancel** (Esc cancels too). Nothing else can be changed while it runs, so
  nothing (Show mode, an undo, another song, another replace) can meet a half-done replace. *(My call, after the builder
  check.)* When the file is written the command runs, unless the part or the song was removed meanwhile (from another
  computer, through the band folder): then the new file is deleted and the status line says so. The song reloads its
  audio as it does for any changed file, the track shows a small "NEW AUDIO" label until another song is opened, and the
  status line says what changed, with Undo. If the new file is longer than the song, the status line and the Part card
  say by how much the song now ends later.
- **The Add parts window:** over the editor, as the New song window is. Title "Add parts to “<song>”", then "Each file
  becomes a part that starts with the song, like its other parts." A row per audio file: FILE, PART (a name field), ROLE
  (a dropdown; amber "Choose a role" when unguessed), LENGTH, ADD (a switch). A note under a row when there is one (a
  click left out; a file that can't be read, left out and its switch off). The footer says what is missing ("Pad needs a
  role.") or "Undo takes the new parts back.", then **Cancel** and **Add N parts**. Adding shows progress as the New song
  window does, and closes when done. It warns, as the New song window does, when the song would be too big for this
  computer's memory, and refuses when the song would pass the most parts a song can have.

### What follows by itself

- The song cache reloads the song when a part's file changes or a part is added or removed (it compares the files).
- The effects preparation and the level check see the new file (its path, size and time are in their keys), so the song
  is prepared and measured again by themselves.
- The mixer under the tracks and the Outputs tab show a new part's strip at once (its role's), and lose a removed one's.

## Constraints

- C++20, JUCE, Catch2, as the rest of the app. No Node or Python on this PC.
- Every change to the band folder goes through commands, in Edit mode only (the command layer's Show-mode guard).
- The slow work (reading and converting audio) is off the message thread.
- Tests don't open windows (the `[.window]` tag is for those that must).

## Left to the builder

- Whether the Add parts window is its own class or a mode of `NewSongDialog`; reuse its rows, role guessing and
  conversion either way.
- How the drop targets are found (the Song editor page as the `FileDragAndDropTarget`, asking the part lanes where each
  track is).
- What a replace does while that song is playing: whatever a changed file does today (the cache reloads it).
- The exact layout values, within the mockup's look.

## Calls made after the builder check

- The Part card shows the file in the song's folder, read from its header; nothing new is stored in the song document.
- A replace runs under a small progress window with Cancel, like the New song and Add parts windows, so the editor can't
  change under it. A part or song removed meanwhile (from another computer) gets no file: what was written is deleted.
- A stereo part replaced by a mono file (or the other way) takes the new file's channels.
- Adding several parts: all the files are converted first; if one fails, nothing is added and what was written is
  deleted, so the add is all or nothing.

## Files with more than two channels (decided by the user, 2026-11-28)

A part is mono or stereo. An audio file with more than two channels (5.1, a multi-channel recording) is refused, in the
New song window, in the Add parts window and for a replace, with the sentence "This file has N channels; a part can be
mono or stereo." In the two windows it shows as a file that can't be used (its switch off, the sentence as its note); a
replace says it in the status line and changes nothing. Until now such a file was imported whole and only its first two
channels were heard, without a word.
