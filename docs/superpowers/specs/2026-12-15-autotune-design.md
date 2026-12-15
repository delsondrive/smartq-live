# Live mics and autotune: design

Date: 2026-12-15
Status: approved by the user on 2026-12-15

This is the "live mic tracks" project that the effects design (`2026-11-22-effects-design.md`, "What comes next") set
aside. It adds live microphones to Smart Q Live, each with its own effects chain, and a new **Autotune** module. It
builds on that design's chain, effects window and saved format.

The mockup is `docs/mockups/live-mics.html` (four frames: `#strips`, `#autotune`, `#setup`, `#show`). The user approved
it on 2026-12-15. Where this document and the mockup differ, this document wins. The rest of the look follows the mixer
console and effects mockups.

## Why

- **The singer wants autotune at shows.** His mic already goes into the band's in-ear rig (the audio interface the app
  plays through). Since the app already sends the backing tracks to the in-ears and the PA, it can take his mic in,
  autotune it, and send it out the same way.
- **The band has up to 3 or 4 vocal mics** (lead and backing vocals), and any of them may want autotune.
- **Where the voice goes is per output:** the in-ears and the PA, or only one of them. That's what each output's mix
  already decides for every role.

## What the user decided

- **Live mics through the app, all in software** (approach 1 below). No hardware vocal processors.
- **Up to 4 mic inputs.** Each can carry autotune.
- **The tuned voice can go to the PA, the in-ears, or both,** chosen per output like any role.
- **Autotune settings are set per song and stay fixed for the whole song** (no changes between sections).
- **The usual autotune controls,** so the band can set how hard it corrects: key and scale, speed, humanize, tolerance,
  vibrato, voice type, formant (see "The Autotune module").
- **MIDI steering is a later phase.** MIDI notes in a song will one day give the autotune its target notes, falling
  back to key-and-scale correction where there's no note. This design leaves room for it but doesn't build it.
- The user accepted these proposals as shown in conversation: the muted backup split at the venue desk; the mic always
  live, playing or stopped; autotune off between songs; mic settings in the rig and autotune settings in the song; the
  Show-mode "autotune off" switch; the load meter; the output delay rule for mics.

## Approaches considered

| | Approach | Trade-off |
|---|---|---|
| **1** | **Mics through the app, in software** (chosen). Mic inputs come into the app, through a chain (gate, EQ, dynamics, autotune), out to the outputs. The whole app runs at a small buffer. Our own low-delay autotune. | Everything in one place, set per song, saved in the band folder, ready for the MIDI phase. The hardest piece in the app, and the stage computer now carries the vocals live. |
| 2 | **Hardware vocal pedals, steered by the app.** One vocal processor per mic, set per song by a MIDI program change, as the app already does for guitar pedals. | No computer risk to the vocals and almost nothing to build. But it costs money per mic, the settings live in the pedals, and there's less control. |
| — | A separate small interface just for the mics, at its own small buffer | Dropped: two interfaces have two clocks that drift apart, and the timing gets messy. |
| — | A ready-made pitch library | Dropped: the free ones (phase-vocoder or stretch libraries) add 30 ms or more, far too slow for a live voice. |

### How the autotune works inside (my call, from brief research)

Correcting pitch takes two steps: working out what note he's singing, and moving the voice to the right note.

- **Finding the note:** a detector of the YIN kind looks at the last few periods of the voice (about 25 ms for a low
  male voice). It looks only at what has already been sung, so it doesn't delay the voice. It only means the correction
  starts a few ms after a note does, which the Speed control smooths over anyway.
- **Moving the note:** in the time domain, by short slices of the voice cut in step with its own pitch and laid back
  closer together or further apart (pitch-synchronous overlap-add, or a delay-line shifter that splices at pitch
  periods). It adds a few ms at most, and it keeps the voice's character (its formants) for the small moves autotune
  makes.
