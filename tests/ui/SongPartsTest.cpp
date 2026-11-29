#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <utility>
#include <vector>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "model/JsonObject.h"
#include "tests/support/DemoSession.h"
#include "tests/support/Pixels.h"
#include "tests/support/Signals.h"
#include "tests/support/TempDir.h"
#include "ui/AddPartsDialog.h"
#include "ui/BarRuler.h"
#include "ui/EditorInspector.h"
#include "ui/Format.h"
#include "ui/PartCard.h"
#include "ui/PartLanes.h"
#include "ui/SongEditorPage.h"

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

PartLane* laneOf(SongEditorPage& page, const juce::String& partId) {
    for (const auto& lane : page.timeline().lanes())
        if (auto* part = dynamic_cast<PartLane*>(lane.get()); part != nullptr && part->partId() == partId) return part;
    return nullptr;
}

// The file's length as the card says it ("0:12"), read from its header here.
juce::String lengthOf(const juce::File& file) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    REQUIRE(reader != nullptr);
    return formatTime(static_cast<double>(reader->lengthInSamples) / reader->sampleRate);
}

template <typename Done>
void pumpUntil(Done done) {
    for (int i = 0; i < 200 && !done(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
}

const juce::String kMiddle = juce::String::fromUTF8(" \xc2\xb7 ");   // " · "

AddPartsRow* addRowOf(SongEditorPage& page) { return &page.addRow(); }

// Where a component's middle is, in the page.
juce::Point<int> middleOf(SongEditorPage& page, juce::Component& c) { return page.getLocalPoint(&c, c.getLocalBounds().getCentre()); }

// On the BARS ruler: on the tracks, but on no lane.
juce::Point<int> onRuler(SongEditorPage& page) {
    return page.getLocalPoint(&page.timeline(), juce::Point<int>(Timeline::headerWidth + 40, 10));
}

juce::String quoted(const juce::String& s) { return juce::String::fromUTF8("\xe2\x80\x9c") + s + juce::String::fromUTF8("\xe2\x80\x9d"); }

}  // namespace

TEST_CASE("selecting a part's track shows its Part card at the top of the inspector", "[songparts]") {
    DemoSession d; auto& s = *d.session;
    ScopedLook look;
    const auto songId = songNamed(s, "First Light");
    const auto* keys = partNamed(s, songId, "Keys");
    REQUIRE(keys != nullptr);
    const auto keysId = keys->id;
    const auto file = s.folder().audioFile(*s.model().song(songId), *keys);

    SongEditorPage page(s);
    page.openSong(songId);
    page.setBounds(0, 0, 1280, 698);
    CHECK_FALSE(page.inspector().partCard().isVisible());
    page.timeline().select({EditorSelection::Kind::Part, {}, keysId});
    auto& card = page.inspector().partCard();
    CHECK(card.isVisible());
    const auto& state = card.state();
    CHECK(state.title == "PART" + kMiddle + "KEYS");
    CHECK(state.name == "Keys");
    CHECK(state.roleId == keys->roleId);
    CHECK(state.fileName == file.getFileName());
    CHECK(state.fileFacts == "Mono" + kMiddle + lengthOf(file) + kMiddle + "48 kHz");   // the demo's parts are mono
    CHECK_FALSE(state.missing);
    CHECK(state.editable);
    CHECK(card.buttonsShown());
    CHECK(state == makePartCardState(s, songId, keysId));
    CHECK(card.getY() < page.inspector().getHeight() / 4);         // at the top of the column

    auto image = snapshot(page, 1280, 698);
    CHECK(childrenInside(page));
    CHECK(fractionNotBackground(image) > 0.05);

    // A file that is gone says so.
    REQUIRE(file.deleteFile());
    const auto gone = makePartCardState(s, songId, keysId);
    CHECK(gone.missing);
    CHECK(gone.fileFacts == "The audio file is missing");
}

TEST_CASE("a part's menu offers Rename, Role, Replace audio and Remove part", "[songparts]") {
    DemoSession d; auto& s = *d.session;
    ScopedLook look;
    const auto songId = songNamed(s, "First Light");
    const auto keysId = partNamed(s, songId, "Keys")->id;
    SongEditorPage page(s);
    page.openSong(songId);
    auto* lane = laneOf(page, keysId);
    REQUIRE(lane != nullptr);
    std::vector<juce::String> items;
    juce::String removeKey;
    const auto menu = lane->menu();
    for (juce::PopupMenu::MenuItemIterator it(menu, false); it.next();) {
        const auto& item = it.getItem();
        items.push_back(item.isSeparator ? juce::String("---") : item.text);
        if (item.text.startsWith("Remove")) removeKey = item.shortcutKeyDescription;
    }
    const auto dots = juce::String::fromUTF8("\xe2\x80\xa6");
    CHECK(items == std::vector<juce::String>{"Rename" + dots, "Role", "---", "Replace audio" + dots, "---", "Remove part" + dots});
    CHECK(removeKey == "Del");
}

TEST_CASE("Del asks to remove the selected part, and yes removes it", "[songparts]") {
    DemoSession d; auto& s = *d.session;
    ScopedLook look;
    const auto songId = songNamed(s, "First Light");
    const auto keysId = partNamed(s, songId, "Keys")->id;
    SongEditorPage page(s);
    page.openSong(songId);
    page.setBounds(0, 0, 1280, 698);

    SongEditorPage::Question asked;
    std::function<void(bool)> answer;
    int asks = 0;
    page.askHook = [&](const SongEditorPage::Question& q, std::function<void(bool)> a) {
        ++asks;
        asked = q;
        answer = std::move(a);
    };
    CHECK_FALSE(page.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));   // nothing selected: nothing to ask
    CHECK(asks == 0);

    page.timeline().select({EditorSelection::Kind::Part, {}, keysId});
    CHECK(page.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
    REQUIRE(asks == 1);
    CHECK(asked.title == "Remove Keys from First Light?");
    CHECK(asked.message == "Undo brings it back.");
    answer(true);
    CHECK(partNamed(s, songId, "Keys") == nullptr);
    REQUIRE(s.commands().undo().ok);
    CHECK(partNamed(s, songId, "Keys") != nullptr);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);   // the page hears of it

    // The card's Remove asks the same; no keeps the part.
    page.timeline().select({EditorSelection::Kind::Part, {}, keysId});
    page.inspector().partCard().removeButton().onClick();
    REQUIRE(asks == 2);
    CHECK(asked.message == "Undo brings it back.");
    answer(false);
    CHECK(partNamed(s, songId, "Keys") != nullptr);
}

