#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Session.h"
#include "model/Mics.h"
#include "tests/support/DemoSession.h"
#include "tests/support/Params.h"
#include "tests/support/Pixels.h"
#include "ui/EffectsChainColumn.h"
#include "ui/EffectsWindow.h"
#include "ui/MixerPanel.h"
#include "ui/fx/AutotuneMiniature.h"
#include "ui/fx/AutotunePage.h"
#include "ui/fx/GatePage.h"
#include "ui/fx/PitchGraph.h"

// The effects window on a mic (the live-mics mockup's #autotune): the rig's modules under "EVERY SONG · THE RIG'S", this
// song's Autotune under "THIS SONG · <song>", and the autotune page with its controls, its pitch graph and its footer.

using namespace sqlive;
using sqlive::test::DemoSession;
using ui::fx::TuneKnob;

namespace {

void pump() { juce::MessageManager::getInstance()->runDispatchLoopUntil(30); }

juce::String u(const char* s) { return juce::String::fromUTF8(s); }

double hzOf(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }

juce::MouseEvent eventOn(juce::Component& c, juce::Point<float> at, bool buttonDown) {
    const auto now = juce::Time::getCurrentTime();
    const auto mods = buttonDown ? juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, mods, juce::MouseInputSource::defaultPressure,
                            0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, at, now, 1, false);
}

void click(juce::Component& c) {
    const auto at = c.getLocalBounds().getCentre().toFloat();
    c.mouseDown(eventOn(c, at, true));
    c.mouseUp(eventOn(c, at, false));
}

void press(juce::Button& b) {
    b.triggerClick();
    pump();
}

// The column's sections, moved in (an effect holds its miniature, so a braced list, which copies, can't make them).
using Section = ui::EffectsChainColumn::Section;
std::vector<Section> sections(Section a) {
    std::vector<Section> all;
    all.push_back(std::move(a));
    return all;
}
std::vector<Section> sections(Section a, Section b) {
    auto all = sections(std::move(a));
    all.push_back(std::move(b));
    return all;
}

// A demo session with a mic "Lead vox" on the rig (with a Gate and an EQ), sent to its first output, the first song in
// E minor, open in the Edit page.
struct MicFixture {
    DemoSession d;
    sqlive::test::ScopedLook look;
    app::Session& s = *d.session;
    juce::String songId = d.setlist().entries[0].songId;
    juce::String lead;
    app::EffectsTarget mic;

    MicFixture() {
        REQUIRE(s.commands().run("song.setInfo", sqlive::test::params({{"songId", songId}, {"key", "E minor"}})).ok);
        REQUIRE(s.addMic({}, "Lead vox"));
        lead = s.mics().back().roleId;
        REQUIRE(s.commands().run("mix.setLevel", sqlive::test::params({{"rigId", s.rigId()},
                                                                        {"outputId", s.model().rig(s.rigId())->outputs[0].id},
                                                                        {"roleId", lead}, {"db", -4.0}})).ok);
        mic = app::EffectsTarget{{}, {}, s.rigId(), {}, lead};
        REQUIRE(s.addEffect(mic, "gate"));
        REQUIRE(s.addEffect(mic, "eq"));
        s.setEditFocus(songId);
        pump();
    }
    juce::String songTitle() const { return s.model().song(songId)->title; }
};

}  // namespace

// ---- The pitch graph's arithmetic ----------------------------------------------------------------------------------------

