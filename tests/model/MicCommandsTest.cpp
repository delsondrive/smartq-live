#include <catch2/catch_test_macros.hpp>

#include "engine/OutputEffects.h"
#include "model/BandFolder.h"
#include "model/CoreCommands.h"
#include "model/DocumentsJson.h"
#include "model/EffectCommands.h"
#include "model/Effects.h"
#include "model/MicCommands.h"
#include "model/Mics.h"
#include "model/Routing.h"
#include "model/SnapshotChanges.h"
#include "tests/support/Params.h"
#include "tests/support/TempDir.h"

using namespace sqlive::model;
using sqlive::test::params;

namespace {

struct Fixture {
    sqlive::test::TempDir dir;
    BandModel model;
    CommandLayer commands{model};
    juce::String songId, secondSongId, outputId;

    Fixture() {
        auto root = dir.dir().getChildFile("Band");
        BandFolder::create(root, "Band");
        BandFolder folder(root);
        folder.load(model);
        registerCoreCommands(commands);
        registerEffectCommands(commands);
        registerMicCommands(commands);
        songId = addSong("One", "E minor");
        secondSongId = addSong("Two", "");
        outputId = rig().outputs[0].id;
    }
    juce::String addSong(const juce::String& title, const juce::String& key) {
        SongDoc s; s.id = newId(); s.title = title; s.key = key;
        REQUIRE(commands.run("song.add", params({{"song", toVar(s)}})).ok);
        return s.id;
    }
    CommandResult run(const char* name, const juce::var& p) { return commands.run(name, p); }
    juce::String rigId() const { return model.rigIds()[0]; }
    const RigDoc& rig() const { return *model.rig(rigId()); }
    const BandDoc& band() const { return model.band(); }
    juce::String addMic(const char* name) {
        auto r = run("micRole.add", params({{"name", name}}));
        REQUIRE(r.ok);
        return r.value.toString();
    }
    juce::String addInput(const juce::String& mic, int channel) {
        REQUIRE(run("input.add", params({{"rigId", rigId()}, {"roleId", mic}, {"channel", channel}})).ok);
        return mic;
    }
    juce::var onMic(const juce::String& mic, std::initializer_list<std::pair<const char*, juce::var>> more = {}) const {
        auto p = params({{"rigId", rigId()}, {"micRoleId", mic}});
        for (auto& m : more) p.getDynamicObject()->setProperty(juce::Identifier(m.first), m.second);
        return p;
    }
    juce::var tune(const juce::String& song, const juce::String& mic, std::initializer_list<std::pair<const char*, juce::var>> more = {}) const {
        auto p = params({{"songId", song}, {"micRoleId", mic}});
        for (auto& m : more) p.getDynamicObject()->setProperty(juce::Identifier(m.first), m.second);
        return p;
    }
    const std::vector<EffectDoc>& micChain() const { return rig().inputs.at(0).effects; }
};

juce::String refusal(const CommandResult& r) { REQUIRE_FALSE(r.ok); return r.message; }

}  // namespace

TEST_CASE("mic roles are added, renamed and removed", "[model][mics]") {
    Fixture f;
    const auto lead = f.addMic("Lead vox");
    REQUIRE(f.band().micRoles.size() == 1);
    CHECK(f.band().micRoles[0].name == "Lead vox");
    CHECK(refusal(f.run("micRole.add", params({{"name", "lead VOX"}}))) == "There is already a role called lead VOX.");
    CHECK(refusal(f.run("micRole.add", params({{"name", f.band().roles[0].name}}))).startsWith("There is already a role called"));
    CHECK(refusal(f.run("micRole.add", params({{"name", ""}}))) == "A role needs a name.");

    CHECK(f.run("micRole.set", params({{"roleId", lead}, {"name", "Singer"}, {"colour", "ff9a68"}})).ok);
    CHECK(f.band().micRoles[0].name == "Singer");
    CHECK(f.band().micRoles[0].colour == juce::Colour(0xffff9a68));
    CHECK_FALSE(f.run("micRole.set", params({{"roleId", lead}, {"colour", "nope"}})).ok);
    CHECK(refusal(f.run("micRole.set", params({{"roleId", "gone"}, {"name", "x"}}))) == "That mic no longer exists.");

    f.addMic("BV 1"); f.addMic("BV 2"); f.addMic("BV 3");
    CHECK(refusal(f.run("micRole.add", params({{"name", "BV 4"}}))) == "A band can have up to 4 mics.");
    CHECK(f.band().micRoles.size() == 4);
}