TEST_CASE("a replaced part says so in the status line, with Undo, and its track says NEW AUDIO", "[songparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    ScopedLook look;
    const auto songId = songNamed(s, "First Light");
    const auto keysId = partNamed(s, songId, "Keys")->id;
    const auto oldFile = partNamed(s, songId, "Keys")->file;
    const auto source = writeSine(files.dir().getChildFile("Keys v2.wav"), 48000.0, 2, 5.0, 330.0, 0.3f);
    SongEditorPage page(s);
    page.openSong(songId);
    page.setBounds(0, 0, 1280, 698);
    page.timeline().select({EditorSelection::Kind::Part, {}, keysId});
    CHECK(page.statusMessage().isEmpty());
    CHECK_FALSE(page.newAudioShown(keysId));

    page.replaceAudio(keysId, source);
    pumpUntil([&] { return page.statusMessage().isNotEmpty(); });
    CHECK(page.statusMessage().startsWith(juce::String::fromUTF8("Keys now plays \xe2\x80\x9c")));
    CHECK(page.newAudioShown(keysId));
    CHECK(partNamed(s, songId, "Keys")->file != oldFile);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);   // the page hears of the change; the window closes
    CHECK(page.statusMessage().startsWith(juce::String::fromUTF8("Keys now plays \xe2\x80\x9c")));   // it stays
    CHECK(page.inspector().partCard().state().fileFacts.startsWith("Stereo" + kMiddle));
    CHECK(laneOf(page, keysId)->subtitle() == "NEW AUDIO");
    CHECK(page.statusUndoShown());
    CHECK(childrenInside(page));

    // Its Undo undoes the replace, and the message goes with the change.
    page.undoFromStatus();
    CHECK(partNamed(s, songId, "Keys")->file == oldFile);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    CHECK(page.statusMessage().isEmpty());

    // Opening another song clears the message and the label.
    page.replaceAudio(keysId, source);
    pumpUntil([&] { return page.statusMessage().isNotEmpty(); });
    REQUIRE(page.newAudioShown(keysId));
    page.openSong(songNamed(s, "Low Tide"));
    CHECK(page.statusMessage().isEmpty());
    CHECK_FALSE(page.newAudioShown(keysId));
}