TEST_CASE("note names, pitches and the readout of a reading", "[autotune-page]") {
    CHECK(ui::fx::midiOfHz(440.0) == Catch::Approx(69.0));
    CHECK(ui::fx::midiOfHz(220.0) == Catch::Approx(57.0));
    CHECK(ui::fx::noteNameOf(57) == "A3");
    CHECK(ui::fx::noteNameOf(60) == "C4");
    CHECK(ui::fx::noteNameOf(54) == u("F\xe2\x99\xaf" "3"));

    CHECK(ui::fx::centsText(18.2) == u("+18 \xc2\xa2"));
    CHECK(ui::fx::centsText(-12.4) == u("\xe2\x88\x92" "12 \xc2\xa2"));
    CHECK(ui::fx::centsText(0.3) == u("0 \xc2\xa2"));

    // Sung 18 cents sharp of A3, corrected onto it: the big note, how far off it was, and where it landed.
    const tune::TuneReading reading{(float) hzOf(57.18), (float) hzOf(57.0), true};
    const auto readout = ui::fx::readoutOf(reading);
    CHECK(readout.note == "A3");
    CHECK(readout.sung == u("+18 \xc2\xa2"));
    CHECK(readout.corrected == u("0 \xc2\xa2"));
    CHECK(ui::fx::readoutText(readout) == u("A3 +18 \xc2\xa2 \xe2\x86\x92 0 \xc2\xa2"));

    // Flat of D4, pulled most of the way.
    const auto flat = ui::fx::readoutOf({(float) hzOf(61.6), (float) hzOf(61.95), true});
    CHECK(flat.note == "D4");
    CHECK(ui::fx::readoutText(flat) == u("D4 \xe2\x88\x92" "40 \xc2\xa2 \xe2\x86\x92 \xe2\x88\x92" "5 \xc2\xa2"));

    // Nothing sung: no readout.
    CHECK(ui::fx::readoutText(ui::fx::readoutOf({0.0f, 0.0f, false})).isEmpty());
    CHECK(ui::fx::readoutOf({0.0f, 0.0f, false}).note.isEmpty());
}

TEST_CASE("the graph's note rows run from a D below the readings to an E above them, the scale's notes lit", "[autotune-page]") {
    using ui::fx::NoteRange;
    // Nothing sung yet: the voice's range (Mid D3 to E4, as the mockup's).
    CHECK(ui::fx::noteRangeFor({}, model::TuneVoice::Mid) == NoteRange{50, 64});
    CHECK(ui::fx::noteRangeFor({}, model::TuneVoice::Low) == NoteRange{38, 52});
    CHECK(ui::fx::noteRangeFor({}, model::TuneVoice::High) == NoteRange{62, 76});
    // A phrase from A3 to E4: D3 to E4.
    CHECK(ui::fx::noteRangeFor({57.0, 59.4, 62.0, 64.3}, model::TuneVoice::Mid) == NoteRange{50, 64});
    // Wider: the D at or below the lowest, the E at or above the highest.
    CHECK(ui::fx::noteRangeFor({45.2, 70.1}, model::TuneVoice::Mid) == NoteRange{38, 76});
    // Never fewer than D to the E an octave and a tone above it.
    CHECK(ui::fx::noteRangeFor({62.0, 63.0}, model::TuneVoice::Mid) == NoteRange{62, 76});

    model::AutotuneDoc eMinor;
    eMinor.key = 4;
    eMinor.scale = model::TuneScale::Minor;
    const auto rows = ui::fx::noteRows({50, 64}, ui::fx::notesShown(eMinor), eMinor.key);
    REQUIRE(rows.size() == 15);
    CHECK(rows.front().midi == 64);                                   // the top row first
    CHECK(rows.front().name == "E4");
    CHECK(rows.front().inScale);
    CHECK(rows.front().isKey);
    CHECK(rows.back().midi == 50);
    CHECK(rows.back().name == "D3");
    CHECK(rows.back().inScale);
    CHECK_FALSE(rows.back().isKey);
    const auto row = [&](int midi) { return rows[(std::size_t) (64 - midi)]; };
    CHECK(row(54).inScale);                                           // F#
    CHECK_FALSE(row(53).inScale);                                     // F
    CHECK_FALSE(row(56).inScale);                                     // G#

    // Each note's row is an equal share of the height, the top row's middle half a row down from the top.
    const float share = 300.0f / 15.0f;
    CHECK(ui::fx::yOfMidi(64.0, {50, 64}, 0.0f, 300.0f) == Catch::Approx(share / 2.0f));
    CHECK(ui::fx::yOfMidi(50.0, {50, 64}, 0.0f, 300.0f) == Catch::Approx(300.0f - share / 2.0f));
    CHECK(ui::fx::yOfMidi(57.5, {50, 64}, 0.0f, 300.0f) == Catch::Approx(share / 2.0f + 6.5f * share));
}

// ---- The page's edits ------------------------------------------------------------------------------------------------------

