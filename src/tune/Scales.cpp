#include "tune/Scales.h"

#include <cmath>

namespace sqlive::tune {

namespace {

constexpr std::uint16_t kAllNotes = 0x0FFF;

std::uint16_t rotated(std::uint16_t pattern, int key) noexcept {
    const int k = ((key % 12) + 12) % 12;
    return static_cast<std::uint16_t>(((pattern << k) | (pattern >> (12 - k))) & kAllNotes);
}

}  // namespace

std::uint16_t scaleNotes(const AutotuneSettings& settings) noexcept {
    switch (settings.scale) {
        case Scale::Major: return rotated(0b101010110101, settings.key);      // 0 2 4 5 7 9 11
        case Scale::Minor: return rotated(0b010110101101, settings.key);      // 0 2 3 5 7 8 10
        case Scale::Chromatic: return kAllNotes;
        case Scale::Custom: return static_cast<std::uint16_t>(settings.notes & kAllNotes);
    }
    return kAllNotes;
}

double nearestNote(double midiNote, std::uint16_t notes) noexcept {
    notes &= kAllNotes;
    if (notes == 0) return midiNote;
    const int first = static_cast<int>(std::floor(midiNote)) - 12;
    const int last = static_cast<int>(std::floor(midiNote)) + 13;
    double best = midiNote;
    double bestDistance = 1.0e9;
    for (int n = first; n <= last; ++n) {   // going up, so a tie is won by the higher note
        const int pitchClass = ((n % 12) + 12) % 12;
        if ((notes & (1u << pitchClass)) == 0) continue;
        const double distance = std::abs(static_cast<double>(n) - midiNote);
        if (distance <= bestDistance) {
            bestDistance = distance;
            best = static_cast<double>(n);
        }
    }
    return best;
}

VoiceRange rangeOf(Voice voice) noexcept {
    switch (voice) {
        case Voice::Low: return {70.0, 400.0};
        case Voice::Mid: return {100.0, 700.0};
        case Voice::High: return {150.0, 1100.0};
    }
    return {100.0, 700.0};
}

}  // namespace sqlive::tune