TEST_CASE("a band's roles and mics together stay within the most roles", "[model][mics]") {
    Fixture f;
    while ((int) f.band().roles.size() < sqlive::engine::kMaxRoles)
        REQUIRE(f.run("role.add", params({{"name", "R" + juce::String((int) f.band().roles.size())}})).ok);
    const auto message = refusal(f.run("micRole.add", params({{"name", "Lead"}})));
    CHECK(message == "A band can have up to " + juce::String(sqlive::engine::kMaxRoles) + " roles.");
}

TEST_CASE("micRole.remove cleans the rigs, mixes and songs", "[model][mics]") {
    Fixture f;
    const auto lead = f.addMic("Lead vox"), bv = f.addMic("BV 1");
    f.addInput(lead, 1); f.addInput(bv, 2);
    REQUIRE(f.run("mix.setLevel", params({{"rigId", f.rigId()}, {"outputId", f.outputId}, {"roleId", lead}, {"db", -3.0}})).ok);
    REQUIRE(f.run("mix.setPan", params({{"rigId", f.rigId()}, {"outputId", f.outputId}, {"roleId", lead}, {"pan", 20}})).ok);
    REQUIRE(f.run("autotune.add", f.tune(f.songId, lead)).ok);
    REQUIRE(f.run("autotune.add", f.tune(f.songId, bv)).ok);

    REQUIRE(f.run("micRole.remove", params({{"roleId", lead}})).ok);
    CHECK(f.band().micRoles.size() == 1);
    REQUIRE(f.rig().inputs.size() == 1);
    CHECK(f.rig().inputs[0].roleId == bv);
    CHECK(f.rig().outputs[0].mix.count(lead) == 0);
    CHECK(f.rig().outputs[0].pan.count(lead) == 0);
    CHECK(f.model.song(f.songId)->autotune.count(lead) == 0);
    CHECK(f.model.song(f.songId)->autotune.count(bv) == 1);
    CHECK(refusal(f.run("micRole.remove", params({{"roleId", lead}}))) == "That mic no longer exists.");
}

TEST_CASE("input.add, set and remove", "[model][mics]") {
    Fixture f;
    const auto lead = f.addMic("Lead vox");
    CHECK(refusal(f.run("input.add", params({{"rigId", f.rigId()}, {"roleId", "gone"}, {"channel", 1}}))) == "That mic no longer exists.");
    f.addInput(lead, 3);
    CHECK(f.rig().inputs[0].channel == 3);
    CHECK(refusal(f.run("input.add", params({{"rigId", f.rigId()}, {"roleId", lead}, {"channel", 4}}))) == "Lead vox already has an input in this rig.");

    CHECK(f.run("input.set", params({{"rigId", f.rigId()}, {"roleId", lead}, {"channel", 5}, {"gainDb", 40}, {"levelDb", -2.0}})).ok);
    CHECK(f.rig().inputs[0].channel == 5);
    CHECK(f.rig().inputs[0].gainDb == 24.0f);
    CHECK(f.rig().inputs[0].levelDb == -2.0f);
    CHECK(refusal(f.run("input.set", params({{"rigId", f.rigId()}, {"roleId", "gone"}, {"channel", 5}}))) == "That mic input no longer exists.");

    f.addInput(f.addMic("BV 1"), 2); f.addInput(f.addMic("BV 2"), 3); f.addInput(f.addMic("BV 3"), 4);
    CHECK(f.rig().inputs.size() == 4);
    // a fifth input is refused by the rig's own limit; the band holds no fifth mic, so a second rig's role is used again
    CHECK(refusal(f.run("input.add", params({{"rigId", f.rigId()}, {"roleId", f.band().micRoles[0].id}, {"channel", 9}}))).isNotEmpty());

    REQUIRE(f.run("autotune.add", f.tune(f.songId, lead)).ok);
    REQUIRE(f.run("input.remove", params({{"rigId", f.rigId()}, {"roleId", lead}})).ok);
    CHECK(f.rig().inputs.size() == 3);
    CHECK(f.band().micRoles.size() == 4);
    CHECK(f.model.song(f.songId)->autotune.count(lead) == 1);
    CHECK(refusal(f.run("input.remove", params({{"rigId", f.rigId()}, {"roleId", lead}}))) == "That mic input no longer exists.");
}