TEST_CASE("in Show mode Del does nothing and the Part card has no buttons", "[songparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    ScopedLook look;
    const auto songId = songNamed(s, "First Light");
    const auto keysId = partNamed(s, songId, "Keys")->id;
    SongEditorPage page(s);
    page.openSong(songId);
    page.setBounds(0, 0, 1280, 698);
    int asks = 0;
    page.askHook = [&](const SongEditorPage::Question&, std::function<void(bool)>) { ++asks; };
    s.enterShow();
    REQUIRE(s.mode() == app::Mode::Show);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    page.timeline().select({EditorSelection::Kind::Part, {}, keysId});
    auto& card = page.inspector().partCard();
    CHECK(card.isVisible());
    CHECK_FALSE(card.state().editable);
    CHECK_FALSE(card.buttonsShown());
    CHECK_FALSE(page.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
    page.askRemovePart(keysId);
    CHECK(asks == 0);
    CHECK(partNamed(s, songId, "Keys") != nullptr);
    page.replaceAudio(keysId, writeSine(files.dir().getChildFile("Keys v2.wav"), 48000.0, 2, 2.0, 330.0, 0.3f));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    CHECK_FALSE(page.newAudioShown(keysId));
    auto image = snapshot(page, 1280, 698);
    CHECK(childrenInside(page));
}

TEST_CASE("the status line's Undo goes once anything else has been done", "[songparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    ScopedLook look;
    const auto songId = songNamed(s, "First Light");
    const auto lowTide = songNamed(s, "Low Tide");
    const auto keysId = partNamed(s, songId, "Keys")->id;
    const auto source = writeSine(files.dir().getChildFile("Keys v2.wav"), 48000.0, 2, 5.0, 330.0, 0.3f);
    SongEditorPage page(s);
    page.openSong(songId);
    page.setBounds(0, 0, 1280, 698);
    page.replaceAudio(keysId, source);
    pumpUntil([&] { return page.statusMessage().isNotEmpty(); });
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    const auto replaced = partNamed(s, songId, "Keys")->file;
    CHECK(page.statusUndoShown());

    // A change to another song (as from another page, while this one is hidden) leaves this song as it was, so the
    // message stays, but its Undo would now undo that change: it goes, and undoFromStatus does nothing.
    page.setVisible(false);
    REQUIRE(s.commands().run("song.setInfo", model::jsonObject({{"songId", lowTide}, {"title", "Ebb"}})).ok);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    page.setVisible(true);
    CHECK(page.statusMessage().isNotEmpty());
    CHECK_FALSE(page.statusUndoShown());
    page.undoFromStatus();
    CHECK(s.model().song(lowTide)->title == "Ebb");
    CHECK(partNamed(s, songId, "Keys")->file == replaced);
}

TEST_CASE("the Part card says the file is missing once the page finds it gone", "[songparts]") {
    DemoSession d; auto& s = *d.session;
    ScopedLook look;
    const auto songId = songNamed(s, "First Light");
    const auto* keys = partNamed(s, songId, "Keys");
    const auto keysId = keys->id;
    const auto file = s.folder().audioFile(*s.model().song(songId), *keys);
    SongEditorPage page(s);
    page.openSong(songId);
    page.setBounds(0, 0, 1280, 698);
    page.timeline().select({EditorSelection::Kind::Part, {}, keysId});
    REQUIRE_FALSE(page.inspector().partCard().state().missing);
    REQUIRE(file.deleteFile());
    // The page looks for missing files when the song changes: the card follows it, with the same part still selected.
    REQUIRE(s.commands().run("song.setInfo", model::jsonObject({{"songId", songId}, {"key", "E"}})).ok);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    REQUIRE(page.timeline().selection().id == keysId);
    CHECK(page.inspector().partCard().state().missing);
    CHECK(page.inspector().partCard().state().fileFacts == "The audio file is missing");
}

TEST_CASE("one audio file held over a part's track replaces it; elsewhere, or several files, adds", "[songparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    ScopedLook look;
    const auto songId = songNamed(s, "First Light");
    const auto keysId = partNamed(s, songId, "Keys")->id;
    const auto one = files.dir().getChildFile("one.wav").getFullPathName();
    const auto a = files.dir().getChildFile("a.wav").getFullPathName(), b = files.dir().getChildFile("b.flac").getFullPathName();
    const auto midi = files.dir().getChildFile("song.mid").getFullPathName();
    const auto text = files.dir().getChildFile("notes.txt").getFullPathName();
    const auto stems = files.dir().getChildFile("Stems");
    REQUIRE(stems.createDirectory());
    writeSine(stems.getChildFile("Pad.wav"), 48000.0, 1, 0.5, 330.0, 0.3f);
    const auto midis = files.dir().getChildFile("Midis");
    REQUIRE(midis.createDirectory());
    REQUIRE(midis.getChildFile("song.mid").replaceWithText("not really"));

    SongEditorPage page(s);
    page.openSong(songId);
    page.setBounds(0, 0, 1280, 698);
    auto* keys = laneOf(page, keysId);
    auto* row = addRowOf(page);
    REQUIRE(keys != nullptr);
    REQUIRE(row != nullptr);
    const auto onKeys = middleOf(page, *keys);
    const auto onKeysName = page.getLocalPoint(keys, juce::Point<int>(-Timeline::headerWidth / 2, keys->getHeight() / 2));
    const auto onRow = middleOf(page, *row);
    REQUIRE(row->isVisible());
    REQUIRE(page.getLocalBounds().contains(row->getBounds()));    // always in sight, under the tracks
    using Target = SongEditorPage::DropTarget;

    CHECK(page.dropTargetAt({one}, onKeys) == Target::Replace);
    CHECK(page.dropTargetAt({one}, onKeysName) == Target::Replace);   // its name is its track too
    CHECK(page.dropTargetAt({one, midi}, onKeys) == Target::Replace);  // a MIDI file doesn't count
    CHECK(page.dropTargetAt({a, b}, onKeys) == Target::Add);
    CHECK(page.dropTargetAt({one}, onRow) == Target::Add);
    CHECK(page.dropTargetAt({one}, onRuler(page)) == Target::Add);
    CHECK(page.dropTargetAt({stems.getFullPathName()}, onKeys) == Target::Add);   // a folder is added from
    CHECK(page.dropTargetAt({midi}, onKeys) == Target::None);
    CHECK(page.dropTargetAt({midi, text}, onRow) == Target::None);
    CHECK(page.dropTargetAt({midis.getFullPathName()}, onRow) == Target::None);   // a folder with no audio in it
    CHECK(page.dropTargetAt({one}, {20, 20}) == Target::None);        // the list of songs is not the tracks
    CHECK(page.isInterestedInFileDrag({one}));
    CHECK_FALSE(page.isInterestedInFileDrag({midi, text}));

    // Held over Keys: its track lights up and says what a drop does, the other tracks dim, the add row offers itself.
    page.fileDragEnter({one}, onKeys.x, onKeys.y);
    CHECK(keys->drop() == PartLane::Drop::Replace);
    CHECK(keys->dropWords() == "Drop to replace Keys's audio with " + quoted("one.wav"));
    for (const auto& lane : page.timeline().lanes())
        if (auto* part = dynamic_cast<PartLane*>(lane.get()); part != nullptr && part != keys) CHECK(part->drop() == PartLane::Drop::Dimmed);
    CHECK_FALSE(row->hot());
    CHECK(row->headline() == "+ Add parts");
    CHECK(row->line() == "Or drop it here to add it as a new part.");
    CHECK(std::abs(laneOf(page, partNamed(s, songId, "Bass")->id)->getAlpha() - 0.35f) < 0.01f);   // dimmed, header and lane alike
    page.fileDragMove({one}, onRow.x, onRow.y);
    CHECK(keys->drop() == PartLane::Drop::Dimmed);
    CHECK(row->hot());
    CHECK(row->headline() == "Drop to add 1 part to First Light");
    page.fileDragExit({one});
    CHECK(keys->drop() == PartLane::Drop::None);
    CHECK_FALSE(row->hot());
    CHECK(row->line() == "Drop audio files here, or click to choose them. Each one starts with the song.");

    // Several files: the add row lights up as a drop zone, wherever they are held on the tracks.
    page.fileDragEnter({a, b, midi}, onKeys.x, onKeys.y);
    CHECK(row->hot());
    CHECK(row->headline() == "Drop to add 2 parts to First Light");
    CHECK(row->line() == "You choose their roles before anything is added.");
    CHECK(keys->drop() == PartLane::Drop::Dimmed);
    page.fileDragExit({a, b, midi});

    // Nothing that is audio: nothing lights up.
    page.fileDragEnter({midi}, onKeys.x, onKeys.y);
    CHECK(keys->drop() == PartLane::Drop::None);
    CHECK_FALSE(row->hot());
    page.fileDragExit({midi});

    // Show mode: nothing is a target, and the add row is gone.
    s.enterShow();
    REQUIRE(s.mode() == app::Mode::Show);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    CHECK(page.dropTargetAt({one}, onKeys) == Target::None);
    CHECK(page.dropTargetAt({a, b}, onRuler(page)) == Target::None);
    CHECK_FALSE(page.isInterestedInFileDrag({one}));
    CHECK_FALSE(row->isVisible());
    CHECK(childrenInside(page));
}

TEST_CASE("a file dropped on a part's track replaces its audio; several open the Add parts window", "[songparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    ScopedLook look;
    const auto songId = songNamed(s, "First Light");
    const auto keysId = partNamed(s, songId, "Keys")->id;
    const auto oldFile = partNamed(s, songId, "Keys")->file;
    const auto source = writeSine(files.dir().getChildFile("Keys v2.wav"), 48000.0, 2, 2.0, 330.0, 0.3f);
    const auto pad = writeSine(files.dir().getChildFile("Pad.wav"), 48000.0, 1, 1.0, 220.0, 0.3f);
    const auto shaker = writeSine(files.dir().getChildFile("Shaker.wav"), 48000.0, 1, 1.0, 440.0, 0.3f);
    SongEditorPage page(s);
    page.openSong(songId);
    page.setBounds(0, 0, 1280, 698);
    CHECK(page.addPartsDialog() == nullptr);

    const auto onKeys = middleOf(page, *laneOf(page, keysId));
    page.fileDragEnter({source.getFullPathName()}, onKeys.x, onKeys.y);
    page.filesDropped({source.getFullPathName()}, onKeys.x, onKeys.y);
    CHECK(laneOf(page, keysId)->drop() == PartLane::Drop::None);   // the look goes with the drop
    pumpUntil([&] { return page.statusMessage().isNotEmpty(); });
    CHECK(page.statusMessage().startsWith("Keys now plays " + quoted("Keys v2.wav")));
    CHECK(partNamed(s, songId, "Keys")->file != oldFile);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);   // the Replacing window closes

    const auto onRow = middleOf(page, *addRowOf(page));
    page.filesDropped({pad.getFullPathName(), shaker.getFullPathName()}, onRow.x, onRow.y);
    auto* dialog = page.addPartsDialog();
    REQUIRE(dialog != nullptr);
    CHECK(dialog->state().rows.size() == 2);
    CHECK(dialog->state().title == "Add parts to " + quoted("First Light"));
    // While it is open nothing else is a target.
    CHECK(page.dropTargetAt({pad.getFullPathName()}, onRow) == SongEditorPage::DropTarget::None);
}