- **Rejected for this:** frequency-domain shifting (a phase vocoder). It sounds smooth on big moves, but it needs 20–50
  ms windows. It could suit prepared stems some day, not a live voice.
- The exact method is the builder's, within the targets under "Delay".

## Inputs and routing

- **Mic roles.** The band gets **mic roles**, named by the band ("Lead vox", "BV 1"), routed like other roles. Like every
  role, a mic role is band-wide, so songs can refer to it on any rig. *(My call, from the builder check.)* They're saved
  in their own list, not as a new kind in the band's `roles` (see "Saving").
- **Mic inputs in the rig.** The rig gets a list of up to 4 **inputs**. Each gives a mic role, the interface input it
  comes in on (1-based, mono), a **gain** (dB), and the mic's own effects chain. Like outputs, inputs belong to the
  rig, so they're the same in every song. A rig duplicated to start a new one keeps them.
- *(My call, from the builder check.)* **+ Add mic** offers the band's mic roles not yet on this rig ("Lead vox") or a
  new one, so a second rig picks up every song's autotune for that voice. **Removing a mic input** removes only the
  input. The role and its songs' autotune stay for other rigs. A mic role is deleted from the band's roles (in Setup),
  which also clears its autotune from every song (one undo step).
- *(My call, from the builder check.)* **Drivers:** mic inputs need a driver that opens inputs and outputs as one device
  at a small buffer: **ASIO** on Windows (CoreAudio with one device for both on the Mac, later). The binding keeps its
  single device name. With Windows Audio (WASAPI), Setup doesn't offer Mic inputs and says why ("Live mics need your
  interface's ASIO driver"). A rig with mic inputs opened on a computer without ASIO plays without its mics, and the
  pre-show check names that as an Error.
- *(My call.)* Mic inputs are mono. A stereo mic input isn't needed for vocals.
- **Routing:** each output's mix decides whether it gets each mic role and at what level, exactly as for parts' roles.
  That gives PA only, in-ears only, or both. The routing grid in Setup shows mic roles as rows with their checkboxes. The
  Outputs page shows a strip for each mic role in each output's mix.
- **Pan:** a mic's role pan on an output works as other roles' own pans do. There's no song pan for a mic: it sits at
  centre unless an output gives it its own pan.
- *(My call.)* **The mic's level:** each mic has its own fader (the rig's, the same in every song), before each output's
  mix level for its role. In Show mode it moves as a tonight-only change, as faders do today.
- **Direct monitoring:** Setup says, beside the Mic inputs, to turn off the interface's own direct monitoring for those
  inputs, or the singer hears himself twice (once dry and early, once through the app). The app can't switch it off
  itself.
- **A rig with no mic inputs** opens the device with no inputs and stays exactly as today.

## Each mic's chain

- **The rig's part of the chain** (the same in every song): up to 4 modules from **Gate, EQ, Dynamic, De-Ess**, in the
  order set. Gate comes back from Smart Q (`smarteq_vst/src/dsp/GateModule`, copied in as the other modules were),
  offered on mics only. Dynamic plays no lookahead here, as on parts.
- **The song's part of the chain:** the **Autotune**, with that song's settings (below).
- *(My call.)* **Order:** gain → the rig's modules → Autotune → the mic's fader → each output's mix. The gate and EQ
  clean up drum bleed and rumble before the autotune listens for pitch, which helps it lock on and keeps it from
  chasing the cymbals.
- The chain shows in the same effects window as parts and outputs (see "The screens").

## The Autotune module

### Its controls

Each song holds, for each mic role, either no autotune (the mic plays dry in that song) or these settings. The ranges
and defaults are my call, modelled on the usual live autotune tools.