TEST_CASE("a rig holds up to 4 mic inputs", "[model][mics]") {
    Fixture f;
    // Four mics in the band is the limit, so the rig's own limit is met with a hand-made fifth input in a copy.
    for (int i = 0; i < 4; ++i) f.addInput(f.addMic(("M" + juce::String(i)).toRawUTF8()), i + 1);
    f.model.editRig(f.rigId())->inputs.resize(4);
    auto* rig = f.model.editRig(f.rigId());
    auto& bandMics = f.model.editBand().micRoles;
    MicRoleDoc extra; extra.id = "m5"; extra.name = "M5";
    bandMics.push_back(extra);                                      // as a file of a newer version might
    CHECK(refusal(f.run("input.add", params({{"rigId", f.rigId()}, {"roleId", "m5"}, {"channel", 9}}))) == "A rig can have up to 4 mic inputs.");
    CHECK(rig->inputs.size() == 4);
}

TEST_CASE("the effects commands play on a mic's chain", "[model][mics]") {
    Fixture f;
    const auto lead = f.addMic("Lead vox");
    f.addInput(lead, 1);
    for (auto kind : {"gate", "eq", "dynamic", "deess"}) REQUIRE(f.run("effects.add", f.onMic(lead, {{"kind", kind}})).ok);
    CHECK(f.micChain().size() == 4);
    CHECK(refusal(f.run("effects.add", f.onMic(lead, {{"kind", "eq"}}))) == "A chain holds up to 4 effects.");
    CHECK(f.run("effects.remove", f.onMic(lead, {{"index", 0}})).ok);
    CHECK(refusal(f.run("effects.add", f.onMic(lead, {{"kind", "limit"}}))) == "That effect can't go there.");
    CHECK(refusal(f.run("effects.add", f.onMic(lead, {{"kind", "width"}}))) == "That effect can't go there.");
    CHECK(f.run("effects.add", f.onMic(lead, {{"kind", "gate"}, {"at", 0}})).ok);
    CHECK(f.micChain()[0].kind == "gate");
    CHECK(f.run("effects.switch", f.onMic(lead, {{"index", 0}, {"on", false}})).ok);
    CHECK_FALSE(f.micChain()[0].on);
    CHECK(f.run("effects.move", f.onMic(lead, {{"from", 0}, {"to", 1}})).ok);
    CHECK(f.micChain()[1].kind == "gate");
    CHECK(refusal(f.run("effects.add", f.onMic("gone", {{"kind", "gate"}}))) == "That mic input no longer exists.");

    // a Gate goes on a mic only
    f.run("effects.remove", f.onMic(lead, {{"index", 0}}));
    auto part = params({{"songId", f.songId}, {"partId", "x"}, {"kind", "gate"}});
    CHECK_FALSE(f.run("effects.add", part).ok);
    CHECK(effectKindsFor(EffectPlace::Part, true).contains("gate") == false);
    CHECK(effectKindsFor(EffectPlace::Output, true).contains("gate") == false);
}

TEST_CASE("a mic's chain kinds, names and settings", "[model][mics]") {
    CHECK(effectKindsFor(EffectPlace::Mic, false) == juce::StringArray{"gate", "eq", "dynamic", "deess"});
    CHECK(effectKindsFor(EffectPlace::Mic, true) == juce::StringArray{"gate", "eq", "dynamic", "deess"});
    CHECK(effectName("gate") == "Gate");
    const auto gate = defaultEffect("gate");
    CHECK(gate.kind == "gate");
    CHECK(whyEffectCantBeAdded({}, EffectPlace::Mic, false, "gate").isEmpty());
    CHECK(whyEffectCantBeAdded({}, EffectPlace::Part, true, "gate") == "That effect can't go there.");

    const auto settings = settingsOf(gate, EffectPlace::Mic);
    const auto* g = std::get_if<smartq::dsp::GateSettings>(&settings);
    REQUIRE(g != nullptr);
    CHECK(*g == smartq::dsp::GateSettings{});
    auto loud = gate; loud.values.set("threshold", 12.0); loud.values.set("hold", 9000.0); loud.on = false;
    const auto held = std::get<smartq::dsp::GateSettings>(settingsOf(loud, EffectPlace::Mic));
    CHECK(held.thresholdDb == 0.0);
    CHECK(held.holdMs == 500.0);
    CHECK(held.bypassed);
    CHECK(withSettings(gate, settings) == gate);

    auto dynamic = defaultEffect("dynamic");
    dynamic.values.set("lookahead", 8.0);
    CHECK(std::get<smartq::dsp::DynamicSettings>(settingsOf(dynamic, EffectPlace::Mic)).lookaheadMs == 0.0);
    CHECK(chainOf({gate, defaultEffect("eq")}, EffectPlace::Mic, false).size() == 2);
    CHECK(chainOf({gate, defaultEffect("eq")}, EffectPlace::Part, false).size() == 1);   // a part has no Gate: left out
    CHECK(chainOf({defaultEffect("limit")}, EffectPlace::Mic, false).empty());
}

