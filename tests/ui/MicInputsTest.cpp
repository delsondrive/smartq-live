#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/PreShowCheck.h"
#include "tests/support/DemoSession.h"
#include "tests/support/Params.h"
#include "ui/Helpers.h"
#include "ui/MicInputsPanel.h"
#include "ui/RoutingGrid.h"

// Setup's Mic inputs: the state the section shows (rows in the rig's input order, the band's mics it can add, what is
// offered without ASIO, "Mic to ears" and its parts, the buffer offers), the panel's gestures as commands, and the routing
// grid's rows for the rig's mics.

using namespace sqlive;
using namespace sqlive::ui;
using sqlive::test::DemoSession;
using sqlive::test::params;

namespace {

MicDeviceFacts asio(int inputs = 8, int buffer = 512) {
    MicDeviceFacts facts;
    facts.asio = true;
    facts.inputCount = inputs;
    facts.bufferSize = buffer;
    return facts;
}

void sendTo(app::Session& s, const juce::String& roleId, int output = 0) {
    REQUIRE(s.commands().run("mix.setLevel", params({{"rigId", s.rigId()}, {"outputId", s.model().rig(s.rigId())->outputs[(size_t) output].id},
                                                     {"roleId", roleId}, {"db", 0.0}})).ok);
}

}  // namespace

TEST_CASE("the mic inputs list the rig's mics in input order, with the band's others to add", "[mic-inputs]") {
    DemoSession d; auto& s = *d.session;
    REQUIRE(s.addMic({}, "Lead vox"));
    REQUIRE(s.addMic({}, "BV 1"));
    REQUIRE(s.addMic({}, "BV 2"));
    const auto bv2 = s.mics()[2].roleId;
    REQUIRE(s.removeMic(bv2));                                   // a band mic that is not on this rig
    s.setMicInput(s.mics()[0].roleId, 5);
    s.setMicGain(s.mics()[1].roleId, 4.5f, "g");
    REQUIRE(s.addEffect({{}, {}, s.rigId(), {}, s.mics()[1].roleId}, "eq"));
    const auto state = makeMicInputsState(s, asio());
    REQUIRE(state.rows.size() == 2);
    CHECK(state.rows[0].name == "Lead vox");  CHECK(state.rows[0].channel == 5);
    CHECK(state.rows[1].name == "BV 1");  CHECK(state.rows[1].gainDb == 4.5f);
    CHECK(state.rows[0].effects.empty());
    REQUIRE(state.rows[1].effects.size() == 1);
    CHECK(state.rows[1].effects[0].name == "EQ");
    REQUIRE(state.addChoices.size() == 1);                        // roles on this rig are not offered
    CHECK(state.addChoices[0].first == bv2);  CHECK(state.addChoices[0].second == "BV 2");
    CHECK(state.canAdd);
    CHECK(state.asio);  CHECK(state.inputCount == 8);
}

TEST_CASE("a full rig cannot add another mic", "[mic-inputs]") {
    DemoSession d; auto& s = *d.session;
    for (int i = 0; i < 4; ++i) REQUIRE(s.addMic({}, "Mic " + juce::String(i)));
    const auto state = makeMicInputsState(s, asio());
    CHECK(state.rows.size() == 4);
    CHECK_FALSE(state.canAdd);
}

TEST_CASE("without ASIO the rig's mics are listed, to remove, and nothing is offered", "[mic-inputs]") {
    DemoSession d; auto& s = *d.session;
    REQUIRE(s.addMic({}, "Lead vox"));
    const auto state = makeMicInputsState(s, MicDeviceFacts{});
    CHECK_FALSE(state.asio);
    REQUIRE(state.rows.size() == 1);
    CHECK(state.rows[0].name == "Lead vox");
    CHECK(state.addChoices.empty());
    CHECK_FALSE(state.canAdd);
    CHECK(state.micToEars.isEmpty());
    CHECK(state.offers.empty());
}