TEST_CASE("the page's edits make the right autotune: key, scale, Custom notes, knobs held to their ranges", "[autotune-page]") {
    model::AutotuneDoc doc;
    doc.key = 4;
    doc.scale = model::TuneScale::Minor;

    CHECK(ui::fx::withKey(doc, 9).key == 9);
    CHECK(ui::fx::withKey(doc, 14).key == 2);                         // held to C..B
    CHECK(ui::fx::scaleText(doc) == "E minor");
    CHECK(ui::fx::scaleText(ui::fx::withKey(ui::fx::withScale(doc, model::TuneScale::Major), 6)) == u("F\xe2\x99\xaf major"));
    CHECK(ui::fx::scaleText(ui::fx::withScale(doc, model::TuneScale::Chromatic)) == "Chromatic");

    // Custom starts from the notes the scale had: E minor's E F# G A B C D.
    const auto custom = ui::fx::withScale(doc, model::TuneScale::Custom);
    CHECK(custom.scale == model::TuneScale::Custom);
    CHECK(custom.notes == std::vector<int>{0, 2, 4, 6, 7, 9, 11});
    CHECK(ui::fx::scaleText(custom) == "Custom");
    // A note switched on a scale that isn't Custom makes it Custom, from the notes it showed.
    const auto withSharp = ui::fx::withNote(doc, 8, true);           // G#
    CHECK(withSharp.scale == model::TuneScale::Custom);
    CHECK(withSharp.notes == std::vector<int>{0, 2, 4, 6, 7, 8, 9, 11});
    CHECK(ui::fx::withNote(withSharp, 2, false).notes == std::vector<int>{0, 4, 6, 7, 8, 9, 11});
    CHECK(ui::fx::withNote(withSharp, 8, true).notes == withSharp.notes);   // on already: as it was

    // The knobs, each held to its range.
    CHECK(ui::fx::withKnob(doc, TuneKnob::Speed, 500.0).speedMs == 400.0);
    CHECK(ui::fx::withKnob(doc, TuneKnob::Speed, -3.0).speedMs == 0.0);
    CHECK(ui::fx::withKnob(doc, TuneKnob::Speed, 55.0).speedMs == 55.0);
    CHECK(ui::fx::withKnob(doc, TuneKnob::Humanize, 150.0).humanize == 100.0);
    CHECK(ui::fx::withKnob(doc, TuneKnob::Tolerance, 80.0).toleranceCents == 50.0);
    CHECK(ui::fx::withKnob(doc, TuneKnob::Vibrato, -1.0).vibrato == 0.0);
    CHECK(ui::fx::knobValue(ui::fx::withKnob(doc, TuneKnob::Tolerance, 10.0), TuneKnob::Tolerance) == 10.0);

    // Their words, verbatim.
    CHECK(juce::String(ui::fx::knobInfo(TuneKnob::Speed).hint) == "0 = robotic");
    CHECK(juce::String(ui::fx::knobInfo(TuneKnob::Humanize).hint) == "long notes");
    CHECK(juce::String(ui::fx::knobInfo(TuneKnob::Tolerance).hint) == "leave close notes");
    CHECK(juce::String(ui::fx::knobInfo(TuneKnob::Vibrato).hint) == "kept");
    CHECK(juce::String(ui::fx::knobInfo(TuneKnob::Speed).name) == "SPEED");
    CHECK(ui::fx::knobText(TuneKnob::Speed, 20.0) == "20 ms");
    CHECK(ui::fx::knobText(TuneKnob::Humanize, 15.0) == "15 %");
    CHECK(ui::fx::knobText(TuneKnob::Tolerance, 10.0) == u("10 \xc2\xa2"));
    CHECK(ui::fx::knobText(TuneKnob::Vibrato, 80.0) == "80 %");

    CHECK(ui::fx::tuneCardText(doc) == u("E minor \xc2\xb7 20 ms"));
    CHECK(ui::fx::songKeyNote("E minor") == u("From the song's key, \xe2\x80\x9c" "E minor\xe2\x80\x9d"));
}

