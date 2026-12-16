#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "model/Routing.h"
#include "tests/support/DemoSession.h"
#include "tests/support/Params.h"
#include "ui/ChannelStrip.h"
#include "ui/MixerPanel.h"
#include "ui/MixerState.h"
#include "ui/StripEffects.h"

// The mic strips (the live-mics mockup's #strips): after the parts in the Song editor's mixer, no pan and no S, the rig's
// effects, this song's Autotune in the pan's place, the input level under the name; and an output view's strips for the
// mics it sends.

using namespace sqlive;
using namespace sqlive::ui;
using namespace sqlive::test;
using app::LevelTarget;

namespace {

juce::String addMic(app::Session& s, const juce::String& name, bool sendToFirstOutput) {
    REQUIRE(s.addMic({}, name));
    const auto id = s.mics().back().roleId;
    if (sendToFirstOutput)
        REQUIRE(s.commands().run("mix.setLevel", params({{"rigId", s.rigId()}, {"outputId", s.model().rig(s.rigId())->outputs[0].id},
                                                         {"roleId", id}, {"db", -4.0}})).ok);
    return id;
}

juce::MouseEvent mouseAt(juce::Component& c, juce::Point<float> at) {
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, {}, 1.0f, 0, 0, 0, 0, &c, &c, now, at, now, 1, false);
}

void press(juce::Component& c, juce::Point<float> at) {
    c.mouseDown(mouseAt(c, at));
    c.mouseUp(mouseAt(c, at));
}

MixerState::Strip micStrip(std::optional<MixerState::Strip::Tune> tune) {
    MixerState::Strip s;
    s.target = {LevelTarget::Kind::Mic, {}, {}, {}, "lead"};
    s.name = "Lead vox";
    s.colour = juce::Colour(0xffff8fd0);
    s.db = -2.0f;
    s.canMute = true;
    s.mic = true;
    s.tune = tune;
    s.effects = std::vector<MixerState::EffectSlot>{};
    s.inputMeter = MixerState::Meter{MixerState::Meter::Kind::MicInput, 0, -1};
    return s;
}

}  // namespace

TEST_CASE("the song's mixer ends with a strip per rig mic, with their fields", "[mixer][mixer-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto songId = d.setlist().entries[0].songId;
    const auto lead = addMic(s, "Lead vox", true);
    const auto bv = addMic(s, "BV 1", false);
    REQUIRE(s.addEffect({{}, {}, s.rigId(), {}, lead}, "eq"));
    REQUIRE(s.addAutotune(songId, lead));
    auto doc = *s.autotune(songId, lead);
    doc.key = 4;  doc.scale = model::TuneScale::Minor;
    s.setAutotune(songId, lead, doc, "g");

    const auto state = makeMixerState(s, songId, {});
    REQUIRE(state.strips.size() == 7);                            // Click, Cues, 3 parts, 2 mics
    CHECK(state.strips[4].target.kind == LevelTarget::Kind::Part);
    const auto& a = state.strips[5];
    CHECK(a.target == LevelTarget{LevelTarget::Kind::Mic, {}, {}, {}, lead});
    CHECK(a.mic);
    CHECK(a.name == "Lead vox");
    CHECK(a.colour == s.mics()[0].colour);
    CHECK_FALSE(a.pan.has_value());
    CHECK_FALSE(a.canSolo);
    CHECK(a.canMute);
    CHECK_FALSE(a.inEarsOnly);
    CHECK(a.meter == MixerState::Meter{MixerState::Meter::Kind::Mic, 0, -1});
    REQUIRE(a.inputMeter.has_value());
    CHECK(*a.inputMeter == MixerState::Meter{MixerState::Meter::Kind::MicInput, 0, -1});
    REQUIRE(a.effects.has_value());
    REQUIRE(a.effects->size() == 1);
    CHECK((*a.effects)[0].kind == "eq");
    CHECK(a.effectsTarget == app::EffectsTarget{{}, {}, s.rigId(), {}, lead});
    REQUIRE(a.tune.has_value());
    CHECK(a.tune->has);  CHECK(a.tune->on);
    CHECK(a.tune->key == "Em");

    const auto& b = state.strips[6];
    CHECK(b.target.roleId == bv);
    CHECK(b.mic);
    CHECK(b.meter == MixerState::Meter{MixerState::Meter::Kind::Mic, 1, -1});
    CHECK_FALSE(b.tune.has_value());                              // no autotune in this song: "+ Autotune"
    CHECK_FALSE(state.strips[2].mic);  CHECK_FALSE(state.strips[2].tune.has_value());
    CHECK_FALSE(state.strips[2].inputMeter.has_value());
}