TEST_CASE("mic to ears is the session's, with its parts named, and each smaller buffer says what it would give", "[mic-inputs]") {
    DemoSession d; auto& s = *d.session;
    REQUIRE(s.addMic({}, "Lead vox"));
    auto facts = asio(8, s.engine().maxBlockFrames());
    facts.inputLatencySamples = 96;  facts.outputLatencySamples = 48;
    const auto state = makeMicInputsState(s, facts);
    REQUIRE(s.micToEarsMs() > 0.0);
    CHECK(state.micToEars == juce::String(s.micToEarsMs(), 1) + " ms");
    CHECK(state.breakdown.contains("input"));  CHECK(state.breakdown.contains("output"));  CHECK(state.breakdown.contains("buffers"));
    // No autotune and no chain here: the parts the text names are the buffer's and the device's.
    CHECK_FALSE(state.breakdown.contains("autotune"));
    CHECK_FALSE(state.breakdown.contains("output effects"));
    // The driver's latencies hold the buffers: input and output name what each says beyond its buffer, the buffers once each.
    auto device = asio(8, 128);
    device.inputLatencySamples = 160;  device.outputLatencySamples = 200;
    const auto parts = makeMicInputsState(s, device).breakdown;
    INFO(parts);
    CHECK(parts.startsWith(juce::String("input 0.7") + kDot + "output 1.5" + kDot + "buffers 5.3"));
    // Above 128 each of 128 and 64 is offered; at or below it only the smaller ones.
    auto big = asio(8, 512);
    const auto offers = makeMicInputsState(s, big).offers;
    REQUIRE(offers.size() == 2);
    CHECK(offers[0].bufferSize == 128);  CHECK(offers[1].bufferSize == 64);
    CHECK(offers[0].ms > offers[1].ms);
    CHECK(offers[0].ms - offers[1].ms == Catch::Approx(1000.0 * 2 * 64 / 48000.0).margin(0.01));
    CHECK(offers[0].text.startsWith("Switch to 128"));
    CHECK(makeMicInputsState(s, asio(8, 128)).offers.empty());   // 128 is already a small buffer: no banner
}

TEST_CASE("the routing grid has a MICS heading and a row for each of the rig's mics after the parts", "[mic-inputs][routing-ui]") {
    DemoSession d; auto& s = *d.session;
    s.commands().run("output.add", params({{"rigId", s.rigId()}, {"name", "PA"}, {"firstChannel", 3}, {"stereo", true}, {"label", "foh"}}));
    s.commands().run("output.add", params({{"rigId", s.rigId()}, {"name", "TC"}, {"firstChannel", 5}, {"stereo", false}, {"label", "timecode"}}));
    CHECK(makeRoutingState(s, nullptr).rows.size() == 11);       // no mics: no heading
    REQUIRE(s.addMic({}, "Lead vox"));
    REQUIRE(s.addMic({}, "BV 1"));
    const auto lead = s.mics()[0].roleId;
    sendTo(s, lead, 1);
    const auto state = makeRoutingState(s, nullptr);
    REQUIRE(state.rows.size() == 14);
    CHECK(state.rows[11].heading);  CHECK(state.rows[11].name == "MICS");  CHECK(state.rows[11].cells.empty());
    CHECK(state.rows[12].name == "Lead vox");  CHECK(state.rows[12].mic);  CHECK(state.rows[12].roleId == lead);
    CHECK(state.rows[13].name == "BV 1");
    REQUIRE(state.rows[12].cells.size() == 3);
    CHECK(state.rows[12].cells[0].allowed);  CHECK_FALSE(state.rows[12].cells[0].sent);   // the in-ear output: could be
    CHECK(state.rows[12].cells[1].allowed);  CHECK(state.rows[12].cells[1].sent);         // PA: sent
    CHECK_FALSE(state.rows[12].cells[2].allowed);                                         // timecode
    CHECK(state.rows[12].cells[2].whyNot == "A timecode output carries timecode only.");
}

TEST_CASE("ticking a mic's cell sends it at 0 dB, and unticking stops it", "[mic-inputs][routing-ui]") {
    DemoSession d; auto& s = *d.session;
    REQUIRE(s.addMic({}, "Lead vox"));
    juce::Component::SafePointer<RoutingGrid> keep;
    RoutingGrid grid(s);
    grid.refreshNow();
    const int row = 12;                                          // 11 as before, then the heading is 11, the mic 12
    REQUIRE(grid.state().rows.size() == 13);
    grid.clickCell(11, 0);                                       // the heading: nothing
    CHECK_FALSE(grid.state().rows[12].cells[0].sent);
    grid.clickCell(row, 0);
    CHECK(grid.state().rows[12].cells[0].sent);
    const auto roleId = s.mics()[0].roleId;
    CHECK(s.model().rig(s.rigId())->outputs[0].mix.at(roleId) == 0.0f);
    grid.clickCell(row, 0);
    CHECK_FALSE(grid.state().rows[12].cells[0].sent);
    CHECK(s.model().rig(s.rigId())->outputs[0].mix.count(roleId) == 0);
}