TEST_CASE("the autotune page edits the song's autotune through the session, one undo step a drag", "[autotune-page]") {
    MicFixture f;
    REQUIRE(f.s.addAutotune(f.songId, f.lead));
    f.s.commands().clearHistory();
    ui::fx::AutotunePage page(f.s, f.songId, f.lead);
    page.setBounds(0, 0, 1300, 840);
    CHECK(page.state().doc.key == 4);                                 // from the song's key
    CHECK(page.state().doc.scale == model::TuneScale::Minor);
    CHECK(page.state().songKeyText == "E minor");

    page.setKey(9);
    CHECK(f.s.autotune(f.songId, f.lead)->key == 9);
    page.setScale(model::TuneScale::Custom);
    CHECK(f.s.autotune(f.songId, f.lead)->scale == model::TuneScale::Custom);
    CHECK(f.s.autotune(f.songId, f.lead)->notes == std::vector<int>{0, 2, 4, 5, 7, 9, 11});   // A minor's
    page.setNote(1, true);
    CHECK(f.s.autotune(f.songId, f.lead)->notes == std::vector<int>{0, 1, 2, 4, 5, 7, 9, 11});
    page.setVoice(model::TuneVoice::Low);
    CHECK(f.s.autotune(f.songId, f.lead)->voice == model::TuneVoice::Low);
    page.setFormant(false);
    CHECK_FALSE(f.s.autotune(f.songId, f.lead)->formant);

    // A drag on a knob: every value it passes through is one undo step, and a value past the end is held there.
    const auto before = *f.s.autotune(f.songId, f.lead);
    page.beginGesture();
    page.setKnob(TuneKnob::Speed, 60.0);
    page.setKnob(TuneKnob::Speed, 120.0);
    page.setKnob(TuneKnob::Speed, 900.0);
    page.endGesture();
    CHECK(f.s.autotune(f.songId, f.lead)->speedMs == 400.0);
    f.s.commands().undo();
    CHECK(*f.s.autotune(f.songId, f.lead) == before);
    // The edits before it were each a step of their own.
    for (int i = 0; i < 5; ++i) {
        INFO(i);
        REQUIRE(f.s.commands().canUndo());
        f.s.commands().undo();
    }
    CHECK_FALSE(f.s.commands().canUndo());
    CHECK(f.s.autotune(f.songId, f.lead)->key == 4);

    // The page reads what the session says now.
    page.refresh();
    CHECK(page.state().doc == *f.s.autotune(f.songId, f.lead));
}

TEST_CASE("Apply to every song asks once, then copies all but key and scale", "[autotune-page]") {
    MicFixture f;
    const auto other = f.d.setlist().entries[1].songId;
    REQUIRE(f.s.addAutotune(f.songId, f.lead));
    REQUIRE(f.s.addAutotune(other, f.lead));
    ui::fx::AutotunePage page(f.s, f.songId, f.lead);
    // At the width the window gives it at 1920 px, the button has room for its words (it was once squeezed to 32 px).
    page.setBounds(0, 0, 1300, 620);
    bool found = false;
    for (auto* child : page.getChildren())
        if (auto* button = dynamic_cast<juce::Button*>(child); button != nullptr && button->getButtonText().startsWith("Apply to every song")) {
            found = true;
            CHECK(button->getWidth() > 100);
        }
    CHECK(found);
    page.beginGesture();
    page.setKnob(TuneKnob::Humanize, 35.0);
    page.endGesture();

    int asked = 0;
    std::function<void()> yes;
    page.confirm = [&](const juce::String& question, std::function<void()> then) {
        ++asked;
        CHECK(question.isNotEmpty());
        yes = std::move(then);
    };
    page.askApplyToAll();
    CHECK(asked == 1);
    CHECK(f.s.autotune(other, f.lead)->humanize == 0.0);             // nothing yet: it waits for the answer
    REQUIRE(yes);
    yes();
    CHECK(f.s.autotune(other, f.lead)->humanize == 35.0);
    CHECK(f.s.commands().undoWords() == "apply Autotune on Lead vox to every song");
}

// ---- The chain column's sections -------------------------------------------------------------------------------------------

