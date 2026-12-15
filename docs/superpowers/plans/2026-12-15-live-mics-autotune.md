# Live mics and autotune Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Up to 4 live mic inputs per rig, each through the rig's chain (Gate, EQ, Dynamic, De-Ess) and this song's
Autotune, out to the outputs each mix sends it to, at a small buffer, with stage safety (Tune off, load meter, pre-show
items).

**Architecture:** A new plain-C++ library `src/tune` (no JUCE) holds pitch detection, pitch shifting and the `Autotune`
module, tested offline on made-up voices. The engine gets a `LiveMics` object (made on the control thread, like
`OutputEffects`) that reads the device's inputs every block, plays each mic's `EffectChain` and `Autotune`, and mixes the
voices into the buses after the output alignment delay and before the output chains. Per-song autotune settings travel
with the song slot (`SongTunes`, as `PartEffects` do). The model gets mic roles, rig inputs and per-song autotune; the UI
adds Setup's Mic inputs, mic strips, the autotune page and Show mode's Tune.

**Tech Stack:** C++20, JUCE 9.0.4, Catch2 v3, CMake (sources are globbed). Windows first; ASIO for inputs.

**Spec:** `docs/superpowers/specs/2026-12-15-autotune-design.md` (mockup `docs/mockups/live-mics.html`, frames
`#strips`, `#autotune`, `#setup`, `#show`). Read both before each task.

## Global Constraints

- Build and test: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Test "<filter>"`; the app:
  `-Target SmartQLive`; the whole suite: `build/tests/Release/sqlive_tests.exe "~[benchmark]"` (one test process at a
  time). No Node or Python on this PC.
- Tests never open windows; a test that must is tagged `[.window]` and kept out of routine runs.
- The audio thread never allocates, locks, waits or frees. Everything is allocated when the rig or the device is set up.
  Every new audio-thread path gets an `AllocGuard` test (`tests/support/AllocGuard.h`).
- A rig with no mic inputs: the device is opened with no inputs, and every output is bit for bit what it is today.
- The mic path's output depends only on its input samples, never on how the device splits blocks: no fixed internal
  chunks that add delay; decisions on sample counters, not block edges.
- Limits, verbatim from the spec: up to **4** mic inputs per rig, mono; autotune delay fixed per mic, at most **5 ms**
  for Mid and High voices and **8 ms** for Low (48 kHz); a Limit on an output that gets any mic plays at most **1 ms** of
  lookahead; switching dry↔tuned crossfades over **20 ms**; load meter amber above **60 %**, red above **80 %**.
- Control ranges and defaults, verbatim: Key C–B (from the song's key, else C); Scale Major / Minor / Chromatic /
  Custom (from the song's key, else Chromatic); Speed 0–400 ms, 20; Humanize 0–100 %, 0; Tolerance 0–50 cents, 0; Vibrato
  0–100 %, 100; Voice Low / Mid / High, Mid; Formant on/off, on.
- Words, verbatim: "Live mics need your interface's ASIO driver", "Turn off your interface's direct monitoring for these
  inputs, or singers hear themselves twice.", "Mic to ears", "RIG EFFECTS", "+ Autotune", "Autotune", "+ Add mic",
  "Apply to every song…", "EVERY SONG · THE RIG'S", "THIS SONG · <song>", "Autotune delay <n> ms · mic to ears <n> ms",
  "Audio load <n> %", "<n> dropouts", "TUNE", "TUNE OFF", "<mic>: autotune off tonight", "Autotune off: <mic>",
  "<mic> reaches the in-ears <n> ms late".
- Show mode never writes the band folder (the command layer's guard, `Session.cpp:57`); mic levels and Tune off are
  tonight-only; Tune off is never kept.
- Meaning colours: mint on/ready, caution amber changed/off tonight, danger red mute/over 0 dB. Files over ~800 lines are
  split.
- Commit each task by path (`git add <files>`), never `-A`; push to origin main after each task. End commit messages with
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

- **Drum bleed and talking into a mic with autotune on:** unpitched sound passes as the delayed dry input, never a warble
  (Task 2 test `noise and an "s" pass through as the delayed input`).
- **A device whose input channel count is smaller than a mic's input number** (the interface changed, ASIO with fewer
  inputs): that mic is silent and named in the pre-show check, nothing crashes (Task 5 test `a mic past the device's
  inputs plays silence`; Task 8 item).
- **A song with autotune edited while it plays in Edit mode, then followed seamlessly by another song:** the new song's
  settings take over at its first sample, not when the timer next runs (Task 6 test).
- **An older band computer saving band.json:** `micRoles`, rig `inputs` and song `autotune` come back untouched, and mix
  entries for mic role ids survive (Task 3 test reads and writes them through `extra` paths).
- **Low voice's 8 ms in one song, Mid in all others:** the mic's whole delay is 8 ms in every song and the dry voice is
  held back by it too (Task 3 test `micDelay` and Task 5 test `the dry voice keeps the mic's delay`).

---

### Task 1: Pitch detection and scales (`src/tune`)

**Files:**
- Create: `src/tune/Scales.h`, `src/tune/Scales.cpp`, `src/tune/PitchDetector.h`, `src/tune/PitchDetector.cpp`
- Modify: `CMakeLists.txt` (a static library `sqlive_tune`, plain C++, linked into the engine library and the tests,
  as `smartq_dsp` is)
- Test: `tests/tune/ScalesTest.cpp`, `tests/tune/PitchDetectorTest.cpp`, `tests/support/Voices.h` (made-up voices)

