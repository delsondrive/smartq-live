#include <catch2/catch_test_macros.hpp>

#include "app/Session.h"
#include "model/DocumentsJson.h"
#include "tests/support/DemoSession.h"
#include "tests/support/Params.h"
#include "ui/TopBar.h"

using namespace sqlive;
using namespace sqlive::model;
using sqlive::test::DemoSession;
using sqlive::test::params;

namespace {

juce::String partRole(const BandModel& m) {
    for (const auto& r : m.band().roles) if (r.kind == RoleKind::Part) return r.id;
    return {};
}
juce::String clickRole(const BandModel& m) {
    for (const auto& r : m.band().roles) if (r.kind == RoleKind::Click) return r.id;
    return {};
}
juce::String undoTip(const app::Session& s) { return ui::makeTopBarState(s, nullptr, nullptr, ui::Page::Outputs).undoTip; }

juce::var addParams(const juce::String& song, const juce::String& role, const juce::String& file, double seconds) {
    return params({{"songId", song}, {"name", "Shaker"}, {"roleId", role}, {"file", file}, {"channels", 1}, {"seconds", seconds}});
}

}  // namespace

TEST_CASE("part.add adds a part at the end, with its file, and makes the song longer when it is", "[core][parts]") {
    DemoSession d; auto& s = *d.session;
    const auto songId = d.setlist().entries[0].songId;
    const auto before = *s.model().song(songId);
    const auto role = partRole(s.model());
    const auto r = s.commands().run("part.add", addParams(songId, role, "audio/Shaker.wav", before.lengthSeconds + 7));
    REQUIRE(r.ok);
    const auto& song = *s.model().song(songId);
    REQUIRE(song.parts.size() == before.parts.size() + 1);
    const auto& p = song.parts.back();
    CHECK(r.value.toString() == p.id);
    CHECK(p.id.isNotEmpty());
    CHECK(p.name == "Shaker"); CHECK(p.roleId == role); CHECK(p.file == "audio/Shaker.wav"); CHECK(p.channels == 1);
    CHECK(p.gainDb == 0.0f); CHECK_FALSE(p.mute); CHECK(p.pan == 0); CHECK(p.effects.empty());
    CHECK(song.lengthSeconds == before.lengthSeconds + 7);

    const auto len = song.lengthSeconds;
    REQUIRE(s.commands().run("part.add", addParams(songId, role, "audio/Shaker 2.wav", 1.0)).ok);
    CHECK(s.model().song(songId)->lengthSeconds == len);
}

TEST_CASE("part.add refuses what part.set refuses, a file outside the song, and a 129th part", "[core][parts]") {
    DemoSession d; auto& s = *d.session;
    const auto songId = d.setlist().entries[0].songId;
    const auto before = *s.model().song(songId);
    const auto role = partRole(s.model());

    const auto setRefusal = s.commands().run("part.set", params({{"songId", songId}, {"partId", before.parts[0].id}, {"roleId", clickRole(s.model())}}));
    REQUIRE_FALSE(setRefusal.ok);
    const auto addRefusal = s.commands().run("part.add", addParams(songId, clickRole(s.model()), "audio/x.wav", 1));
    CHECK_FALSE(addRefusal.ok);
    CHECK(addRefusal.message == setRefusal.message);
    CHECK(*s.model().song(songId) == before);

    const auto outside = s.commands().run("part.add", addParams(songId, role, "../x.wav", 1));
    CHECK_FALSE(outside.ok);
    CHECK(outside.message == "The audio file must be in the song's folder.");
    CHECK(*s.model().song(songId) == before);

    auto full = before;
    while (full.parts.size() < 128) { auto q = before.parts[0]; q.id = newId(); full.parts.push_back(q); }
    full.id = newId();
    REQUIRE(s.commands().run("song.add", params({{"song", toVar(full)}})).ok);
    const auto fullBefore = *s.model().song(full.id);
    const auto over = s.commands().run("part.add", addParams(full.id, role, "audio/x.wav", 1));
    CHECK_FALSE(over.ok);
    CHECK(over.message == "A song can have up to 128 parts.");
    CHECK(*s.model().song(full.id) == fullBefore);
}