TEST_CASE("the chain column holds sections: one plain one for parts, two headed ones for a mic", "[autotune-page]") {
    juce::ScopedJuceInitialiser_GUI gui;
    ui::EffectsChainColumn column;
    column.setBounds(0, 0, ui::EffectsChainColumn::width, 800);

    // One section without a heading: as it always was.
    std::vector<ui::EffectsChainColumn::Effect> one(1);
    one[0].kind = "eq";
    column.setSections(sections({{}, std::move(one), true}));
    CHECK(column.sectionCount() == 1);
    CHECK(column.heading(0).isEmpty());
    CHECK(column.cardCount() == 1);
    CHECK(column.slotsText() == "1 of 4 slots used.");

    // A mic: the rig's modules, then this song's Autotune, or + Autotune.
    std::vector<ui::EffectsChainColumn::Effect> rig(2);
    rig[0].kind = "gate";
    rig[1].kind = "eq";
    std::vector<ui::EffectsChainColumn::Effect> song(1);
    song[0].kind = "autotune";
    song[0].detail = u("E minor \xc2\xb7 20 ms");
    column.setSections(sections({u("EVERY SONG \xc2\xb7 THE RIG'S"), std::move(rig), true},
                                {u("THIS SONG \xc2\xb7 FIRST LIGHT"), std::move(song), false}));
    REQUIRE(column.sectionCount() == 2);
    CHECK(column.heading(0) == u("EVERY SONG \xc2\xb7 THE RIG'S"));
    CHECK(column.heading(1) == u("THIS SONG \xc2\xb7 FIRST LIGHT"));
    REQUIRE(column.cardCount() == 3);
    CHECK(column.card(2).kind() == "autotune");
    CHECK(column.card(2).detail() == u("E minor \xc2\xb7 20 ms"));
    CHECK(column.card(0).getBottom() < column.addButton().getY());   // the rig's add button under its cards
    CHECK(column.addButton().getBottom() < column.card(2).getY());   // and the song's section under it
    CHECK(column.tuneAddButton() == nullptr);                         // it has one: no + Autotune

    int switched = -1, selected = -1;
    juce::String added;
    column.onSwitch = [&](int index, bool) { switched = index; };
    column.onSelect = [&](int index) { selected = index; };
    column.onAdd = [&](const juce::String& kind) { added = kind; };
    press(column.card(2).powerButton());
    CHECK(switched == 2);
    click(column.card(2));
    CHECK(selected == 2);

    // None in this song: "+ Autotune", which adds it.
    std::vector<ui::EffectsChainColumn::Effect> rig2(1);
    rig2[0].kind = "gate";
    column.setSections(sections({u("EVERY SONG \xc2\xb7 THE RIG'S"), std::move(rig2), true}, {u("THIS SONG \xc2\xb7 FIRST LIGHT"), {}, true, "autotune"}));
    CHECK(column.cardCount() == 1);
    auto* tuneAdd = column.tuneAddButton();
    REQUIRE(tuneAdd != nullptr);
    CHECK(tuneAdd->getButtonText() == "+ Autotune");
    press(*tuneAdd);
    CHECK(added == "autotune");
}

// ---- The window on a mic ---------------------------------------------------------------------------------------------------

TEST_CASE("the effects window on a mic: the rig's modules, then this song's Autotune", "[autotune-page]") {
    MicFixture f;
    ui::EffectsWindow window(f.s);
    window.setBounds(0, 0, 1600, 960);

    window.show(f.mic, 0);
    REQUIRE(window.isOpen());
    CHECK(window.title() == "Lead vox");
    CHECK(window.subtitle() == u("Mic \xc2\xb7 heard on every output Lead vox goes to"));
    CHECK(dynamic_cast<smartq::GatePage*>(window.page()) != nullptr);
    auto& column = window.column();
    REQUIRE(column.sectionCount() == 2);
    CHECK(column.heading(0) == u("EVERY SONG \xc2\xb7 THE RIG'S"));
    CHECK(column.heading(1) == u("THIS SONG \xc2\xb7 ") + f.songTitle().toUpperCase());
    CHECK(column.cardCount() == 2);                                   // no autotune in this song yet
    REQUIRE(column.tuneAddButton() != nullptr);

    // The add menu offers the mic's kinds.
    column.openAddMenu();
    REQUIRE(column.addMenu() != nullptr);
    juce::StringArray kinds;
    for (int i = 0; i < column.addMenu()->itemCount(); ++i) kinds.add(column.addMenu()->item(i).choice().kind);
    CHECK(kinds == juce::StringArray{"gate", "eq", "dynamic", "deess"});
    column.closeAddMenu();

    // + Autotune adds it, and shows its page; the footer says the mic's delay.
    press(*column.tuneAddButton());
    pump();
    REQUIRE(f.s.autotune(f.songId, f.lead).has_value());
    REQUIRE(column.cardCount() == 3);
    CHECK(column.card(2).kind() == "autotune");
    CHECK(column.card(2).detail() == u("E minor \xc2\xb7 20 ms"));
    CHECK(window.shownIndex() == 2);
    auto* page = dynamic_cast<ui::fx::AutotunePage*>(window.page());
    REQUIRE(page != nullptr);
    CHECK(f.s.tuneHeldOpen(f.lead));                                  // on while its page is open, even stopped
    const int delay = f.s.mics()[0].delaySamples;
    REQUIRE(delay > 0);
    CHECK(window.footer().delay.startsWith("Autotune delay " + juce::String(1000.0 * delay / f.s.sampleRate(), 1) + " ms"));
    CHECK(window.footer().note == u("On while this page is open, even stopped \xc2\xb7 every change is one undo step"));

    // Its power dot switches it; a rig card's page lets go of the hold.
    press(column.card(2).powerButton());
    pump();
    CHECK_FALSE(f.s.autotune(f.songId, f.lead)->on);
    click(column.card(1));
    CHECK(window.shownIndex() == 1);
    CHECK_FALSE(f.s.tuneHeldOpen(f.lead));
    CHECK(window.footer().note == "Every change is one undo step");

    // Removing it leaves + Autotune.
    click(column.card(2));
    CHECK(f.s.tuneHeldOpen(f.lead));
    press(column.card(2).removeButton());
    pump();
    CHECK_FALSE(f.s.autotune(f.songId, f.lead).has_value());
    CHECK(column.cardCount() == 2);
    CHECK(column.tuneAddButton() != nullptr);
    CHECK_FALSE(f.s.tuneHeldOpen(f.lead));
    CHECK(sqlive::test::childrenInside(window));
}

