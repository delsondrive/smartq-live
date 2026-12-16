#include "engine/LiveMics.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include "engine/Meters.h"

namespace sqlive::engine {
namespace {

constexpr double kTimeConstantSeconds = 0.010;
constexpr double kSnap = 1e-6;

}  // namespace

std::shared_ptr<LiveMics> LiveMics::make(std::vector<Mic> mics, double sampleRate, int maxBlockFrames) {
    std::shared_ptr<LiveMics> live(new LiveMics());
    live->max_block_ = std::max(1, maxBlockFrames);
    live->coefficient_ = sampleRate > 0.0 ? 1.0 - std::exp(-1.0 / (kTimeConstantSeconds * sampleRate)) : 1.0;
    live->count_ = std::min(static_cast<int>(mics.size()), kMaxMics);
    live->work_.assign(static_cast<std::size_t>(live->max_block_), 0.0);
    for (int m = 0; m < live->count_; ++m) {
        State& s = live->mics_[static_cast<std::size_t>(m)];
        s.mic = std::move(mics[static_cast<std::size_t>(m)]);
        s.voice.assign(static_cast<std::size_t>(live->max_block_), 0.0f);
        s.gainIn.store(s.mic.gain, std::memory_order_relaxed);
        s.inGain.value = s.inGain.target = static_cast<double>(s.mic.gain);
        if (s.mic.delaySamples > 0) {
            s.tune = std::make_unique<tune::Autotune>();
            s.tune->prepare(sampleRate, s.mic.delaySamples, live->max_block_);
        }
    }
    return live;
}

LiveMics::State* LiveMics::at(int mic) noexcept {
    return mic >= 0 && mic < count_ ? &mics_[static_cast<std::size_t>(mic)] : nullptr;
}

const LiveMics::State* LiveMics::at(int mic) const noexcept {
    return mic >= 0 && mic < count_ ? &mics_[static_cast<std::size_t>(mic)] : nullptr;
}

void LiveMics::setLevel(int mic, float linear) noexcept {
    if (State* s = at(mic)) s->level.store(std::max(0.0f, linear), std::memory_order_relaxed);
}

void LiveMics::setGain(int mic, float linear) noexcept {
    if (State* s = at(mic)) s->gainIn.store(std::max(0.0f, linear), std::memory_order_relaxed);
}

void LiveMics::setMuted(int mic, bool muted) noexcept {
    if (State* s = at(mic)) s->muted.store(muted, std::memory_order_relaxed);
}

void LiveMics::setTuneOff(int mic, bool off) noexcept {
    if (State* s = at(mic)) s->tuneOff.store(off, std::memory_order_relaxed);
}

void LiveMics::setTuneWhileStopped(int mic, bool on) noexcept {
    if (State* s = at(mic)) s->whileStopped.store(on, std::memory_order_relaxed);
}

void LiveMics::setTuneSettings(int mic, const tune::AutotuneSettings& settings) noexcept {
    if (State* s = at(mic)) s->pageSettings.write(settings);
}

void LiveMics::setHeldDry(int mic, bool held) noexcept {
    State* s = at(mic);
    if (s == nullptr) return;
    s->heldDry.store(held, std::memory_order_relaxed);
    if (s->mic.chain) s->mic.chain->setHeldWithoutEffects(held);
}

tune::TuneReading LiveMics::reading(int mic) const noexcept {
    const State* s = at(mic);
    return s != nullptr && s->tune ? s->tune->reading() : tune::TuneReading{};
}

int LiveMics::readHistory(int mic, std::uint64_t& position, tune::TuneReading* out, int max) noexcept {
    State* s = at(mic);
    return s != nullptr && s->tune ? s->tune->readHistory(position, out, max) : 0;
}

int LiveMics::delaySamples(int mic) const noexcept {
    const State* s = at(mic);
    return s != nullptr && s->tune ? s->tune->delaySamples() : 0;
}

void LiveMics::step(Smoothed& s) const noexcept {
    s.value += coefficient_ * (s.target - s.value);
    if (std::abs(s.target - s.value) < kSnap) s.value = s.target;
}

void LiveMics::process(const float* const* in, int numIn, int frames, const SongTunes* playing, bool songPlaying,
                       BlockMeters* meters) noexcept {
    frames = std::min(frames, max_block_);
    if (frames <= 0) return;
    for (int m = 0; m < count_; ++m) {
        State& s = mics_[static_cast<std::size_t>(m)];
        float* voice = s.voice.data();

        // The input, after the gain (which glides per sample, so a drag never steps).
        s.inGain.target = static_cast<double>(s.gainIn.load(std::memory_order_relaxed));
        const int channel = s.mic.inputChannel;
        const float* source = in != nullptr && channel >= 0 && channel < numIn ? in[channel] : nullptr;
        float inputPeak = 0.0f;
        if (source != nullptr) {
            for (int i = 0; i < frames; ++i) {
                step(s.inGain);
                voice[i] = source[i] * static_cast<float>(s.inGain.value);
                inputPeak = std::max(inputPeak, std::abs(voice[i]));
            }
        } else {
            for (int i = 0; i < frames; ++i) step(s.inGain);
            std::fill_n(voice, frames, 0.0f);   // still played on: the chain and the autotune keep counting samples
        }

        // The rig's modules.
        if (s.mic.chain) {
            for (int i = 0; i < frames; ++i) work_[static_cast<std::size_t>(i)] = voice[i];
            s.mic.chain->process(work_.data(), nullptr, frames);
            for (int i = 0; i < frames; ++i) voice[i] = static_cast<float>(work_[static_cast<std::size_t>(i)]);
        }

        // The song's autotune, or the page's while it holds it on. The audio thread is the Autotune's one settings writer.
        if (s.tune) {
            s.pageSettings.readIfNew(s.page);
            const std::size_t place = static_cast<std::size_t>(m);
            const bool songHas = songPlaying && playing != nullptr && playing->byMic[place].has_value();
            const bool whileStopped = s.whileStopped.load(std::memory_order_relaxed);
            const bool active = (songHas || whileStopped) && !s.tuneOff.load(std::memory_order_relaxed)
                                && !s.heldDry.load(std::memory_order_relaxed);
            // New settings only for a mic that will be on: one turning off fades out on the settings it had (a song's
            // tuned voice at its stop keeps the song's notes, never jumping to the page's).
            const tune::AutotuneSettings& settings = songHas ? *playing->byMic[place] : s.page;
            if (!s.haveSent || (active && !(settings == s.sent))) {
                s.tune->setSettings(settings);
                s.sent = settings;
                s.haveSent = true;
            }
            s.tune->setActive(active);
            s.tune->process(voice, frames);
        }

        // The mic's level and mute.
        s.gain.target = s.muted.load(std::memory_order_relaxed) ? 0.0 : static_cast<double>(s.level.load(std::memory_order_relaxed));
        if (!started_) s.gain.value = s.gain.target;
        float stripPeak = 0.0f;
        for (int i = 0; i < frames; ++i) {
            step(s.gain);
            voice[i] *= static_cast<float>(s.gain.value);
            stripPeak = std::max(stripPeak, std::abs(voice[i]));
        }

        if (meters != nullptr) {
            float& input = meters->micInput[static_cast<std::size_t>(m)];
            float& strip = meters->mic[static_cast<std::size_t>(m)];
            input = std::max(input, inputPeak);
            strip = std::max(strip, stripPeak);
        }
    }
    started_ = true;
}

void LiveMics::mixInto(float* const* out, int numChannels, int frames, const MixSetup& mix, BlockMeters* meters) noexcept {
    frames = std::min(frames, max_block_);
    if (frames <= 0) return;
    const int busCount = std::min(static_cast<int>(mix.buses.size()), kMaxBuses);
    bool sameLayout = has_mix_ && busCount == bus_count_;
    for (int b = 0; sameLayout && b < busCount; ++b) {
        const OutputBus& bus = mix.buses[static_cast<std::size_t>(b)];
        sameLayout = bus.firstChannel == bus_first_[static_cast<std::size_t>(b)] && bus.stereo == bus_stereo_[static_cast<std::size_t>(b)];
    }
    for (int b = 0; b < busCount; ++b) {
        bus_first_[static_cast<std::size_t>(b)] = mix.buses[static_cast<std::size_t>(b)].firstChannel;
        bus_stereo_[static_cast<std::size_t>(b)] = mix.buses[static_cast<std::size_t>(b)].stereo;
    }
    has_mix_ = true;
    bus_count_ = busCount;

    const auto channel = [&](int c) -> float* { return out != nullptr && c >= 0 && c < numChannels ? out[c] : nullptr; };
    const std::uint32_t watched = meters != nullptr ? meters->watchedBuses : 0u;
    for (int m = 0; m < count_; ++m) {
        State& s = mics_[static_cast<std::size_t>(m)];
        const float* voice = s.voice.data();
        // What the mic puts into each watched bus, for its strip's meter on that output's page (as SongRenderer does for a
        // role's parts): its voice through the bus's cell, on each side, whether or not the device has the channel.
        const bool metered = watched != 0u && s.mic.role >= 0 && s.mic.role < kMaxRoles;
        float voicePeak = 0.0f;
        if (metered)
            for (int i = 0; i < frames; ++i) voicePeak = std::max(voicePeak, std::abs(voice[i]));
        const auto meter = [&](int b, float leftPeak, float rightPeak) {
            if (!metered || (watched & (1u << static_cast<unsigned>(b))) == 0u) return;
            const std::size_t c = static_cast<std::size_t>(s.mic.role) * kMaxBuses + static_cast<std::size_t>(b);
            meters->roleLeft[c] = std::max(meters->roleLeft[c], leftPeak);
            meters->roleRight[c] = std::max(meters->roleRight[c], rightPeak);
        };
        for (int b = 0; b < kMaxBuses; ++b) {
            Smoothed& left = s.cells[static_cast<std::size_t>(b) * 2];
            Smoothed& right = s.cells[static_cast<std::size_t>(b) * 2 + 1];
            // The cell: the mix level × the trim, on each side by the output's own pan (centre without one, or mono).
            left.target = right.target = 0.0;
            if (b < busCount) {
                const OutputBus& bus = mix.buses[static_cast<std::size_t>(b)];
                const double cell = static_cast<double>(mix.at(s.mic.role, b)) * static_cast<double>(bus.trim);
                const auto pan = bus.stereo && mix.panOwnAt(s.mic.role, b) ? balanceGains(mix.panAt(s.mic.role, b))
                                                                            : std::pair<float, float>{1.0f, 1.0f};
                left.target = cell * static_cast<double>(pan.first);
                right.target = bus.stereo ? cell * static_cast<double>(pan.second) : 0.0;
            }
            if (!sameLayout) {
                left.value = left.target;
                right.value = right.target;
            }
            const bool moving = left.value != left.target || right.value != right.target;
            if (!moving && left.value == 0.0 && right.value == 0.0) continue;

            float* l = b < busCount ? channel(bus_first_[static_cast<std::size_t>(b)]) : nullptr;
            float* r = b < busCount && bus_stereo_[static_cast<std::size_t>(b)] ? channel(bus_first_[static_cast<std::size_t>(b)] + 1)
                                                                                : nullptr;
            const bool stereo = b < busCount && bus_stereo_[static_cast<std::size_t>(b)];
            if (!moving) {
                const float gl = static_cast<float>(left.value), gr = static_cast<float>(right.value);
                meter(b, voicePeak * std::abs(gl), voicePeak * std::abs(stereo ? gr : gl));   // a mono bus: one value, both sides
                if (l != nullptr)
                    for (int i = 0; i < frames; ++i) l[i] += voice[i] * gl;
                if (r != nullptr)
                    for (int i = 0; i < frames; ++i) r[i] += voice[i] * gr;
                continue;
            }
            // Gliding: on every sample, whether or not the device has the channel, so the glide keeps the same time.
            float leftPeak = 0.0f, rightPeak = 0.0f;
            for (int i = 0; i < frames; ++i) {
                step(left);
                step(right);
                const float onLeft = voice[i] * static_cast<float>(left.value), onRight = voice[i] * static_cast<float>(right.value);
                if (l != nullptr) l[i] += onLeft;
                if (r != nullptr) r[i] += onRight;
                leftPeak = std::max(leftPeak, std::abs(onLeft));
                rightPeak = std::max(rightPeak, std::abs(onRight));
            }
            meter(b, leftPeak, stereo ? rightPeak : leftPeak);
        }
    }
}

}  // namespace sqlive::engine
