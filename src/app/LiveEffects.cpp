#include "app/LiveEffects.h"

#include <algorithm>
#include <set>
#include <utility>

#include "engine/Engine.h"
#include "engine/OutputEffects.h"
#include "engine/PartEffects.h"
#include "model/Effects.h"
#include "model/Routing.h"

namespace sqlive::app {

namespace {

bool sameKinds(std::span<const engine::EffectKind> kinds, const std::vector<engine::ModuleSettings>& chain) {
    return std::equal(kinds.begin(), kinds.end(), chain.begin(), chain.end(),
                      [](engine::EffectKind kind, const engine::ModuleSettings& s) { return kind == engine::kindOf(s); });
}

}  // namespace

bool sameApartFromEffects(model::SongDoc a, model::SongDoc b) {
    for (auto& part : a.parts) part.effects.clear();
    for (auto& part : b.parts) part.effects.clear();
    a.autotune.clear();                                          // the engine has it as SongTunes (Session::tunesOf)
    b.autotune.clear();
    return a == b;
}

// ---- One chain ---------------------------------------------------------------------------------------------------------

bool LiveEffects::bringUp(Chain& c, const std::vector<model::EffectDoc>& effects, model::EffectPlace place, bool stereo,
                          double sampleRate, int maxBlockFrames, bool fresh, bool getsMic) {
    auto wanted = model::chainOf(effects, place, stereo);
    c.slots = model::chainSlots(effects, place, stereo);
    // A mic sent here must reach the ears in time: the Limit looks ahead 1 ms at most (a setting, so no new chain).
    if (getsMic)
        for (auto& s : wanted)
            if (auto* limit = std::get_if<smartq::dsp::LimitSettings>(&s)) limit->lookaheadMs = std::min(limit->lookaheadMs, 1.0);
    // Kept while it has effects, all of them off included: a switch is a setting (every slot bypassed plays the audio as it
    // is, bit for bit, as a show plays such a part), never a cold chain, nor a jump in an output's delay.
    if (wanted.empty()) {
        const bool had = c.chain != nullptr;
        c.chain = nullptr;
        c.settings.clear();
        return had;
    }
    if (!fresh && c.chain != nullptr && sameKinds(c.chain->kinds(), wanted)) {
        for (std::size_t slot = 0; slot < wanted.size(); ++slot)
            if (!(c.settings[slot] == wanted[slot])) c.chain->setSettings((int) slot, wanted[slot]);
        c.settings = std::move(wanted);
        return false;
    }
    c.chain = engine::EffectChain::make(wanted, sampleRate, maxBlockFrames, stereo);
    c.chain->setHeldWithoutEffects(c.held);
    c.settings = std::move(wanted);
    return true;
}

float LiveEffects::reductionOf(const Chain& c, int index) {
    if (c.chain == nullptr || index < 0 || index >= (int) c.slots.size() || c.slots[(std::size_t) index] < 0) return 0.0f;
    return c.chain->reductionDb(c.slots[(std::size_t) index]);
}

// ---- Songs -------------------------------------------------------------------------------------------------------------

bool LiveEffects::bringUpSong(SongChains& song, const model::SongDoc& doc, int maxBlockFrames, bool fresh) {
    bool changed = false;
    for (std::size_t i = 0; i < song.parts.size(); ++i) {
        const auto part = std::find_if(doc.parts.begin(), doc.parts.end(),
                                       [&](const model::PartDoc& p) { return p.id == song.partIds[i]; });
        static const std::vector<model::EffectDoc> none;
        changed = bringUp(song.parts[i], part != doc.parts.end() ? part->effects : none, model::EffectPlace::Part, song.stereo[i],
                          song.sampleRate,
                          maxBlockFrames, fresh)
                  || changed;
    }
    return changed;
}

std::shared_ptr<engine::PartEffects> LiveEffects::partEffectsOf(const SongChains& song, int maxBlockFrames) const {
    std::vector<std::shared_ptr<engine::EffectChain>> byPart;
    bool any = false;
    for (const auto& part : song.parts) {
        byPart.push_back(part.chain);
        any = any || part.chain != nullptr;
    }
    return any ? engine::PartEffects::make(std::move(byPart), maxBlockFrames) : nullptr;
}

void LiveEffects::songCued(const Song& song, int maxBlockFrames) {
    if (song.serial == 0 || song.doc == nullptr || song.prepared == nullptr || songs_.count(song.serial) > 0) return;
    SongChains chains;
    chains.sampleRate = song.prepared->sampleRate;
    for (const auto& part : song.prepared->parts) {
        chains.partIds.push_back(juce::String(part.partId));
        chains.stereo.push_back(part.audio != nullptr && !part.audio->right.empty());
        chains.parts.emplace_back();
    }
    // Every chain is new: a cue never shares one with another song, nor with an earlier play of the same.
    if (bringUpSong(chains, *song.doc, maxBlockFrames, true)) unsent_parts_[song.serial] = partEffectsOf(chains, maxBlockFrames);
    songs_[song.serial] = std::move(chains);
}

void LiveEffects::updateSongs(const std::vector<Song>& live, int maxBlockFrames) {
    std::set<std::uint64_t> kept;
    for (const auto& song : live) {
        if (song.serial == 0 || song.doc == nullptr || song.prepared == nullptr) continue;
        kept.insert(song.serial);
        const auto found = songs_.find(song.serial);
        if (found == songs_.end()) {
            songCued(song, maxBlockFrames);
            continue;
        }
        if (bringUpSong(found->second, *song.doc, maxBlockFrames, false))
            unsent_parts_[song.serial] = partEffectsOf(found->second, maxBlockFrames);
    }
    std::erase_if(songs_, [&](const auto& song) { return kept.count(song.first) == 0; });
    std::erase_if(unsent_parts_, [&](const auto& unsent) { return kept.count(unsent.first) == 0; });
}

const LiveEffects::Chain* LiveEffects::partChainOf(std::uint64_t serial, const juce::String& partId) const {
    const auto song = songs_.find(serial);
    if (serial == 0 || song == songs_.end()) return nullptr;
    for (std::size_t i = 0; i < song->second.partIds.size(); ++i)
        if (song->second.partIds[i] == partId) return &song->second.parts[i];
    return nullptr;
}

float LiveEffects::partReductionDb(std::uint64_t serial, const juce::String& partId, int index) const {
    const auto* c = partChainOf(serial, partId);
    return c != nullptr ? reductionOf(*c, index) : 0.0f;
}

void LiveEffects::holdPart(std::uint64_t serial, const juce::String& partId, bool held) {
    auto* c = const_cast<Chain*>(partChainOf(serial, partId));
    if (c == nullptr || c->chain == nullptr) return;
    c->held = held;
    c->chain->setHeldWithoutEffects(held);
}

// ---- Outputs -----------------------------------------------------------------------------------------------------------

void LiveEffects::updateOutputs(const model::RigDoc& rig, const engine::MixSetup& mix, int deviceOutputChannels,
                                double sampleRate, int maxBlockFrames) {
    std::vector<std::pair<int, bool>> layout;
    for (const auto& bus : mix.buses) layout.emplace_back(bus.firstChannel, bus.stereo);
    const bool fresh = outputs_fresh_ || layout != layout_ || sampleRate != output_rate_ || maxBlockFrames != output_block_;
    outputs_fresh_ = false;
    layout_ = std::move(layout);
    output_rate_ = sampleRate;
    output_block_ = maxBlockFrames;

    bool changed = false;
    std::map<juce::String, Output> next;
    for (const auto& o : rig.outputs) {
        const int bus = model::busIndexOf(rig, o.id, deviceOutputChannels);
        if (bus < 0 || bus >= (int) mix.buses.size()) continue;   // a timecode or unused output, one off the device
        Output out;
        bool moved = false;
        if (const auto old = outputs_.find(o.id); old != outputs_.end()) {
            moved = old->second.bus != bus || old->second.stereo != o.stereo;
            out = std::move(old->second);
            outputs_.erase(old);
        }
        out.bus = bus;
        out.stereo = o.stereo;
        // An output that sends any of the rig's mics holds its Limit to 1 ms of lookahead.
        const bool getsMic = std::any_of(rig.inputs.begin(), rig.inputs.end(),
                                         [&o](const model::InputDoc& in) { return o.mix.count(in.roleId) > 0; });
        changed = bringUp(out.chain, o.effects, model::EffectPlace::Output, o.stereo, sampleRate, maxBlockFrames, fresh || moved,
                          getsMic)
                  || changed;
        next.emplace(o.id, std::move(out));
    }
    for (const auto& [id, gone] : outputs_) changed = changed || gone.chain.chain != nullptr;   // removed, or off the mix
    outputs_ = std::move(next);
    if (!changed) return;

    std::vector<std::shared_ptr<engine::EffectChain>> byBus(mix.buses.size());
    bool any = false;
    for (const auto& [id, out] : outputs_) {
        byBus[(std::size_t) out.bus] = out.chain.chain;
        any = any || out.chain.chain != nullptr;
    }
    unsent_outputs_ = any ? engine::OutputEffects::make(std::move(byBus), mix, maxBlockFrames) : nullptr;
}

void LiveEffects::deviceStarted() {
    outputs_fresh_ = true;
    mics_fresh_ = true;
}

LiveEffects::Playing LiveEffects::playingPart(std::uint64_t serial, const juce::String& partId) const {
    const auto* c = partChainOf(serial, partId);
    return c != nullptr && c->chain != nullptr ? Playing{c->chain, c->slots} : Playing{};
}

LiveEffects::Playing LiveEffects::playingOutput(const juce::String& outputId) const {
    const auto found = outputs_.find(outputId);
    if (found == outputs_.end() || found->second.chain.chain == nullptr) return {};
    return {found->second.chain.chain, found->second.chain.slots};
}

float LiveEffects::outputReductionDb(const juce::String& outputId, int index) const {
    const auto found = outputs_.find(outputId);
    return found != outputs_.end() ? reductionOf(found->second.chain, index) : 0.0f;
}

void LiveEffects::releaseHolds() {
    const auto release = [](Chain& c) {
        c.held = false;
        if (c.chain != nullptr) c.chain->setHeldWithoutEffects(false);
    };
    for (auto& [serial, song] : songs_)
        for (auto& part : song.parts) release(part);
    for (auto& [id, out] : outputs_) release(out.chain);
}

void LiveEffects::holdOutput(const juce::String& outputId, bool held) {
    const auto found = outputs_.find(outputId);
    if (found == outputs_.end() || found->second.chain.chain == nullptr) return;
    found->second.chain.held = held;
    found->second.chain.chain->setHeldWithoutEffects(held);
}

// ---- Mic inputs --------------------------------------------------------------------------------------------------------

bool LiveEffects::updateMics(const model::RigDoc& rig, double sampleRate, int maxBlockFrames, bool fresh) {
    fresh = fresh || mics_fresh_ || sampleRate != mic_rate_ || maxBlockFrames != mic_block_;
    mics_fresh_ = false;
    mic_rate_ = sampleRate;
    mic_block_ = maxBlockFrames;
    const auto bring = [&](bool all) {
        bool changed = false;
        std::map<juce::String, Chain> next;
        for (const auto& input : rig.inputs) {
            Chain chain;
            if (const auto old = mics_.find(input.roleId); old != mics_.end()) {
                chain = std::move(old->second);
                mics_.erase(old);
            }
            changed = bringUp(chain, input.effects, model::EffectPlace::Mic, false, sampleRate, maxBlockFrames, all) || changed;
            next.emplace(input.roleId, std::move(chain));
        }
        for (const auto& [id, gone] : mics_) changed = changed || gone.chain != nullptr;   // its input removed
        mics_ = std::move(next);
        return changed;
    };
    // A new LiveMics takes every chain new, so none is shared with the one the engine still plays until it takes the new.
    const bool changed = bring(fresh);
    if (changed && !fresh) bring(true);
    return changed || fresh;
}

std::shared_ptr<engine::EffectChain> LiveEffects::micChain(const juce::String& roleId) const {
    const auto found = mics_.find(roleId);
    return found != mics_.end() ? found->second.chain : nullptr;
}

LiveEffects::Playing LiveEffects::playingMic(const juce::String& roleId) const {
    const auto found = mics_.find(roleId);
    if (found == mics_.end() || found->second.chain == nullptr) return {};
    return {found->second.chain, found->second.slots};
}

float LiveEffects::micReductionDb(const juce::String& roleId, int index) const {
    const auto found = mics_.find(roleId);
    return found != mics_.end() ? reductionOf(found->second, index) : 0.0f;
}
// ---- Sending -----------------------------------------------------------------------------------------------------------

void LiveEffects::send(engine::Engine& engine) {
    for (auto it = unsent_parts_.begin(); it != unsent_parts_.end();) {
        if (!engine.setPartEffects(it->first, it->second)) {
            ++it;                                                // the queue is full: the next call sends it
            continue;
        }
        ++part_effects_sent_;
        it = unsent_parts_.erase(it);
    }
    if (unsent_outputs_.has_value() && engine.setOutputEffects(*unsent_outputs_)) {
        ++output_effects_sent_;
        unsent_outputs_.reset();
    }
}

}  // namespace sqlive::app
