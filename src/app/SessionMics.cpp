// Session's live mics, kept here so Session.cpp doesn't grow: the rig's mic inputs as the views list and change them, their
// levels and switches, each song's autotune, and what the engine plays of them (a LiveMics, and each song's SongTunes).
//
// The LiveMics is made here from the rig chosen now: each input's device channel, its row of the mix (model::roleIndex),
// its chain (LiveEffects::updateMics, EffectPlace::Mic) and its delay (model::micDelaySamples, the largest any of
// its songs' autotune voices needs). It is made again only when one of those changes, the chains' kinds included, or the
// device starts (Engine::prepare drops it); a chain's setting goes into the chain that plays, and a mic's level, mute and
// switches and gain into the LiveMics that plays (starting from the gain it has), so a fader or a knob never rebuilds
// anything.
//
// Each song the engine holds (the playing one and the cue) gets the autotune of each mic in it, as a SongTunes by the mic's
// place in the rig's inputs, sent with its cue so it is heard from its first sample, and again whenever it differs from
// what the engine took (an edit, a LiveMics made again, a device start). Unlike part effects, autotune plays in Show mode.

#include <algorithm>

#include "app/AudioHost.h"
#include "app/Session.h"
#include "model/DocumentsJson.h"
#include "model/JsonObject.h"
#include "model/Mics.h"
#include "model/Routing.h"
#include "model/Units.h"