namespace {
// A song of one part with a level, a mute, a pan, an EQ effect and an automation lane.
SongDoc richSong(const BandModel& m) {
    SongDoc song; song.id = newId(); song.title = "Rich"; song.lengthSeconds = 30;
    PartDoc p; p.id = newId(); p.name = "Keys"; p.roleId = partRole(m); p.file = "audio/Keys.wav"; p.channels = 2;
    p.gainDb = -3.0f; p.mute = true; p.pan = 20;
    EffectDoc eq; eq.kind = "eq"; p.effects.push_back(eq);
    song.parts.push_back(p);
    AutomationPoint a; a.bar = 2; a.db = -6.0f;
    song.automation[p.id] = {a};
    return song;
}
}  // namespace

TEST_CASE("part.setFile keeps everything else about the part", "[core][parts]") {
    DemoSession d; auto& s = *d.session;
    const auto song = richSong(s.model());
    REQUIRE(s.commands().run("song.add", params({{"song", toVar(song)}})).ok);
    const auto before = *s.model().song(song.id);
    const auto& old = before.parts[0];
    REQUIRE(s.commands().run("part.setFile", params({{"songId", song.id}, {"partId", old.id}, {"file", "audio/Keys 2.wav"}, {"channels", 1}, {"seconds", 10}})).ok);
    auto expected = before.parts[0];
    expected.file = "audio/Keys 2.wav"; expected.channels = 1;
    const auto& after = *s.model().song(song.id);
    CHECK(after.parts[0] == expected);
    CHECK(after.automation == before.automation);
    CHECK(after.lengthSeconds == 30);
    s.commands().undo();
    CHECK(s.model().song(song.id)->parts[0].file == "audio/Keys.wav");
    CHECK(*s.model().song(song.id) == before);

    CHECK_FALSE(s.commands().run("part.setFile", params({{"songId", song.id}, {"partId", old.id}, {"file", "C:/x.wav"}, {"channels", 1}, {"seconds", 1}})).ok);
    CHECK_FALSE(s.commands().run("part.setFile", params({{"songId", song.id}, {"partId", "nope"}, {"file", "audio/a.wav"}, {"channels", 1}, {"seconds", 1}})).ok);
}

TEST_CASE("part.remove takes the part's automation with it, and undo brings both back", "[core][parts]") {
    DemoSession d; auto& s = *d.session;
    const auto song = richSong(s.model());
    REQUIRE(s.commands().run("song.add", params({{"song", toVar(song)}})).ok);
    const auto before = *s.model().song(song.id);
    REQUIRE(before.automation.count(before.parts[0].id) == 1);
    REQUIRE(s.commands().run("part.remove", params({{"songId", song.id}, {"partId", before.parts[0].id}})).ok);
    CHECK(s.model().song(song.id)->parts.empty());
    CHECK(s.model().song(song.id)->automation.count(before.parts[0].id) == 0);
    s.commands().undo();
    CHECK(*s.model().song(song.id) == before);
}

TEST_CASE("the undo tip names part changes", "[core][parts]") {
    DemoSession d; auto& s = *d.session;
    const auto songId = d.setlist().entries[0].songId;
    const auto r = s.commands().run("part.add", addParams(songId, partRole(s.model()), "audio/Shaker.wav", 1));
    REQUIRE(r.ok);
    CHECK(undoTip(s).contains("add parts"));
    REQUIRE(s.commands().run("part.setFile", params({{"songId", songId}, {"partId", r.value.toString()}, {"file", "audio/S2.wav"}, {"channels", 2}, {"seconds", 1}})).ok);
    CHECK(undoTip(s).contains("replace a part's audio"));
    REQUIRE(s.commands().run("part.remove", params({{"songId", songId}, {"partId", r.value.toString()}})).ok);
    CHECK(undoTip(s).contains("remove a part"));
}
