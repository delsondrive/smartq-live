#include <catch2/catch_test_macros.hpp>

#include "model/BandModel.h"
#include "model/Documents.h"
#include "model/DocumentsJson.h"
#include "model/Effects.h"
#include "model/Mics.h"
#include "model/Routing.h"
#include "model/Units.h"
#include "tune/PitchShifter.h"

using namespace sqlive::model;
namespace tune = sqlive::tune;

namespace {

BandDoc bandWithMics() {
    BandDoc b; b.id = "b"; b.name = "The Parallels";
    b.roles = {{"keys", "Keys", RoleKind::Part, juce::Colour(0xffff9a68)}, {"click", "Click", RoleKind::Click, juce::Colour(0xfff29a78)}};
    b.micRoles = {{"mic-lead", "Lead", juce::Colour(0xff8ad0a0)}, {"mic-bv", "BV", juce::Colour(0xff7aa8e0)}};
    return b;
}
RigDoc rigWithMics() {
    RigDoc g; g.id = "g"; g.name = "Tour rig";
    g.outputs = {{"o1", "Drummer", 3, true, OutputLabel::Monitor, 0.0f, {{"keys", -3.0f}, {"mic-lead", -2.0f}}}};
    InputDoc a; a.roleId = "mic-lead"; a.channel = 5; a.gainDb = 12.5f; a.levelDb = -4.0f;
    a.effects = {defaultEffect("eq"), defaultEffect("dynamic")};
    InputDoc b; b.roleId = "mic-bv"; b.channel = 6;
    g.inputs = {a, b};
    return g;
}
AutotuneDoc fullTune() {
    AutotuneDoc a; a.on = false; a.key = 6; a.scale = TuneScale::Custom; a.notes = {0, 2, 4, 6, 11};
    a.speedMs = 75.0; a.humanize = 30.0; a.toleranceCents = 12.0; a.vibrato = 40.0; a.voice = TuneVoice::Low; a.formant = false;
    return a;
}
SongDoc songWithTune() {
    SongDoc s; s.id = "s1"; s.title = "Hold The Line"; s.key = "E minor";
    s.autotune["mic-lead"] = fullTune();
    s.autotune["mic-bv"] = AutotuneDoc{};
    return s;
}
// What an older reader does with a key it doesn't know: it keeps the value as it was in the file.
template <typename Doc> juce::String throughOlderReader(const juce::String& text, std::initializer_list<const char*> keys) {
    Doc doc; ParseNotes notes;
    REQUIRE(fromJson(text, doc, notes));
    const auto original = juce::JSON::parse(text);
    // The new reader's fields are gone (the older code has none) and its `extra` holds each as read.
    if constexpr (std::is_same_v<Doc, BandDoc>) doc.micRoles.clear();
    if constexpr (std::is_same_v<Doc, RigDoc>) doc.inputs.clear();
    if constexpr (std::is_same_v<Doc, SongDoc>) doc.autotune.clear();
    for (auto* k : keys) doc.extra.set(juce::Identifier(k), original.getProperty(juce::Identifier(k), {}));
    return toJson(doc);
}
}  // namespace

TEST_CASE("mic roles, inputs and autotune survive a trip through JSON", "[model][mics]") {
    ParseNotes notes;
    const auto band = bandWithMics(); BandDoc band2;
    REQUIRE(fromJson(toJson(band), band2, notes)); CHECK(band2 == band); CHECK(band2.micRoles.size() == 2);
    const auto rig = rigWithMics(); RigDoc rig2;
    REQUIRE(fromJson(toJson(rig), rig2, notes)); CHECK(rig2 == rig); CHECK(rig2.inputs[0].effects.size() == 2);
    const auto song = songWithTune(); SongDoc song2;
    REQUIRE(fromJson(toJson(song), song2, notes)); CHECK(song2 == song);
    CHECK(notes.notes.isEmpty());
}

TEST_CASE("the autotune is written as names and percentages", "[model][mics]") {
    const auto json = juce::JSON::parse(toJson(songWithTune()));
    const auto lead = json.getProperty("autotune", {}).getProperty("mic-lead", {});
    CHECK(lead.getProperty("key", {}).toString() == "F#");
    CHECK(lead.getProperty("scale", {}).toString() == "custom");
    CHECK(lead.getProperty("voice", {}).toString() == "low");
    CHECK(lead.getProperty("notes", {}).size() == 5);
    CHECK(lead.getProperty("notes", {})[1].toString() == "D");
    CHECK((double) lead.getProperty("humanize", {}) == 30.0);
    CHECK((double) lead.getProperty("vibrato", {}) == 40.0);
}

