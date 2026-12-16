#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/AudioHost.h"
#include "tests/support/DemoSession.h"
#include "tests/support/Params.h"
#include "ui/ChannelStrip.h"
#include "ui/MixerPanel.h"
#include "ui/MixerState.h"
#include "ui/ShowState.h"
#include "ui/TopBar.h"

// Show mode's mics (the live-mics mockup's #show): the load pill and the amber "autotune off tonight" pill in the top bar, the
// compact strip's Tune button, the stage view's amber line, and the dropout count that starts again with each show.

using namespace sqlive;
using namespace sqlive::ui;
using namespace sqlive::test;
using Level = StatusPill::Level;

namespace {

juce::String addMic(app::Session& s, const juce::String& name) {
    REQUIRE(s.addMic({}, name));
    return s.mics().back().roleId;
}

const TopBarState::Pill* pillWith(const TopBarState& t, const juce::String& start) {
    const auto it = std::find_if(t.pills.begin(), t.pills.end(), [&](const auto& p) { return p.text.startsWith(start); });
    return it == t.pills.end() ? nullptr : &*it;
}

}  // namespace

TEST_CASE("the load pill: percent, dropouts, and amber above 60 and red above 80", "[ui][show-tune]") {
    CHECK(loadPill(0.34, 0).text == "Audio load 34 % \xc2\xb7 0 dropouts");
    CHECK(loadPill(0.34, 1).text == "Audio load 34 % \xc2\xb7 1 dropout");
    CHECK(loadPill(0.34, 7).text == "Audio load 34 % \xc2\xb7 7 dropouts");
    CHECK(loadPill(0.34, -1).text == "Audio load 34 %");           // the driver can't tell: no dropouts part
    for (const double load : {0.0, 0.34, 0.60}) CHECK(loadPill(load, 0).level == Level::Ok);
    for (const double load : {0.61, 0.80}) CHECK(loadPill(load, 0).level == Level::Warning);
    for (const double load : {0.81, 1.0}) CHECK(loadPill(load, 0).level == Level::Bad);
    CHECK(loadPill(0.5, 0).editToo);
}

TEST_CASE("the top bar has the load pill only when the rig has mics, in both modes", "[ui][show-tune]") {
    DemoSession d; auto& s = *d.session; app::AudioHost host(s);
    CHECK(pillWith(makeTopBarState(s, &host, nullptr, Page::Setlists), "Audio load") == nullptr);
    addMic(s, "Lead vox");
    const auto edit = makeTopBarState(s, &host, nullptr, Page::Setlists);
    const auto* load = pillWith(edit, "Audio load");
    REQUIRE(load != nullptr);
    CHECK(load->text == "Audio load 0 % \xc2\xb7 0 dropouts");
    CHECK(load->editToo);
    s.enterShow();
    CHECK(pillWith(makeTopBarState(s, &host, nullptr, Page::Setlists), "Audio load") != nullptr);
}

TEST_CASE("a caution pill names each mic whose autotune is off tonight, in Show mode only", "[ui][show-tune]") {
    DemoSession d; auto& s = *d.session;
    const auto lead = addMic(s, "Lead vox");  const auto bv = addMic(s, "BV 1");
    CHECK(pillWith(makeTopBarState(s, nullptr, nullptr, Page::Setlists), "Lead vox") == nullptr);
    s.enterShow();
    CHECK(pillWith(makeTopBarState(s, nullptr, nullptr, Page::Setlists), "Lead vox") == nullptr);   // nothing is off yet
    s.setTuneOffTonight(bv, true);
    auto t = makeTopBarState(s, nullptr, nullptr, Page::Setlists);
    const auto* pill = pillWith(t, "BV 1");
    REQUIRE(pill != nullptr);
    CHECK(pill->text == "BV 1: autotune off tonight");
    CHECK(pill->level == Level::Warning);
    CHECK_FALSE(pill->editToo);
    CHECK(pillWith(t, "Lead vox") == nullptr);
    s.setTuneOffTonight(lead, true);
    t = makeTopBarState(s, nullptr, nullptr, Page::Setlists);
    CHECK(pillWith(t, "Lead vox") != nullptr);
    REQUIRE(s.leaveShow());
    CHECK(pillWith(makeTopBarState(s, nullptr, nullptr, Page::Setlists), "BV 1") == nullptr);
}

