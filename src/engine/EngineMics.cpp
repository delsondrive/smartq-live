#include "engine/Engine.h"

#include <algorithm>
#include <utility>

#include "engine/LiveMics.h"
#include "engine/OutputEffects.h"

// The Engine's live mics (Engine::setLiveMics, setSongTunes; LiveMics.h): the device's inputs through the rig's mics on every
// block, added to each piece of it after the outputs' alignment delay and before their chains, with the playing song's
// tunes while a song plays. The rest of the Engine is in Engine.cpp.
//
// The mics are played inside renderChunk, piece by piece: each piece ends where the song's state may change (renderChunk
// settles after it), so a song's tunes are read from its first sample to its last, and what the mics give never depends
// on how the device splits blocks.

namespace sqlive::engine {

bool Engine::setLiveMics(std::shared_ptr<LiveMics> mics) {
    return push({.type = Command::Type::SetLiveMics, .object = std::move(mics)});
}

bool Engine::setSongTunes(std::uint64_t serial, std::shared_ptr<const SongTunes> tunes) {
    return push({.type = Command::Type::SetSongTunes, .serial = serial, .object = std::move(tunes)});
}

// From the next block on. The ones replaced go back through the garbage queue.
void Engine::takeLiveMics(Command& command) noexcept {
    std::shared_ptr<const void> old = std::move(mics_hold_);
    mics_hold_ = std::move(command.object);
    // The engine is the only user of what it is sent: it plays the mics.
    mics_ = const_cast<LiveMics*>(static_cast<const LiveMics*>(mics_hold_.get()));
    retire(old);
}

// For the playing song at once; for the cued song kept with the cue, for takeCue to hand on with the song. Any other
// serial: ignored, and what the command carries is retired with it. The ones replaced go back through the garbage queue.
void Engine::takeSongTunes(Command& command) noexcept {
    SongSlot* slot = nullptr;
    if (command.serial != 0 && command.serial == playing_.serial) slot = &playing_;
    else if (command.serial != 0 && command.serial == cued_.serial) slot = &cued_;
    if (slot == nullptr) return;
    std::shared_ptr<const void> old = std::move(slot->tunes);
    slot->tunes = std::static_pointer_cast<const SongTunes>(std::move(command.object));
    retire(old);
}

void Engine::retireTunes(SongSlot& slot) noexcept {
    std::shared_ptr<const void> tunes = std::move(slot.tunes);
    retire(tunes);
}

// prepare, with process not running: the control thread sends them again once the device has started.
void Engine::dropLiveMics() noexcept {
    mics_ = nullptr;
    retire(mics_hold_);
}

// prepare, with process not running, before dropPartEffects lets go of a song still fading out (whose tunes go with it).
void Engine::dropSongTunes() noexcept {
    retireTunes(playing_);
    retireTunes(cued_);
}

// From the count-in or lead-in (a count-off too) to the song's end, its stop fade included; not stopped, in a gap, or in
// the tail after its last step (or goToNext's end).
bool Engine::songPlays() const noexcept {
    return state_ != PlayState::Stopped && !in_gap_ && !ending_ && playing_.song != nullptr;
}

void Engine::playMics(float* const* out, int numChannels, int at, int frames) noexcept {
    if (frames <= 0 || (output_fx_ == nullptr && mics_ == nullptr)) return;
    for (int c = 0; c < numChannels; ++c) mic_outputs_[static_cast<std::size_t>(c)] = out[c] != nullptr ? out[c] + at : nullptr;
    if (output_fx_ != nullptr) output_fx_->delay(mic_outputs_.data(), numChannels, frames);
    if (mics_ == nullptr) return;

    const SongTunes* tunes = playing_.tunes.get();
    const bool plays = songPlays();
    const int inputs = mic_in_ != nullptr ? std::min(mic_num_in_, kMaxDeviceChannels) : 0;
    const int most = mics_->maxBlockFrames();
    for (int done = 0; done < frames; done += most) {   // one piece, unless the mics were made for shorter blocks
        const int n = std::min(most, frames - done);
        for (int c = 0; c < inputs; ++c)
            mic_inputs_[static_cast<std::size_t>(c)] = mic_in_[c] != nullptr ? mic_in_[c] + at + done : nullptr;
        if (done > 0)
            for (int c = 0; c < numChannels; ++c)
                if (mic_outputs_[static_cast<std::size_t>(c)] != nullptr) mic_outputs_[static_cast<std::size_t>(c)] += most;
        mics_->process(mic_inputs_.data(), inputs, n, tunes, plays, block_meters_.get());
        if (mix_ != nullptr) mics_->mixInto(mic_outputs_.data(), numChannels, n, *mix_, block_meters_.get());
    }
}

}  // namespace sqlive::engine
