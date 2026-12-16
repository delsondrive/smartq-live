#pragma once

#include <cstdint>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "model/Documents.h"
#include "tune/Autotune.h"

namespace sqlive::app { class Session; }

namespace sqlive::ui::fx {

// ---- What the pitch graph shows, worked out apart from drawing it --------------------------------------------------------

// A pitch as a MIDI note number, fractional (A4 = 440 Hz = 69); 0 for none (0 Hz or less).
double midiOfHz(double hz) noexcept;
// A note's name with its octave, as the mockup writes them: "A3", "F♯3" (sharps; C4 = 60). And a pitch class's: "C", "F♯".
juce::String noteNameOf(int midiNote);
juce::String pitchClassName(int pitchClass);

// The notes the graph's rows run over, both ends included (MIDI numbers).
struct NoteRange {
    int low = 50, high = 64;
    bool operator==(const NoteRange&) const = default;
};
// From the D at or below the lowest note shown to the E at or above the highest (each to its nearest note), and never
// fewer than a D to the E an octave and a tone above it; with nothing to show, the voice's: Low D2 to E3, Mid D3 to E4
// (the mockup's), High D4 to E5.
NoteRange noteRangeFor(const std::vector<double>& midiNotes, model::TuneVoice);

// One row of the graph: its note, its name, and whether the scale holds it (lit) and it is the key's (lit more).
struct NoteRow {
    int midi = 0;
    juce::String name;
    bool inScale = false, isKey = false;
};
// The range's rows from the top (the highest note) down. scaleNotes has bit n set for pitch class n (tune::scaleNotes).
std::vector<NoteRow> noteRows(NoteRange, std::uint16_t scaleNotes, int key);
// Where a pitch falls between top and bottom: each note an equal share of the height, its middle in the middle of it.
float yOfMidi(double midi, NoteRange, float top, float bottom) noexcept;

// The big readout: the note the voice was pulled to, how far off it was sung and where it landed, in cents from it.
struct Readout {
    juce::String note, sung, corrected;   // all "" when nothing is sung
    bool operator==(const Readout&) const = default;
};
Readout readoutOf(const tune::TuneReading&);
juce::String readoutText(const Readout&);   // "A3 +18 ¢ → 0 ¢"; "" for none
juce::String centsText(double cents);       // "+18 ¢", "−12 ¢", "0 ¢", to the nearest cent

// The pitches a scale allows, as the graph lights them (tune::scaleNotes of the autotune's settings).
std::uint16_t notesShown(const model::AutotuneDoc&);
// The legend's words for the lit rows: "Notes of E minor", "Every note" (Chromatic), "Your notes" (Custom).
juce::String scaleLegend(const model::AutotuneDoc&);

// ---- The graph ----------------------------------------------------------------------------------------------------------

// The autotune page's live pitch graph (the mockup's #pitch): note rows (the scale's lit), the sung pitch (ember) and the
// corrected pitch (violet) over the last four seconds, a mint line at now, the legend at the top left and the big readout
// at the top right.
//
// step() (the window's timer, 30 times a second) reads what the mic's autotune wrote since (Session::readTuneHistory, one
// reading a hop) into a ring made once, works out the rows and the readout, and repaints when anything arrived. paint only
// draws what step left: nothing in it reaches the audio thread. Message thread.
class PitchGraph : public juce::Component {
public:
    static constexpr double kSeconds = 4.0;

    PitchGraph(app::Session&, juce::String micRoleId);
    ~PitchGraph() override;

    // The rows lit, the voice's range with nothing sung, and the legend.
    void setScale(const model::AutotuneDoc&);
    void step();

    NoteRange range() const noexcept { return range_; }
    const Readout& readout() const noexcept { return readout_; }
    const juce::String& legend() const noexcept { return legend_; }
    int readings() const noexcept { return count_; }   // how many hops it holds, up to four seconds' worth

    void paint(juce::Graphics&) override;

private:
    const tune::TuneReading& reading(int age) const noexcept;   // 0 the newest
    void work();                                                // the range and the readout from what it holds
    juce::Rectangle<float> plot() const;

    app::Session& session_;
    const juce::String role_;
    std::vector<tune::TuneReading> ring_, chunk_;
    std::vector<double> notes_;                                 // the pitches shown, for the range (made once)
    int newest_ = -1, count_ = 0;
    std::uint64_t position_ = 0;
    std::uint16_t scale_ = 0x0FFF;
    int key_ = 0;
    model::TuneVoice voice_ = model::TuneVoice::Mid;
    NoteRange range_;
    Readout readout_;
    juce::String legend_;
};

}  // namespace sqlive::ui::fx