| Control | What it does | Range, default |
|---|---|---|
| **Key** | The key notes are pulled to | C to B; from the song's key when that names one, else C |
| **Scale** | Which notes count as "in tune" | Major, Minor, Chromatic (every note), Custom (12 note switches); from the song's key, else Chromatic |
| **Speed** | How fast it pulls to the note. 0 is the instant, robotic snap; slower sounds natural | 0 to 400 ms; 20 ms |
| **Humanize** | Long held notes are corrected more gently, keeping a little natural drift, so they don't sound frozen | 0 to 100 %; 0 |
| **Tolerance** | A note sung within this many cents of the target is left as sung; only clearly off notes are pulled | 0 to 50 cents; 0 |
| **Vibrato** | How much of his own vibrato is kept: 100 % as sung, 0 % flattened | 0 to 100 %; 100 % |
| **Voice type** | The range the detector listens in, so it locks on faster and doesn't make octave mistakes | Low, Mid, High; Mid |
| **Formant** | On keeps the voice sounding like him when a note is moved a lot; off lets his character move with the pitch, for effect | on, off; on |

- The song's key is free text today ("E minor", "Bb"). When it reads as a key, Key and Scale start from it. When it
  doesn't, the user picks.
- **A song that changes key** needs Chromatic, or a Custom scale holding both keys' notes, since settings are fixed for
  the song. The later MIDI phase solves this properly.
- **Notes that aren't sung** ("s", "t", breaths, talking, drum bleed with no clear pitch) pass through untouched: the
  autotune only moves sounds it is confident are a sung pitch. That's what keeps it from warbling.
- *(My call.)* **Starting settings:** adding autotune for a mic in a song starts from the settings that mic had in the
  song most recently edited, with Key and Scale taken from this song's key. The autotune page has **Apply to every
  song**, which copies everything but Key and Scale to that mic's autotune in every song that has one (one undo step).

### When it is on

- **While a song plays** (from its count-in to its end), each mic with autotune in that song is corrected with that
  song's settings.
- **Between songs it's off,** so talking to the crowd sounds natural. The mic itself stays live.
- *(My call.)* **Switching** on or off, or from one song's settings to the next (a seamless or crossfade transition),
  crossfades between the dry and the tuned voice over about 20 ms, so there's no click or gap in the voice.
- *(My call.)* **In Edit mode, while the autotune page is open** for a mic, that autotune is on even when stopped, so the
  singer and drummer can set it up by ear without playing a song.
- **Show mode, "autotune off":** each mic has a switch that drops to the dry voice. *(My call, from the builder check.)*
  It's a toggle: pressed again, autotune comes back (with the same crossfade), so a stray pedal press costs nothing. It
  is tonight-only, never saved, and shown in caution amber while off. It can be bound to a key or a MIDI pedal like any action
  ("Autotune off: Lead vox"), so the drummer can hit it mid-song if it misbehaves.

### Room for the MIDI phase

- The module takes an optional **target note** at each moment. When one is given, it pulls to that note instead of the
  nearest note of the scale, with the same Speed, Humanize, Tolerance, Vibrato and Formant.
- The later phase adds a **voice lane** per mic role in the Song editor (its own kind of lane, not a MIDI device's lane,
  sending nothing out), with notes written in the app or imported from the DAW's MIDI file of the vocal melody. Where
  the lane holds no note, the autotune falls back to key and scale. None of that is built now. The module's interface,
  tests and page (its pitch graph) should simply not rule it out.

## Delay

The singer hears his own voice through the app. More than about 10–12 ms from mouth to ear sounds like an echo in his
head.

- **A small buffer:** a rig with mic inputs runs at 64 or 128 samples. *(My call.)* When the first mic input is added,
  Setup offers to switch the rig to 128 and shows what each choice gives. The whole app runs at that size (one device,
  one buffer): parts are prepared in advance, so the stage work per block stays light.
