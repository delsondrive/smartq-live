#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "app/ControlInput.h"
#include "app/Controls.h"
#include "app/MidiEcho.h"
#include "app/MidiPorts.h"
#include "app/ShowController.h"
#include "model/ActionNames.h"
#include "tests/support/AllocGuard.h"
#include "tests/support/DemoSession.h"
#include "tests/support/MidiParams.h"
#include "tests/support/Params.h"

using namespace sqlive;
using namespace sqlive::app;
using sqlive::test::binding;
using sqlive::test::DemoSession;
using sqlive::test::params;

namespace {
// A demo session in Show mode with the given controls, a ShowController that performs what it acts on (and notes it), and a
// ControlInput that never opens a real MIDI input.
struct Pedals {
    DemoSession d;
    Session& s = *d.session;
    std::vector<Action> seen;
    std::unique_ptr<ShowController> show;
    std::unique_ptr<ControlInput> input;

    explicit Pedals(std::initializer_list<std::pair<const char*, juce::var>> controls) {
        for (auto& [action, b] : controls) REQUIRE(s.commands().run("controls.set", params({{"action", action}, {"binding", b}})).ok);
        s.enterShow();
        show = std::make_unique<ShowController>(s);
        show->onAction = [this](Action a) { seen.push_back(a); s.perform(a); s.advanceWithoutDevice(4800); };
        input = std::make_unique<ControlInput>(s, *show, [] { return juce::StringArray(); }, ControlInput::InputOpener());
    }
    void cc(int channel, int number, int value, double t) { input->handle(juce::MidiMessage::controllerEvent(channel, number, value), t); }
    void noteOn(int channel, int note, double t) { input->handle(juce::MidiMessage::noteOn(channel, note, 0.8f), t); }
    void noteOff(int channel, int note, double t) { input->handle(juce::MidiMessage::noteOff(channel, note), t); }
    void program(int channel, int number, double t) { input->handle(juce::MidiMessage::programChange(channel, number), t); }
    void space(double down, double up) { show->keyDown(ShowKey::Space, down);  show->keyUp(ShowKey::Space, up); }
    void drain() { juce::MessageManager::getInstance()->runDispatchLoopUntil(50); }
};
}  // namespace

