#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include "engine/LatestValue.h"
#include "tune/PitchDetector.h"
#include "tune/PitchShifter.h"
#include "tune/Scales.h"

namespace sqlive::tune {

// What the autotune hears and makes of it, for the pitch graph: the sung pitch, and the pitch the tuned voice is moved
// to (whether or not the tuned voice is being heard). Both are 0 while nothing pitched is heard.
struct TuneReading {
    float sungHz = 0, correctedHz = 0;
    bool voiced = false;
};

// One mic's autotune. Everything that comes out is the input held back by delaySamples(): the dry voice exactly, the
// tuned voice within half a period of it.
//
// Every PitchDetector::kHop samples, counted from prepare(), it takes the newest settings, on/off and target note, and
// the detector's newest estimate; sample by sample in between it moves the pitch. So the samples it gives depend only on
// the samples it is given, never on how they were split into blocks.
//
// The note pulled to is the target note when one is set, else the scale's note nearest the sung pitch (kept until the
// voice is clearly nearer another, so a vibrato doesn't flip it). The pitch it aims for is that note plus `vibrato`'s
// share of the sung pitch's swing around its 150 ms average. A note whose average is within `toleranceCents` of the
// note is left as sung. The pull on the average glides with a time constant of `speedMs`, which `humanize` lengthens
// as a note is held (up to four times at 100 % after 300 ms). When the voice moves to a new note of the scale, the
// average starts afresh from the voice, as at an onset, so the new note is pulled in at `speedMs` from where it was
// sung and never pushed past it by the old note's average. After an onset or a new note the average stays the voice
// itself for as long as the voice keeps moving steadily one way (a scoop or a slide into the note, which a vibrato's
// swing would not do for long), so a scoop is not taken for vibrato; meanwhile the voice is taken where its movement
// has got it by the stretch being moved, not where the detector last heard it. And while the average is the voice the
// pull never carries the voice past the note: the correction stays between none and the whole gap to the note, except
// while it glides over from a note that was changed for it (a new target or new notes). Sound with no
// clear pitch (consonants, breaths, drum bleed, silence) lets go within about 10 ms, and is then passed through
// exactly as the dry voice.
//
// prepare() allocates; nothing else does. A NaN or infinite input sample is taken as silence.
class Autotune {
public:
    static constexpr int kHistory = 4096;   // the pitch graph's ring, one entry per hop

    Autotune();
    ~Autotune();
    Autotune(const Autotune&) = delete;
    Autotune& operator=(const Autotune&) = delete;

    // `delaySamples` must be at least delayFor() of every voice the mic's songs use. The work runs a hop at a time, so
    // no buffer depends on `maxBlockFrames`, and process() takes any number of frames.
    void prepare(double sampleRate, int delaySamples, int maxBlockFrames);

    // Any one writer thread. Taken at the next hop.
    void setSettings(const AutotuneSettings& settings) noexcept;
    // Any thread. Taken at the next hop; the output then crossfades between the dry and tuned voice over 20 ms.
    void setActive(bool active) noexcept;
    // Any thread. Taken at the next hop. A target note (MIDI) replaces the scale's nearest note until cleared.
    void setTarget(int midiNote) noexcept;
    void clearTarget() noexcept;

    // The audio thread.
    void process(float* inOut, int frames) noexcept;

    // Any thread.
    int delaySamples() const noexcept { return delay_.load(std::memory_order_relaxed); }
    TuneReading reading() const noexcept;

    // One reader thread. Copies up to `max` entries from `position` on (counted in hops since prepare()) and moves
    // `position` past them. A reader more than the ring behind skips to the oldest entry still there.
    int readHistory(std::uint64_t& position, TuneReading* out, int max) noexcept;

private:
    void hop() noexcept;
    void take(const AutotuneSettings& settings) noexcept;
    void runSegment(float* inOut, int frames) noexcept;
    void publish(float sungHz, float correctedHz) noexcept;
    double stepFor(double seconds) const noexcept;   // a one-pole step per sample for that time constant

    double rate_ = 48000.0;
    std::atomic<int> delay_{0};
    PitchShifter shifter_;
    std::array<PitchDetector, 3> detectors_;   // one per voice type; only the settings' voice runs
    PitchDetector* detector_ = nullptr;
    std::vector<float> dry_;
    int dryMask_ = 0;
    int dryWrite_ = 0;
    int phase_ = 0;                            // samples since the last hop

    engine::LatestValue<AutotuneSettings> pending_;
    AutotuneSettings settings_;
    std::uint16_t notes_ = 0x0FFF;
    std::atomic<bool> wantActive_{false};
    std::atomic<int> wantTarget_{-1};

    // The tuned voice, worked out each hop.
    bool active_ = false;
    double gain_ = 0.0;                        // 0 dry, 1 tuned
    double gainStep_ = 0.0;
    double averageStep_ = 0.0;                 // each smoothing's step per hop
    int target_ = -1;
    bool voiced_ = false;
    double period_ = 240.0;                    // the input's period, in samples
    double averageA_ = 0.0, averageB_ = 0.0;   // the sung pitch's average (two smoothings in a row), in semitones
    double sinceSettle_ = 0.0;                 // seconds since the average started afresh (an onset or a new note)
    double held_ = 0.0;                        // seconds since the note last changed
    static constexpr int kGlideHops = 8;      // how far back (about 10 ms) the voice's steady movement is measured
    std::array<double, kGlideHops> recent_{}; // the sung pitch of the last kGlideHops hops, in semitones
    int recentAt_ = 0;                         // the oldest of them
    bool gliding_ = false;                     // since the onset or new note, the voice has kept moving one way
    int glideWay_ = 0;                         // that way: 1 up, -1 down, 0 not yet seen
    bool haveNote_ = false;
    double note_ = 0.0;

    // The correction, in semitones: a slow part gliding to its goal, and a fast part that takes out vibrato.
    double slow_ = 0.0;
    double slowGoal_ = 0.0;
    double slowGlide_ = 1.0;                   // the slow part's step toward its goal, per sample
    double fast_ = 0.0;
    bool lettingGo_ = true;                    // heading back to as sung: it lands on exactly that
    bool keepInside_ = false;                  // the slow part is kept between 0 and its goal
    bool followedVoice_ = false;               // the average was the voice itself at the last hop
    double lastCorrection_ = 0.0;
    double ratio_ = 1.0;

    std::atomic<std::uint64_t> reading_{0};
    std::unique_ptr<std::atomic<std::uint64_t>[]> history_;
    std::atomic<std::uint64_t> written_{0};
};

}  // namespace sqlive::tune