TEST_CASE("autotune commands", "[model][mics]") {
    Fixture f;
    const auto lead = f.addMic("Lead vox");
    CHECK(refusal(f.run("autotune.add", f.tune(f.songId, "gone"))) == "That mic no longer exists.");
    REQUIRE(f.run("autotune.add", f.tune(f.songId, lead)).ok);
    const auto& tune = f.model.song(f.songId)->autotune.at(lead);
    CHECK(tune.key == 4);                                           // E minor
    CHECK(tune.scale == TuneScale::Minor);
    CHECK(refusal(f.run("autotune.add", f.tune(f.songId, lead))) == "That song already has autotune for Lead vox.");

    auto next = tune;
    next.speedMs = 80.0; next.voice = TuneVoice::Low; next.key = 9;
    CHECK(f.run("autotune.set", f.tune(f.songId, lead, {{"autotune", toVar(next)}})).ok);
    CHECK(f.model.song(f.songId)->autotune.at(lead).speedMs == 80.0);
    CHECK(f.model.song(f.songId)->autotune.at(lead).voice == TuneVoice::Low);
    CHECK_FALSE(f.run("autotune.set", f.tune(f.songId, lead, {{"autotune", 5}})).ok);
    CHECK(refusal(f.run("autotune.set", f.tune(f.secondSongId, lead, {{"autotune", toVar(next)}}))) == "That autotune no longer exists.");

    // another song copies what a song has, but not its key, scale or notes
    REQUIRE(f.run("autotune.add", f.tune(f.secondSongId, lead, {{"from", f.songId}})).ok);
    const auto& copy = f.model.song(f.secondSongId)->autotune.at(lead);
    CHECK(copy.speedMs == 80.0);
    CHECK(copy.voice == TuneVoice::Low);
    CHECK(copy.key == 0);
    CHECK(copy.scale == TuneScale::Chromatic);
    CHECK(f.run("autotune.remove", f.tune(f.secondSongId, lead)).ok);
    CHECK(refusal(f.run("autotune.remove", f.tune(f.secondSongId, lead))) == "That autotune no longer exists.");
    CHECK(f.run("autotune.add", f.tune(f.secondSongId, lead, {{"from", "no such song"}})).ok);   // none to copy: the defaults
    CHECK(f.model.song(f.secondSongId)->autotune.at(lead).speedMs == 20.0);
}