TEST_CASE("documents with none of the new keys are as before", "[model][mics]") {
    ParseNotes notes;
    BandDoc band; RigDoc rig; SongDoc song;
    REQUIRE(fromJson("{\"id\":\"b\"}", band, notes)); CHECK(band.micRoles.empty());
    REQUIRE(fromJson("{\"id\":\"g\"}", rig, notes)); CHECK(rig.inputs.empty());
    REQUIRE(fromJson("{\"id\":\"s\"}", song, notes)); CHECK(song.autotune.empty());
    CHECK(notes.notes.isEmpty());
    CHECK_FALSE(juce::JSON::parse(toJson(band)).hasProperty("micRoles"));
    CHECK_FALSE(juce::JSON::parse(toJson(rig)).hasProperty("inputs"));
    CHECK_FALSE(juce::JSON::parse(toJson(song)).hasProperty("autotune"));
}

TEST_CASE("an autotune with keys missing takes the defaults", "[model][mics]") {
    ParseNotes notes; SongDoc song;
    REQUIRE(fromJson("{\"id\":\"s\",\"autotune\":{\"m\":{}}}", song, notes));
    CHECK(song.autotune.at("m") == AutotuneDoc{});
    const auto& a = song.autotune.at("m");
    CHECK(a.on); CHECK(a.key == 0); CHECK(a.scale == TuneScale::Chromatic); CHECK(a.speedMs == 20.0); CHECK(a.humanize == 0.0);
    CHECK(a.toleranceCents == 0.0); CHECK(a.vibrato == 100.0); CHECK(a.voice == TuneVoice::Mid); CHECK(a.formant);
}

TEST_CASE("a fifth input is dropped with a note", "[model][mics]") {
    RigDoc g; g.id = "g";
    for (int i = 0; i < 5; ++i) { InputDoc d; d.roleId = "m" + juce::String(i); d.channel = i + 1; g.inputs.push_back(d); }
    auto json = juce::JSON::parse(toJson(g));
    REQUIRE(json.getProperty("inputs", {}).size() == 5);
    ParseNotes notes; RigDoc back;
    REQUIRE(fromVar(json, back, notes));
    CHECK(back.inputs.size() == 4);
    CHECK(back.inputs.back().roleId == "m3");
    CHECK(notes.notes.size() == 1);
    CHECK(notes.notes[0].contains("inputs"));
}

TEST_CASE("values outside their ranges are limited", "[model][mics]") {
    ParseNotes notes; RigDoc rig; SongDoc song;
    REQUIRE(fromJson("{\"id\":\"g\",\"inputs\":[{\"roleId\":\"m\",\"channel\":5000,\"gainDb\":40,\"levelDb\":-200}]}", rig, notes));
    CHECK(rig.inputs[0].channel == 1024); CHECK(rig.inputs[0].gainDb == 24.0f); CHECK(rig.inputs[0].levelDb == kMinDb);
    REQUIRE(fromJson("{\"id\":\"g\",\"inputs\":[{\"roleId\":\"m\",\"channel\":0,\"gainDb\":-40}]}", rig, notes));
    CHECK(rig.inputs[0].channel == 1); CHECK(rig.inputs[0].gainDb == -24.0f);
    REQUIRE(fromJson("{\"id\":\"s\",\"autotune\":{\"m\":{\"speedMs\":900,\"humanize\":250,\"toleranceCents\":99,\"vibrato\":-5,"
                     "\"key\":\"H\",\"scale\":\"dorian\",\"voice\":\"bass\",\"notes\":[\"C\",\"x\",\"Db\",\"C\"]}}}", song, notes));
    const auto& a = song.autotune.at("m");
    CHECK(a.speedMs == 400.0); CHECK(a.humanize == 100.0); CHECK(a.toleranceCents == 50.0); CHECK(a.vibrato == 0.0);
    CHECK(a.key == 0); CHECK(a.scale == TuneScale::Chromatic); CHECK(a.voice == TuneVoice::Mid);
    CHECK(a.notes == std::vector<int>{0, 1});
    CHECK(notes.notes.size() > 5);
}

