#include <catch2/catch_test_macros.hpp>

#include <juce_gui_basics/juce_gui_basics.h>

#include "model/JsonObject.h"
#include "tests/support/DemoSession.h"
#include "tests/support/Signals.h"
#include "tests/support/TempDir.h"
#include "ui/ReplaceAudioDialog.h"

using namespace sqlive;
using namespace sqlive::ui;
using namespace sqlive::test;

namespace {

juce::String songNamed(const app::Session& s, const juce::String& title) {
    for (const auto& id : s.model().songIds())
        if (s.model().song(id)->title == title) return id;
    return {};
}

const model::PartDoc* partNamed(const app::Session& s, const juce::String& songId, const juce::String& name) {
    for (const auto& p : s.model().song(songId)->parts)
        if (p.name == name) return &p;
    return nullptr;
}

int audioFiles(app::Session& s, const juce::String& songId) {
    return s.folder().songFolder(songId).getChildFile("audio").getNumberOfChildFiles(juce::File::findFiles);
}

template <typename Done>
void pumpUntil(Done done) {
    for (int i = 0; i < 200 && !done(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
}

}  // namespace

TEST_CASE("replacing a part's audio converts on a thread, then swaps the file as one undo step", "[replaceaudio]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto* keys = partNamed(s, songId, "Keys");
    REQUIRE(keys != nullptr);
    const auto partId = keys->id;
    const auto oldFile = keys->file;
    const double length = s.model().song(songId)->lengthSeconds;
    const int filesBefore = audioFiles(s, songId);
    const auto source = writeSine(files.dir().getChildFile("Keys v2.wav"), 48000.0, 2, length + 10.0, 330.0, 0.3f);

    ReplaceAudioDialog dialog(s, songId, partId, source);
    bool done = false, ok = false;
    juce::String sentence;
    double longer = -1.0;
    dialog.onDone = [&](bool o, juce::String text, double by) { done = true; ok = o; sentence = text; longer = by; };
    pumpUntil([&] { return done; });
    REQUIRE(done);
    CHECK(ok);
    CHECK(sentence.startsWith(juce::String::fromUTF8("Keys now plays \xe2\x80\x9c" "Keys v2.wav\xe2\x80\x9d. Its level, pan, effects and automation stay.")));
    CHECK(sentence.contains("It's 10 s longer than the song's other parts: the song now ends 10 s later."));
    CHECK(longer == 10.0);
    const auto* now = partNamed(s, songId, "Keys");
    REQUIRE(now != nullptr);
    CHECK(now->file != oldFile);
    CHECK(audioFiles(s, songId) == filesBefore + 1);
    REQUIRE(s.commands().undo().ok);
    CHECK(partNamed(s, songId, "Keys")->file == oldFile);
}

TEST_CASE("a replacement that isn't longer says nothing about the song's length", "[replaceaudio]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto partId = partNamed(s, songId, "Keys")->id;
    const auto source = writeSine(files.dir().getChildFile("Short.wav"), 48000.0, 1, 1.0, 330.0, 0.3f);
    ReplaceAudioDialog dialog(s, songId, partId, source);
    bool done = false, ok = false;
    juce::String sentence;
    dialog.onDone = [&](bool o, juce::String text, double) { done = true; ok = o; sentence = text; };
    pumpUntil([&] { return done; });
    REQUIRE(done);
    CHECK(ok);
    CHECK(sentence == juce::String::fromUTF8("Keys now plays \xe2\x80\x9c" "Short.wav\xe2\x80\x9d. Its level, pan, effects and automation stay."));
}

TEST_CASE("cancelling a replacement writes nothing and leaves the part as it was", "[replaceaudio]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto* keys = partNamed(s, songId, "Keys");
    const auto partId = keys->id;
    const auto oldFile = keys->file;
    const int filesBefore = audioFiles(s, songId);
    const auto source = writeSine(files.dir().getChildFile("Keys v2.wav"), 48000.0, 2, 30.0, 330.0, 0.3f);
    ReplaceAudioDialog dialog(s, songId, partId, source);
    bool cancelled = false, done = false;
    dialog.onCancelled = [&] { cancelled = true; };
    dialog.onDone = [&](bool, juce::String, double) { done = true; };
    dialog.cancel();
    CHECK(cancelled);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    CHECK_FALSE(done);
    CHECK(partNamed(s, songId, "Keys")->file == oldFile);
    CHECK(audioFiles(s, songId) == filesBefore);
}

TEST_CASE("Esc cancels the replacing window", "[replaceaudio]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto source = writeSine(files.dir().getChildFile("Keys v2.wav"), 48000.0, 2, 5.0, 330.0, 0.3f);
    ReplaceAudioDialog dialog(s, songId, partNamed(s, songId, "Keys")->id, source);
    bool cancelled = false;
    dialog.onCancelled = [&] { cancelled = true; };
    CHECK(dialog.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(cancelled);
}

TEST_CASE("a source that can't be read is refused with a sentence", "[replaceaudio]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto* keys = partNamed(s, songId, "Keys");
    const auto partId = keys->id;
    const auto oldFile = keys->file;
    const int filesBefore = audioFiles(s, songId);
    auto bad = files.dir().getChildFile("Broken.wav");
    bad.replaceWithText("not audio");
    ReplaceAudioDialog dialog(s, songId, partId, bad);
    bool done = false, ok = true;
    juce::String sentence;
    dialog.onDone = [&](bool o, juce::String text, double) { done = true; ok = o; sentence = text; };
    pumpUntil([&] { return done; });
    REQUIRE(done);
    CHECK_FALSE(ok);
    CHECK(sentence == "This file couldn't be read as audio.");
    CHECK(partNamed(s, songId, "Keys")->file == oldFile);
    CHECK(audioFiles(s, songId) == filesBefore);
}

TEST_CASE("in Show mode the replacing window converts nothing", "[replaceaudio]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto* keys = partNamed(s, songId, "Keys");
    const auto partId = keys->id;
    const auto oldFile = keys->file;
    const int filesBefore = audioFiles(s, songId);
    const auto source = writeSine(files.dir().getChildFile("Keys v2.wav"), 48000.0, 2, 5.0, 330.0, 0.3f);
    s.enterShow();
    REQUIRE(s.mode() == app::Mode::Show);
    ReplaceAudioDialog dialog(s, songId, partId, source);
    bool done = false, ok = true;
    juce::String sentence;
    dialog.onDone = [&](bool o, juce::String text, double) { done = true; ok = o; sentence = text; };   // set after it was made
    pumpUntil([&] { return done; });
    REQUIRE(done);
    CHECK_FALSE(ok);
    CHECK(sentence == "Replacing audio is for Edit mode.");
    CHECK(partNamed(s, songId, "Keys")->file == oldFile);
    CHECK(audioFiles(s, songId) == filesBefore);
}

TEST_CASE("a replacement whose part was removed meanwhile is deleted and says so", "[replaceaudio]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto partId = partNamed(s, songId, "Keys")->id;
    const int filesBefore = audioFiles(s, songId);
    const auto source = writeSine(files.dir().getChildFile("Keys v2.wav"), 48000.0, 2, 5.0, 330.0, 0.3f);
    ReplaceAudioDialog dialog(s, songId, partId, source);
    REQUIRE(s.commands().run("part.remove", model::jsonObject({{"songId", songId}, {"partId", partId}})).ok);
    bool done = false, ok = true;
    juce::String sentence;
    dialog.onDone = [&](bool o, juce::String text, double) { done = true; ok = o; sentence = text; };
    pumpUntil([&] { return done; });
    REQUIRE(done);
    CHECK_FALSE(ok);
    CHECK(sentence == "That part no longer exists.");
    CHECK(partNamed(s, songId, "Keys") == nullptr);
    CHECK(audioFiles(s, songId) == filesBefore);
}

TEST_CASE("a replacement whose song was removed meanwhile leaves no file behind", "[replaceaudio]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    const auto songId = songNamed(s, "First Light");
    const auto partId = partNamed(s, songId, "Keys")->id;
    const auto audioDir = s.folder().songFolder(songId).getChildFile("audio");
    const int filesBefore = audioDir.getNumberOfChildFiles(juce::File::findFiles);
    const auto source = writeSine(files.dir().getChildFile("Keys v2.wav"), 48000.0, 2, 5.0, 330.0, 0.3f);
    ReplaceAudioDialog dialog(s, songId, partId, source);
    REQUIRE(s.commands().run("song.remove", model::jsonObject({{"songId", songId}})).ok);
    bool done = false, ok = true;
    juce::String sentence;
    dialog.onDone = [&](bool o, juce::String text, double) { done = true; ok = o; sentence = text; };
    pumpUntil([&] { return done; });
    REQUIRE(done);
    CHECK_FALSE(ok);
    CHECK(sentence.isNotEmpty());
    CHECK(sentence.contains("no longer exists"));
    CHECK(audioDir.getNumberOfChildFiles(juce::File::findFiles) == filesBefore);
}