namespace sqlive::app {

// The engine keeps no model headers, so its own count of mics is checked against the model's here, where both are seen.
static_assert(engine::kMaxMics == model::kMaxMics);

namespace {

const model::InputDoc* inputIn(const model::RigDoc& rig, const juce::String& roleId) {
    const auto it = std::find_if(rig.inputs.begin(), rig.inputs.end(), [&](const model::InputDoc& i) { return i.roleId == roleId; });
    return it != rig.inputs.end() ? &*it : nullptr;
}

const model::MicRoleDoc* micRoleIn(const model::BandDoc& band, const juce::String& roleId) {
    const auto it = std::find_if(band.micRoles.begin(), band.micRoles.end(), [&](const model::MicRoleDoc& m) { return m.id == roleId; });
    return it != band.micRoles.end() ? &*it : nullptr;
}

// The mic's autotune in the song, when it is switched on there.
const model::AutotuneDoc* tuneOn(const model::SongDoc* song, const juce::String& roleId) {
    if (song == nullptr) return nullptr;
    const auto it = song->autotune.find(roleId);
    return it != song->autotune.end() && it->second.on ? &it->second : nullptr;
}

bool sameTunes(const std::shared_ptr<const engine::SongTunes>& a, const std::shared_ptr<const engine::SongTunes>& b) {
    if (a == nullptr || b == nullptr) return a == b;
    return a->byMic == b->byMic;
}

}  // namespace

// ---- The documents -----------------------------------------------------------------------------------------------------

std::vector<MicNow> Session::mics() const {
    std::vector<MicNow> list;
    const auto rig = rigAsHeard();                               // the levels as heard, tonight's included
    const auto* song = model_.song(playing_.active() ? playing_.songId : songIdOf(next_entry_id_));
    for (const auto& input : rig.inputs) {
        MicNow mic;
        mic.roleId = input.roleId;
        if (const auto* role = micRoleIn(model_.band(), input.roleId)) {
            mic.name = role->name;
            mic.colour = role->colour;
        }
        mic.channel = input.channel;
        mic.gainDb = input.gainDb;
        mic.levelDb = input.levelDb;
        mic.muted = mic_muted_.count(input.roleId) > 0;
        mic.tuneOffTonight = tuneOffTonight(input.roleId);
        mic.hasTune = tuneOn(song, input.roleId) != nullptr;
        mic.delaySamples = model::micDelaySamples(model_, input.roleId, engine_.sampleRate());
        list.push_back(std::move(mic));
    }
    return list;
}

bool Session::runMics(const juce::String& command, juce::var params, const juce::String& words, const juce::String& gestureId) {
    if (mode_ == Mode::Show) return false;                       // Show mode never changes the band folder
    return commands_.run(command, params, gestureId, words).ok;
}

bool Session::addMic(const juce::String& existingRoleIdOrEmpty, const juce::String& newName) {
    if (mode_ == Mode::Show) return false;
    const auto* rig = model_.rig(rig_id_);
    if (rig == nullptr || (int) rig->inputs.size() >= model::kMaxMics) return false;
    int channel = 1;                                             // the lowest input no other mic of the rig comes in on
    while (std::any_of(rig->inputs.begin(), rig->inputs.end(), [&](const model::InputDoc& i) { return i.channel == channel; }))
        ++channel;
    // The role (when new) and the input under one key: one undo step.
    const auto key = juce::Uuid().toString();
    auto roleId = existingRoleIdOrEmpty;
    if (roleId.isEmpty()) {
        const auto made = commands_.run("micRole.add", model::jsonObject({{"name", newName}}), key, "add mic");
        if (!made.ok) return false;
        roleId = made.value.toString();
    }
    if (commands_.run("input.add", model::jsonObject({{"rigId", rig_id_}, {"roleId", roleId}, {"channel", channel}}), key, "add mic").ok)
        return true;
    if (existingRoleIdOrEmpty.isEmpty()) {                      // the role made for it goes too, never to be redone
        commands_.undo();
        commands_.clearRedo();
    }
    return false;
}

bool Session::removeMic(const juce::String& roleId) {
    return runMics("input.remove", model::jsonObject({{"rigId", rig_id_}, {"roleId", roleId}}), "remove mic");
}

void Session::setMicInput(const juce::String& roleId, int channel) {
    const auto* role = micRoleIn(model_.band(), roleId);
    runMics("input.set", model::jsonObject({{"rigId", rig_id_}, {"roleId", roleId}, {"channel", channel}}),
            role != nullptr ? "input of " + role->name : juce::String());
}

void Session::setMicGain(const juce::String& roleId, float db, const juce::String& gestureId) {
    const auto* role = micRoleIn(model_.band(), roleId);
    runMics("input.set", model::jsonObject({{"rigId", rig_id_}, {"roleId", roleId}, {"gainDb", db}}),
            role != nullptr ? "gain of " + role->name : juce::String(), gestureId);
}

// ---- Mute and "autotune off" -------------------------------------------------------------------------------------------

void Session::setMute(const LevelTarget& target, bool mute) {
    if (target.kind == LevelTarget::Kind::Part) {
        setMute(target.songId, target.partId, mute);
        return;
    }
    if (target.kind != LevelTarget::Kind::Mic) return;
    if (mute) mic_muted_.insert(target.roleId);
    else mic_muted_.erase(target.roleId);
    refreshMics();
    // In Show mode it is one of tonight's changes, as a part's mute is: the show's memory mutes it again after a restart
    // (tonight only, never the band folder).
    if (mode_ == Mode::Show && tonight_.hasMicMute(target.roleId) != mute) {
        tonight_.setMicMute(target.roleId, mute);
        tonightChanged();
        return;
    }
    changed();
}

bool Session::muted(const LevelTarget& target) const {
    if (target.kind == LevelTarget::Kind::Part) return muted(target.songId, target.partId);
    return target.kind == LevelTarget::Kind::Mic && mic_muted_.count(target.roleId) > 0;
}

void Session::setTuneOffTonight(const juce::String& roleId, bool off) {
    if (mode_ != Mode::Show) return;                             // a show's switch
    if (off) tune_off_.insert(roleId);
    else tune_off_.erase(roleId);
    refreshMics();
    changed();
}

bool Session::tuneOffTonight(const juce::String& roleId) const { return mode_ == Mode::Show && tune_off_.count(roleId) > 0; }

void Session::micsShowChanged() {
    if (mode_ == Mode::Show) {                                   // nothing held here could be let go of during the show
        tune_open_.clear();
        mic_held_.clear();
    } else {
        tune_off_.clear();                                       // tonight's only
    }
}

// ---- Autotune ----------------------------------------------------------------------------------------------------------

namespace {

juce::String tuneWords(const model::BandDoc& band, const juce::String& verb, const juce::String& roleId,
                       const juce::String& after = {}) {
    const auto* role = micRoleIn(band, roleId);
    if (role == nullptr) return {};
    return (verb.isEmpty() ? juce::String() : verb + " ") + "Autotune on " + role->name + after;
}

}  // namespace

std::optional<model::AutotuneDoc> Session::autotune(const juce::String& songId, const juce::String& roleId) const {
    const auto* song = model_.song(songId);
    if (song == nullptr) return std::nullopt;
    const auto it = song->autotune.find(roleId);
    return it != song->autotune.end() ? std::optional<model::AutotuneDoc>(it->second) : std::nullopt;
}

bool Session::addAutotune(const juce::String& songId, const juce::String& roleId) {
    auto params = model::jsonObject({{"songId", songId}, {"micRoleId", roleId}});
    // From the song whose autotune for this mic was edited last here, with this song's own key and scale.
    if (const auto last = tune_last_song_.find(roleId); last != tune_last_song_.end() && last->second != songId)
        params.getDynamicObject()->setProperty("from", last->second);
    if (!runMics("autotune.add", params, tuneWords(model_.band(), "add", roleId))) return false;
    tune_last_song_[roleId] = songId;
    return true;
}

bool Session::removeAutotune(const juce::String& songId, const juce::String& roleId) {
    return runMics("autotune.remove", model::jsonObject({{"songId", songId}, {"micRoleId", roleId}}),
                   tuneWords(model_.band(), "remove", roleId));
}

void Session::setAutotune(const juce::String& songId, const juce::String& roleId, const model::AutotuneDoc& doc,
                          const juce::String& gestureId) {
    if (runMics("autotune.set", model::jsonObject({{"songId", songId}, {"micRoleId", roleId}, {"autotune", model::toVar(doc)}}),
                tuneWords(model_.band(), {}, roleId), gestureId))
        tune_last_song_[roleId] = songId;
}

bool Session::switchAutotune(const juce::String& songId, const juce::String& roleId, bool on) {
    auto doc = autotune(songId, roleId);
    if (!doc.has_value()) return false;
    doc->on = on;
    if (!runMics("autotune.set", model::jsonObject({{"songId", songId}, {"micRoleId", roleId}, {"autotune", model::toVar(*doc)}}),
                 tuneWords(model_.band(), on ? "switch on" : "switch off", roleId)))
        return false;
    tune_last_song_[roleId] = songId;
    return true;
}

bool Session::applyAutotuneToAll(const juce::String& songId, const juce::String& roleId) {
    return runMics("autotune.applyToAll", model::jsonObject({{"songId", songId}, {"micRoleId", roleId}}),
                   tuneWords(model_.band(), "apply", roleId, " to every song"));
}

void Session::holdTuneOpen(const juce::String& roleId, bool open) {
    if (open && mode_ != Mode::Edit) return;                     // Edit mode's page only
    if (open) tune_open_.insert(roleId);
    else tune_open_.erase(roleId);
    refreshMics();
}

tune::TuneReading Session::tuneReading(const juce::String& roleId) const {
    const int mic = micIndex(roleId);
    return mic >= 0 && live_mics_ != nullptr ? live_mics_->reading(mic) : tune::TuneReading{};
}

int Session::readTuneHistory(const juce::String& roleId, std::uint64_t& position, tune::TuneReading* out, int max) {
    const int mic = micIndex(roleId);
    return mic >= 0 && live_mics_ != nullptr ? live_mics_->readHistory(mic, position, out, max) : 0;
}

// ---- The device's numbers ----------------------------------------------------------------------------------------------

void Session::attachAudioHost(const AudioHost* host) { host_ = host; }

int Session::deviceRoundTripSamples(int bufferSize, int inputLatency, int outputLatency) noexcept {
    // Each way, the driver's latency already holds its buffer (see Session.h): never add the buffers on top.
    return std::max(inputLatency, bufferSize) + std::max(outputLatency, bufferSize);
}

double Session::micToEarsMs() const {
    const auto* rig = model_.rig(rig_id_);
    const double rate = engine_.sampleRate();
    if (rig == nullptr || rig->inputs.empty() || rate <= 0.0) return 0.0;
    if (host_ != nullptr && !host_->isOpen()) return 0.0;        // no device: nothing to say
    const int buffer = host_ != nullptr ? host_->bufferSize() : engine_.maxBlockFrames();
    const int samples = host_ != nullptr ? deviceRoundTripSamples(buffer, host_->inputLatencySamples(), host_->outputLatencySamples())
                                   : deviceRoundTripSamples(buffer, 0, 0);
    int delay = 0;
    for (const auto& input : rig->inputs) delay = std::max(delay, model::micDelaySamples(model_, input.roleId, rate));
    // The mic skips the outputs' alignment delay: only the chain of the output it goes through holds it back.
    int chain = 0;
    for (const auto& out : rig->outputs) {
        const bool getsMic = std::any_of(rig->inputs.begin(), rig->inputs.end(),
                                         [&](const model::InputDoc& in) { return out.mix.count(in.roleId) > 0; });
        if (!getsMic) continue;
        if (const auto playing = live_effects_.playingOutput(out.id); playing.chain != nullptr)
            chain = std::max(chain, playing.chain->latencySamples());
    }
    return 1000.0 * (samples + delay + chain) / rate;
}

double Session::audioLoad() const { return host_ != nullptr ? host_->audioLoad() : 0.0; }
int Session::dropouts() const { return host_ != nullptr ? host_->dropouts() : 0; }

// ---- What plays --------------------------------------------------------------------------------------------------------

int Session::micIndex(const juce::String& roleId) const {
    for (std::size_t i = 0; i < mic_shapes_.size(); ++i)
        if (mic_shapes_[i].roleId == roleId) return (int) i;
    return -1;
}

std::shared_ptr<const engine::SongTunes> Session::tunesOf(const juce::String& songId) const {
    const auto* song = model_.song(songId);
    if (song == nullptr || mic_shapes_.empty()) return nullptr;
    auto tunes = std::make_shared<engine::SongTunes>();
    bool any = false;
    for (std::size_t i = 0; i < mic_shapes_.size(); ++i)
        if (const auto* doc = tuneOn(song, mic_shapes_[i].roleId)) {
            tunes->byMic[i] = model::settingsOf(*doc);
            any = true;
        }
    return any ? tunes : nullptr;
}

void Session::micsDeviceStarted() {
    // Engine::prepare dropped the mics and every song's tunes: made again at the engine's rate by the next refreshMics.
    mics_fresh_ = true;
    mics_unsent_ = false;
    tunes_sent_.clear();
}

void Session::refreshMics() {
    static const model::RigDoc none;
    const auto* found = model_.rig(rig_id_);
    const auto& rig = found != nullptr ? *found : none;
    const double rate = engine_.sampleRate();
    const int block = std::max(1, engine_.maxBlockFrames());
    const auto band = bandAsHeard();                             // the mix's rows, as refreshMix builds them
    std::vector<MicShape> shapes;
    for (const auto& input : rig.inputs) {
        if ((int) shapes.size() >= engine::kMaxMics) break;
        shapes.push_back({input.roleId, model::roleIndex(band, input.roleId), input.channel,
                          model::micDelaySamples(model_, input.roleId, rate)});
    }
    const bool reshape = mics_fresh_ || shapes != mic_shapes_;
    mics_fresh_ = false;
    if (live_effects_.updateMics(rig, rate, block, reshape)) {
        const bool had = live_mics_ != nullptr;
        mic_shapes_ = std::move(shapes);
        page_sent_.assign(mic_shapes_.size(), std::nullopt);
        live_mics_ = nullptr;
        if (!mic_shapes_.empty()) {
            std::vector<engine::LiveMics::Mic> list;
            for (const auto& shape : mic_shapes_) {
                const auto* input = inputIn(rig, shape.roleId);
                list.push_back({std::max(0, shape.channel - 1), shape.role, model::dbToGain(input != nullptr ? input->gainDb : 0.0f),
                                live_effects_.micChain(shape.roleId), shape.delaySamples});
            }
            live_mics_ = engine::LiveMics::make(std::move(list), rate, block);
            ++mics_built_;
        }
        mics_unsent_ = mics_unsent_ || had || live_mics_ != nullptr;   // a rig with no mics sends nothing
        tunes_sent_.clear();                                     // the mics' places may have moved: every song's tunes again
    }

    if (live_mics_ != nullptr) {
        const auto heard = rigAsHeard();
        const auto* focus = mode_ == Mode::Edit ? model_.song(edit_focus_) : nullptr;
        for (std::size_t i = 0; i < mic_shapes_.size(); ++i) {
            const int mic = (int) i;
            const auto& id = mic_shapes_[i].roleId;
            const auto* input = inputIn(heard, id);
            live_mics_->setGain(mic, model::dbToGain(input != nullptr ? input->gainDb : 0.0f));
            live_mics_->setLevel(mic, model::dbToGain(input != nullptr ? input->levelDb : 0.0f));
            live_mics_->setMuted(mic, mic_muted_.count(id) > 0);
            live_mics_->setTuneOff(mic, tuneOffTonight(id));
            live_mics_->setHeldDry(mic, mic_held_.count(id) > 0);
            // The autotune page held open: the settings of the song open in the Edit page, while stopped.
            const auto* page = tune_open_.count(id) > 0 ? tuneOn(focus, id) : nullptr;
            if (page != nullptr) {
                const auto settings = model::settingsOf(*page);
                if (page_sent_[i] != settings) live_mics_->setTuneSettings(mic, settings);
                page_sent_[i] = settings;
            }
            live_mics_->setTuneWhileStopped(mic, page != nullptr);
        }
    }
    resendMics();
}

void Session::cueTunes(std::uint64_t serial, const Prepared& prepared) {
    sendTunes(serial, prepared.doc.id);                          // a full queue: resendMics sends it on the next tick
}

bool Session::sendTunes(std::uint64_t serial, const juce::String& songId) {
    auto wanted = tunesOf(songId);
    if (const auto sent = tunes_sent_.find(serial); sent != tunes_sent_.end() && sameTunes(sent->second, wanted)) return true;
    if (!engine_.setSongTunes(serial, wanted)) return false;
    tunes_sent_[serial] = std::move(wanted);
    return true;
}

void Session::resendMics() {
    if (mics_unsent_ && engine_.setLiveMics(live_mics_)) mics_unsent_ = false;
    for (auto it = tunes_sent_.begin(); it != tunes_sent_.end();)   // only the songs the engine holds keep theirs
        it = it->first == playing_.serial || it->first == cue_.serial ? std::next(it) : tunes_sent_.erase(it);
    if (playing_.active()) sendTunes(playing_.serial, playing_.songId);
    if (cue_.serial != 0 && cue_.prepared != nullptr) sendTunes(cue_.serial, cue_.prepared->doc.id);
}

}  // namespace sqlive::app