TEST_CASE("without ASIO the panel shows only its sentence and does nothing", "[mic-inputs]") {
    DemoSession d; auto& s = *d.session;
    MicInputsPanel panel(s, nullptr);
    panel.setSize(1200, 400);
    CHECK_FALSE(panel.state().asio);
    CHECK_FALSE(panel.addButton().isVisible());
    panel.addNewMic("Lead vox");
    CHECK(s.mics().empty());
    CHECK(panel.rowCount() == 0);
}

TEST_CASE("without ASIO a rig with a mic offers only its Remove, which clears the pre-show blocker", "[mic-inputs][preshow]") {
    // A rig set up with mics, opened on a computer without the interface's ASIO driver: Setup must give a way out.
    DemoSession d; auto& s = *d.session;
    REQUIRE(s.addMic({}, "Lead vox"));
    app::CheckInputs in{true, "Test device", 48000.0, 512, 2, {true, false, 100}};
    in.inputsAvailable = false;
    const auto blocked = [&] {
        for (const auto& item : app::runPreShowCheck(s, in))
            if (item.id == "mics.driver") return item.level == app::CheckItem::Level::Blocker;
        return false;
    };
    REQUIRE(blocked());

    MicInputsPanel panel(s, nullptr);
    panel.setSize(1200, 400);
    CHECK_FALSE(panel.state().asio);
    CHECK_FALSE(panel.addButton().isVisible());
    REQUIRE(panel.rowCount() == 1);
    CHECK(panel.idealHeight() > 2 * 10 + 28);                    // the row has its room under the sentence
    const auto offers = panel.rowOffers(0);
    CHECK(offers.remove);
    CHECK_FALSE(offers.input);
    CHECK_FALSE(offers.gain);
    CHECK_FALSE(offers.slots);
    int opened = 0;
    panel.onOpenEffects = [&](const app::EffectsTarget&, int) { ++opened; };
    panel.clickSlot(0, 0);
    CHECK(opened == 0);                                          // the chain waits for the driver
    panel.chooseInput(0, 3);
    CHECK(s.mics()[0].channel == 1);                             // as does the input
    panel.setGain(0, 6.0f, "g");
    CHECK(s.mics()[0].gainDb == 0.0f);                           // and the gain

    panel.removeMic(s.mics()[0].roleId);
    CHECK(s.mics().empty());
    CHECK(s.commands().undoWords() == "remove mic");
    CHECK(panel.rowCount() == 0);
    CHECK_FALSE(blocked());
    CHECK(app::mayEnterShow(app::runPreShowCheck(s, in)));
}

TEST_CASE("the panel adds, moves, tunes and removes mics as commands in Edit mode only", "[mic-inputs]") {
    DemoSession d; auto& s = *d.session;
    MicInputsPanel panel(s, nullptr);
    panel.setSize(1200, 400);
    panel.overrideDevice(asio(8, 512));
    CHECK(panel.state().asio);
    CHECK(panel.addButton().isVisible());
    const int emptyHeight = panel.idealHeight();

    panel.addNewMic("Lead vox");
    REQUIRE(s.mics().size() == 1);
    CHECK(s.commands().undoWords() == "add mic");
    CHECK(panel.rowCount() == 1);
    CHECK(panel.idealHeight() > emptyHeight);
    CHECK(panel.offering());                                     // the first mic, at 512: the banner
    CHECK(panel.state().offers.size() == 2);

    panel.chooseInput(0, 3);
    CHECK(s.mics()[0].channel == 3);
    panel.setGain(0, 4.5f, "g");
    panel.setGain(0, 6.0f, "g");
    CHECK(s.mics()[0].gainDb == 6.0f);
    panel.setGain(0, 60.0f, "g2");
    CHECK(s.mics()[0].gainDb == 24.0f);                          // -24 to +24
    const auto id = s.mics()[0].roleId;

    panel.addNewMic("BV 1");
    REQUIRE(s.mics().size() == 2);
    panel.removeMic(s.mics()[1].roleId);
    CHECK(s.mics().size() == 1);
    panel.addNewMic("  ");
    CHECK(panel.lastMessage() == "Give the mic a name.");
    CHECK(s.mics().size() == 1);

    panel.removeMic(id);
    CHECK(s.mics().empty());
    CHECK_FALSE(panel.offering());                               // nothing left to offer a buffer for

    s.enterShow();
    panel.addNewMic("Late");
    panel.refreshNow();
    CHECK(s.mics().empty());                                     // Show mode never writes the band folder
    CHECK_FALSE(panel.addButton().isEnabled());
}