TEST_CASE("showTune opens the window on the song's Autotune and holds it on until it closes", "[autotune-page]") {
    MicFixture f;
    REQUIRE(f.s.addAutotune(f.songId, f.lead));
    pump();
    ui::EffectsWindow window(f.s);
    window.setBounds(0, 0, 1600, 960);

    window.showTune(f.songId, f.lead);
    REQUIRE(window.isOpen());
    CHECK(window.target().micRoleId == f.lead);
    CHECK(window.shownIndex() == 2);
    REQUIRE(dynamic_cast<ui::fx::AutotunePage*>(window.page()) != nullptr);
    CHECK(f.s.tuneHeldOpen(f.lead));
    window.step(1.0 / 30.0);                                          // the graph reads the mic's history
    const auto image = window.createComponentSnapshot(window.getLocalBounds());
    CHECK(sqlive::test::hasColour(image, theme::tuneViolet));

    window.close();
    CHECK_FALSE(window.isOpen());
    CHECK_FALSE(f.s.tuneHeldOpen(f.lead));

    // A song without autotune for the mic: + Autotune on the strip adds it as the window opens on it.
    const auto other = f.d.setlist().entries[1].songId;
    window.showTune(other, f.lead);
    REQUIRE(window.isOpen());
    CHECK(f.s.autotune(other, f.lead).has_value());
    CHECK(dynamic_cast<ui::fx::AutotunePage*>(window.page()) != nullptr);

    // Never in Show mode; entering it closes the window and lets go.
    f.s.enterShow();
    pump();
    CHECK_FALSE(window.isOpen());
    CHECK_FALSE(f.s.tuneHeldOpen(f.lead));
    window.showTune(f.songId, f.lead);
    CHECK_FALSE(window.isOpen());
}

TEST_CASE("the autotune card's miniature and the page paint", "[autotune-page]") {
    MicFixture f;
    REQUIRE(f.s.addAutotune(f.songId, f.lead));
    ui::fx::AutotuneMiniature miniature;
    miniature.setBounds(0, 0, 236, 58);
    CHECK_FALSE(miniature.update(1.0 / 30.0));
    CHECK(sqlive::test::hasColour(miniature.createComponentSnapshot(miniature.getLocalBounds()), theme::tuneViolet));

    ui::fx::AutotunePage page(f.s, f.songId, f.lead);
    page.setBounds(0, 0, 1300, 840);
    page.update(1.0 / 30.0);
    CHECK(page.graph().range() == ui::fx::NoteRange{50, 64});
    CHECK(page.graph().legend() == "Notes of E minor");
    CHECK(sqlive::test::childrenInside(page));
    page.createComponentSnapshot(page.getLocalBounds());
}