**Interfaces:**
- Produces (namespace `sqlive::tune`):
  - `enum class Scale : std::uint8_t { Major, Minor, Chromatic, Custom };` `enum class Voice : std::uint8_t { Low, Mid, High };`
  - `struct AutotuneSettings { int key = 0; Scale scale = Scale::Chromatic; std::uint16_t notes = 0x0FFF; double speedMs = 20.0; double humanize = 0.0; double toleranceCents = 0.0; double vibrato = 1.0; Voice voice = Voice::Mid; bool formant = true; bool operator==(const AutotuneSettings&) const = default; };`
    (key 0 = C … 11 = B; notes: bit n = pitch class n, used for Custom; humanize and vibrato 0–1)
  - `std::uint16_t scaleNotes(const AutotuneSettings&) noexcept;` (Major/Minor from key, Chromatic 0x0FFF, Custom `notes`)
  - `double nearestNote(double midiNote, std::uint16_t notes) noexcept;` (the nearest allowed note; an exact tie goes up;
    notes 0 → midiNote unchanged)
  - `struct VoiceRange { double lowHz, highHz; };` `VoiceRange rangeOf(Voice) noexcept;` Low 70–400 Hz, Mid 100–700 Hz, High 150–1100 Hz
  - `struct PitchEstimate { double hz = 0.0; double confidence = 0.0; bool voiced = false; };`
  - `class PitchDetector { void prepare(double sampleRate, Voice); void reset() noexcept; void push(const float* in, int frames) noexcept; PitchEstimate current() const noexcept; static constexpr int kHop = 64; };`
    YIN-style difference function over a window of 2 periods of the range's lowest note, re-estimated every `kHop`
    samples counted from `reset` (so block-independent); `voiced` when the YIN minimum is under 0.15 and the input is
    above −50 dBFS. `prepare` allocates; nothing else does.
- `tests/support/Voices.h`: `std::vector<float> sungNote(double sampleRate, double hz, double seconds, double vibratoCents = 0, double vibratoHz = 5.5, double glideFromCents = 0);`
  (harmonics 1–8 at 1/k amplitude), `std::vector<float> whiteNoise(int frames, std::uint32_t seed);`,
  `double measureHz(std::span<const float>, double sampleRate);` (autocorrelation, independent of `PitchDetector`),
  `double centsBetween(double hz, double refHz);`

- [ ] **Step 1: Write the failing tests**

```cpp
TEST_CASE("scales give the notes of the key", "[tune]") {
    AutotuneSettings e{.key = 4, .scale = Scale::Minor};
    CHECK(scaleNotes(e) == 0x0AD5);   // E F# G A B C D: bits 0,2,4,6,7,9,11
    CHECK(nearestNote(69.4, scaleNotes(e)) == 69);   // A
    CHECK(nearestNote(70.0, scaleNotes(e)) == 71);   // A# ties A/B: up to B
    CHECK(nearestNote(61.2, 0x0FFF) == 61);
}
TEST_CASE("the detector finds a sung note within 5 cents", "[tune]") {
    for (auto [voice, hz] : {std::pair{Voice::Low, 98.0}, {Voice::Mid, 220.0}, {Voice::High, 660.0}}) {
        PitchDetector d; d.prepare(48000, voice);
        auto x = sungNote(48000, hz, 0.5);
        d.push(x.data(), (int) x.size());
        REQUIRE(d.current().voiced);
        CHECK(std::abs(centsBetween(d.current().hz, hz)) < 5.0);
    }
}
TEST_CASE("the detector makes no octave mistakes across each voice's range", "[tune]") { /* every semitone of rangeOf(v): |cents| < 50 */ }
TEST_CASE("noise and silence are not voiced", "[tune]") { /* whiteNoise at -20 dBFS, zeros: voiced == false */ }
TEST_CASE("the detector gives the same estimate for any block split", "[tune]") { /* blocks of 1, 37, 64, 512: identical PitchEstimate after the same input */ }
TEST_CASE("the detector allocates nothing after prepare", "[tune]") { /* AllocGuard around push */ }
```

- [ ] **Step 2: Run them to see them fail:** `scripts/build.ps1 -Test "[tune]"` → fails to compile (no `tune/Scales.h`).
- [ ] **Step 3: Implement** `Scales.cpp` and `PitchDetector.cpp` as the interfaces say (parabolic refinement of the YIN
  minimum for sub-sample periods).
- [ ] **Step 4: Run** `scripts/build.ps1 -Test "[tune]"` → all pass.
- [ ] **Step 5: Commit and push** (`src/tune/*`, `tests/tune/*`, `tests/support/Voices.h`, `CMakeLists.txt`).

---

### Task 2: Pitch shifting and the Autotune module

**Files:**
- Create: `src/tune/PitchShifter.h/.cpp`, `src/tune/Autotune.h/.cpp`
- Test: `tests/tune/AutotuneTest.cpp`

**Interfaces:**
- Consumes: Task 1's `AutotuneSettings`, `scaleNotes`, `nearestNote`, `PitchDetector`, `rangeOf`.
- Produces (namespace `sqlive::tune`):
  - `int delayFor(Voice, double sampleRate) noexcept;` at most `5 ms` for Mid and High, `8 ms` for Low, in samples.
  - `class PitchShifter { void prepare(double sampleRate, int delaySamples); void reset() noexcept; float process(float x, double ratio, double periodSamples) noexcept; };`
    Time domain, pitch-synchronous (grains or a two-tap delay line spliced at pitch periods): ratio exactly 1 returns the
    input delayed by exactly `delaySamples`. Method within the delay is the builder's.
  - `struct TuneReading { float sungHz = 0, correctedHz = 0; bool voiced = false; };`
  - `class Autotune {`
    - `void prepare(double sampleRate, int delaySamples, int maxBlockFrames);` (allocates; delaySamples ≥ `delayFor` of
      every voice the mic's songs use: the voice's own shifter delay plus padding to it)
    - `void setSettings(const AutotuneSettings&) noexcept;` (any one writer thread; taken at the next sample counter
      boundary of `PitchDetector::kHop`)
    - `void setActive(bool) noexcept;` (crossfades dry↔tuned over 20 ms; the dry path is the input delayed by
      `delaySamples`)
    - `void setTarget(int midiNote) noexcept;` / `void clearTarget() noexcept;` (the later MIDI phase: a target note
      replaces the scale's nearest note)
    - `void process(float* inOut, int frames) noexcept;` (audio thread; always delays by `delaySamples`)
    - `int delaySamples() const noexcept;` `TuneReading reading() const noexcept;` (any thread, atomics)
    - `int readHistory(std::uint64_t& position, TuneReading* out, int max) noexcept;` (one reader; one entry per
      `kHop` samples, ring of 4096; for the pitch graph) `}`
  - Behaviour: target = `clearTarget`-or-MIDI note, else `nearestNote(sung, scaleNotes)`; a note within
    `toleranceCents` of its target is left as sung; the correction glides with time constant `speedMs` (0 = at once);
    `humanize` lengthens the time constant as a note is held (up to ×4 at 100 % after 300 ms held); `vibrato` keeps that
    share of the sung pitch's deviation around its slow average (a 150 ms average); `formant` on keeps the formants (the
    pitch-synchronous method does), off resamples the grains (character moves with pitch). Unvoiced input: ratio 1.