TEST_CASE("autotune.applyToAll keeps each song's key, scale and notes", "[model][mics]") {
    Fixture f;
    const auto lead = f.addMic("Lead vox");
    const auto third = f.addSong("Three", "G");
    const auto fourth = f.addSong("Four", "A");                     // no autotune: left alone
    REQUIRE(f.run("autotune.add", f.tune(f.songId, lead)).ok);
    REQUIRE(f.run("autotune.add", f.tune(f.secondSongId, lead)).ok);
    REQUIRE(f.run("autotune.add", f.tune(third, lead)).ok);
    auto source = f.model.song(f.songId)->autotune.at(lead);
    source.speedMs = 120.0; source.humanize = 30.0; source.toleranceCents = 10.0; source.vibrato = 40.0;
    source.voice = TuneVoice::High; source.formant = false; source.on = false;
    REQUIRE(f.run("autotune.set", f.tune(f.songId, lead, {{"autotune", toVar(source)}})).ok);

    REQUIRE(f.run("autotune.applyToAll", f.tune(f.songId, lead)).ok);
    for (const auto& id : {f.secondSongId, third}) {
        const auto& t = f.model.song(id)->autotune.at(lead);
        CHECK(t.speedMs == 120.0); CHECK(t.humanize == 30.0); CHECK(t.toleranceCents == 10.0); CHECK(t.vibrato == 40.0);
        CHECK(t.voice == TuneVoice::High); CHECK_FALSE(t.formant); CHECK_FALSE(t.on);
    }
    CHECK(f.model.song(f.songId)->autotune.at(lead).key == 4);
    CHECK(f.model.song(third)->autotune.at(lead).key == 7);         // G major
    CHECK(f.model.song(third)->autotune.at(lead).scale == TuneScale::Major);
    CHECK(f.model.song(f.secondSongId)->autotune.at(lead).scale == TuneScale::Chromatic);
    CHECK(f.model.song(fourth)->autotune.empty());
    CHECK(refusal(f.run("autotune.applyToAll", f.tune(fourth, lead))) == "That autotune no longer exists.");
}

TEST_CASE("a mic may be mixed to in-ear and PA outputs only", "[model][mics]") {
    Fixture f;
    const auto lead = f.addMic("Lead vox");
    const auto mixTo = [&](const juce::String& output, const juce::var& db) {
        return f.run("mix.setLevel", params({{"rigId", f.rigId()}, {"outputId", output}, {"roleId", lead}, {"db", db}}));
    };
    REQUIRE(mixTo(f.outputId, -4.0).ok);
    CHECK(f.rig().outputs[0].mix.at(lead) == -4.0f);
    CHECK(mixTo(f.outputId, juce::var()).ok);
    CHECK(f.rig().outputs[0].mix.count(lead) == 0);
    REQUIRE(f.run("output.add", params({{"rigId", f.rigId()}, {"name", "TC"}, {"firstChannel", 20}, {"stereo", false}, {"label", "timecode"}})).ok);
    const auto tc = f.rig().outputs.back().id;
    CHECK(refusal(mixTo(tc, -3.0)) == "A timecode output carries timecode only.");
    CHECK(refusal(f.run("mix.setLevel", params({{"rigId", f.rigId()}, {"outputId", f.outputId}, {"roleId", "gone"}, {"db", 0.0}}))) == "That role no longer exists.");
    CHECK(f.run("mix.setPan", params({{"rigId", f.rigId()}, {"outputId", tc}, {"roleId", lead}, {"pan", -30}})).ok);
    CHECK(f.rig().outputs.back().pan.at(lead) == -30);
}

TEST_CASE("rig.duplicate copies the mic inputs", "[model][mics]") {
    Fixture f;
    const auto lead = f.addMic("Lead vox");
    f.addInput(lead, 2);
    REQUIRE(f.run("effects.add", f.onMic(lead, {{"kind", "gate"}})).ok);
    auto copy = f.run("rig.duplicate", params({{"rigId", f.rigId()}, {"name", "Copy"}}));
    REQUIRE(copy.ok);
    const auto* dup = f.model.rig(copy.value.toString());
    REQUIRE(dup != nullptr);
    CHECK(dup->inputs == f.rig().inputs);
    CHECK(dup->inputs[0].effects.size() == 1);
}

TEST_CASE("a limit holds at most 1 ms of lookahead on an output that gets a mic", "[model][mics][fx]") {
    BandDoc band; band.roles = {{"keys", "Keys", RoleKind::Part, {}}}; band.micRoles = {{"lead", "Lead vox", {}, {}}};
    auto limit = defaultEffect("limit");
    limit.values.set("lookahead", 5.0);
    RigDoc rig;
    rig.inputs = {{"lead", 1, 0.0f, 0.0f, {}, {}}};
    rig.outputs = {{"pa", "PA", 1, true, OutputLabel::Foh, 0.0f, {{"keys", 0.0f}}},
                   {"ears", "Ears", 3, false, OutputLabel::Monitor, 0.0f, {{"keys", 0.0f}}}};
    for (auto& o : rig.outputs) o.effects = {limit};
    constexpr double rate = 48000.0;

    auto withoutMic = [&](RigDoc r) {
        const auto mix = buildMixSetup(band, r, 8);
        return buildOutputEffects(r, *mix, rate, 256)->latencySamples();
    };
    const int long5 = withoutMic(rig);
    CHECK(long5 >= 240);                                            // 5 ms at 48 kHz
    auto earsMic = rig;
    earsMic.outputs[1].mix["lead"] = 0.0f;
    CHECK(withoutMic(earsMic) == long5);                            // the PA still plays 5 ms: only the ears' own is cut
    auto both = earsMic;
    both.outputs[0].mix["lead"] = -3.0f;
    const int capped = withoutMic(both);
    CHECK(capped <= 48 + 2);
    CHECK(capped >= 48 - 2);
}

