#include <catch2/catch_test_macros.hpp>

#include <juce_gui_basics/juce_gui_basics.h>

#include "model/DocumentsJson.h"
#include "model/JsonObject.h"
#include "model/PartImport.h"
#include "tests/support/DemoSession.h"
#include "tests/support/Pixels.h"
#include "tests/support/Signals.h"
#include "tests/support/TempDir.h"
#include "ui/AddPartsDialog.h"

using namespace sqlive;
using namespace sqlive::ui;
using namespace sqlive::test;

namespace {

juce::String songNamed(const app::Session& s, const juce::String& title) {
    for (const auto& id : s.model().songIds())
        if (s.model().song(id)->title == title) return id;
    return {};
}

juce::String roleNamed(const app::Session& s, const juce::String& name) {
    for (const auto& r : s.model().band().roles)
        if (r.name == name) return r.id;
    return {};
}

// Shaker.wav (Perc, guessed), Pad.wav (no part role is named Pad: unguessed) and Click.wav (left out), one second each.
juce::Array<juce::File> threeFiles(const TempDir& files) {
    const auto dir = files.dir().getChildFile("Drop");
    juce::Array<juce::File> out;
    for (const auto* name : {"Shaker.wav", "Pad.wav", "Click.wav"})
        out.add(writeSine(dir.getChildFile(name), 48000.0, 1, 1.0, 330.0, 0.3f));
    return out;
}

int audioFiles(app::Session& s, const juce::String& songId) {
    return s.folder().songFolder(songId).getChildFile("audio").getNumberOfChildFiles(juce::File::findFiles);
}

template <typename Done>
void pumpUntil(Done done) {
    for (int i = 0; i < 200 && !done(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
}

}  // namespace

TEST_CASE("the add-parts window shows each file's part, role and length, and what still needs a role", "[addparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    REQUIRE(songId.isNotEmpty());
    ScopedLook look;
    AddPartsDialog dialog(s, songId, threeFiles(files));

    const auto& state = dialog.state();
    CHECK(state.title == juce::String::fromUTF8("Add parts to \xe2\x80\x9c" "First Light\xe2\x80\x9d"));
    REQUIRE(state.rows.size() == 3);                              // sorted by name: Click, Pad, Shaker
    CHECK(state.rows[0].file == "Click.wav");  CHECK(state.rows[0].name == "Click");
    CHECK(state.rows[0].leftOut);  CHECK_FALSE(state.rows[0].needsRole);
    CHECK(state.rows[0].role == juce::String::fromUTF8("\xe2\x80\x94"));
    CHECK(state.rows[0].note == "Click.wav looks like a click: left out, since the app makes its own. Switch it on to add it anyway.");
    CHECK(state.rows[1].file == "Pad.wav");  CHECK(state.rows[1].name == "Pad");
    CHECK(state.rows[1].needsRole);  CHECK(state.rows[1].role == "Choose a role");  CHECK(state.rows[1].note.isEmpty());
    CHECK(state.rows[2].name == "Shaker");  CHECK(state.rows[2].role == "Perc");  CHECK_FALSE(state.rows[2].needsRole);
    CHECK(state.rows[2].length == "0:01");
    CHECK(state.waiting == "Pad needs a role.");
    CHECK_FALSE(state.canAdd);
    CHECK(state.adding == 2);
    CHECK(state.refused.isEmpty());  CHECK(state.midiNote.isEmpty());  CHECK(state.tooBig.isEmpty());

    dialog.setRole(1, roleNamed(s, "Perc"));
    CHECK(dialog.state().canAdd);
    CHECK(dialog.state().waiting.isEmpty());
    CHECK(dialog.state().rows[1].role == "Perc");

    dialog.setLeftOut(0, false);                                  // the click switched on: it needs a role too
    CHECK(dialog.state().adding == 3);
    CHECK(dialog.state().waiting == "Click needs a role.");
    CHECK(dialog.state().rows[0].note.isEmpty());
    dialog.setLeftOut(0, true);

    const auto image = snapshot(dialog, AddPartsDialog::width, dialog.idealHeight());
    CHECK(fractionNotBackground(image) > 0.05);
    CHECK(childrenInside(dialog));
}

TEST_CASE("the add-parts window counts the files still needing a role, and makes the same state as its function", "[addparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto dir = files.dir().getChildFile("Drop");
    juce::Array<juce::File> dropped;
    for (const auto* name : {"Pad.wav", "Bell.wav"}) dropped.add(writeSine(dir.getChildFile(name), 48000.0, 2, 1.0, 330.0, 0.3f));
    juce::String note;
    const auto plan = model::inspectPartFiles(dropped, s.model().band(), note);
    const auto state = makeAddPartsState(plan, s, songId, note);
    CHECK(state.waiting == "2 files need a role.");
    CHECK(state.adding == 2);
    AddPartsDialog dialog(s, songId, dropped);
    CHECK(dialog.state() == state);
}

TEST_CASE("the add-parts window leaves out a MIDI file and a file it can't read, and says why", "[addparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto dir = files.dir().getChildFile("Drop");
    auto keys = writeSine(dir.getChildFile("Keys.wav"), 48000.0, 2, 1.0, 330.0, 0.3f);
    auto bad = dir.getChildFile("Broken.wav");  bad.replaceWithText("not audio");
    auto midi = dir.getChildFile("Song.mid");  midi.replaceWithText("not read here");
    AddPartsDialog dialog(s, songId, {keys, bad, midi});
    const auto& state = dialog.state();
    CHECK(state.midiNote == "MIDI files go with a new song: Song.mid was left out.");
    REQUIRE(state.rows.size() == 2);
    CHECK(state.rows[0].file == "Broken.wav");
    CHECK(state.rows[0].hasProblem);  CHECK(state.rows[0].leftOut);
    CHECK(state.rows[0].note == "This file couldn't be read as audio.");
    dialog.setLeftOut(0, false);                                  // it can't be switched on
    CHECK(dialog.state().rows[0].leftOut);
    CHECK(dialog.state().adding == 1);
    CHECK(dialog.state().canAdd);
}

TEST_CASE("adding converts the files on its own thread and adds the parts as one undo step", "[addparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto before = s.model().song(songId)->parts.size();
    const int filesBefore = audioFiles(s, songId);
    AddPartsDialog dialog(s, songId, threeFiles(files));
    dialog.setRole(1, roleNamed(s, "Perc"));
    dialog.setName(2, "Shakers");
    int added = -1;
    dialog.onAdded = [&](int n) { added = n; };
    dialog.add();
    CHECK(dialog.adding());
    pumpUntil([&] { return added >= 0; });
    REQUIRE(added == 2);
    CHECK_FALSE(dialog.adding());
    const auto& parts = s.model().song(songId)->parts;
    REQUIRE(parts.size() == before + 2);
    CHECK(parts[before].name == "Pad");
    CHECK(parts[before + 1].name == "Shakers");
    CHECK(audioFiles(s, songId) == filesBefore + 2);
    REQUIRE(s.commands().undo().ok);                             // one step takes both back
    CHECK(s.model().song(songId)->parts.size() == before);
}

TEST_CASE("cancelling an add leaves the song and its folder as they were", "[addparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto before = s.model().song(songId)->parts.size();
    const int filesBefore = audioFiles(s, songId);
    AddPartsDialog dialog(s, songId, threeFiles(files));
    dialog.setRole(1, roleNamed(s, "Perc"));
    bool cancelled = false, added = false;
    dialog.onCancelled = [&] { cancelled = true; };
    dialog.onAdded = [&](int) { added = true; };
    dialog.add();
    dialog.cancel();
    CHECK(cancelled);
    CHECK_FALSE(dialog.adding());
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    CHECK_FALSE(added);
    CHECK(s.model().song(songId)->parts.size() == before);
    CHECK(audioFiles(s, songId) == filesBefore);
}

TEST_CASE("Esc cancels the add-parts window", "[addparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    AddPartsDialog dialog(s, songNamed(s, "First Light"), threeFiles(files));
    bool cancelled = false;
    dialog.onCancelled = [&] { cancelled = true; };
    CHECK(dialog.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(cancelled);
}

TEST_CASE("in Show mode the add-parts window adds nothing", "[addparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto before = s.model().song(songId)->parts.size();
    AddPartsDialog dialog(s, songId, threeFiles(files));
    dialog.setRole(1, roleNamed(s, "Perc"));
    s.enterShow();
    REQUIRE(s.mode() == app::Mode::Show);
    dialog.add();
    CHECK_FALSE(dialog.adding());
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    CHECK(s.model().song(songId)->parts.size() == before);
}

TEST_CASE("the add-parts window refuses to take a song past 128 parts", "[addparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    auto full = *s.model().song(songNamed(s, "First Light"));
    full.id = model::newId();
    full.title = "Full";
    while (full.parts.size() < 127) { auto p = full.parts[0]; p.id = model::newId(); full.parts.push_back(p); }
    REQUIRE(s.commands().run("song.add", model::jsonObject({{"song", model::toVar(full)}})).ok);
    AddPartsDialog dialog(s, full.id, threeFiles(files));
    dialog.setRole(1, roleNamed(s, "Perc"));
    CHECK(dialog.state().adding == 2);
    CHECK(dialog.state().refused == "A song can have up to 128 parts.");
    CHECK_FALSE(dialog.state().canAdd);
    dialog.setLeftOut(1, true);                                   // one more is fine
    CHECK(dialog.state().refused.isEmpty());
    CHECK(dialog.state().canAdd);
}