TEST_CASE("the + Add parts row sits under the tracks, above the mixer, in sight at every size", "[songparts]") {
    DemoSession d; auto& s = *d.session;
    ScopedLook look;
    const auto songId = songNamed(s, "First Light");
    const juce::StringArray two{"C:/stems/Pad.wav", "C:/stems/Shaker.wav"};
    SongEditorPage page(s);
    page.openSong(songId);
    for (const auto& [w, h] : {std::pair{1100, 618}, std::pair{1280, 698}, std::pair{1920, 1018}}) {
        INFO(w << " x " << h);
        page.setBounds(0, 0, w, h);
        auto& row = page.addRow();
        CHECK(row.isVisible());
        // 56 px; at the smallest window, with the mixer at its own minimum (its Effects box given way), one line of at least
        // 24 px. The tracks keep their ruler and two lanes at every size.
        if (w == 1100) CHECK((row.getHeight() >= AddPartsRow::compactHeight && row.getHeight() < AddPartsRow::height));
        else CHECK(row.getHeight() == AddPartsRow::height);
        CHECK(page.timeline().getHeight() >= BarRuler::height + 2 * PartLane::height);
        CHECK(page.getLocalBounds().contains(row.getBounds()));
        CHECK(row.getY() == page.timeline().getBottom());          // right under the tracks' scrolling area
        CHECK(row.getBottom() == page.mixerDock().getY());         // and over the mixer
        CHECK(row.getX() == page.timeline().getX());
        CHECK(row.getWidth() == page.timeline().getWidth());
        CHECK(row.headline() == "+ Add parts");
        CHECK(row.line() == "Drop audio files here, or click to choose them. Each one starts with the song.");
        CHECK(childrenInside(page));

        // Files held: it lights up in place, the same size.
        const auto before = row.getBounds();
        const auto at = onRuler(page);
        page.fileDragEnter(two, at.x, at.y);
        CHECK(row.hot());
        CHECK(row.getBounds() == before);
        page.fileDragExit(two);
        CHECK_FALSE(row.hot());
        CHECK(childrenInside(page));
    }
}