TEST_CASE("the key's short form: a major key's note, a minor key's with m, Chr and Cust", "[mixer][mixer-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto songId = d.setlist().entries[0].songId;
    const auto lead = addMic(s, "Lead vox", true);
    REQUIRE(s.addAutotune(songId, lead));
    const auto keyOf = [&](int key, model::TuneScale scale, bool on = true) {
        auto doc = *s.autotune(songId, lead);
        doc.key = key;  doc.scale = scale;  doc.on = on;
        if (scale == model::TuneScale::Custom) doc.notes = {0, 2, 4};
        s.setAutotune(songId, lead, doc, "g" + juce::String(key) + juce::String((int) scale));
        const auto state = makeMixerState(s, songId, {});
        REQUIRE(state.strips.back().tune.has_value());
        return *state.strips.back().tune;
    };
    CHECK(keyOf(0, model::TuneScale::Major).key == "C");
    CHECK(keyOf(6, model::TuneScale::Major).key == "F#");
    CHECK(keyOf(10, model::TuneScale::Minor).key == "A#m");
    CHECK(keyOf(3, model::TuneScale::Chromatic).key == "Chr");
    CHECK(keyOf(3, model::TuneScale::Custom).key == "Cust");
    CHECK_FALSE(keyOf(0, model::TuneScale::Major, false).on);     // switched off in this song
}

TEST_CASE("a rig without mic inputs has no mic strips", "[mixer][mixer-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto songId = d.setlist().entries[0].songId;
    for (const auto& strip : makeMixerState(s, songId, {}).strips) CHECK_FALSE(strip.mic);
    CHECK(makeMixerState(s, songId, {}).strips.size() == 5);
}

TEST_CASE("an output view has a strip for each mic that output sends, and no others", "[mixer][mixer-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto songId = d.setlist().entries[0].songId;
    const auto outputId = s.model().rig(s.rigId())->outputs[0].id;
    const auto sent = addMic(s, "Lead vox", true);
    addMic(s, "BV 1", false);                                     // on the rig, not sent here
    const auto before = makeMixerState(s, songId, {}).strips.size();   // (the song view's own are not these)
    (void) before;

    const auto state = makeMixerState(s, songId, outputId);
    int mics = 0;
    for (const auto& strip : state.strips)
        if (strip.target.kind == LevelTarget::Kind::Mix && strip.target.roleId == sent) {
            ++mics;
            CHECK(strip.name == "Lead vox");
            CHECK(strip.colour == s.mics()[0].colour);
            CHECK(strip.value == "-4.0");
            CHECK(strip.pan.has_value());                         // a role strip: pan, Follow
            CHECK_FALSE(strip.mic);
            CHECK(strip.meter.kind == MixerState::Meter::Kind::RoleOnBus);
            // The row LiveMics raises for the mic (model::roleIndex, as the session builds it) on this output's bus.
            CHECK(strip.meter.index == model::roleIndex(s.model().band(), sent));
            CHECK(strip.meter.bus == 0);
            CHECK(strip.group == 2);
        }
    CHECK(mics == 1);
    CHECK(state.strips.back().name != "BV 1");
    for (const auto& strip : state.strips) CHECK(strip.name != "BV 1");
}

TEST_CASE("a mic strip's Tune button: the dot switches, the rest opens, and none is a dashed + Autotune", "[mixer][mixer-mics]") {
    ChannelStrip strip;
    strip.setBounds(0, 0, ChannelStrip::stripWidth(ChannelStrip::Size::Full), 640);
    strip.set(micStrip(MixerState::Strip::Tune{true, true, "Em"}), ChannelStrip::Size::Full);
    const auto area = strip.tuneArea();
    CHECK(area.getWidth() == 96);  CHECK(area.getHeight() == 18);
    CHECK(strip.tuneText() == "Autotune");
    CHECK(strip.tuneKeyText() == "Em");

    int opened = 0, switched = 0;  bool lastOn = true;
    strip.onTuneOpen = [&] { ++opened; };
    strip.onTuneSwitch = [&](bool on) { ++switched; lastOn = on; };
    press(strip, strip.tuneDotArea().getCentre().toFloat());
    CHECK(switched == 1);  CHECK_FALSE(lastOn);  CHECK(opened == 0);
    press(strip, area.getRight() - 8.0f > 0 ? juce::Point<float>(area.getRight() - 8.0f, (float) area.getCentreY()) : juce::Point<float>());
    CHECK(opened == 1);  CHECK(switched == 1);

    auto off = micStrip(MixerState::Strip::Tune{true, false, "Em"});
    strip.set(off, ChannelStrip::Size::Full);
    press(strip, strip.tuneDotArea().getCentre().toFloat());
    CHECK(switched == 2);  CHECK(lastOn);                         // off: the dot turns it on

    strip.set(micStrip(std::nullopt), ChannelStrip::Size::Full);
    CHECK(strip.tuneText() == "+ Autotune");
    CHECK(strip.tuneKeyText().isEmpty());
    press(strip, strip.tuneArea().getCentre().toFloat());
    CHECK(opened == 2);  CHECK(switched == 2);                    // the whole dashed button opens

    // A part strip has none; a mic has neither pan nor S.
    CHECK(strip.panArea().isEmpty());  CHECK(strip.soloArea().isEmpty());  CHECK_FALSE(strip.muteArea().isEmpty());
    ChannelStrip part;
    part.setBounds(0, 0, 112, 640);
    auto p = micStrip(std::nullopt);  p.mic = false;  p.pan = 0;
    part.set(p, ChannelStrip::Size::Full);
    CHECK(part.tuneArea().isEmpty());
}

