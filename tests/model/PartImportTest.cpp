#include <catch2/catch_test_macros.hpp>

#include "model/BandFolder.h"
#include "model/CoreCommands.h"
#include "model/Defaults.h"
#include "model/DocumentsJson.h"
#include "model/PartImport.h"
#include "tests/support/Signals.h"
#include "tests/support/TempDir.h"

using namespace sqlive::model;
using sqlive::test::writeSine;

namespace {
juce::var obj(std::initializer_list<std::pair<const char*, juce::var>> items) {
    auto* o = new juce::DynamicObject();
    juce::var holder(o);
    for (const auto& [k, v] : items) o->setProperty(k, v);
    return holder;
}
const auto yes = [](double) { return true; };

struct Rig {
    sqlive::test::TempDir t; juce::File root = t.dir().getChildFile("Band");
    BandModel model; CommandLayer commands{model};
    std::unique_ptr<BandFolder> folder; juce::String songId; juce::File songDir;
    Rig() {
        BandFolder::create(root, "Band");
        folder = std::make_unique<BandFolder>(root);
        folder->load(model);
        registerCoreCommands(commands);
        auto src = t.dir().getChildFile("Seed");
        writeSine(src.getChildFile("Keys.wav"), 44100.0, 2, 2.0, 440.0, 0.5f);
        auto done = importSong(inspectFiles({src}, model.band()), *folder, commands, yes);
        songId = done.songId; songDir = folder->songFolder(songId);
        commands.clearHistory();
    }
    juce::String partRole() const { for (auto& r : model.band().roles) if (r.kind == RoleKind::Part) return r.id; return {}; }
    ImportPlan planOf(std::initializer_list<const char*> names) {
        auto dir = t.dir().getChildFile("Drop");
        for (auto* n : names) writeSine(dir.getChildFile(n), 48000.0, 1, 1.0, 220.0, 0.5f);
        auto plan = inspectFiles({dir}, model.band());
        for (auto& f : plan.files) f.roleId = partRole();
        return plan;
    }
    int audioFiles() const { return songDir.getChildFile("audio").getNumberOfChildFiles(juce::File::findFiles); }
    double rate() const { return model.band().sampleRate; }
};
}  // namespace

TEST_CASE("added parts are converted into the song's audio folder and added as one undo step", "[import][parts]") {
    Rig r; const auto before = r.model.song(r.songId)->parts.size(); const int files = r.audioFiles();
    auto conv = convertPartFiles(r.planOf({"Pad.wav", "Bell.wav"}), r.songDir, r.rate(), yes);
    REQUIRE(conv.result.wasOk());
    CHECK(r.songDir.getChildFile("audio/Bell.wav").existsAsFile());
    CHECK(r.songDir.getChildFile("audio/Pad.wav").existsAsFile());
    REQUIRE(commitAddedParts(conv, r.songId, r.commands).wasOk());
    const auto& parts = r.model.song(r.songId)->parts;
    REQUIRE(parts.size() == before + 2);
    CHECK(parts[before].file == "audio/Bell.wav");  CHECK(parts[before + 1].file == "audio/Pad.wav");
    CHECK(r.commands.undo().ok);
    CHECK(r.model.song(r.songId)->parts.size() == before);
    CHECK(r.audioFiles() == files + 2);
}

TEST_CASE("a cancelled or failing add leaves nothing behind", "[import][parts]") {
    Rig r; const int files = r.audioFiles();
    auto plan = r.planOf({"Pad.wav", "Bell.wav"});

    auto stopped = convertPartFiles(plan, r.songDir, r.rate(), [&](double p) { return p < 0.6; });
    CHECK(stopped.result.failed());
    CHECK(r.audioFiles() == files);

    auto bad = r.t.dir().getChildFile("Drop/Zed.wav");
    bad.replaceWithText("not audio");
    plan.files.push_back(plan.files[0]);
    plan.files.back().file = bad; plan.files.back().partName = "Zed"; plan.files.back().problem = {}; plan.files.back().leaveOut = false;
    CHECK(convertPartFiles(plan, r.songDir, r.rate(), yes).result.failed());
    CHECK(r.audioFiles() == files);
}