- **Targets** (at 48 kHz):
  - *(My call, from the builder check.)* The autotune has a **fixed delay**, the same on every note whether moved or not:
    at most **5 ms** for Mid and High voices, at most **8 ms** for Low. A low voice's pitch periods are long, and
    slicing them shorter would cost sound quality, so for Low the delay gives way, not the sound. The rig's mic modules
    add none.
  - *(My call, from the builder check.)* **A mic keeps one delay all night.** On a mic that has autotune in any song,
    the dry voice (between songs, "autotune off", a song without autotune, Hold to hear without effects) is held back by
    that same delay. Switching is then a clean crossfade with no flanging, and the singer's timing in his ears never
    shifts. The delay is the largest any of that mic's songs needs (8 ms if one of them uses Low). A mic with no
    autotune in any song adds no delay.
  - Mouth to ear through the app at 128 samples: about **12 ms or less** on a typical USB interface for Mid and High
    voices, and about 8 ms at 64. For Low, 64 is the better buffer.
- **Setup shows "Mic to ears: 9.6 ms"** beside the Mic inputs, from the device's own input and output delays, the
  buffer, the autotune and the output chains.
- **Output effects and mics.** The effects design delays every output to match the slowest one (a Limit's lookahead, up
  to 10 ms), so all outputs stay in time. A live voice can't wait for that. *(My call.)*
  - On an output that gets any mic, a Limit's lookahead is held to **1 ms** at most (its control stops there, and a
    longer one already set is played at 1 ms with a note in the effects window).
  - **The mic skips the alignment delay:** on each output, the backing tracks, click and cues are delayed to line up
    with the other outputs as today, then the mic is added, then the output's chain plays on the whole. So the voice is
    held back only by that output's own chain (1 ms at most), while the backing stays in time across outputs.
- **What the band hears:** the backing and click may reach the in-ears a few ms later than today, and the singer sings
  to them. His voice comes back to him a few ms after he sings, which is what a digital desk gives too.

## Stage safety

- **The backup split** *(the user accepted)*: each mic also goes to the venue desk by its own plain split, muted there.
  If the computer fails, the sound engineer unmutes it. The app can't protect against its own crash. `docs/acceptance.md`
  and the in-app help say so.
- **The load meter:** the app shows how busy the audio thread is ("Audio load 34 %"): in the status line in Edit mode,
  and on the Show mode main view. It turns caution amber above 60 % and danger red above 80 % *(my call)*. Dropouts the
  driver reports are counted since the show started and shown beside it.
- **The pre-show check** adds, for a rig with mic inputs:
  - a Warning if the buffer is above 128 ("Lead vox reaches the in-ears 23 ms late"),
  - a Warning if a mic input shows no signal at all during the check (an unplugged mic or a wrong input), with its
    level meter so it can be tested by singing a note,
  - a Warning if the audio load was above 80 % during the check.
- **Device loss** works as today (a loud warning, a pause, no resume on its own). The voice goes silent with it, which
  is why the backup split matters.

## The screens

### Setup: Audio and routing

- A **Mic inputs** section: up to 4 rows, each with the mic role's name and colour, the interface input, the gain with
  an input meter and clip light (the level coming in, before anything), and an Effects box for the rig's chain.
  **+ Add mic** adds a row and a new mic role.
- Under it: "Mic to ears: 9.6 ms", and the line about turning off the interface's direct monitoring.
- The routing grid lists mic roles as rows, with checkboxes per output, as for other roles.

### The mixer strip for a mic

- In the Song editor's mixer panel (this song's mix), each mic gets a strip after the parts (`#strips`). Its fader is the
  mic's own level (the rig's). It has M but no S.
- Its **Effects box** is labelled **RIG EFFECTS** and holds the rig's modules in the same 4 slots as other strips.
- **In the pan's place** (a mic has no song pan) sits this song's **Autotune** button: its power dot, "Autotune" and
  the key ("Em"), or "+ Autotune" when the song has none. A click opens the autotune page, a click on the dot switches it
  off or on. Putting it there keeps every strip's rows aligned.
- Under the name, a small **input meter** ("in", a bar and the dB) shows the level coming in, so a quiet or clipping mic
  is seen at once.
- On the Outputs page, each output's mix has a strip for each mic role it gets, as for other roles.