TEST_CASE("a mic strip shows its input level under the name, and the rack as the rig's", "[mixer][mixer-mics]") {
    ChannelStrip strip;
    strip.setBounds(0, 0, 112, 640);
    strip.set(micStrip(std::nullopt), ChannelStrip::Size::Full);
    CHECK(strip.inputText() == juce::String::fromUTF8("\xe2\x88\x92\xe2\x88\x9e"));   // nothing yet
    strip.setInputMeter({0.2f, 0.0f}, 0.0);                       // -14 dB
    CHECK(strip.inputDb() == Catch::Approx(-14.0f).margin(0.1f));
    CHECK(strip.inputText() == juce::String::fromUTF8("\xe2\x88\x92" "14"));
    CHECK_FALSE(strip.inputLineArea().isEmpty());
    CHECK(strip.rackLabel() == "RIG EFFECTS");
    ChannelStrip part;
    part.setBounds(0, 0, 112, 640);
    auto p = micStrip(std::nullopt);  p.mic = false;  p.inputMeter.reset();
    part.set(p, ChannelStrip::Size::Full);
    CHECK(part.rackLabel() == "EFFECTS");
    CHECK(part.inputLineArea().isEmpty());
    strip.clearMeter();
    CHECK(strip.inputDb() == ChannelStrip::kMinDb);
}

TEST_CASE("the panel's mic strips: M mutes the mic, the Tune button opens the page or switches it", "[mixer][mixer-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto songId = d.setlist().entries[0].songId;
    const auto lead = addMic(s, "Lead vox", true);
    REQUIRE(s.addAutotune(songId, lead));
    MixerPanel panel(s);
    panel.setBounds(0, 0, 1400, 700);
    panel.show(songId, {});
    juce::String openedSong, openedMic;
    panel.onOpenTune = [&](const juce::String& song, const juce::String& mic) { openedSong = song; openedMic = mic; };

    const int index = static_cast<int>(panel.state().strips.size()) - 1;
    REQUIRE(panel.state().strips[(std::size_t) index].mic);
    panel.toggleMute(index);
    CHECK(s.mics()[0].muted);
    panel.toggleMute(index);
    CHECK_FALSE(s.mics()[0].muted);

    auto* strip = panel.stripAt(index);
    REQUIRE(strip != nullptr);
    press(*strip, strip->tuneArea().getRight() - 8.0f > 0 ? juce::Point<float>((float) strip->tuneArea().getRight() - 8.0f, (float) strip->tuneArea().getCentreY()) : juce::Point<float>());
    CHECK(openedSong == songId);  CHECK(openedMic == lead);

    press(*strip, strip->tuneDotArea().getCentre().toFloat());
    CHECK_FALSE(s.autotune(songId, lead)->on);
    REQUIRE(panel.state().strips[(std::size_t) index].tune.has_value());
    CHECK_FALSE(panel.state().strips[(std::size_t) index].tune->on);

    // Show mode: the panel no longer switches it, even if a strip asks (the autotune is edited in Edit mode only, like its page).
    s.enterShow();
    REQUIRE(s.mode() == app::Mode::Show);
    auto* shown = panel.stripAt(index);
    REQUIRE(shown != nullptr);
    REQUIRE(shown->onTuneSwitch);
    shown->onTuneSwitch(true);
    CHECK_FALSE(s.autotune(songId, lead)->on);
}