TEST_CASE("an add past 128 parts is undone whole and its files deleted", "[import][parts]") {
    Rig r; const int files = r.audioFiles();
    auto full = *r.model.song(r.songId);
    full.id = newId();
    while (full.parts.size() < 127) { auto q = full.parts[0]; q.id = newId(); full.parts.push_back(q); }
    REQUIRE(r.commands.run("song.add", obj({{"song", toVar(full)}})).ok);
    auto conv = convertPartFiles(r.planOf({"Pad.wav", "Bell.wav"}), r.songDir, r.rate(), yes);
    REQUIRE(conv.result.wasOk());
    auto res = commitAddedParts(conv, full.id, r.commands);
    CHECK(res.failed());
    CHECK(res.getErrorMessage() == "A song can have up to 128 parts.");
    CHECK(r.model.song(full.id)->parts.size() == 127);
    CHECK(r.audioFiles() == files);
}

TEST_CASE("a replacement is written beside the old file, never over it", "[import][parts]") {
    Rig r;
    const auto part = r.model.song(r.songId)->parts[0];                 // "Keys", audio/Keys.wav
    auto src = writeSine(r.t.dir().getChildFile("new.wav"), 48000.0, 1, 3.0, 330.0, 0.5f);
    auto conv = convertReplacement(src, part.name, r.songDir, r.rate(), yes);
    REQUIRE(conv.result.wasOk());
    CHECK(conv.file == "audio/Keys 2.wav");  CHECK(conv.channels == 1);
    REQUIRE(commitReplacement(conv, r.songId, part.id, r.commands).wasOk());
    CHECK(r.model.song(r.songId)->parts[0].file == "audio/Keys 2.wav");
    CHECK(r.songDir.getChildFile("audio/Keys.wav").existsAsFile());
}

TEST_CASE("a replacement for a part that went away is deleted", "[import][parts]") {
    Rig r;
    const auto part = r.model.song(r.songId)->parts[0];
    auto src = writeSine(r.t.dir().getChildFile("new.wav"), 48000.0, 1, 1.0, 330.0, 0.5f);
    auto conv = convertReplacement(src, part.name, r.songDir, r.rate(), yes);
    REQUIRE(conv.result.wasOk());
    REQUIRE(r.commands.run("part.remove", obj({{"songId", r.songId}, {"partId", part.id}})).ok);
    const auto after = *r.model.song(r.songId);
    auto res = commitReplacement(conv, r.songId, part.id, r.commands);
    CHECK(res.failed());
    CHECK(res.getErrorMessage() == "That part no longer exists.");
    CHECK_FALSE(conv.written.existsAsFile());
    CHECK(*r.model.song(r.songId) == after);
}

TEST_CASE("MIDI files are left out of an Add parts plan, with a note", "[import][parts]") {
    Rig r;
    auto dir = r.t.dir().getChildFile("Mixed");
    writeSine(dir.getChildFile("Pad.wav"), 48000.0, 1, 1.0, 220.0, 0.5f);
    dir.getChildFile("Tune.mid").replaceWithText("MThd");
    juce::String note;
    auto plan = inspectPartFiles({dir}, r.model.band(), note);
    CHECK(plan.midiFile == juce::File());
    CHECK(plan.files.size() == 1);
    CHECK(note == "MIDI files go with a new song: Tune.mid was left out.");
    juce::String none;
    inspectPartFiles({dir.getChildFile("Pad.wav")}, r.model.band(), none);
    CHECK(none.isEmpty());
}

TEST_CASE("a cancelled replacement leaves nothing in the audio folder", "[import][parts]") {
    Rig r; const int files = r.audioFiles();
    auto src = writeSine(r.t.dir().getChildFile("new.wav"), 48000.0, 1, 1.0, 330.0, 0.5f);
    auto conv = convertReplacement(src, "Keys", r.songDir, r.rate(), [](double) { return false; });
    CHECK(conv.result.failed());
    CHECK(r.audioFiles() == files);
    CHECK(r.songDir.getChildFile("audio").getNumberOfChildFiles(juce::File::findFiles, "*.part") == 0);
}

TEST_CASE("a replacement with more than two channels changes nothing", "[import][parts]") {
    Rig r; const int files = r.audioFiles();
    auto src = writeSine(r.t.dir().getChildFile("quad.wav"), 48000.0, 4, 1.0, 330.0, 0.5f);
    auto conv = convertReplacement(src, "Keys", r.songDir, r.rate(), yes);
    CHECK(conv.result.failed());
    CHECK(conv.result.getErrorMessage() == "This file has 4 channels; a part can be mono or stereo.");
    CHECK(r.audioFiles() == files);
    CHECK(r.songDir.getChildFile("audio").getNumberOfChildFiles(juce::File::findFiles, "*.part") == 0);
}
