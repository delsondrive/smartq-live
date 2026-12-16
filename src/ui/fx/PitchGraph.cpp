#include "ui/fx/PitchGraph.h"

#include <algorithm>
#include <cmath>

#include "app/Session.h"
#include "model/Mics.h"
#include "tune/PitchDetector.h"
#include "tune/Scales.h"
#include "ui/Helpers.h"
#include "ui/Theme.h"

namespace sqlive::ui::fx {

namespace {

constexpr int kD = 2, kE = 4;                         // pitch classes
constexpr int kLeastSpan = 14;                        // D to the E an octave and a tone above it
constexpr double kFallbackRate = 48000.0;
constexpr int kChunk = 256;                           // readings taken at a time

// The mockup's #pitch: rows from 60 px down to 30 px above the foot, their names in the 60 px on the left; the legend at
// 70, 18; the readout 26 px in from the right and 22 down.
constexpr float kTop = 60.0f, kBottom = 30.0f, kNames = 60.0f;

int pitchClassOf(int midi) { return ((midi % 12) + 12) % 12; }

}  // namespace

// ---- The arithmetic ----------------------------------------------------------------------------------------------------

double midiOfHz(double hz) noexcept { return hz > 0.0 ? 69.0 + 12.0 * std::log2(hz / 440.0) : 0.0; }

juce::String pitchClassName(int pitchClass) {
    static const char* const names[] = {"C", "C\xe2\x99\xaf", "D", "D\xe2\x99\xaf", "E", "F",
                                        "F\xe2\x99\xaf", "G", "G\xe2\x99\xaf", "A", "A\xe2\x99\xaf", "B"};
    return juce::String::fromUTF8(names[pitchClassOf(pitchClass)]);
}

juce::String noteNameOf(int midiNote) {
    const int octave = (midiNote - pitchClassOf(midiNote)) / 12 - 1;
    return pitchClassName(midiNote) + juce::String(octave);
}

NoteRange noteRangeFor(const std::vector<double>& midiNotes, model::TuneVoice voice) {
    if (midiNotes.empty()) {
        const int low = voice == model::TuneVoice::Low ? 38 : voice == model::TuneVoice::High ? 62 : 50;
        return {low, low + kLeastSpan};
    }
    const auto [lowest, highest] = std::minmax_element(midiNotes.begin(), midiNotes.end());
    int low = (int) std::lround(*lowest), high = (int) std::lround(*highest);
    low -= pitchClassOf(low - kD);                    // down to a D
    high += pitchClassOf(kE - high);                  // up to an E
    return {low, std::max(high, low + kLeastSpan)};
}

std::vector<NoteRow> noteRows(NoteRange range, std::uint16_t scaleNotes, int key) {
    std::vector<NoteRow> rows;
    for (int midi = range.high; midi >= range.low; --midi) {
        const int pc = pitchClassOf(midi);
        rows.push_back({midi, noteNameOf(midi), (scaleNotes & (1u << pc)) != 0, pc == pitchClassOf(key)});
    }
    return rows;
}

float yOfMidi(double midi, NoteRange range, float top, float bottom) noexcept {
    const int rows = std::max(1, range.high - range.low + 1);
    const float share = (bottom - top) / (float) rows;
    return top + share * (0.5f + (float) (range.high - midi));
}

juce::String centsText(double cents) {
    const auto r = (int) std::lround(cents);
    if (r == 0) return juce::String::fromUTF8("0 \xc2\xa2");
    return (r > 0 ? juce::String("+") : utf8("\xe2\x88\x92")) + juce::String(std::abs(r)) + utf8(" \xc2\xa2");
}

Readout readoutOf(const tune::TuneReading& reading) {
    if (!reading.voiced || reading.sungHz <= 0.0f) return {};
    const double sung = midiOfHz(reading.sungHz);
    const double corrected = reading.correctedHz > 0.0f ? midiOfHz(reading.correctedHz) : sung;
    const auto note = (int) std::lround(corrected);
    return {noteNameOf(note), centsText(100.0 * (sung - note)), centsText(100.0 * (corrected - note))};
}

juce::String readoutText(const Readout& readout) {
    if (readout.note.isEmpty()) return {};
    return readout.note + " " + readout.sung + utf8(" \xe2\x86\x92 ") + readout.corrected;
}

std::uint16_t notesShown(const model::AutotuneDoc& doc) { return tune::scaleNotes(model::settingsOf(doc)); }

juce::String scaleLegend(const model::AutotuneDoc& doc) {
    switch (doc.scale) {
        case model::TuneScale::Major: return "Notes of " + pitchClassName(doc.key) + " major";
        case model::TuneScale::Minor: return "Notes of " + pitchClassName(doc.key) + " minor";
        case model::TuneScale::Chromatic: return "Every note";
        case model::TuneScale::Custom: return "Your notes";
    }
    return {};
}

// ---- The graph ----------------------------------------------------------------------------------------------------------

PitchGraph::PitchGraph(app::Session& session, juce::String micRoleId) : session_(session), role_(std::move(micRoleId)) {
    setInterceptsMouseClicks(false, false);
    const double rate = session_.sampleRate() > 0.0 ? session_.sampleRate() : kFallbackRate;
    const int hops = std::max(1, (int) std::ceil(kSeconds * rate / tune::PitchDetector::kHop));
    ring_.resize((std::size_t) hops);
    chunk_.resize((std::size_t) kChunk);
    notes_.reserve(2 * ring_.size());
    work();
}

PitchGraph::~PitchGraph() = default;

void PitchGraph::setScale(const model::AutotuneDoc& doc) {
    const auto scale = notesShown(doc);
    const auto legend = scaleLegend(doc);
    if (scale == scale_ && doc.key == key_ && doc.voice == voice_ && legend == legend_) return;
    scale_ = scale;
    key_ = doc.key;
    voice_ = doc.voice;
    legend_ = legend;
    work();
    repaint();
}

void PitchGraph::step() {
    const int size = (int) ring_.size();
    int arrived = 0;
    // A reader more than the autotune's ring behind skips ahead, so a few chunks always catch up.
    for (int pass = 0; pass < tune::Autotune::kHistory / kChunk + 2; ++pass) {
        const int n = session_.readTuneHistory(role_, position_, chunk_.data(), kChunk);
        if (n <= 0) break;
        for (int i = 0; i < n; ++i) {
            newest_ = (newest_ + 1) % size;
            ring_[(std::size_t) newest_] = chunk_[(std::size_t) i];
        }
        count_ = std::min(size, count_ + n);
        arrived += n;
    }
    if (arrived == 0) return;
    work();
    repaint();
}

const tune::TuneReading& PitchGraph::reading(int age) const noexcept {
    const int size = (int) ring_.size();
    return ring_[(std::size_t) (((newest_ - age) % size + size) % size)];
}

void PitchGraph::work() {
    notes_.clear();
    readout_ = {};
    for (int age = 0; age < count_; ++age) {
        const auto& r = reading(age);
        if (!r.voiced || r.sungHz <= 0.0f) continue;
        if (readout_.note.isEmpty()) readout_ = readoutOf(r);   // the newest note sung
        notes_.push_back(midiOfHz(r.sungHz));
        if (r.correctedHz > 0.0f) notes_.push_back(midiOfHz(r.correctedHz));
    }
    range_ = noteRangeFor(notes_, voice_);
}

juce::Rectangle<float> PitchGraph::plot() const {
    auto area = getLocalBounds().toFloat();
    return {area.getX() + kNames, area.getY() + kTop, std::max(0.0f, area.getWidth() - kNames),
            std::max(0.0f, area.getHeight() - kTop - kBottom)};
}

void PitchGraph::paint(juce::Graphics& g) {
    const auto area = getLocalBounds().toFloat();
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff151119), area.getY(), juce::Colour(0xff0f0d12), area.getBottom()));
    g.fillRect(area);
    const auto p = plot();
    if (p.isEmpty()) return;

    // The rows: the scale's notes lit (the key's more), a faint line through each, and its name on the left.
    const auto rows = noteRows(range_, scale_, key_);
    const float share = p.getHeight() / (float) std::max<std::size_t>(1, rows.size());
    for (const auto& row : rows) {
        const float y = yOfMidi(row.midi, range_, p.getY(), p.getBottom());
        if (row.inScale) {
            g.setColour(theme::tuneViolet.withAlpha(row.isKey ? 0.13f : 0.06f));
            g.fillRect(p.getX(), y - share / 2.0f, p.getWidth(), share);
        }
        g.setColour(juce::Colours::white.withAlpha(0.05f));
        g.fillRect(p.getX(), y, p.getWidth(), 1.0f);
        g.setColour(row.inScale ? theme::mid : juce::Colour(0xff5d5563));
        g.setFont(theme::font(theme::sizeSmall, row.inScale));
        g.drawText(row.name, juce::Rectangle<float>(area.getX() + 14.0f, y - 8.0f, kNames - 16.0f, 16.0f),
                   juce::Justification::centredLeft, false);
    }

    // The seconds: a faint line at each, "4 s ago" … "1 s ago" under the rows.
    for (int i = 0; i < 4; ++i) {
        const float x = p.getX() + p.getWidth() * (float) i / 4.0f;
        g.setColour(juce::Colours::white.withAlpha(0.04f));
        g.fillRect(x, p.getY(), 1.0f, p.getHeight());
        g.setColour(theme::dim);
        g.setFont(theme::font(theme::sizeSmall));
        g.drawText(juce::String(4 - i) + " s ago", juce::Rectangle<float>(x + 6.0f, p.getBottom() + 6.0f, 80.0f, 16.0f),
                   juce::Justification::centredLeft, false);
    }

    // The sung and the corrected pitch, newest at the right, broken where nothing was sung.
    const int size = (int) ring_.size();
    juce::Path sung, corrected;
    bool drawing = false;
    for (int age = count_ - 1; age >= 0; --age) {
        const auto& r = reading(age);
        if (!r.voiced || r.sungHz <= 0.0f) {
            drawing = false;
            continue;
        }
        const float x = p.getRight() - p.getWidth() * (float) age / (float) size;
        const float ys = yOfMidi(midiOfHz(r.sungHz), range_, p.getY(), p.getBottom());
        const float yc = yOfMidi(midiOfHz(r.correctedHz > 0.0f ? r.correctedHz : r.sungHz), range_, p.getY(), p.getBottom());
        if (!drawing) {
            sung.startNewSubPath(x, ys);
            corrected.startNewSubPath(x, yc);
            drawing = true;
        } else {
            sung.lineTo(x, ys);
            corrected.lineTo(x, yc);
        }
    }
    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(p.toNearestInt());
        g.setColour(theme::ember.withAlpha(0.85f));
        g.strokePath(sung, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(theme::tuneViolet);
        g.strokePath(corrected, juce::PathStrokeType(3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour(theme::mint);
    g.fillRect(p.getRight() - 2.0f, p.getY(), 2.0f, p.getHeight());

    // The legend.
    float x = area.getX() + 70.0f;
    const float ly = area.getY() + 18.0f;
    const auto legendItem = [&](const juce::String& words, juce::Colour colour, float height) {
        g.setColour(colour);
        g.fillRoundedRectangle(x, ly + 8.0f - height / 2.0f, 18.0f, height, 1.5f);
        x += 25.0f;
        g.setColour(theme::mid);
        g.setFont(theme::font(theme::sizeSmall));
        const float w = widthOf(theme::font(theme::sizeSmall), words) + 1.0f;
        g.drawText(words, juce::Rectangle<float>(x, ly, w, 16.0f), juce::Justification::centredLeft, false);
        x += w + 18.0f;
    };
    legendItem("Sung", theme::ember, 3.0f);
    legendItem("Corrected", theme::tuneViolet, 3.0f);
    legendItem(legend_, theme::tuneViolet.withAlpha(0.25f), 10.0f);

    // The readout: the note, big, and under it how far off it was sung (ember) and where it landed (mint).
    if (readout_.note.isNotEmpty()) {
        const float right = area.getRight() - 26.0f;
        g.setColour(theme::text);
        g.setFont(theme::light(64.0f));
        g.drawText(readout_.note, juce::Rectangle<float>(right - 300.0f, area.getY() + 22.0f, 300.0f, 64.0f),
                   juce::Justification::centredRight, false);
        const auto font = theme::font(18.0f, true);
        const auto to = utf8(" \xe2\x86\x92 ");
        const float wc = widthOf(font, readout_.corrected) + 1.0f, wt = widthOf(font, to), ws = widthOf(font, readout_.sung) + 1.0f;
        const float y = area.getY() + 90.0f;
        g.setFont(font);
        g.setColour(theme::mint);
        g.drawText(readout_.corrected, juce::Rectangle<float>(right - wc, y, wc, 24.0f), juce::Justification::centredRight, false);
        g.setColour(theme::ember);
        g.drawText(to, juce::Rectangle<float>(right - wc - wt, y, wt, 24.0f), juce::Justification::centred, false);
        g.drawText(readout_.sung, juce::Rectangle<float>(right - wc - wt - ws, y, ws, 24.0f), juce::Justification::centredRight, false);
    }
}

}  // namespace sqlive::ui::fx