TEST_CASE("files held still over the tracks keep their target, and the tracks never scroll under them", "[songparts]") {
    DemoSession d; auto& s = *d.session;
    ScopedLook look;
    const auto songId = songNamed(s, "First Light");
    const juce::StringArray one{"C:/stems/Keys v2.wav"};
    SongEditorPage page(s);
    page.openSong(songId);
    page.setBounds(0, 0, 1280, 698);
    const auto& view = page.lanesViewport();
    REQUIRE(view.getViewedComponent()->getHeight() > view.getViewHeight());   // the tracks are taller than the view
    const auto keys = partNamed(s, songId, "Keys")->id;
    using Target = SongEditorPage::DropTarget;

    // One file held on a lane that is no part's (the ruler, then the Sections lane): Add, and it stays Add.
    for (const auto at : {onRuler(page), middleOf(page, *page.timeline().lanes()[1])}) {
        const auto scrolled = view.getViewPosition();
        page.fileDragEnter(one, at.x, at.y);
        for (int i = 0; i < 10; ++i) {
            page.fileDragMove(one, at.x, at.y);
            CHECK(page.dropTargetAt(one, at) == Target::Add);
            CHECK(page.addRow().hot());
            CHECK(laneOf(page, keys)->drop() == PartLane::Drop::Dimmed);
            CHECK(view.getViewPosition() == scrolled);
        }
        page.fileDragExit(one);
    }

    // On a part's track: Replace, and it stays Replace.
    const auto onKeys = middleOf(page, *laneOf(page, keys));
    const auto scrolled = view.getViewPosition();
    page.fileDragEnter(one, onKeys.x, onKeys.y);
    for (int i = 0; i < 10; ++i) {
        page.fileDragMove(one, onKeys.x, onKeys.y);
        CHECK(page.dropTargetAt(one, onKeys) == Target::Replace);
        CHECK(laneOf(page, keys)->drop() == PartLane::Drop::Replace);
        CHECK_FALSE(page.addRow().hot());
        CHECK(view.getViewPosition() == scrolled);
    }
    page.fileDragExit(one);
}

