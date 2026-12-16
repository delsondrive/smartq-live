#include "model/Mics.h"

#include <algorithm>
#include <cmath>

#include "tune/PitchShifter.h"

namespace sqlive::model {

namespace {

const char* const kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

// A value that is a number within lo..hi, else def (limited when out of range; def for NaN and infinity).
double limited(double x, double def, double lo, double hi) noexcept {
    return std::isfinite(x) ? std::clamp(x, lo, hi) : def;
}

}  // namespace

juce::String noteName(int pitchClass) { return kNames[((pitchClass % 12) + 12) % 12]; }

int noteIndex(const juce::String& name) noexcept {
    const auto text = name.trim();
    if (text.isEmpty()) return -1;
    const auto letter = text.toUpperCase()[0];
    static constexpr int kBase[7] = {9, 11, 0, 2, 4, 5, 7};   // A B C D E F G
    if (letter < 'A' || letter > 'G') return -1;
    int pitch = kBase[letter - 'A'];
    const auto rest = text.substring(1);
    if (rest == "#") ++pitch;
    else if (rest == "b") --pitch;
    else if (rest.isNotEmpty()) return -1;
    return ((pitch % 12) + 12) % 12;
}

std::optional<std::pair<int, TuneScale>> parseSongKey(const juce::String& text) {
    const auto s = text.trim();
    if (s.isEmpty()) return std::nullopt;
    const auto letter = s.toUpperCase()[0];
    if (letter < 'A' || letter > 'G') return std::nullopt;
    int length = 1;
    if (s.length() > 1 && (s[1] == '#' || s[1] == 'b')) length = 2;
    const int pitch = noteIndex(s.substring(0, length));
    if (pitch < 0) return std::nullopt;

    const auto rest = s.substring(length).trim().toLowerCase();
    if (rest.isEmpty() || rest.startsWith("maj") || rest.startsWith("sus") || rest.startsWith("add") || rest.startsWith("dim")
        || juce::CharacterFunctions::isDigit(rest[0]))
        return std::pair{pitch, TuneScale::Major};
    if (rest.startsWith("m")) return std::pair{pitch, TuneScale::Minor};
    return std::nullopt;
}

AutotuneDoc defaultAutotune(const SongDoc& song) {
    AutotuneDoc doc;
    if (const auto key = parseSongKey(song.key)) { doc.key = key->first; doc.scale = key->second; }
    return doc;
}

tune::AutotuneSettings settingsOf(const AutotuneDoc& doc) noexcept {
    tune::AutotuneSettings s;
    s.key = std::clamp(doc.key, 0, 11);
    switch (doc.scale) {
        case TuneScale::Major: s.scale = tune::Scale::Major; break;
        case TuneScale::Minor: s.scale = tune::Scale::Minor; break;
        case TuneScale::Custom: s.scale = tune::Scale::Custom; break;
        default: s.scale = tune::Scale::Chromatic; break;
    }
    if (doc.scale == TuneScale::Custom) {
        std::uint16_t mask = 0;
        for (const int n : doc.notes)
            if (n >= 0 && n < 12) mask = static_cast<std::uint16_t>(mask | (1u << n));
        s.notes = mask;
    }
    s.speedMs = limited(doc.speedMs, 20.0, 0.0, 400.0);
    s.humanize = limited(doc.humanize, 0.0, 0.0, 100.0) / 100.0;
    s.toleranceCents = limited(doc.toleranceCents, 0.0, 0.0, 50.0);
    s.vibrato = limited(doc.vibrato, 100.0, 0.0, 100.0) / 100.0;
    switch (doc.voice) {
        case TuneVoice::Low: s.voice = tune::Voice::Low; break;
        case TuneVoice::High: s.voice = tune::Voice::High; break;
        default: s.voice = tune::Voice::Mid; break;
    }
    s.formant = doc.formant;
    return s;
}

int micDelaySamples(const BandModel& model, const juce::String& micRoleId, double sampleRate) {
    int most = 0;
    for (const auto& id : model.songIds()) {
        const auto* song = model.song(id);
        if (song == nullptr) continue;
        const auto found = song->autotune.find(micRoleId);
        if (found == song->autotune.end()) continue;
        const auto voice = found->second.voice == TuneVoice::Low    ? tune::Voice::Low
                           : found->second.voice == TuneVoice::High ? tune::Voice::High
                                                                    : tune::Voice::Mid;
        most = std::max(most, tune::delayFor(voice, sampleRate));
    }
    return most;
}

bool mayRouteMic(OutputLabel label) noexcept { return label == OutputLabel::Monitor || label == OutputLabel::Foh; }

}  // namespace sqlive::model
