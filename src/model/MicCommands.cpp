#include "model/MicCommands.h"

#include "engine/MixSetup.h"
#include "model/CommandParams.h"
#include "model/Defaults.h"
#include "model/DocumentsJson.h"
#include "model/Mics.h"

namespace sqlive::model {

namespace {

using juce::String;
using namespace commands;

MicRoleDoc& micOf(BandModel& m, const String& id) {
    return found(findIn(m.editBand().micRoles, [&](const MicRoleDoc& r) { return r.id == id; }), "mic");
}

InputDoc& inputOf(RigDoc& rig, const String& roleId) {
    return found(findIn(rig.inputs, [&](const InputDoc& i) { return i.roleId == roleId; }), "mic input");
}

// A name is unique among every role of the band, part roles and mics alike.
void checkName(const BandModel& m, const String& name, const String& exceptId) {
    nonEmpty(name, "A role needs a name.");
    for (auto& r : m.band().roles)
        if (r.name.equalsIgnoreCase(name)) refuse("There is already a role called " + name + ".");
    for (auto& r : m.band().micRoles)
        if (r.id != exceptId && r.name.equalsIgnoreCase(name)) refuse("There is already a role called " + name + ".");
}

AutotuneDoc& tuneOf(SongDoc& song, const String& micRoleId) {
    auto it = song.autotune.find(micRoleId);
    if (it == song.autotune.end()) refuse("That autotune no longer exists.");
    return it->second;
}

// Every control but the song's own key, scale and notes.
void copyControls(const AutotuneDoc& from, AutotuneDoc& to) {
    to.on = from.on; to.speedMs = from.speedMs; to.humanize = from.humanize; to.toleranceCents = from.toleranceCents;
    to.vibrato = from.vibrato; to.voice = from.voice; to.formant = from.formant;
}

}  // namespace

void registerMicCommands(CommandLayer& layer) {
    auto add = [&layer](const char* name, auto fn) { addCommand(layer, name, fn); };

    add("micRole.add", [](BandModel& m, const Params& p) {
        const auto& band = m.band();
        if (band.roles.size() + band.micRoles.size() >= (size_t) engine::kMaxRoles)
            refuse("A band can have up to " + String(engine::kMaxRoles) + " roles.");
        if (band.micRoles.size() >= (size_t) kMaxMics) refuse("A band can have up to " + String(kMaxMics) + " mics.");
        const auto name = p.text("name");
        checkName(m, name, {});
        auto& mics = m.editBand().micRoles;
        MicRoleDoc mic; mic.id = newId(); mic.name = name; mic.colour = roleColour((int) (band.roles.size() + mics.size()));
        mics.push_back(mic);
        return CommandResult::success(mic.id);
    });
    add("micRole.set", [](BandModel& m, const Params& p) {
        auto& mic = micOf(m, p.id("roleId"));
        if (p.given("name")) { const auto name = p.text("name"); checkName(m, name, mic.id); mic.name = name; }
        if (p.given("colour")) mic.colour = parseColour(p.text("colour"));
        return CommandResult::success();
    });
    add("micRole.remove", [](BandModel& m, const Params& p) {
        const auto id = micOf(m, p.id("roleId")).id;
        eraseIf(m.editBand().micRoles, [&](const MicRoleDoc& r) { return r.id == id; });
        for (auto& rigId : m.rigIds()) {
            auto& rig = *m.editRig(rigId);
            eraseIf(rig.inputs, [&](const InputDoc& i) { return i.roleId == id; });
            for (auto& out : rig.outputs) { out.mix.erase(id); out.pan.erase(id); }
        }
        for (auto& songId : m.songIds()) m.editSong(songId)->autotune.erase(id);
        return CommandResult::success();
    });

    add("input.add", [](BandModel& m, const Params& p) {
        auto& rig = rigOf(m, p);
        const auto& mic = micOf(m, p.id("roleId"));
        const int channel = p.whole("channel", 1, 1024);
        if (rig.inputs.size() >= (size_t) kMaxMics) refuse("A rig can have up to " + String(kMaxMics) + " mic inputs.");
        if (findIn(rig.inputs, [&](const InputDoc& i) { return i.roleId == mic.id; }) != nullptr)
            refuse(mic.name + " already has an input in this rig.");
        InputDoc input; input.roleId = mic.id; input.channel = channel;
        rig.inputs.push_back(std::move(input));
        return CommandResult::success();
    });
    add("input.set", [](BandModel& m, const Params& p) {
        auto& input = inputOf(rigOf(m, p), p.id("roleId"));
        if (p.given("channel")) input.channel = p.whole("channel", 1, 1024);
        if (p.given("gainDb")) input.gainDb = (float) p.number("gainDb", -24.0, 24.0);
        if (p.given("levelDb")) input.levelDb = p.db("levelDb");
        return CommandResult::success();
    });
    add("input.remove", [](BandModel& m, const Params& p) {
        auto& rig = rigOf(m, p);
        const auto id = inputOf(rig, p.id("roleId")).roleId;
        eraseIf(rig.inputs, [&](const InputDoc& i) { return i.roleId == id; });
        return CommandResult::success();
    });

    add("autotune.add", [](BandModel& m, const Params& p) {
        auto& song = songOf(m, p);
        const auto& mic = micOf(m, p.id("micRoleId"));
        if (song.autotune.count(mic.id) > 0) refuse("That song already has autotune for " + mic.name + ".");
        auto doc = defaultAutotune(song);
        if (p.given("from"))
            if (const auto* source = m.song(p.id("from")))
                if (const auto it = source->autotune.find(mic.id); it != source->autotune.end()) copyControls(it->second, doc);
        song.autotune[mic.id] = std::move(doc);
        return CommandResult::success();
    });
    add("autotune.set", [](BandModel& m, const Params& p) {
        auto& song = songOf(m, p);
        auto& tune = tuneOf(song, p.id("micRoleId"));
        AutotuneDoc next; ParseNotes notes;
        if (! fromVar(p.raw("autotune"), next, notes)) refuse("An autotune needs its settings.");
        tune = std::move(next);
        return CommandResult::success();
    });
    add("autotune.remove", [](BandModel& m, const Params& p) {
        auto& song = songOf(m, p);
        const auto id = p.id("micRoleId");
        tuneOf(song, id);
        song.autotune.erase(id);
        return CommandResult::success();
    });
    add("autotune.applyToAll", [](BandModel& m, const Params& p) {
        const auto id = p.id("micRoleId");
        const AutotuneDoc source = tuneOf(songOf(m, p), id);
        for (auto& songId : m.songIds())
            if (auto* other = m.editSong(songId))
                if (auto it = other->autotune.find(id); it != other->autotune.end()) copyControls(source, it->second);
        return CommandResult::success();
    });
}

}  // namespace sqlive::model