TEST_CASE("with no song open nothing is a drop target and there is no add row", "[songparts]") {
    DemoSession d; auto& s = *d.session;
    ScopedLook look;
    SongEditorPage page(s);
    page.openSong({});
    page.setBounds(0, 0, 1280, 698);
    const juce::StringArray one{"C:/stems/Keys v2.wav"};
    for (const auto at : {juce::Point<int>(600, 300), juce::Point<int>(600, 600), juce::Point<int>(20, 20)})
        CHECK(page.dropTargetAt(one, at) == SongEditorPage::DropTarget::None);
    CHECK_FALSE(page.isInterestedInFileDrag(one));
    CHECK_FALSE(page.addRow().isVisible());
    CHECK(childrenInside(page));
}

TEST_CASE("the longer-song warning comes from the numbers, not from the words of a file's name", "[songparts]") {
    DemoSession d; auto& s = *d.session; TempDir files;
    ScopedLook look;
    const auto songId = songNamed(s, "First Light");
    const auto keysId = partNamed(s, songId, "Keys")->id;
    const double length = s.model().song(songId)->lengthSeconds;
    SongEditorPage page(s);
    page.openSong(songId);
    page.setBounds(0, 0, 1280, 698);
    page.timeline().select({EditorSelection::Kind::Part, {}, keysId});

    // A short file whose name has " It's " in it: no warning.
    page.replaceAudio(keysId, writeSine(files.dir().getChildFile("Keys It's Over.wav"), 48000.0, 2, 2.0, 330.0, 0.3f));
    pumpUntil([&] { return page.statusMessage().isNotEmpty(); });
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    REQUIRE(page.newAudioShown(keysId));
    CHECK(page.inspector().partCard().warning().isEmpty());

    // A longer one: the warning shows.
    page.replaceAudio(keysId, writeSine(files.dir().getChildFile("Keys long.wav"), 48000.0, 2, length + 10.0, 330.0, 0.3f));
    pumpUntil([&] { return page.statusMessage().contains("long.wav"); });
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    CHECK(page.inspector().partCard().warning() == "It's 10 s longer than the song's other parts: the song now ends 10 s later.");
}