- [ ] **Step 1: Write the failing tests** (48 kHz; `sungNote`, `measureHz`, `centsBetween` from Task 1)

```cpp
TEST_CASE("a note sung 30 cents flat lands within 5 cents after the speed time", "[tune]") {
    Autotune a; a.prepare(48000, delayFor(Voice::Mid, 48000), 512);
    a.setSettings({.scale = Scale::Chromatic, .speedMs = 20}); a.setActive(true);
    auto x = sungNote(48000, 220.0 * std::pow(2.0, -30 / 1200.0), 1.0);
    a.process(x.data(), (int) x.size());
    CHECK(std::abs(centsBetween(measureHz(std::span(x).subspan(24000, 4096), 48000), 220.0)) < 5.0);
}
TEST_CASE("speed 0 snaps within 30 ms", "[tune]") { /* measured over [30 ms, 30 ms + 2048): |cents| < 5 */ }
TEST_CASE("tolerance leaves notes inside it as sung", "[tune]") { /* toleranceCents 40, input -30 c: output within 3 c of input */ }
TEST_CASE("vibrato 0 flattens and 100 keeps a vibrato", "[tune]") { /* ±50 c at 5.5 Hz on 220: spread < 15 c at 0; > 70 c at 1 */ }
TEST_CASE("each scale pulls to its own notes", "[tune]") { /* E minor: A3 +40 c -> A3; Major C: C#4 -20 c -> C4; Custom {E} : F3 -> E3 */ }
TEST_CASE("no octave jumps across each voice's range", "[tune]") { /* every semitone ±20 c: |cents to nearest| < 10 */ }
TEST_CASE("noise and an \"s\" pass through as the delayed input", "[tune]") { /* whiteNoise: max |out[n] - in[n-d]| < 1e-4 */ }
TEST_CASE("silence stays silence", "[tune]") {}
TEST_CASE("the delay is the declared one and at most the spec's", "[tune]") { /* impulse at ratio 1 lands at delaySamples(); delayFor(Mid) <= 240, delayFor(Low) <= 384 */ }
TEST_CASE("the delay is the same on a moved note and an unmoved one", "[tune]") { /* onset of a moved tone arrives at delaySamples ± 1 period/2; dry inactive output == input delayed exactly */ }
TEST_CASE("switching and fast changes make no click", "[tune]") { /* setActive on/off mid-note, settings change, a 1-semitone step: max |x[n]-2x[n-1]+x[n-2]| of output <= 1.5 × that of the input over the same span */ }
TEST_CASE("a target note replaces the scale", "[tune]") { /* setTarget(64) with 220 Hz input in C major -> E4 */ }
TEST_CASE("autotune gives the same samples for any block split", "[tune]") { /* blocks 1, 37, 64, 512: identical output */ }
TEST_CASE("autotune allocates nothing after prepare", "[tune]") {}
```

- [ ] **Step 2: Run** `-Test "[tune]"` → fails (no `tune/Autotune.h`).
- [ ] **Step 3: Implement** `PitchShifter.cpp`, `Autotune.cpp` as the interfaces say.
- [ ] **Step 4: Run** `-Test "[tune]"` → all pass; also `"~[benchmark]"` → nothing else broke.
- [ ] **Step 5: Commit and push.**

---

### Task 3: Mic roles, rig inputs and per-song autotune in the documents

**Files:**
- Modify: `src/model/Documents.h`, `src/model/DocumentsJson.cpp` (and `DocumentsJsonDetail.h` only if a helper is
  missing), `src/model/Routing.h/.cpp`
- Create: `src/model/Mics.h`, `src/model/Mics.cpp`
- Test: `tests/model/MicDocumentsTest.cpp`

