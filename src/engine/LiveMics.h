#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "engine/EffectChain.h"
#include "engine/LatestValue.h"
#include "engine/MixSetup.h"
#include "tune/Autotune.h"
#include "tune/Scales.h"

namespace sqlive::engine {

// The most live mic inputs a rig has (model::kMaxMics, checked against it where both are seen: the engine keeps no model
// headers).
inline constexpr int kMaxMics = 4;

struct BlockMeters;   // Meters.h, which needs kMaxMics from here

// The playing song's autotune for each mic, by the mic's place in the rig's inputs (LiveMics' order): none where the song
// plays that mic dry. Travels with the song, as its part effects do.
struct SongTunes {
    std::array<std::optional<tune::AutotuneSettings>, kMaxMics> byMic;
};

// The rig's live mics: each mic's input channel, every callback, playing or stopped, through
//   its gain → its chain (the rig's Gate, EQ, Dynamic, De-Ess) → its Autotune → its level and mute
// into a voice of its own (process), which mixInto then adds into each output bus its role's mix row sends it to. The
// engine adds the voices after the outputs' alignment delay and before their chains.
//
// A mic with a delay (Mic::delaySamples above 0: it has autotune in some song) runs its Autotune all the time, on or not,
// so the dry voice is held back by that same delay and switching is a crossfade of two voices in time. The Autotune is on
// while a song plays that has settings for the mic (its settings), or while the autotune page holds it on when stopped
// (setTuneWhileStopped, with setTuneSettings' settings); never while the mic's tune is off for tonight or it is held to be
// heard without effects. Switching crossfades over 20 ms (Autotune); a mic turning off fades out on the settings it had
// (a song's, at its stop), and takes new ones only as it is on. A mic with no delay has no Autotune.
//
// The level and mute, and each mix cell (the mix level × the bus trim × the pan's side), glide with a 10 ms one-pole
// counted per sample, so what comes out depends only on the input samples, never on how the device splits blocks. The
// first process starts the levels where they are set, and the first mixInto (or one after the buses' layout changed) the
// cells where the mix puts them, with no glide.
//
// Made on the control thread, where everything is allocated; then process and mixInto never allocate, lock, wait or free.
// One LiveMics belongs to one engine, and each of its chains to it alone. The control thread may keep the chains to send
// them settings (EffectChain::setSettings) while the audio thread plays them.
class LiveMics {
public:
    struct Mic {
        int inputChannel = 0;                  // the device input, 0-based
        int role = -1;                         // its row of the MixSetup; -1 sends it nowhere
        float gain = 1.0f;                     // linear, on the input before anything
        std::shared_ptr<EffectChain> chain;    // mono; null: no modules
        int delaySamples = 0;                  // 0: no autotune on this mic; else the mic's whole delay (model micDelaySamples)
    };

    // Control thread; allocates. Mics past kMaxMics are left out. maxBlockFrames: at least 1, the most frames process and
    // mixInto are given (the engine plays longer blocks in pieces: process, then mixInto, for each).
    static std::shared_ptr<LiveMics> make(std::vector<Mic>, double sampleRate, int maxBlockFrames);

    LiveMics(const LiveMics&) = delete;
    LiveMics& operator=(const LiveMics&) = delete;

    // Any thread; a mic out of range is ignored. Each is heard from the next process.
    void setLevel(int mic, float linear) noexcept;
    void setMuted(int mic, bool muted) noexcept;
    void setGain(int mic, float linear) noexcept;               // the input gain (Mic::gain is where it starts); glided like the level
    void setTuneOff(int mic, bool off) noexcept;                 // Show mode's "autotune off", tonight only
    void setTuneWhileStopped(int mic, bool on) noexcept;         // Edit mode's autotune page held open
    // One writing thread (the control thread): the settings the page holds, played while tune while stopped is on and no
    // song with settings for the mic plays.
    void setTuneSettings(int mic, const tune::AutotuneSettings& settings) noexcept;
    // Any thread. Hold to hear without effects: the chain held as EffectChain::setHeldWithoutEffects, the autotune off.
    void setHeldDry(int mic, bool held) noexcept;

    // Any thread. The mic's autotune's latest reading; nothing voiced for a mic with no autotune (or out of range).
    tune::TuneReading reading(int mic) const noexcept;
    // One reader thread. As Autotune::readHistory; 0 for a mic with no autotune (or out of range).
    int readHistory(int mic, std::uint64_t& position, tune::TuneReading* out, int max) noexcept;
    // Any thread. The mic's whole delay in samples, 0 with no autotune (or out of range).
    int delaySamples(int mic) const noexcept;
    int count() const noexcept { return count_; }
    int maxBlockFrames() const noexcept { return max_block_; }   // make's, at least 1

    // Audio thread. Each mic's voice for these frames (at most maxBlockFrames; more are cut to it), from its input channel:
    // in[inputChannel], silence where that is past numIn or null. playing: the playing song's tunes, read only while
    // songPlaying. meters, when given, has each mic's input and strip peaks raised.
    void process(const float* const* in, int numIn, int frames, const SongTunes* playing, bool songPlaying,
                 BlockMeters* meters) noexcept;

    // Audio thread, after process with the same frames. Adds each mic's voice into each bus of the mix at its role's cell
    // (mix.at(role, bus) × the bus trim), placed on a stereo bus by balanceGains of the output's own pan for the role
    // (panOwnAt), else centred; a mono bus takes it as it is. A bus whose first channel isn't among numChannels, or is
    // null, gets nothing; a stereo bus without its second channel gets its first alone. meters, when given, has each mic's
    // role-on-bus peaks raised on its watched buses (what the mic puts into that bus: its voice through the cell, each side;
    // a mono bus's one value on both), as SongRenderer raises a role's for its parts.
    void mixInto(float* const* out, int numChannels, int frames, const MixSetup& mix, BlockMeters* meters = nullptr) noexcept;

private:
    struct Smoothed {
        double value = 0.0, target = 0.0;   // double: a float one-pole stalls short of its target, so would never snap
    };

    struct State {
        Mic mic;
        std::unique_ptr<tune::Autotune> tune;          // null when the mic has no delay
        std::vector<float> voice;                      // max_block_: this block's voice, for mixInto
        std::atomic<float> level{1.0f}, gainIn{1.0f};
        std::atomic<bool> muted{false}, tuneOff{false}, whileStopped{false}, heldDry{false};
        LatestValue<tune::AutotuneSettings> pageSettings;   // setTuneSettings → the audio thread
        tune::AutotuneSettings page;                   // the audio thread's: the page's latest
        tune::AutotuneSettings sent;                   // the audio thread's: what the Autotune was last given
        bool haveSent = false;
        Smoothed gain;                                 // the level after mute
        Smoothed inGain;                               // the input gain
        std::array<Smoothed, static_cast<std::size_t>(kMaxBuses) * 2> cells;   // by bus: left, right
    };

    LiveMics() = default;
    void step(Smoothed&) const noexcept;
    State* at(int mic) noexcept;
    const State* at(int mic) const noexcept;

    std::array<State, kMaxMics> mics_;
    int count_ = 0;
    int max_block_ = 1;
    double coefficient_ = 1.0;                 // the one-pole's step per sample
    bool started_ = false;                     // the audio thread's: process has run
    std::vector<double> work_;                 // max_block_: the samples a chain plays, in place
    // The buses' layout the cells were last aimed at (the audio thread's): a different one snaps them.
    bool has_mix_ = false;
    int bus_count_ = 0;
    std::array<int, kMaxBuses> bus_first_{};
    std::array<bool, kMaxBuses> bus_stereo_{};
};

}  // namespace sqlive::engine