TEST_CASE("the banner's choice sets the rig's buffer", "[mic-inputs]") {
    DemoSession d; auto& s = *d.session;
    MicInputsPanel panel(s, nullptr);
    panel.setSize(1200, 400);
    panel.overrideDevice(asio(8, 512));
    int chosen = 0;
    panel.onBufferChosen = [&] { ++chosen; };
    REQUIRE(s.addMic({}, "Lead vox"));
    panel.refreshNow();
    panel.switchBuffer(128);
    CHECK(s.model().rig(s.rigId())->bufferSize == 128);
    CHECK(chosen == 1);
    panel.overrideDevice(asio(8, 128));                          // the device opened again at 128
    CHECK_FALSE(panel.offering());
}

TEST_CASE("a mic's slots open the effects window on that mic", "[mic-inputs]") {
    DemoSession d; auto& s = *d.session;
    REQUIRE(s.addMic({}, "Lead vox"));
    const auto id = s.mics()[0].roleId;
    REQUIRE(s.addEffect({{}, {}, s.rigId(), {}, id}, "eq"));
    MicInputsPanel panel(s, nullptr);
    panel.setSize(1200, 400);
    panel.overrideDevice(asio());
    std::vector<std::pair<app::EffectsTarget, int>> opened;
    panel.onOpenEffects = [&](const app::EffectsTarget& t, int i) { opened.emplace_back(t, i); };
    panel.clickSlot(0, 0);
    panel.clickSlot(0, 1);                                       // the empty one: add
    REQUIRE(opened.size() == 2);
    CHECK(opened[0].first.isMic());  CHECK(opened[0].first.micRoleId == id);  CHECK(opened[0].first.rigId == s.rigId());
    CHECK(opened[0].second == 0);
    CHECK(opened[1].second == -1);
    CHECK(panel.slotBounds(0, 0).getWidth() > 0);
}

TEST_CASE("the buffer offer shows whenever a mic is on a rig above 128, and Not now hides it for the visit", "[mic-inputs]") {
    DemoSession d; auto& s = *d.session;
    CHECK(makeMicInputsState(s, asio(8, 512)).offers.empty());   // no mics, 512: nothing to offer
    REQUIRE(s.addMic({}, "Lead vox"));
    const auto at256 = makeMicInputsState(s, asio(8, 256)).offers;
    REQUIRE(at256.size() == 2);
    CHECK(at256[0].bufferSize == 128);  CHECK(at256[1].bufferSize == 64);
    CHECK(at256[0].ms > at256[1].ms);
    CHECK(makeMicInputsState(s, asio(8, 128)).offers.empty());

    // A panel made with the mic already there (Setup reopened, the app restarted) offers it, without any add.
    MicInputsPanel panel(s, nullptr);
    panel.setSize(1200, 400);
    panel.overrideDevice(asio(8, 256));
    CHECK(panel.offering());
    CHECK(panel.switchButton(0).isVisible());  CHECK(panel.dismissButton().isVisible());
    const int with = panel.idealHeight();
    panel.dismissBanner();
    CHECK_FALSE(panel.offering());
    CHECK_FALSE(panel.switchButton(0).isVisible());
    CHECK(panel.idealHeight() < with);
    panel.setVisible(false);
    panel.setVisible(true);                                      // a new visit
    CHECK(panel.offering());
}

TEST_CASE("a refused add leaves its message, and the next good gesture clears it", "[mic-inputs]") {
    DemoSession d; auto& s = *d.session;
    for (int i = 0; i < 4; ++i) REQUIRE(s.addMic({}, "Mic " + juce::String(i)));
    MicInputsPanel panel(s, nullptr);
    panel.setSize(1200, 400);
    panel.overrideDevice(asio());
    panel.addMic(s.mics()[0].roleId);                            // already on the rig
    CHECK(panel.lastMessage().contains("up to 4"));
    panel.setGain(0, 3.0f, "g");
    CHECK(panel.lastMessage().isEmpty());
}