### The effects window on a mic

- The chain column lists the rig's modules under "EVERY SONG · THE RIG'S", then the Autotune under "THIS SONG · <song>"
  (`#autotune`).
- **The autotune page:** the controls above, and a **live pitch graph**. Note rows (the scale's notes highlighted)
  scroll past with the sung pitch as one line and the corrected pitch as another, plus a big readout of the note and
  how many cents off it was ("A3 +18 ¢"). It lets the singer see it working and trust it. In the MIDI phase the
  target notes join the same graph.
- **Hold to hear without effects** works as on parts (for autotune: the dry voice; no loudness match is needed, since
  autotune doesn't change the level).
- Footer: "Autotune delay 3.1 ms · mic to ears 9.6 ms".

### Show mode

- The compact strips of the main view include the mics: fader, M, and a **Tune** button (mint on; caution amber
  "off tonight" once switched off). No effects window opens.
- The stage view shows a small amber "Lead vox: autotune off" while one is off tonight.

## Saving, undo, snapshots

- **Band:** a new `"micRoles"` key: a list of `{ "id", "name", "colour" }`. *(My call, from the builder check.)* Not a
  new `"kind"` in `"roles"`: an older version reads an unknown kind as Part and would write it back as `"part"`, so any
  band computer still on it would quietly turn every mic into a part when it saves. A separate key is kept untouched in
  `extra`. The builder makes sure an older version also leaves mix entries for mic role ids in the rig as they are (or
  says plainly what it does).
- **Rig:** a new `"inputs"` key: a list of `{ "roleId", "channel", "gainDb", "levelDb", "effects" }` (`effects` in the
  effects design's shape: kind, on, named values).
- **Song:** a new `"autotune"` key: mic role id → `{ "on", "key", "scale", "notes", "speedMs", "humanize",
  "toleranceCents", "vibrato", "voice", "formant" }`. Absent = that mic plays dry in that song.
- New keys only. The previous version keeps them in `extra`.
- Every change goes through the command layer, one undo step per gesture, in the app's words ("Undo: Autotune on Lead
  vox", "Undo: add Gate on BV 1", "Undo: add mic").
- Show mode never writes the band folder: mic levels and "autotune off" are tonight-only; the command layer's guard
  refuses every mic, input and autotune command.
- Snapshots list the changes in words ("Lead vox: Autotune added", "Lead vox: Autotune speed changed", "BV 1: Gate
  switched off").

## The engine

- **Inputs:** `AudioHost` opens the device with as many input channels as the rig's mic inputs need (today it opens
  none) and passes them to the engine.
- **The mic path runs in every callback,** playing or stopped, Edit or Show: input channel → gain → the rig's chain →
  Autotune → the mic's level (gliding as other levels) → each output bus by its mix cell and pan, added after the
  output's alignment delay, before the output's chain.
- The engine's rules hold: nothing on the audio thread allocates, locks, waits or frees (everything, the autotune's
  buffers included, is allocated when the rig or the device is set up). Settings reach the audio thread without locks.
- **Block size:** the mic path's output depends only on its input samples, never on how the device splits blocks. It
  can't be run in fixed internal chunks as the part chains are, since that would add delay. So every module on a mic
  works sample by sample, or keeps its decisions on sample counts, not block edges. A test feeds a recorded voice at
  several block sizes and expects the same samples.
- **A song's settings** are sent when it starts. The switch between dry and tuned is the 20 ms crossfade above.
- **Meters:** each mic's input level (before anything) and its strip's meter (after its fader, as other strips).
- **A device change** (rate, buffer) rebuilds the mic path off the audio thread, as part chains are.
- **The level check** (`measureSong`) leaves mics out: their level is live and unknown. A Limit on the PA output covers
  the voice too.
- **The mic's delay** (the autotune's, see "Delay") is fixed per mic and changes only when a song's autotune is edited
  (Edit mode) or the rig changes.
- **A rig with no mics** renders bit for bit as today.

## Tests

- **Autotune, offline, on made-up voices** (a tone with harmonics, with vibrato, slides and steps, at each voice type's
  range):
  - a note sung 30 cents flat ends up within a few cents of the target after the Speed time;
  - Speed 0 snaps at once; Tolerance leaves notes inside it untouched; Vibrato 0 flattens a vibrato, 100 keeps it;
  - Chromatic, Major, Minor and Custom pull to the right notes; no octave jumps across each voice type's range;
  - noise, silence and an unpitched "s" pass through unchanged; the delay is the declared one and at most 5 ms;
  - no clicks (a click detector on the output) when switching on or off, between songs' settings, or on fast pitch
    changes;
  - the delay is the same on a moved note and an unmoved one, and the dry voice on that mic is held back by it too.
- **The engine:** the block-size test above; a rig with no mics bit-identical to today; the mic reaches only the
  outputs whose mix gets it, at the mix's level; the mic skips the alignment delay and a Limit on a mic output holds its
  lookahead to 1 ms; autotune switches with the song's start and stop and with "autotune off"; nothing allocates
  (the existing allocation checks).
- **The documents and commands:** reading and writing the new keys, an older file unchanged, undo words, the Show-mode
  guard.
- **By ear** (`docs/acceptance.md`, a new section, done with the singer): delay not heard as an echo at 128; each control
  heard doing what it says; talking between songs sounds natural; "autotune off" on a pedal mid-song; four mics with
  autotune and a full song at 128 with no dropout, the load meter below amber.

## Goals, non-goals, anti-goals

**Goals:** everything above, with tests; the screenshots (`--screenshots`) show the Mic inputs section, a mic strip, the
autotune page and the Show-mode Tune button.

**Non-goals:**
- MIDI-driven target notes and the voice lane (the later phase; room is left for it).
- Harmonies, doubling, or other voice effects beyond correction.
- Reverb or delay on the mics (the venue desk adds reverb for the PA; an in-ear reverb could be a later module).
- Recording the mics.
- Stereo mic inputs, or more than 4 mics.
- Autotune on prepared stems (parts). It would fit the effects design easily later, but wasn't asked for.
- Autotune settings that change within a song.
- Mic controls on the phone remote.
- Hardware vocal processors (approach 2).

**Anti-goals** (a failure even if it works):
- A dropout or click heard in the vocal.
- The singer hearing his voice as an echo with the default settings.
- The voice cut, gapped or clicking when a song starts or stops, or between songs.
- Autotune warbling on talking, breaths, "s" sounds or drum bleed.
- An octave jump on a sung note.
- A stage computer that can't keep up without the app saying so before the show.
- Anything different, bit for bit or in buffer size, for a rig with no mic inputs.
- A mic heard on an output whose mix doesn't send it.

## Constraints

- C++20, JUCE 9.0.4, Catch2. The engine's rules (above). `tests/engine/EngineCombinationsTest.cpp` gets rows for mics
  with each transport feature.
- Show mode never writes the band folder (the command layer's guard).
- Meaning colours (`model/MeaningColours.h`): mint = on, ready; caution amber = changed, off tonight, check this; danger
  red = mute, over 0 dB.
- Files over about 800 lines are split.
- Windows first. The Mac comes later, from the same code.

## Left to the builder

- The pitch detection and shifting methods, within the delay target and the tests.
- How Voice type maps to the detector's range, and how Humanize and Vibrato are worked out.
- Where the mic path sits in the engine's code, and how settings reach the audio thread.
- How the Gate is copied from Smart Q and recorded in `THIRD_PARTY.md` (or a note), as the other modules were.
- How "Mic to ears" is worked out from the device's reported delays.
- The JSON names inside `"autotune"` and `"inputs"` beyond those given.
- How the load meter reads the audio thread's load, and how dropouts are counted where the driver doesn't report them.
- The exact look, within the mockup.