TEST_CASE("parseSongKey reads the ways a key is written", "[model][mics]") {
    using P = std::pair<int, TuneScale>;
    CHECK(parseSongKey("E minor") == P{4, TuneScale::Minor});
    CHECK(parseSongKey("Em") == P{4, TuneScale::Minor});
    CHECK(parseSongKey("Bb") == P{10, TuneScale::Major});
    CHECK(parseSongKey("F# major") == P{6, TuneScale::Major});
    CHECK(parseSongKey("c#m") == P{1, TuneScale::Minor});
    CHECK(parseSongKey("Ebm7") == P{3, TuneScale::Minor});
    CHECK(parseSongKey("C") == P{0, TuneScale::Major});
    CHECK(parseSongKey(" A ") == P{9, TuneScale::Major});
    CHECK_FALSE(parseSongKey("").has_value());
    CHECK_FALSE(parseSongKey("Hello").has_value());
    CHECK_FALSE(parseSongKey("E wobbly").has_value());
}

TEST_CASE("a new autotune starts from the song's key", "[model][mics]") {
    SongDoc s; s.key = "E minor";
    auto a = defaultAutotune(s);
    CHECK(a.key == 4); CHECK(a.scale == TuneScale::Minor);
    CHECK(a.speedMs == 20.0); CHECK(a.vibrato == 100.0); CHECK(a.voice == TuneVoice::Mid); CHECK(a.formant); CHECK(a.on);
    s.key = "";
    a = defaultAutotune(s);
    CHECK(a.key == 0); CHECK(a.scale == TuneScale::Chromatic);
}

TEST_CASE("the engine's settings are the document's, limited", "[model][mics]") {
    const auto s = settingsOf(fullTune());
    CHECK(s.key == 6); CHECK(s.scale == tune::Scale::Custom); CHECK(s.notes == (1u | 1u << 2 | 1u << 4 | 1u << 6 | 1u << 11));
    CHECK(s.speedMs == 75.0); CHECK(s.humanize == 0.3); CHECK(s.toleranceCents == 12.0); CHECK(s.vibrato == 0.4);
    CHECK(s.voice == tune::Voice::Low); CHECK_FALSE(s.formant);

    AutotuneDoc wild; wild.key = 40; wild.speedMs = 1.0e9; wild.humanize = -3.0; wild.toleranceCents = 500.0; wild.vibrato = 1000.0;
    const auto w = settingsOf(wild);
    CHECK(w.key == 11); CHECK(w.speedMs == 400.0); CHECK(w.humanize == 0.0); CHECK(w.toleranceCents == 50.0); CHECK(w.vibrato == 1.0);

    AutotuneDoc bad; bad.speedMs = std::nan(""); bad.humanize = std::nan(""); bad.vibrato = std::numeric_limits<double>::infinity();
    bad.toleranceCents = -std::numeric_limits<double>::infinity();
    const auto b = settingsOf(bad);
    CHECK(b.speedMs == 20.0); CHECK(b.humanize == 0.0); CHECK(b.vibrato == 1.0); CHECK(b.toleranceCents == 0.0);
}

TEST_CASE("a mic's delay is the largest of its songs' voices", "[model][mics]") {
    BandModel model;
    model.editBand() = bandWithMics();
    const double rate = 48000.0;
    CHECK(micDelaySamples(model, "mic-lead", rate) == 0);
    SongDoc a; a.id = "a"; a.title = "A"; a.autotune["mic-lead"] = AutotuneDoc{};
    SongDoc b; b.id = "b"; b.title = "B"; b.autotune["mic-lead"] = AutotuneDoc{};
    SongDoc c; c.id = "c"; c.title = "C"; c.autotune["mic-lead"] = AutotuneDoc{};
    model.putSong(a); model.putSong(b); model.putSong(c);
    CHECK(micDelaySamples(model, "mic-lead", rate) == tune::delayFor(tune::Voice::Mid, rate));
    CHECK(micDelaySamples(model, "mic-bv", rate) == 0);
    b.autotune["mic-lead"].voice = TuneVoice::Low;
    model.putSong(b);
    const int low = tune::delayFor(tune::Voice::Low, rate);
    CHECK(low > tune::delayFor(tune::Voice::Mid, rate));
    CHECK(micDelaySamples(model, "mic-lead", rate) == low);
    b.autotune["mic-lead"].on = false;      // off tonight or in the song still keeps the mic's delay
    model.putSong(b);
    CHECK(micDelaySamples(model, "mic-lead", rate) == low);
    CHECK(micDelaySamples(model, "mic-bv", rate) == 0);
}