TEST_CASE("a compact mic strip's Tune button is TUNE or TUNE OFF and toggles, only where the song has autotune switched on", "[ui][mixer][show-tune]") {
    MixerState::Strip m;
    m.target = {app::LevelTarget::Kind::Mic, {}, {}, {}, "lead"};
    m.name = "Lead vox";  m.db = -2.0f;  m.canMute = true;  m.mic = true;
    m.tune = MixerState::Strip::Tune{true, true, "Em"};
    ChannelStrip strip;
    strip.setBounds(0, 0, ChannelStrip::stripWidth(ChannelStrip::Size::Compact), 400);
    strip.set(m, ChannelStrip::Size::Compact);
    CHECK(strip.compactTuneText() == "TUNE");
    CHECK_FALSE(strip.compactTuneArea().isEmpty());
    CHECK(strip.tuneArea().isEmpty());                            // the full strip's button isn't here

    int toggled = 0;  bool lastOff = false;
    strip.onTuneOffToggle = [&](bool off) { ++toggled; lastOff = off; };
    const auto at = strip.compactTuneArea().getCentre().toFloat();
    const auto now = juce::Time::getCurrentTime();
    const auto click = [&] {
        const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), at, {}, 1.0f, 0, 0, 0, 0, &strip, &strip, now, at, now, 1, false);
        strip.mouseDown(e);  strip.mouseUp(e);
    };
    click();
    CHECK(toggled == 1);  CHECK(lastOff);

    m.tune->offTonight = true;
    strip.set(m, ChannelStrip::Size::Compact);
    CHECK(strip.compactTuneText() == "TUNE OFF");
    click();
    CHECK(toggled == 2);  CHECK_FALSE(lastOff);

    m.tune = MixerState::Strip::Tune{true, false, "Em"};          // the song's autotune switched off: nothing to switch off
    strip.set(m, ChannelStrip::Size::Compact);
    CHECK(strip.compactTuneText().isEmpty());  CHECK(strip.compactTuneArea().isEmpty());

    m.tune.reset();                                               // no autotune in this song: no button
    strip.set(m, ChannelStrip::Size::Compact);
    CHECK(strip.compactTuneText().isEmpty());  CHECK(strip.compactTuneArea().isEmpty());
    ChannelStrip full;
    full.setBounds(0, 0, 112, 640);
    m.tune = MixerState::Strip::Tune{true, true, "Em"};
    full.set(m, ChannelStrip::Size::Full);
    CHECK(full.compactTuneText().isEmpty());
}

TEST_CASE("Show mode's mixer state carries tune off tonight for each mic", "[ui][mixer][show-tune]") {
    DemoSession d; auto& s = *d.session;
    const auto id = addMic(s, "Lead vox");
    const auto songId = d.setlist().entries[0].songId;
    REQUIRE(s.addAutotune(songId, id));
    s.enterShow();
    auto state = makeMixerState(s, songId, {});
    REQUIRE(state.strips.back().tune.has_value());
    CHECK_FALSE(state.strips.back().tune->offTonight);
    s.setTuneOffTonight(id, true);
    state = makeMixerState(s, songId, {});
    CHECK(state.strips.back().tune->offTonight);
}

TEST_CASE("the stage view's state lists the mics off tonight in the same amber words", "[ui][show-tune]") {
    DemoSession d; auto& s = *d.session;
    const auto id = addMic(s, "Lead vox");
    s.enterShow();
    CHECK(makeShowState(s).tuneOff.isEmpty());
    s.setTuneOffTonight(id, true);
    const auto st = makeShowState(s);
    REQUIRE(st.tuneOff.size() == 1);
    CHECK(st.tuneOff[0] == "Lead vox: autotune off tonight");
}

TEST_CASE("entering Show starts the dropout count again", "[audiohost][show-tune]") {
    DemoSession d; auto& s = *d.session; app::AudioHost host(s);
    int xruns = 7;
    host.xrunCountForTest = [&] { return xruns; };
    CHECK(host.dropouts() == 7);
    xruns = 9;
    s.enterShow();
    s.changes().dispatchPendingMessages();
    CHECK(host.dropouts() == 0);                                  // counted since the show started
    xruns = 12;
    CHECK(host.dropouts() == 3);
    s.changes().dispatchPendingMessages();                        // other changes in the show don't reset it
    CHECK(host.dropouts() == 3);
    REQUIRE(s.leaveShow());
    s.changes().dispatchPendingMessages();
    xruns = 20;
    s.enterShow();
    s.changes().dispatchPendingMessages();
    CHECK(host.dropouts() == 0);
}
