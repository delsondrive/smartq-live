#pragma once

#include <optional>
#include <utility>

#include <juce_core/juce_core.h>

#include "model/BandModel.h"
#include "model/Documents.h"
#include "tune/Scales.h"

namespace sqlive::model {

// Up to this many live mic inputs in a rig, mono each (the same number as the engine's).
inline constexpr int kMaxMics = 4;

// A note name as the files write it: "C", "C#", "D", ... "B" (sharps only); pitch 0 to 11. noteIndex also reads flats
// ("Db") and any case; anything else is -1.
juce::String noteName(int pitchClass);
int noteIndex(const juce::String& name) noexcept;

// A song's key text ("E minor", "Em", "Bb", "F# major", "c#m", "Ebm7") as a key and Major or Minor; anything else
// (including "") has none.
std::optional<std::pair<int, TuneScale>> parseSongKey(const juce::String&);

// A new autotune for the song: its key and Major or Minor when its key says them, else C and Chromatic; the rest as
// the spec's defaults.
AutotuneDoc defaultAutotune(const SongDoc&);

// The engine's settings for an autotune, every value limited to its range (a value that isn't a number is the default).
tune::AutotuneSettings settingsOf(const AutotuneDoc&) noexcept;

// The mic's whole delay in samples: the largest delay of the voices of every song's autotune for it, so the mic's dry
// voice and its tuned voice stay in time in every song. 0 when no song has one.
int micDelaySamples(const BandModel&, const juce::String& micRoleId, double sampleRate);

// A mic may be sent to in-ear (Monitor) and PA (Foh) outputs only.
bool mayRouteMic(OutputLabel) noexcept;

}  // namespace sqlive::model