TEST_CASE("a mic role is a mix row after the band's roles", "[model][mics][routing]") {
    const auto band = bandWithMics();
    CHECK(roleIndex(band, "keys") == 0);
    CHECK(roleIndex(band, "click") == 1);
    CHECK(roleIndex(band, "mic-lead") == 2);
    CHECK(roleIndex(band, "mic-bv") == 3);
    CHECK(roleIndex(band, "nobody") == -1);

    auto rig = rigWithMics();
    rig.outputs.push_back({"o2", "PA", 1, true, OutputLabel::Foh, 0.0f, {{"mic-bv", 0.0f}, {"click", 0.0f}}});
    const auto mix = buildMixSetup(band, rig, 8);
    REQUIRE(mix != nullptr);
    CHECK(mix->roleCount == 4);
    CHECK(mix->clickRole == 1);
    REQUIRE(mix->buses.size() == 2);
    CHECK(mix->at(2, 0) > 0.0f);      // the lead in the drummer's ears
    CHECK(mix->at(2, 1) == 0.0f);
    CHECK(mix->at(3, 1) == 1.0f);     // the BV on the PA
    CHECK(mix->at(3, 0) == 0.0f);
    CHECK(mix->at(1, 1) == 0.0f);     // the click still never reaches the PA
}

TEST_CASE("a mic may go to in-ears and the PA, never timecode or unused", "[model][mics][routing]") {
    CHECK(mayRouteMic(OutputLabel::Monitor));
    CHECK(mayRouteMic(OutputLabel::Foh));
    CHECK_FALSE(mayRouteMic(OutputLabel::Timecode));
    CHECK_FALSE(mayRouteMic(OutputLabel::Unused));

    const auto band = bandWithMics();
    RigDoc rig;
    rig.outputs = {{"o1", "Timecode", 1, false, OutputLabel::Timecode, 0.0f, {{"mic-lead", 0.0f}}},
                   {"o2", "Ears", 3, true, OutputLabel::Monitor, 0.0f, {{"mic-lead", 0.0f}}}};
    const auto problems = checkRig(band, rig, 8);
    int forbidden = 0;
    for (auto& p : problems) if (p.kind == RoutingProblem::Kind::ForbiddenSend) { ++forbidden; CHECK(p.roleId == "mic-lead"); }
    CHECK(forbidden == 1);
    for (auto& p : problems) CHECK(p.kind != RoutingProblem::Kind::NothingHeard);   // the mic in the ears is heard

    const auto mix = buildMixSetup(band, rig, 8);
    REQUIRE(mix->buses.size() == 1);        // the timecode output has no bus
    CHECK(mix->at(2, 0) == 1.0f);
}

TEST_CASE("a mic role's mix entry doesn't give a part a row", "[model][mics][routing]") {
    auto band = bandWithMics();
    CHECK(mayRoute(RoleKind::Part, OutputLabel::Foh));   // unchanged for the band's own roles
    CHECK(roleIndex(band, "mic-lead") >= (int) band.roles.size());
}

TEST_CASE("an older version keeps the new keys untouched", "[model][mics]") {
    // An older build reads these as keys it doesn't know (into `extra`) and writes them back as they were.
    const auto band = toJson(bandWithMics());
    const auto bandBack = throughOlderReader<BandDoc>(band, {"micRoles"});
    CHECK(juce::JSON::parse(bandBack).getProperty("micRoles", {}).size() == 2);
    BandDoc b2; ParseNotes notes;
    REQUIRE(fromJson(bandBack, b2, notes)); CHECK(b2 == bandWithMics());

    const auto rig = toJson(rigWithMics());
    const auto rigBack = throughOlderReader<RigDoc>(rig, {"inputs"});
    RigDoc g2; REQUIRE(fromJson(rigBack, g2, notes)); CHECK(g2 == rigWithMics());
    CHECK(g2.outputs[0].mix.count("mic-lead") == 1);       // the mic role's entry of the mix is kept as any role id is

    const auto song = toJson(songWithTune());
    const auto songBack = throughOlderReader<SongDoc>(song, {"autotune"});
    SongDoc s2; REQUIRE(fromJson(songBack, s2, notes)); CHECK(s2 == songWithTune());
    CHECK(notes.notes.isEmpty());

    // And this version, reading a file whose mic roles an older one has removed, keeps the mix entry of the mic id.
    RigDoc stranger = rigWithMics();
    BandDoc plain = bandWithMics(); plain.micRoles.clear();
    CHECK(roleIndex(plain, "mic-lead") == -1);
    RigDoc g3; REQUIRE(fromJson(toJson(stranger), g3, notes)); CHECK(g3.outputs[0].mix.count("mic-lead") == 1);
    const auto mix = buildMixSetup(plain, g3, 8);
    CHECK(mix->roleCount == 2);                              // no row for it, nothing out of range
}
