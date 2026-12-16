#pragma once

#include <array>
#include <vector>

#include <juce_core/juce_core.h>

#include "app/PartFiles.h"
#include "app/Power.h"
#include "app/Session.h"
#include "model/Mics.h"

namespace sqlive::app {

struct CheckItem { enum class Level { Ok, Warning, Blocker } level; juce::String id, title, detail, fixLabel; };
struct CheckInputs {
    bool deviceOpen = false; juce::String deviceName; double deviceRate = 0; int deviceBuffer = 0, deviceChannels = 0; PowerState power;
    // The live mics: an ASIO device is open (AudioHost::inputsAvailable), the inputs it has (deviceInputCount; 0 unknown), the
    // audio load as the check saw it (the largest, 0 to 1), and each mic's largest input peak during the check, by its place in
    // the rig's inputs. Unread peaks count as heard, so a caller that does not measure names no mic silent.
    bool inputsAvailable = false; int deviceInputs = 0; double audioLoad = 0.0;
    std::array<float, model::kMaxMics> micPeaks{1.0f, 1.0f, 1.0f, 1.0f};
};

// The checks before a show, in the order they are shown; a line is left out when it has nothing to say.
// Ids: audio, routing (one per problem), levels (the level check, LevelChecker: a warning once an output would clip; then a
// warning per output and song whose Limit takes more than 3 dB, "FOH's Limit takes 4.5 dB in Hold The Line at bar 97."), midi
// (one per missing device; none without MIDI devices or ports), cues (at most one: a cue or click sound an entry needs,
// clipsNeeded, is missing; it names them), files (at most one: the audio files still in the cloud, cue and click sounds
// among them, a blocker with "Download now"; else parts with no audio file), effects (a blocker while a setlist song has a
// part not prepared for the show, Session::effectsState: "3 songs need their effects prepared." with "Prepare now", then how
// far Session::prepareForShow has got; a warning with "Try again" for songs left unprepared only because the prepared-audio
// store couldn't be written, Show mode then preparing them as they load; and a warning when the setlist's prepared audio is
// over the store's limit, which keeps it whole all the same), setlist, conflicts, saving, power.
// Reads the session's setlist, rigAsHeard(), levelChecker() (what it has measured so far; never waits for it), midi() (the
// ports' last look; never a scan), conflictCopies() (the list it keeps; never a scan), saveState(), the part files, and
// the cue and click sounds each entry needs (clipFileProblems), and each song's effectsState (its part files' keys).
// Live mics (only for a rig with some): mics.driver (blocker), mics.buffer (at most one), mics.silent.<roleId>, mics.load; after midi.
std::vector<CheckItem> runPreShowCheck(const Session&, const CheckInputs&);
bool mayEnterShow(const std::vector<CheckItem>&);                // no Blocker

}  // namespace sqlive::app