TEST_CASE("the control map has defaults and takes the band's choices", "[controls]") {
    ControlMap defaults({});
    CHECK(defaults.actionForKey(juce::KeyPress::spaceKey, 0) == Action::Start);
    CHECK(defaults.actionForKey(juce::KeyPress::rightKey, 0) == Action::NextSongLater);
    CHECK_FALSE(defaults.actionForKey('q', 0).has_value());
    std::map<juce::String, model::ControlBinding> band;
    band["start"] = {'q', 0, model::MidiKind::Control, 10, 64};                           // Q, and CC 64 on channel 10
    band["nextSongLater"] = {juce::KeyPress::rightKey, 0, model::MidiKind::Note, 0, 36};   // and note 36 on any channel
    ControlMap map(band);
    CHECK(map.actionForKey('q', 0) == Action::Start);
    CHECK_FALSE(map.actionForKey(juce::KeyPress::spaceKey, 0).has_value());
    auto down = map.actionForMidi(juce::MidiMessage::controllerEvent(10, 64, 127));
    REQUIRE(down.has_value());  CHECK(down->action == Action::Start);  CHECK(down->down);
    CHECK_FALSE(map.actionForMidi(juce::MidiMessage::controllerEvent(10, 64, 0))->down);
    CHECK_FALSE(map.actionForMidi(juce::MidiMessage::controllerEvent(9, 64, 127)).has_value());    // the wrong channel
    CHECK(map.actionForMidi(juce::MidiMessage::noteOn(3, 36, 0.8f))->action == Action::NextSongLater);
    CHECK(ControlMap::describe(band["start"]) == "Q");             // the key when there is one
    CHECK(ControlMap::describeKey(band["start"]) == "Q");  CHECK(ControlMap::describeMidi(band["start"]) == "CC 64, ch 10");
    CHECK(ControlMap::describeKey(ControlMap::defaultFor(Action::Start)) == "Space");
    CHECK(ControlMap::describe({0, 0, model::MidiKind::Control, 10, 64}) == "CC 64, ch 10");
    CHECK(ControlMap::describe({0, 0, model::MidiKind::Note, 0, 36}) == "Note 36");
    CHECK(ControlMap::describe({}) == "");
    CHECK(actionTitle(Action::Start) == "Start the song");  CHECK(actionName(Action::NextSongEarlier) == "nextSongEarlier");
    CHECK(ControlMap::bindingFromMidi(juce::MidiMessage::programChange(1, 3))->midiKind == model::MidiKind::Program);
    CHECK_FALSE(ControlMap::bindingFromMidi(juce::MidiMessage::midiClock()).has_value());
    CHECK_FALSE(ControlMap::bindingFromMidi(juce::MidiMessage::controllerEvent(1, 64, 0)).has_value());   // a release teaches nothing
}
TEST_CASE("every action's name comes back to it", "[controls]") {
    CHECK(allActions().size() == model::actionInfos().size());
    for (auto a : allActions()) CHECK(actionFromName(actionName(a)) == a);
    CHECK_FALSE(actionFromName("dance").has_value());
}
TEST_CASE("a pedal acts once per press, even when it sends a stream", "[controls]") {
    // An expression pedal on CC 11, and Start on note 36 too.
    Pedals p({{"nextSongLater", binding(0, 1, 1, 11)}, {"start", binding(juce::KeyPress::spaceKey, 2, 10, 36)}});
    double t = 0.0;
    for (int v : {10, 40, 70, 90, 127, 100, 66, 64, 80}) p.cc(1, 11, v, t += 0.1);       // up through 64 once
    CHECK(p.seen == std::vector{Action::NextSongLater});
    for (int v : {50, 20, 0, 30, 90}) p.cc(1, 11, v, t += 0.1);                          // down, then up again
    CHECK(p.seen.size() == 2);
    p.noteOn(10, 36, 10.0);  p.noteOff(10, 36, 10.1);
    CHECK(p.seen.back() == Action::Start);
    p.noteOn(10, 36, 15.0);  p.show->tick(16.01);                                         // held during the song: a pad only taps
    p.noteOff(10, 36, 16.5);
    CHECK(p.seen.size() == 3);
    CHECK(p.s.now().playing);
}
TEST_CASE("a controller that wavers about halfway, or bounces, is one press", "[controls]") {
    Pedals p({{"nextSongLater", binding(0, 1, 1, 11)}});
    double t = 0.0;
    for (int v : {63, 64, 63, 64, 63, 64, 40, 64}) p.cc(1, 11, v, t += 0.2);             // never back down to 31
    CHECK(p.seen.size() == 1);
    p.cc(1, 11, 0, 5.0);
    p.cc(1, 11, 127, 6.0);  p.cc(1, 11, 0, 6.002);  p.cc(1, 11, 127, 6.004);             // a switch that bounces
    CHECK(p.seen.size() == 2);
}
TEST_CASE("a switch that only ever sends 127 acts on every press", "[controls]") {
    Pedals p({{"nextSongLater", binding(0, 1, 1, 20)}});
    p.cc(1, 20, 127, 1.0);  p.cc(1, 20, 127, 2.0);  p.cc(1, 20, 127, 3.0);
    p.cc(1, 20, 127, 3.01);                                                               // the same press, sent twice
    CHECK(p.seen == std::vector{Action::NextSongLater, Action::NextSongLater, Action::NextSongLater});
}
TEST_CASE("a controller on Start never stops the song, however it is tapped", "[controls]") {
    Pedals p({{"start", binding(juce::KeyPress::spaceKey, 1, 10, 64)}});                // a latching footswitch
    p.cc(10, 64, 127, 1.0);
    REQUIRE(p.seen == std::vector{Action::Start});
    for (int i = 0; i < 6; ++i) {
        const double t = 2.0 + 2.0 * i;
        p.cc(10, 64, i % 2 == 0 ? 0 : 127, t);
        p.show->tick(t + 1.5);
    }
    CHECK(p.seen == std::vector{Action::Start});
    CHECK(p.s.now().playing);
    CHECK_FALSE(p.show->isWatching());
}
TEST_CASE("a pad that sends only note-ons, or toggles, never stops a song on one tap", "[controls]") {
    SECTION("note-ons only, on Start") {
        Pedals p({{"start", binding(juce::KeyPress::spaceKey, 2, 10, 36)}});
        p.noteOn(10, 36, 1.0);  p.noteOn(10, 36, 3.0);  p.show->tick(4.5);  p.show->tick(6.0);
        CHECK(p.seen == std::vector{Action::Start});
    }
    SECTION("toggling, on Start") {
        Pedals p({{"start", binding(juce::KeyPress::spaceKey, 2, 10, 36)}});
        p.noteOn(10, 36, 1.0);  p.noteOff(10, 36, 2.0);  p.noteOn(10, 36, 3.0);  p.show->tick(4.5);  p.show->tick(6.0);
        CHECK(p.seen == std::vector{Action::Start});
    }
    SECTION("note-ons only, on Stop") {
        Pedals p({{"stop", binding(0, 2, 10, 40)}});
        p.space(1.0, 1.1);
        p.noteOn(10, 40, 2.0);  p.show->tick(3.5);  p.noteOn(10, 40, 5.0);  p.show->tick(6.5);
        CHECK(p.seen == std::vector{Action::Start});
    }
    SECTION("toggling, on Stop") {
        Pedals p({{"stop", binding(0, 2, 10, 40)}});
        p.space(1.0, 1.1);
        p.noteOn(10, 40, 2.0);  p.show->tick(3.5);  p.noteOff(10, 40, 5.0);  p.show->tick(6.5);
        CHECK(p.seen == std::vector{Action::Start});
    }
}
TEST_CASE("Stop on a pedal needs two taps within a second, at least 150 ms apart; on a key, a one-second hold", "[controls]") {
    SECTION("a controller") {
        Pedals p({{"stop", binding(0, 1, 10, 65)}});
        p.space(1.0, 1.1);
        p.cc(10, 65, 127, 2.0);  p.cc(10, 65, 0, 2.1);
        CHECK(p.seen == std::vector{Action::Start});
        p.cc(10, 65, 127, 4.0);  p.cc(10, 65, 0, 4.1);  p.cc(10, 65, 127, 4.6);         // 2 s after the first: a first press again
        CHECK(p.seen == std::vector{Action::Start, Action::Stop});
    }
    SECTION("a note") {
        Pedals p({{"stop", binding(0, 2, 10, 40)}});
        p.space(1.0, 1.1);
        p.noteOn(10, 40, 2.0);  p.noteOff(10, 40, 2.06);  p.noteOn(10, 40, 2.12);  p.noteOff(10, 40, 2.18);   // too quick
        CHECK(p.seen == std::vector{Action::Start});
        p.noteOn(10, 40, 2.4);
        CHECK(p.seen == std::vector{Action::Start, Action::Stop});
    }
    SECTION("a program change") {
        Pedals p({{"stop", binding(0, 3, 10, 7)}});
        p.space(1.0, 1.1);
        p.program(10, 7, 2.0);  p.program(10, 7, 2.004);                                  // sent twice, by a merger
        CHECK(p.seen == std::vector{Action::Start});
        p.program(10, 7, 4.0);  p.program(10, 7, 4.5);
        CHECK(p.seen == std::vector{Action::Start, Action::Stop});
    }
    SECTION("a key") {
        Pedals p({{"stop", binding('S')}});
        p.space(1.0, 1.1);
        p.show->keyDown('S', 0, 2.0);  p.show->keyUp('S', 2.2);                          // a tap
        CHECK(p.seen == std::vector{Action::Start});
        p.show->keyDown('s', 0, 3.0);  p.show->tick(3.5);
        CHECK(p.show->holdProgress() == Catch::Approx(0.5).margin(0.02));
        p.show->tick(4.01);
        CHECK(p.seen == std::vector{Action::Start, Action::Stop});
    }
}
TEST_CASE("a Stop tap before the song starts doesn't count toward stopping it", "[controls]") {
    Pedals p({{"stop", binding(0, 1, 10, 65)}});
    p.cc(10, 65, 127, 1.0);  p.cc(10, 65, 0, 1.1);                                       // nothing plays yet
    p.space(1.2, 1.3);
    p.cc(10, 65, 127, 1.6);                                                               // one tap during the song
    CHECK(p.seen == std::vector{Action::Start});
    p.cc(10, 65, 0, 1.7);  p.cc(10, 65, 127, 2.0);                                       // and a second: stop
    CHECK(p.seen == std::vector{Action::Start, Action::Stop});
}
TEST_CASE("a Stop tap in one song doesn't count toward stopping a song started from outside", "[controls]") {
    Pedals p({{"stop", binding(0, 1, 10, 65)}});
    p.space(1.0, 1.1);  p.s.advanceWithoutDevice(48000 * 3);
    p.cc(10, 65, 127, 2.0);  p.cc(10, 65, 0, 2.1);                                       // one tap in the first song
    // The top bar's ▶ held to stop, the next song chosen and ▶ pressed: straight to the session, not through here.
    p.s.perform(Action::Stop);  p.s.advanceWithoutDevice(4800);
    p.s.chooseNext(1);
    p.s.perform(Action::Start);  p.s.advanceWithoutDevice(4800);
    REQUIRE(p.s.now().playing);
    REQUIRE(p.s.now().playingIndex == 1);
    p.cc(10, 65, 127, 2.5);                                                               // within a second of the first tap
    CHECK(p.seen == std::vector{Action::Start});                                          // a first tap in this song
    p.cc(10, 65, 0, 2.6);  p.cc(10, 65, 127, 2.9);
    CHECK(p.seen == std::vector{Action::Start, Action::Stop});
}
TEST_CASE("a Stop tap doesn't count toward stopping the same song started again from outside", "[controls]") {
    Pedals p({{"stop", binding(0, 1, 10, 65)}});
    p.space(1.0, 1.1);  p.s.advanceWithoutDevice(48000 * 3);
    p.cc(10, 65, 127, 2.0);  p.cc(10, 65, 0, 2.1);                                       // one tap, 3 s into the first song
    // The top bar's ▶ held to stop it, the same song chosen again and ▶ pressed: straight to the session.
    p.s.perform(Action::Stop);  p.s.advanceWithoutDevice(4800);
    p.s.chooseNext(0);
    p.s.perform(Action::Start);  p.s.advanceWithoutDevice(4800);
    REQUIRE(p.s.now().playing);
    REQUIRE(p.s.now().playingIndex == 0);                                                 // the same entry, from the top
    p.cc(10, 65, 127, 2.5);                                                               // within a second of the first tap
    CHECK(p.seen == std::vector{Action::Start});
    p.cc(10, 65, 0, 2.6);  p.cc(10, 65, 127, 2.9);
    CHECK(p.seen == std::vector{Action::Start, Action::Stop});
}
TEST_CASE("a pedal stuck down never blocks the keyboard's Start or its hold to stop", "[controls]") {
    Pedals p({{"start", binding(juce::KeyPress::spaceKey, 2, 10, 36)}});
    p.noteOn(10, 36, 1.0);                                                                // and never let go
    REQUIRE(p.seen == std::vector{Action::Start});
    p.show->keyDown(ShowKey::Escape, 2.0);  p.show->keyUp(ShowKey::Escape, 2.1);  p.show->keyDown(ShowKey::Escape, 2.3);
    p.show->keyUp(ShowKey::Escape, 2.4);
    p.space(5.0, 5.1);
    CHECK(p.seen == std::vector{Action::Start, Action::Stop, Action::Start});
    p.show->keyDown(ShowKey::Space, 8.0);  p.show->tick(9.01);
    CHECK(p.seen.back() == Action::Stop);
    CHECK(p.seen.size() == 4);
}
TEST_CASE("learning takes the next press instead of acting on it", "[controls]") {
    DemoSession d; auto& s = *d.session;
    app::ShowController show(s); int actions = 0; show.onAction = [&](Action) { ++actions; };
    app::ControlInput input(s, show, [] { return juce::StringArray(); }, {});
    std::optional<model::ControlBinding> learned;
    CHECK_FALSE(input.learning().has_value());
    input.learn(Action::NextSongLater, [&](model::ControlBinding b) { learned = b; });
    CHECK(input.learning() == Action::NextSongLater);
    input.handle(juce::MidiMessage::midiClock(), 0.0);
    input.handle(juce::MidiMessage::noteOn(10, 40, 0.5f), 0.1);
    REQUIRE(learned.has_value());
    CHECK(learned->midiKind == model::MidiKind::Note);  CHECK(learned->midiChannel == 10);  CHECK(learned->midiNumber == 40);
    CHECK_FALSE(input.learning().has_value());  CHECK(actions == 0);
}
TEST_CASE("a bound pedal does nothing in Edit mode, except to be learned", "[controls]") {
    DemoSession d; auto& s = *d.session;
    REQUIRE(s.commands().run("controls.set", params({{"action", "start"}, {"binding", binding(juce::KeyPress::spaceKey, 1, 10, 64)}})).ok);
    REQUIRE(s.mode() == Mode::Edit);
    app::ShowController show(s); int actions = 0; show.onAction = [&](Action) { ++actions; };
    app::ControlInput input(s, show, [] { return juce::StringArray(); }, {});
    input.handle(juce::MidiMessage::controllerEvent(10, 64, 127), 1.0);
    input.handle(juce::MidiMessage::controllerEvent(10, 64, 0), 1.1);
    CHECK(actions == 0);  CHECK_FALSE(s.now().playing);
    std::optional<model::ControlBinding> learned;
    input.learn(Action::NextSongLater, [&](model::ControlBinding b) { learned = b; });
    input.handle(juce::MidiMessage::controllerEvent(10, 64, 127), 2.0);
    REQUIRE(learned.has_value());                                   // learning takes it
    CHECK(learned->midiNumber == 64);  CHECK(actions == 0);
}
TEST_CASE("learning never takes a pedal on the move, or a note pressed again while down", "[controls]") {
    Pedals p({{"start", binding(juce::KeyPress::spaceKey, 2, 10, 36)}});
    p.cc(1, 11, 100, 1.0);                                                                // an expression pedal, already up
    p.noteOn(10, 36, 1.5);                                                                // the Start pad, never let go
    REQUIRE(p.seen == std::vector{Action::Start});
    std::optional<model::ControlBinding> learned;
    p.input->learn(Action::NextSongLater, [&](model::ControlBinding b) { learned = b; });
    p.cc(1, 11, 110, 2.0);  p.cc(1, 11, 120, 2.1);
    p.noteOn(10, 36, 3.0);                                                                // pressed again, still down
    CHECK_FALSE(learned.has_value());
    CHECK(p.input->learning() == Action::NextSongLater);
    p.cc(1, 11, 0, 4.0);  p.cc(1, 11, 90, 4.5);
    REQUIRE(learned.has_value());
    CHECK(learned->midiKind == model::MidiKind::Control);  CHECK(learned->midiChannel == 1);  CHECK(learned->midiNumber == 11);
    CHECK(p.seen.size() == 1);
}
TEST_CASE("a switch that only ever sends 127 can be learned again", "[controls]") {
    Pedals p({{"nextSongLater", binding(0, 1, 1, 20)}});
    p.cc(1, 20, 127, 1.0);
    REQUIRE(p.seen == std::vector{Action::NextSongLater});
    std::optional<model::ControlBinding> learned;
    p.input->learn(Action::NextSongEarlier, [&](model::ControlBinding b) { learned = b; });
    p.cc(1, 20, 127, 2.0);                                                                // its next press, with no release between
    REQUIRE(learned.has_value());
    CHECK(learned->midiKind == model::MidiKind::Control);  CHECK(learned->midiNumber == 20);
    CHECK(p.seen.size() == 1);
}
TEST_CASE("only what crosses is queued, so a stream never crowds out a press", "[controls]") {
    Pedals p({{"nextSongLater", binding(0, 1, 1, 20)}});
    for (int i = 0; i < 5000; ++i) p.input->receive(juce::MidiMessage::controllerEvent(1, 11, 40 + i % 20));   // never crosses
    p.input->receive(juce::MidiMessage::controllerEvent(1, 20, 127));
    p.drain();
    CHECK(p.seen == std::vector{Action::NextSongLater});
}
TEST_CASE("MIDI inputs are opened only while the band uses a pedal, or one is being learned", "[controls]") {
    DemoSession d; auto& s = *d.session;
    ShowController show(s);
    int opened = 0;
    auto lister = [] { return juce::StringArray{"Pads"}; };
    auto opener = [&](const juce::String&, juce::MidiInputCallback*) { ++opened;  return std::unique_ptr<juce::MidiInput>(); };
    {
        ControlInput input(s, show, lister, opener);
        CHECK(opened == 0);                                                               // the band uses no pedal
        input.learn(Action::Stop, [](model::ControlBinding) {});
        CHECK(opened == 1);
    }
    REQUIRE(s.commands().run("controls.set", params({{"action", "start"}, {"binding", binding(juce::KeyPress::spaceKey, 2, 10, 36)}})).ok);
    ControlInput input(s, show, lister, opener);
    CHECK(opened == 2);
}
TEST_CASE("a learned key works, and a held button is watched like a held key", "[controls]") {
    DemoSession d; auto& s = *d.session;
    s.commands().run("controls.set", params({{"action", "start"}, {"binding", binding('q')}}));
    s.enterShow();
    app::ShowController show(s); std::vector<Action> seen; show.onAction = [&](Action a) { seen.push_back(a); s.perform(a); s.advanceWithoutDevice(4800); };
    show.keyDown(juce::KeyPress::spaceKey, 0, 0.5);  show.keyUp(juce::KeyPress::spaceKey, 0.6);
    CHECK(seen.empty());                                            // Space no longer starts
    show.keyDown('q', 0, 1.0);  show.keyUp('q', 1.1);
    REQUIRE(seen == std::vector{Action::Start});
    show.buttonDown(Action::Start, 5.0, PedalKind::Held);           // held while the song plays
    CHECK(show.isWatching());                                       // the 30 Hz timer runs for a held button too
    show.buttonUp(Action::Start, 5.2);
    CHECK_FALSE(show.isWatching());
    show.buttonDown(Action::Start, 6.0, PedalKind::Tap);            // a tap is never held
    CHECK_FALSE(show.isWatching());
}
TEST_CASE("a pedalboard echoing the app's own MIDI back through Thru presses nothing", "[controls]") {
    DemoSession d; auto& s = *d.session;
    // Note 37, any channel.
    REQUIRE(s.commands().run("controls.set", params({{"action", "section2"}, {"binding", binding('2', 2, 0, 37)}})).ok);
    s.enterShow();
    app::ShowController show(s); std::vector<Action> seen; show.onAction = [&](Action a) { seen.push_back(a); };
    app::ControlInput input(s, show, [] { return juce::StringArray(); }, {});
    const std::uint8_t note[3] = {0x90, 37, 100};
    s.midiEcho().sent("Pedalboard", note, 3, 1.000);               // the app sent it to a device on the port "Pedalboard"
    input.handle(juce::MidiMessage(0x90, 37, 100), 1.010, "Pedalboard");   // back through that device's Thru 10 ms later
    CHECK(seen.empty());
    input.handle(juce::MidiMessage(0x80, 37, 0), 1.100, "Pedalboard");
    input.handle(juce::MidiMessage(0x90, 37, 100), 1.200, "Pedalboard");   // 200 ms later: a real press
    CHECK(seen == std::vector{Action::Section2});
    input.handle(juce::MidiMessage(0x80, 37, 0), 1.900, "Pads");
    s.midiEcho().sent("Pedalboard", note, 3, 2.000);
    input.handle(juce::MidiMessage(0x90, 37, 100), 2.005, "Pads");         // the same bytes on another input: a real press
    CHECK(seen.size() == 2);
}
TEST_CASE("what the app sends to a port is noted, so its echo is no press", "[controls]") {
    DemoSession d; auto& s = *d.session;
    // Program 4, any channel.
    REQUIRE(s.commands().run("controls.set", params({{"action", "stop"}, {"binding", binding(0, 3, 0, 4)}})).ok);
    const auto g1 = s.commands().run("device.add", params({{"name", "Pedalboard"}})).value.toString();
    s.commands().run("rig.setMidi", params({{"rigId", s.rigId()}, {"deviceId", g1}, {"channel", 1},
                                            {"computerId", s.settings().computerName()}, {"port", "Pedalboard"}}));
    struct Quiet : app::MidiPorts::Output { void send(const std::uint8_t*, int) override {} };
    app::MidiPorts ports(s, [] { return juce::StringArray{"Pedalboard"}; },
                         [](const juce::String&) { return std::unique_ptr<app::MidiPorts::Output>(std::make_unique<Quiet>()); });
    s.attachMidi(&ports);  ports.refresh();
    s.enterShow();
    app::ShowController show(s); std::vector<Action> seen; show.onAction = [&](Action a) { seen.push_back(a); };
    app::ControlInput input(s, show, [] { return juce::StringArray(); }, {});
    model::MidiMessageDoc program;  program.program = 4;
    s.perform(Action::Start);  s.advanceWithoutDevice(4800);
    ports.sendNow(g1, {program});                                  // "Send now": program 4 on channel 1
    const double sentAt = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    input.handle(juce::MidiMessage::programChange(1, 4), sentAt + 0.005, "Pedalboard");   // the Thru's echo
    input.handle(juce::MidiMessage::programChange(1, 4), sentAt + 0.4, "Pedalboard");     // a real tap
    CHECK(seen.empty());                                           // one tap of Stop: nothing yet
    input.handle(juce::MidiMessage::programChange(1, 4), sentAt + 0.8, "Pedalboard");     // and a second
    CHECK(seen == std::vector{Action::Stop});                      // the echo wasn't the first of the two
    s.attachMidi(nullptr);
}
TEST_CASE("the MIDI echo allocates nothing once made", "[controls]") {
    app::MidiEcho echo;
    const juce::String port("Pedalboard"), other("Pads");
    const juce::MidiMessage message(0xB0, 64, 127);
    const std::uint8_t bytes[3] = {0xB0, 64, 127};
    bool echoed = false, elsewhere = true, late = true;
    {
        test::AllocGuard guard;
        for (int i = 0; i < 2000; ++i) echo.sent(port, bytes, 3, 1.0 + i * 0.0001);   // round the ring several times
        echoed = echo.isEcho(port, message, 1.2049);
        elsewhere = echo.isEcho(other, message, 1.2049);
        late = echo.isEcho(port, message, 1.3);
    }
    CHECK(test::allocationCount() == 0);  CHECK(test::deallocationCount() == 0);
    CHECK(echoed);  CHECK_FALSE(elsewhere);  CHECK_FALSE(late);
}
TEST_CASE("a song start's whole chase to three pedalboards still knows its first message when the echo comes back", "[controls]") {
    app::MidiEcho echo;
    const juce::String boards[] = {"Board A", "Board B", "Board C"};
    const std::uint8_t program[2] = {0xC0, 7};
    echo.sent(boards[0], program, 2, 5.000);                       // the first of the chase: a program change
    for (int controller = 0; controller < 120; ++controller)       // then every controller of each board, in the same instant
        for (const auto& board : boards) {
            const std::uint8_t cc[3] = {0xB0, static_cast<std::uint8_t>(controller), 64};
            echo.sent(board, cc, 3, 5.001);
        }
    CHECK(echo.isEcho(boards[0], juce::MidiMessage::programChange(1, 7), 5.010));   // 360 later, still known as an echo
}

TEST_CASE("tuneOff1 to 4 are actions at the end, and a binding for one toggles that place's mic in Show mode", "[controls]") {
    CHECK(actionName(Action::TuneOff1) == "tuneOff1");  CHECK(actionName(Action::TuneOff4) == "tuneOff4");
    CHECK(actionTitle(Action::TuneOff2) == "Autotune off: mic 2");
    CHECK(static_cast<int>(Action::TuneOff1) == static_cast<int>(Action::ToggleView) + 1);
    CHECK(actionFromName("tuneOff3") == Action::TuneOff3);
    DemoSession d; auto& s = *d.session;
    REQUIRE(s.addMic({}, "Lead vox"));
    const auto id = s.mics()[0].roleId;
    s.perform(Action::TuneOff1);
    CHECK_FALSE(s.tuneOffTonight(id));                           // Edit mode: nothing
    s.enterShow();
    s.perform(Action::TuneOff4);                                 // no mic at place 4: nothing
    CHECK_FALSE(s.tuneOffTonight(id));
    s.perform(Action::TuneOff1);
    CHECK(s.tuneOffTonight(id));
    s.perform(Action::TuneOff1);
    CHECK_FALSE(s.tuneOffTonight(id));
}