**Interfaces:**
- Produces (namespace `sqlive::model`):
  - `struct MicRoleDoc { juce::String id, name; juce::Colour colour; juce::NamedValueSet extra; bool operator==(const MicRoleDoc&) const = default; };`
    `BandDoc::micRoles` (`std::vector<MicRoleDoc>`), JSON key `"micRoles"`: `{ "id", "name", "colour" }`.
  - `struct InputDoc { juce::String roleId; int channel = 1; float gainDb = 0.0f, levelDb = 0.0f; std::vector<EffectDoc> effects; juce::NamedValueSet extra; bool operator==(const InputDoc&) const = default; };`
    `RigDoc::inputs`, JSON `"inputs"`: `{ "roleId", "channel", "gainDb", "levelDb", "effects" }`; at most
    `kMaxMics = 4` read (more are dropped with a parse note); channel 1–1024; gain −24 to +24 dB; level as faders.
  - `enum class TuneScale { Major, Minor, Chromatic, Custom }; enum class TuneVoice { Low, Mid, High };`
  - `struct AutotuneDoc { bool on = true; int key = 0; TuneScale scale = TuneScale::Chromatic; std::vector<int> notes; double speedMs = 20.0, humanize = 0.0, toleranceCents = 0.0, vibrato = 100.0; TuneVoice voice = TuneVoice::Mid; bool formant = true; juce::NamedValueSet extra; bool operator==(const AutotuneDoc&) const = default; };`
    `SongDoc::autotune` (`std::map<juce::String, AutotuneDoc>`, keyed by mic role id), JSON `"autotune"`: key written
    as a note name `"C"`…`"B"` (♯ as `"C#"`), scale `"major" | "minor" | "chromatic" | "custom"`, notes as note names,
    humanize and vibrato in %, voice `"low" | "mid" | "high"`. Absent key = no autotune; each is written only when the
    song has any.
  - `inline constexpr int kMaxMics = 4;` (in `Mics.h`; equal to `engine::kMaxMics`, static_assert'ed where both are seen)
  - `std::optional<std::pair<int, TuneScale>> parseSongKey(const juce::String&);` ("E minor", "Em", "Bb", "F# major", "c#m"
    → key and Major/Minor; anything else → nullopt)
  - `AutotuneDoc defaultAutotune(const SongDoc&);` (Key and Scale from `parseSongKey`, else C Chromatic; the rest the
    defaults)
  - `tune::AutotuneSettings settingsOf(const AutotuneDoc&) noexcept;` (all ranges limited as the constraints say)
  - `int micDelaySamples(const BandModel&, const juce::String& micRoleId, double sampleRate);` (the largest
    `tune::delayFor` of the voices of every song's autotune for that mic; 0 when no song has one)
  - `bool mayRouteMic(OutputLabel) noexcept;` (Monitor and Foh), used by `buildMixSetup`, which appends mic roles after
    the band's roles: `MixSetup` row index of a mic role = `band.roles.size() + index in band.micRoles`; `roleIndex`
    finds mic roles too.
- Older versions: these are new keys only; a test reads a band, rig and song through a reader that doesn't know them
  (write, drop the struct fields, re-read `extra`) and checks they come back unchanged, and that `OutputDoc::mix` keeps
  entries whose id is a mic role.

- [ ] **Step 1: Write the failing tests:** round trip of each new struct with every field set; absent keys → empty /
  defaults; a fifth input dropped with a note; out-of-range values limited; `parseSongKey` on the examples above and on
  `""`, `"Ebm7"` (→ Eb minor), `"Hello"` (→ nullopt); `defaultAutotune` for "E minor" (key 4, Minor) and "" (C,
  Chromatic); `micDelaySamples` with one Low song among Mid songs = `delayFor(Low)`, none = 0; `buildMixSetup` puts a
  mic role's mix row after the band roles and refuses Timecode/Unused; the older-version round trip.
- [ ] **Step 2: Run** `-Test "[model]"` → fails to compile.
- [ ] **Step 3: Implement** the structs, readers and writers (as `PartDoc::effects` and `OutputDoc::mix` are read),
  `Mics.cpp`, and the `Routing` changes.
- [ ] **Step 4: Run** `-Test "[model]"` and `"~[benchmark]"` → pass.
- [ ] **Step 5: Commit and push.**

---

### Task 4: Gate, the Mic place, and the mic and autotune commands

**Files:**
- Create: `src/dsp/GateModule.h/.cpp` (copied from `D:\development\smarteq_vst\src\dsp` at commit
  `b9b1e3633533293a6fb580ce0ef6934e48b0f329` if it has them there, else at its current commit, byte for byte),
  `src/model/MicCommands.cpp`, `src/model/MicCommands.h`
- Modify: `src/engine/EffectChain.h/.cpp` (`EffectKind::Gate` appended last; `ModuleSettings` gains
  `smartq::dsp::GateSettings` appended last), `src/model/Effects.h/.cpp`, `src/model/EffectCommands.cpp`,
  `src/model/CoreCommands.cpp` (`rig.duplicate` keeps inputs; `role.*` untouched), `src/model/SnapshotChanges.cpp`,
  `src/app/Session.cpp` (register `registerMicCommands`), `THIRD_PARTY.md` (Gate in the Smart Q DSP row with its commit)
- Test: `tests/model/MicCommandsTest.cpp`, `tests/engine/EffectChainTest.cpp` (a Gate row)

**Interfaces:**
- Consumes: Task 3's documents, `kMaxMics`, `mayRouteMic`, `defaultAutotune`.
- Produces:
  - `enum class EffectPlace { Part, Output, Mic };` `effectKindsFor(Mic, false)` = `gate, eq, dynamic, deess` (add-menu
    order); `effectName("gate") == "Gate"`; `defaultEffect("gate")` = Smart Q's; `settingsOf`/`chainOf` handle Gate (no
    lookahead for Dynamic on a mic). `kEffectsCodeVersion` unchanged (parts never get Gate).
  - `buildOutputEffects(rig, mix, rate, block)` holds a Limit's lookahead to at most 1 ms on any output whose mix sends a
    mic role.
  - Commands (each registered in `registerMicCommands(CommandLayer&)`):
    - `micRole.add {name}` → id (refused past `kMaxRoles` together with band roles; names unique among all roles);
      `micRole.set {roleId, name?, colour?}`; `micRole.remove {roleId}` (also drops it from every rig's inputs and
      mixes and from every song's `autotune`)
    - `input.add {rigId, roleId, channel}` (refused past 4 per rig: "A rig can have up to 4 mic inputs."; a role at most
      once per rig); `input.set {rigId, roleId, channel?, gainDb?, levelDb?}`; `input.remove {rigId, roleId}` (the role
      and its songs' autotune stay)
    - `effects.*` with `{rigId, micRoleId}` target the input's chain, place `Mic` (in `EffectCommands.cpp`'s `chainOf`)
    - `autotune.add {songId, micRoleId}` (from `defaultAutotune`, or the settings of that mic in the song most recently
      edited, as the spec says: keep a per-session "last edited" song id in the command's caller — the Session passes
      `from` = a song id, optional); `autotune.set {songId, micRoleId, autotune}` (var form of `AutotuneDoc`);
      `autotune.remove {songId, micRoleId}`; `autotune.applyToAll {songId, micRoleId}` (copies all but key, scale and
      notes into every song that has autotune for that mic)
    - `mix.setLevel` / `mix.setPan` accept mic role ids (checking `mayRouteMic`)
  - Snapshot words: "Lead vox: Autotune added / removed / switched on / switched off / speed changed / changed" (one
    named control when exactly one changed: key, scale, speed, humanize, tolerance, vibrato, voice, formant), "BV 1: Gate
    added" (via `describeEffects` on inputs), "mic inputs changed", "mic roles changed".

- [ ] **Step 1: Write the failing tests:** each command's success and each refusal sentence; `micRole.remove` cleans
  rigs and songs; `input.remove` keeps the role and autotune; `rig.duplicate` copies inputs; `effects.add` on a mic
  offers only the Mic kinds ("That effect can't go there." for Limit); `autotune.applyToAll` keeps each song's key;
  `buildOutputEffects` caps lookahead on a mic output and not on others; the snapshot lines; Gate in `EffectChainTest`
  (a chain with a Gate plays and allocates nothing).
- [ ] **Step 2: Run** `-Test "[model]"` → fails.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `-Test "[model]"`, `-Test "[fx]"`, `"~[benchmark]"` → pass.
- [ ] **Step 5: Commit and push.**

---

### Task 5: The engine's LiveMics

**Files:**
- Create: `src/engine/LiveMics.h`, `src/engine/LiveMics.cpp`
- Modify: `src/engine/Meters.h/.cpp` (mic slots)
- Test: `tests/engine/LiveMicsTest.cpp`

**Interfaces:**
- Consumes: Task 2's `tune::Autotune`, `tune::AutotuneSettings`; `EffectChain`; `MixSetup`.
- Produces (namespace `sqlive::engine`):
  - `inline constexpr int kMaxMics = 4;`
  - `struct SongTunes { std::array<std::optional<tune::AutotuneSettings>, kMaxMics> byMic; };` (by the rig input's
    place; `on == false` docs are left out)
  - Meters: `meter::micInput(m)` (level coming in, after gain, before anything) and `meter::mic(m)` (after its level and
    mute, before the mix), slots after the role-on-bus ones; `kSlots` grows by `2 * kMaxMics`.
  - `class LiveMics {`
    - `struct Mic { int inputChannel = 0; int role = -1; float gain = 1.0f; std::shared_ptr<EffectChain> chain; int delaySamples = 0; };`
      (inputChannel 0-based; role = the MixSetup row; delaySamples 0 = no autotune on this mic, else `micDelaySamples`)
    - `static std::shared_ptr<LiveMics> make(std::vector<Mic>, double sampleRate, int maxBlockFrames);` (control thread;
      allocates everything)
    - any thread: `void setLevel(int mic, float linear) noexcept; void setMuted(int mic, bool) noexcept; void setTuneOff(int mic, bool) noexcept; void setTuneWhileStopped(int mic, bool) noexcept; void setTuneSettings(int mic, const tune::AutotuneSettings&) noexcept;`
      (the last for the page held open while stopped) `void setHeldDry(int mic, bool) noexcept;` (Hold to hear without effects: the chain held as `EffectChain::setHeldWithoutEffects`, the autotune inactive) `TuneReading reading(int mic) const noexcept; int readHistory(int mic, std::uint64_t& position, tune::TuneReading* out, int max) noexcept; int delaySamples(int mic) const noexcept; int count() const noexcept;`
    - audio thread: `void process(const float* const* in, int numIn, int frames, const SongTunes* playing, bool songPlaying, BlockMeters* meters) noexcept;`
      (each mic: input × gain → chain → Autotune (active iff (songPlaying and playing has settings for it) or tune
      while stopped, and not tune off; settings from `playing` when playing) → level and mute (10 ms one-pole) into its
      own voice buffer; a mic whose input channel is past `numIn` or null plays silence)
    - audio thread: `void mixInto(float* const* out, int numChannels, int frames, const MixSetup&) noexcept;` (adds
      each voice into each bus at `mix.at(role, bus)`, placed by `balanceGains(mix.panAt(role, bus))` when the bus is
      stereo and `panOwnAt`, else centre; cell gains glide 10 ms) `}`

- [ ] **Step 1: Write the failing tests:** a mic reaches only buses its row sends, at the mix level (a constant input,
  checked sample values); a centre pan multiplies by exactly 1; mute and level glide; a mic past the device's inputs
  plays silence; the dry voice keeps the mic's delay (delaySamples 384: an impulse in arrives at 384 with autotune
  inactive and active on an unvoiced input); autotune is active only while songPlaying with settings, or tune while
  stopped, and never with tune off (a 30-cents-flat note comes out corrected or not); same samples for any block split
  (1, 64, 128, 512); meters raised; `AllocGuard` around `process` and `mixInto`.
- [ ] **Step 2: Run** `-Test "[mics]"` → fails.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `-Test "[mics]"`, `-Test "[meters]"`, `"~[benchmark]"` → pass.
- [ ] **Step 5: Commit and push.**

---

### Task 6: LiveMics in the Engine

**Files:**
- Modify: `src/engine/Engine.h`, `src/engine/Engine.cpp`, `src/engine/EngineRender.cpp` (or a new
  `src/engine/EngineMics.cpp`, as `EngineOutputEffects.cpp` is), `src/engine/Transition.h` (`SongSlot::tunes`),
  `src/engine/OutputEffects.h/.cpp`, `src/engine/EnginePeaks.cpp`
- Test: `tests/engine/EngineMicsTest.cpp`, `tests/engine/EngineCombinationsTest.cpp` (rows tagged `[mics]`)

**Interfaces:**
- Consumes: Task 5's `LiveMics`, `SongTunes`, mic meter slots.
- Produces:
  - `void Engine::process(const float* const* in, int numIn, float* const* out, int numOut, int frames) noexcept;`
    (the old `process(out, numChannels, frames)` stays, calling it with no inputs)
  - `bool Engine::setLiveMics(std::shared_ptr<LiveMics>);` (as `setOutputEffects`: kept across songs, dropped by
    `prepare` through the garbage queue, null clears)
  - `bool Engine::setSongTunes(std::uint64_t serial, std::shared_ptr<const SongTunes>);` (as `setPartEffects`: for the
    playing song at once, for the cued song kept with the cue and used from its first sample; `SongSlot` gains
    `std::shared_ptr<const SongTunes> tunes`; `kRetiresPerSlot` becomes 3 and `kHeldCapacity` grows so the static
    asserts hold)
  - `OutputEffects` gains `void delay(float* const* out, int numChannels, int frames) noexcept;` and
    `void chains(float* const* out, int numChannels, int frames) noexcept;`; `process` = `delay` then `chains` (was
    chains then delay; equal in the steady state, and a settings change lands `D` samples later — adjust any test that
    pinned the old order, saying so in the commit).
  - A block, after rendering: `output_fx_->delay` → `mics_->process(in, …, playing_.tunes, songPlaying, meters)` →
    `mics_->mixInto(out, …, *mix_)` → `output_fx_->chains` → meters. `songPlaying` = a song plays (count-in and lead-in
    included; not stopped, not in a gap, not the tail after its end).

- [ ] **Step 1: Write the failing tests:** an engine with no mics renders bit for bit as before (the existing suites
  plus a direct comparison of the two `process` forms); the mic is heard stopped and playing; a mic on an output with a
  Limit skips the alignment delay (an impulse into the mic arrives `chain latency` late, not `max latency` late, while
  the parts arrive `max latency` late); tunes switch at the cued song's first sample on a seamless follow-on (the
  Review Focus case: corrected output begins within 20 ms of the follow-on's first sample); `setSongTunes` for the
  playing song changes it at once; `prepare` drops mics and tunes; `AllocGuard` on `process` with mics; combination rows
  (`[mics]` × count-in, jump, loop, crossfade, stop).
- [ ] **Step 2: Run** `-Test "[engine]"` → fails.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `-Test "[engine]"`, `"~[benchmark]"` → pass.
- [ ] **Step 5: Commit and push.**

---

### Task 7: AudioHost inputs and the Session's mics

**Files:**
- Modify: `src/app/AudioHost.h/.cpp`, `src/app/Session.h/.cpp`, `src/app/LiveEffects.h/.cpp` (`EffectsTarget`),
  `src/app/SessionEffects.cpp`, `src/app/Tonight.h/.cpp`, `src/app/SessionTonight.cpp`
- Create: `src/app/SessionMics.cpp`
- Test: `tests/app/SessionMicsTest.cpp`, `tests/app/AudioHostTest.cpp` (rows)

**Interfaces:**
- Consumes: Tasks 3–6.
- Produces:
  - `AudioHost`: opens `rig.inputs`' highest channel as input count when the binding's `deviceType == "ASIO"`, else 0
    inputs; passes inputs to `Engine::process`; `bool inputsAvailable() const;` (ASIO open), `int inputLatencySamples() const;`,
    `double audioLoad() const;` (0–1, `AudioDeviceManager::getCpuUsage`), `int dropouts() const;` (`getXRunCount`
    since the last `resetDropouts()`, −1 where the driver can't tell).
  - `EffectsTarget` gains `juce::String micRoleId;` and `bool isMic() const;` (`rigId` + `micRoleId`); every Session
    effects call accepts it.
  - Session mics API:
    - `struct MicNow { juce::String roleId, name; juce::Colour colour; int channel; float gainDb, levelDb; bool muted, tuneOffTonight, hasTune; int delaySamples; };`
      `std::vector<MicNow> mics() const;` (the current rig's inputs, in order)
    - `bool addMic(const juce::String& existingRoleIdOrEmpty, const juce::String& newName);` `bool removeMic(roleId);`
      `void setMicInput(roleId, int channel); void setMicGain(roleId, float db, gestureId);`
    - `LevelTarget::Kind::Mic` (roleId): `setLevel`/`setMute` work on mics (Edit: `input.set levelDb`; Show:
      tonight-only, kept by "keep" like others)
    - `void setTuneOffTonight(const juce::String& roleId, bool);` `bool tuneOffTonight(roleId) const;` (never kept,
      never written, cleared by `leaveShow`)
    - `std::optional<model::AutotuneDoc> autotune(songId, roleId) const; bool addAutotune(songId, roleId); bool removeAutotune(songId, roleId); void setAutotune(songId, roleId, const model::AutotuneDoc&, const juce::String& gestureId); bool switchAutotune(songId, roleId, bool on); bool applyAutotuneToAll(songId, roleId);`
      (undo words "Autotune on Lead vox", "add Autotune on Lead vox", …)
    - `void holdTuneOpen(const juce::String& roleId, bool open);` (the page open in Edit mode: tune while stopped, with
      the shown song's settings)
    - `tune::TuneReading tuneReading(roleId) const; int readTuneHistory(roleId, std::uint64_t& pos, tune::TuneReading*, int) ;`
    - `double micToEarsMs() const;` (input latency + output latency + 2 buffers + the largest mic delay + output chain
      latency, in ms; 0 with no mics) `double audioLoad() const; int dropouts() const;`
  - The Session builds a `LiveMics` from the rig (each chain with `chainOf(effects, Mic, false)`, delay from
    `micDelaySamples`) on device start, rig change, input change, chain-structure change, and a change of any song's autotune voice that changes `micDelaySamples` (settings-only changes go to
    `EffectChain::setSettings`, no rebuild), and `SongTunes` for the cued and playing songs on cue and on every
    autotune edit (as `cueEffects`/`refreshEffects` do).
- Tests use `test::DemoSession` with a rig given inputs and an engine driven by the test's own `process` calls with fake
  input buffers.

- [ ] **Step 1: Write the failing tests:** `mics()` lists inputs; add/remove; a mic level in Show is tonight-only and
  "keep" makes it a command; tune off tonight never reaches the band folder and `leaveShow` clears it; editing autotune
  while a song plays sends new `SongTunes` (the corrected output changes); a chain settings change rebuilds nothing (the
  same `EffectChain` pointer); `micToEarsMs` with the demo device numbers; AudioHost opens 0 inputs on "Windows Audio".
- [ ] **Step 2: Run** `-Test "[app]"` → fails.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `-Test "[app]"`, `"~[benchmark]"` → pass.
- [ ] **Step 5: Commit and push.**

---

### Task 8: Pre-show items and the Tune actions

**Files:**
- Modify: `src/app/PreShowCheck.h/.cpp`, `src/ui/PreShowDialog.cpp`, `src/model/ActionNames.cpp`, `src/app/Session.h`
  (`Action`), `src/app/Controls.h/.cpp`, `src/app/Session.cpp` (`perform`), `src/ui/MidiSetupPage*.{h,cpp}` (titles)
- Test: `tests/app/PreShowCheckTest.cpp`, `tests/app/ControlsTest.cpp`

**Interfaces:**
- `CheckInputs` gains `bool inputsAvailable; int deviceInputs; double audioLoad; std::array<float, kMaxMics> micPeaks;`.
- Items (ids and levels): `mics.driver` Blocker "Live mics need your interface's ASIO driver" when the rig has inputs and
  inputs aren't available (the show still may not start: Blocker); `mics.buffer` Warning "<mic> reaches the in-ears
  <n> ms late" when the buffer is above 128; `mics.silent.<roleId>` Warning when a mic's peak stayed at 0 during the
  check, or its channel is past the device's inputs, with its level meter in the detail; `mics.load` Warning when the
  audio load was above 80 % during the check.
- Actions: `tuneOff1`…`tuneOff4` appended to `actionInfos()` (titles "Autotune off: mic 1"…; the MIDI setup page shows
  "Autotune off: <the rig's mic at that place>"), `Action::TuneOff1`…`TuneOff4` appended to the enum; `perform` toggles
  tune off tonight for the rig's mic at that place (nothing without one).

- [ ] **Step 1: Write the failing tests:** each item appears exactly when it should, at its level; `mayEnterShow` false
  with `mics.driver`; a binding for `tuneOff1` toggles Lead vox and again back.
- [ ] **Step 2: Run** `-Test "[app]"` → fails.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `-Test "[app]"`, `"~[benchmark]"` → pass.
- [ ] **Step 5: Commit and push.**

---

### Task 9: Setup's Mic inputs and the routing grid

**Files:**
- Create: `src/ui/MicInputsPanel.h/.cpp`
- Modify: `src/ui/SetupPage.h/.cpp`, `src/ui/RoutingGrid.h/.cpp`, `src/ui/RoutingGridParts.h`
- Test: `tests/ui/MicInputsTest.cpp`, `tests/ui/RoutingGridTest.cpp` (rows)

**Interfaces:**
- `struct MicInputsState { struct Row { juce::String roleId, name; juce::Colour colour; int channel; float gainDb; std::vector<MixerState::EffectSlot> effects; }; std::vector<Row> rows; std::vector<std::pair<juce::String, juce::String>> addChoices /* band mic roles not on this rig: id, name */; bool canAdd; bool asio; juce::String micToEars /* "9.6 ms" */, breakdown; int inputCount; };`
  `MicInputsState makeMicInputsState(const app::Session&, const app::AudioHost&);`
- The panel, under the rig row as in `#setup`: rows (name, input choice of the device's inputs, gain box with an input
  meter and clip light, the rig chain's slots opening `EffectsWindow` on `{rigId, micRoleId}`), "+ Add mic" (a menu of
  `addChoices` then "New mic…"), "Mic to ears" and the breakdown, the direct monitoring sentence in caution amber. With a
  non-ASIO device: the section shows only "Live mics need your interface's ASIO driver".
- Adding the first mic while the buffer is above 128 offers "Switch to 128" (and 64) in a one-line banner with the ms
  each gives; choosing runs `rig.set bufferSize`.
- The routing grid adds a "MICS" heading and a row per band mic role on this rig, checkboxes as other rows
  (`mix.setLevel` with 0 dB to send, void to stop; Timecode/Unused cells not allowed with `whyNot` words).

- [ ] **Step 1: Write the failing tests** on the state functions: rows in input order; add choices exclude roles on the
  rig; `asio` false → no rows offered; routing rows for mics after the part roles with the right `allowed`.
- [ ] **Step 2: Run** `-Test "[ui]"` → fails.
- [ ] **Step 3: Implement** the state and the panel (layout per `#setup`).
- [ ] **Step 4: Run** `-Test "[ui]"`, `"~[benchmark]"` → pass.
- [ ] **Step 5: Commit and push.**

---

### Task 10: Mic strips in the mixers

**Files:**
- Modify: `src/ui/MixerState.h/.cpp`, `src/ui/ChannelStrip.h/.cpp`, `src/ui/StripParts.h/.cpp`,
  `src/ui/StripEffects.h/.cpp`, `src/ui/MixerPanel.h/.cpp`, `src/ui/MixerPage.cpp`
- Test: `tests/ui/MixerStateTest.cpp` (rows), `tests/ui/MixerKeysTest.cpp` if keys reach mic strips

**Interfaces:**
- `MixerState::Strip` gains `bool mic = false; struct Tune { bool has, on; juce::String key; /* "Em" */ }; std::optional<Tune> tune; std::optional<Meter> inputMeter;`
  (`Meter::Kind` gains `MicInput` and `Mic` with `index`).
- `addSongStrips` appends a strip per rig mic after the parts (Song editor's mixer): `target` `LevelTarget::Mic`, no
  `pan`, `canSolo` false, `effects` from the input's chain with the frame label "RIG EFFECTS", `tune` from the song's
  autotune (key short form: "Em", "C", "F#"; Chromatic shows "Chr", Custom "Cust").
- `addOutputStrips` adds a strip per mic role the output sends (as role strips).
- `ChannelStrip` paints the Tune button in the pan row (`#strips`: 96 × 18, violet edge `#b48cff`, power dot, "Autotune",
  the key; "+ Autotune" dashed when none), and the input meter line under the name ("in", bar, dB). Callbacks:
  `onTuneOpen()`, `onTuneSwitch(bool)`; `MixerPanel::onOpenTune(songId, micRoleId)`.

- [ ] **Step 1: Write the failing tests** on `makeMixerState`: mic strips after parts with their fields; none in a rig
  without inputs; output view strips for sent mic roles only.
- [ ] **Step 2: Run** `-Test "[ui]"` → fails.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `-Test "[ui]"`, `"~[benchmark]"` → pass.
- [ ] **Step 5: Commit and push.**

---

### Task 11: The effects window on a mic, and the autotune page

**Files:**
- Create: `src/ui/fx/AutotunePage.h/.cpp`, `src/ui/fx/PitchGraph.h/.cpp`, `src/ui/fx/AutotuneMiniature.h/.cpp`,
  `src/ui/fx/GatePage` wiring (Smart Q's Gate page and miniature copied into `src/ui/fx/` from `smarteq_vst/src/ui`,
  recorded in `THIRD_PARTY.md`'s module pages row)
- Modify: `src/ui/EffectsWindow.h/.cpp`, `src/ui/EffectsChainColumn.h/.cpp`, `src/ui/fx/ModulePages.cpp`,
  `src/ui/fx/ChainParams.*` (Gate's parameter table)
- Test: `tests/ui/AutotunePageTest.cpp`, `tests/ui/EffectsWindowTest.cpp` (rows)

**Interfaces:**
- `EffectsWindow::show(EffectsTarget, int index)` accepts a mic target; `EffectsWindow::showTune(songId, micRoleId)`
  opens it on the Autotune card.
- `EffectsChainColumn::setSections(std::vector<Section>)` with `struct Section { juce::String heading; std::vector<Effect> effects; bool canAdd; };`
  (one section for parts and outputs, unchanged look; two for a mic: "EVERY SONG · THE RIG'S" then "THIS SONG · <song>"
  holding the Autotune card or "+ Autotune").
- `struct AutotunePageState { model::AutotuneDoc doc; juce::String songKeyText; };` `AutotunePage` edits through
  `Session::setAutotune` (one gesture id per drag); controls per `#autotune`: key dropdown, scale segments, 12 note
  buttons (Custom), Speed, Humanize, Tolerance, Vibrato knobs with their captions ("0 = robotic", "long notes", "leave
  close notes", "kept"), Voice segments, Formant switch "Keep his character", "Apply to every song…" (asks once, then
  `applyAutotuneToAll`). `holdTuneOpen(roleId, true)` while shown in Edit mode.
- `PitchGraph`: note rows from D an octave below to E above the range of the readings shown, the scale's notes
  highlighted, sung (ember) and corrected (violet) lines over the last 4 s from `readTuneHistory`, readout "A3 +18 ¢ →
  0 ¢" (big note name).
- Footer: "Autotune delay <n> ms · mic to ears <n> ms".

- [ ] **Step 1: Write the failing tests:** the column's sections for a mic; the page's edits produce the right
  `AutotuneDoc` (key change, scale Custom notes, knob values limited); readout text for a reading; `holdTuneOpen` set on
  show and cleared on close.
- [ ] **Step 2: Run** `-Test "[ui]"` → fails.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `-Test "[ui]"`, `"~[benchmark]"` → pass.
- [ ] **Step 5: Commit and push.**

---

### Task 12: Show mode: Tune, the load meter, the stage note

**Files:**
- Modify: `src/ui/MainView.cpp` (compact mic strips with the Tune button), `src/ui/ChannelStrip.cpp` (compact Tune
  button: "TUNE" mint / "TUNE OFF" caution amber), `src/ui/TopBar.h/.cpp` (pills), the stage view file
  (`src/ui/StageView*.cpp`)
- Test: `tests/ui/TopBarTest.cpp`, `tests/ui/MixerStateTest.cpp` (compact rows)

**Interfaces:**
- `TopBarState::pills` gains, when the rig has mics: "Audio load <n> % · <n> dropouts" (`editToo` true; level ok /
  warning above 60 % / danger above 80 %; dropouts omitted where −1), and in Show mode a caution pill per mic with tune
  off: "<mic>: autotune off tonight".
- The compact strip's Tune button toggles `setTuneOffTonight`; the stage view shows the same amber line.

- [ ] **Step 1: Write the failing tests** on `makeTopBarState` (thresholds, the dropouts text, the tune-off pill only in
  Show mode) and on the compact strip state.
- [ ] **Step 2: Run** `-Test "[ui]"` → fails.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `-Test "[ui]"`, `"~[benchmark]"` → pass.
- [ ] **Step 5: Commit and push.**

---

### Task 13: Screenshots, acceptance checks, docs

**Files:**
- Modify: `src/ui/Screens.h/.cpp` (screens `mics-strips`, `autotune`, `mics-setup`, `show-mics`; the demo band gets two
  mic roles, a rig with two inputs and autotune on two songs), `docs/acceptance.md` (a "Live mics and autotune" section),
  `README.md` (a line on live mics and ASIO)
- Test: the screenshots run (`build/SmartQLive_artefacts/Release/Smart Q Live.exe --screenshots <dir>`; check each new
  PNG by eye against the mockup frames)

- [ ] **Step 1:** add the screens and demo data; run `--screenshots`; compare with `#strips`, `#autotune`, `#setup`,
  `#show`; fix what differs.
- [ ] **Step 2:** write the acceptance section, verbatim items from the spec's "By ear" list: delay not heard as an echo
  at 128; each control heard doing what it says; talking between songs sounds natural; "autotune off" on a pedal
  mid-song; four mics with autotune and a full song at 128 with no dropout, the load meter below amber; the backup split
  at the desk tested once.
- [ ] **Step 3:** run the whole suite `build/tests/Release/sqlive_tests.exe "~[benchmark]"` → all pass.
- [ ] **Step 4: Commit and push.**
