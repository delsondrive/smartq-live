#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "model/Documents.h"
#include "ui/fx/ModulePage.h"
#include "ui/fx/PitchGraph.h"

namespace sqlive::app { class Session; }

namespace sqlive::ui::fx {

// ---- What the page edits, worked out apart from the page -----------------------------------------------------------------

// What the page shows: the song's autotune for the mic, and the song's key as written.
struct AutotunePageState {
    model::AutotuneDoc doc;
    juce::String songKeyText;
    bool operator==(const AutotunePageState&) const = default;
};

// The four knobs, each with its caption and the hint under it, verbatim from the spec: Speed 0 to 400 ms ("0 = robotic"),
// Humanize 0 to 100 % ("long notes"), Tolerance 0 to 50 cents ("leave close notes"), Vibrato 0 to 100 % ("kept").
enum class TuneKnob { Speed, Humanize, Tolerance, Vibrato };
struct TuneKnobInfo {
    const char* name;   // "SPEED"
    const char* hint;   // "0 = robotic"
    double minimum, maximum, defaultValue;
};
const TuneKnobInfo& knobInfo(TuneKnob);
double knobValue(const model::AutotuneDoc&, TuneKnob);
juce::String knobText(TuneKnob, double value);   // "20 ms", "15 %", "10 ¢", "80 %"

// The edits, each giving the autotune changed. A key is held to C..B (taken round), a knob's value to its range. Custom
// starts from the notes the scale had (E minor's seven), and a note switched on a scale that isn't Custom makes it Custom
// from the notes it showed; Custom's notes are kept sorted, each once.
model::AutotuneDoc withKey(model::AutotuneDoc, int key);
model::AutotuneDoc withScale(model::AutotuneDoc, model::TuneScale);
model::AutotuneDoc withNote(model::AutotuneDoc, int pitchClass, bool on);
model::AutotuneDoc withKnob(model::AutotuneDoc, TuneKnob, double value);

// "E minor", "F♯ major", "Chromatic", "Custom"; and the Autotune card's line under its name, "E minor · 20 ms".
juce::String scaleText(const model::AutotuneDoc&);
juce::String tuneCardText(const model::AutotuneDoc&);
// The line under the note buttons: "From the song's key, “E minor”" when the key reads as one, else what to do.
juce::String songKeyNote(const juce::String& songKeyText);

// ---- The page -----------------------------------------------------------------------------------------------------------

// One song's autotune for one mic (the live-mics mockup's #autotune .page): the pitch graph over a row of controls: KEY ·
// SCALE (the key's dropdown, Major / Minor / Chromatic / Custom, the 12 note buttons from the key, and where the key came
// from), the knobs Speed, Humanize, Tolerance and Vibrato, VOICE (Low / Mid / High) and FORMANT ("Keep his character"),
// and on the right "Apply to every song…" ("Copies all but key and scale").
//
// Every edit is Session::setAutotune: a knob's drag one gesture id from press to release (one undo step), each other
// click a step of its own. "Apply to every song…" asks first (confirm), then Session::applyAutotuneToAll. The page shows
// what the session says (refresh, which the window calls on every change). It draws in Live's own look. Message thread.
class AutotunePage : public smartq::ModulePage {
public:
    AutotunePage(app::Session&, juce::String songId, juce::String micRoleId);
    ~AutotunePage() override;

    const juce::String& songId() const noexcept { return songId_; }
    const juce::String& micRoleId() const noexcept { return roleId_; }

    // Reads the song's autotune for the mic again (as it was, when the song has none now).
    void refresh();
    const AutotunePageState& state() const noexcept { return state_; }

    // The edits, as the controls make them.
    void setKey(int key);
    void setScale(model::TuneScale);
    void setNote(int pitchClass, bool on);
    void setVoice(model::TuneVoice);
    void setFormant(bool on);
    void beginGesture();                     // a knob pressed: every value until endGesture is one undo step
    void setKnob(TuneKnob, double value);
    void endGesture();
    // Asks once, with confirm, then applies everything but key and scale to the mic's autotune in every song that has one.
    void askApplyToAll();

    // How "Apply to every song…" asks: the question, and what to do on yes. By default a plain dialog over the page.
    std::function<void(const juce::String& question, std::function<void()> yes)> confirm;

    PitchGraph& graph() noexcept { return *graph_; }

    // ---- smartq::ModulePage
    void update(double dtSeconds) override;
    bool anyLayerLost() const override { return false; }
    void endGestures() override { endGesture(); }

    void paint(juce::Graphics&) override;
    void resized() override;

    static constexpr int controlsHeight = 178;   // the mockup's .actl

private:
    class KeyBox;
    class Segments;
    class NoteKeys;
    class Knob;
    class Switch;
    class Button;

    void send(const model::AutotuneDoc&, const juce::String& gestureId);
    void show();                              // the controls as the state has them

    app::Session& session_;
    const juce::String songId_, roleId_;
    AutotunePageState state_;
    juce::String gesture_;                    // the knob's drag, while one is held
    juce::ScopedMessageBox dialog_;

    std::unique_ptr<PitchGraph> graph_;
    std::unique_ptr<KeyBox> key_;
    std::unique_ptr<Segments> scale_, voice_;
    std::unique_ptr<NoteKeys> notes_;
    std::vector<std::unique_ptr<Knob>> knobs_;
    std::unique_ptr<Switch> formant_;
    std::unique_ptr<Button> apply_;
    juce::Rectangle<int> keyColumn_, voiceColumn_, applyColumn_;   // where the headings and notes are drawn
};

}  // namespace sqlive::ui::fx