TEST_CASE("snapshots say what changed on mics", "[model][mics][changes]") {
    Fixture f;
    const auto lead = f.addMic("Lead vox");
    f.addInput(lead, 1);
    const auto where = f.rig().name;
    BandModel then = f.model;
    auto has = [](const std::vector<ChangeLine>& lines, const juce::String& w, const juce::String& what) {
        return std::any_of(lines.begin(), lines.end(), [&](const ChangeLine& l) { return l.where == w && l.what == what; });
    };

    REQUIRE(f.run("effects.add", f.onMic(lead, {{"kind", "gate"}})).ok);
    CHECK(has(describeChanges(then, f.model), where, "Lead vox: Gate added"));
    then = f.model;
    REQUIRE(f.run("effects.switch", f.onMic(lead, {{"index", 0}, {"on", false}})).ok);
    CHECK(has(describeChanges(then, f.model), where, "Lead vox: Gate switched off"));
    then = f.model;

    REQUIRE(f.run("input.set", params({{"rigId", f.rigId()}, {"roleId", lead}, {"channel", 4}})).ok);
    CHECK(has(describeChanges(then, f.model), where, "mic inputs changed"));
    then = f.model;
    REQUIRE(f.run("micRole.add", params({{"name", "BV 1"}})).ok);
    CHECK(has(describeChanges(then, f.model), "Band", "mic roles changed"));
    then = f.model;

    const auto title = f.model.song(f.songId)->title;
    REQUIRE(f.run("autotune.add", f.tune(f.songId, lead)).ok);
    CHECK(has(describeChanges(then, f.model), title, "Lead vox: Autotune added"));
    then = f.model;
    auto tune = f.model.song(f.songId)->autotune.at(lead);
    auto set = [&](const AutotuneDoc& t) { REQUIRE(f.run("autotune.set", f.tune(f.songId, lead, {{"autotune", toVar(t)}})).ok); };
    auto changed = [&](auto edit, const juce::String& what) {
        const auto base = f.model;
        auto t = f.model.song(f.songId)->autotune.at(lead);
        edit(t);
        set(t);
        const auto lines = describeChanges(base, f.model);
        CAPTURE(what);
        CHECK(has(lines, title, "Lead vox: Autotune " + what));
        CHECK(lines.size() == 1);
    };
    changed([](AutotuneDoc& t) { t.key = 2; }, "key changed");
    changed([](AutotuneDoc& t) { t.scale = TuneScale::Chromatic; t.key = t.key; }, "scale changed");
    changed([](AutotuneDoc& t) { t.speedMs = 150.0; }, "speed changed");
    changed([](AutotuneDoc& t) { t.humanize = 40.0; }, "humanize changed");
    changed([](AutotuneDoc& t) { t.toleranceCents = 20.0; }, "tolerance changed");
    changed([](AutotuneDoc& t) { t.vibrato = 10.0; }, "vibrato changed");
    changed([](AutotuneDoc& t) { t.voice = TuneVoice::High; }, "voice changed");
    changed([](AutotuneDoc& t) { t.formant = ! t.formant; }, "formant changed");
    changed([](AutotuneDoc& t) { t.on = false; }, "switched off");
    changed([](AutotuneDoc& t) { t.on = true; }, "switched on");
    changed([](AutotuneDoc& t) { t.speedMs = 1.0; t.vibrato = 1.0; }, "changed");

    then = f.model;
    REQUIRE(f.run("autotune.remove", f.tune(f.songId, lead)).ok);
    CHECK(has(describeChanges(then, f.model), title, "Lead vox: Autotune removed"));
}
