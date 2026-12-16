#pragma once

#include <cstdint>

// The notes an autotune may sing and the voices it listens to. Plain C++, no JUCE.
namespace sqlive::tune {

enum class Scale : std::uint8_t { Major, Minor, Chromatic, Custom };
enum class Voice : std::uint8_t { Low, Mid, High };

// One song's autotune. Key is 0 = C up to 11 = B. `notes` has bit n set for pitch class n (C = bit 0) and is
// read only for the Custom scale. Humanize and vibrato run from 0 to 1.
struct AutotuneSettings {
    int key = 0;
    Scale scale = Scale::Chromatic;
    std::uint16_t notes = 0x0FFF;
    double speedMs = 20.0;
    double humanize = 0.0;
    double toleranceCents = 0.0;
    double vibrato = 1.0;
    Voice voice = Voice::Mid;
    bool formant = true;

    bool operator==(const AutotuneSettings&) const = default;
};

// The pitch classes the settings allow: Major and Minor from the key, Chromatic all twelve, Custom `notes`.
std::uint16_t scaleNotes(const AutotuneSettings& settings) noexcept;

// The allowed note nearest to `midiNote` (an exact tie goes up). With no notes allowed it returns `midiNote`.
double nearestNote(double midiNote, std::uint16_t notes) noexcept;

// The pitches a voice type can sing, which is where the detector looks.
struct VoiceRange {
    double lowHz;
    double highHz;
};

VoiceRange rangeOf(Voice voice) noexcept;

}  // namespace sqlive::tune
