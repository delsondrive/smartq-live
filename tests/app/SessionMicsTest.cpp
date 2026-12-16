#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "app/Session.h"
#include "model/Mics.h"
#include "model/Units.h"
#include "tests/support/DemoSession.h"
#include "tests/support/Params.h"
#include "tests/support/Voices.h"

// The session's live mics (SessionMics.cpp): the rig's inputs as the views list and change them, their levels (tonight only
// in Show mode), autotune per song and "autotune off" for tonight, and the LiveMics and SongTunes the engine plays.

using namespace sqlive;
using namespace sqlive::app;
using sqlive::test::DemoSession;
using sqlive::test::params;

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;

// Adds a new mic on the rig and sends it to the rig's first output at 0 dB; its role id.
juce::String addMic(Session& s, const juce::String& name) {
    REQUIRE(s.addMic({}, name));
    const auto id = s.mics().back().roleId;
    REQUIRE(s.commands().run("mix.setLevel", params({{"rigId", s.rigId()}, {"outputId", s.model().rig(s.rigId())->outputs[0].id},
                                                     {"roleId", id}, {"db", 0.0}})).ok);
    return id;
}

// Runs the engine straight from the test, the device's input 1 playing `voice` from `from` (a multiple of the block); the
// left channel that comes out.
std::vector<float> feed(Session& s, const std::vector<float>& voice, std::size_t from, std::size_t frames) {
    std::vector<float> l(frames), r(frames);
    for (std::size_t at = 0; at < frames; at += (std::size_t) kBlock) {
        const float* in[1] = {voice.data() + from + at};
        float* out[2] = {l.data() + at, r.data() + at};
        s.engine().process(in, 1, out, 2, kBlock);
    }
    return l;
}

double pitchOf(const std::vector<float>& x) {
    return test::measureHz(std::span<const float>(x).subspan(x.size() - 4096, 4096), kRate);
}

LevelTarget micLevel(const juce::String& roleId) { return {LevelTarget::Kind::Mic, {}, {}, {}, roleId}; }
EffectsTarget micChain(const juce::String& roleId) { return {{}, {}, {}, {}, roleId}; }

}  // namespace

TEST_CASE("mics lists the rig's inputs in order, with their role's name and colour", "[session-mics]") {
    DemoSession d; auto& s = *d.session;
    CHECK(s.mics().empty());
    const auto lead = addMic(s, "Lead vox");
    const auto bv = addMic(s, "BV 1");
    const auto mics = s.mics();
    REQUIRE(mics.size() == 2);
    CHECK(mics[0].roleId == lead);  CHECK(mics[0].name == "Lead vox");  CHECK(mics[0].channel == 1);
    CHECK(mics[1].roleId == bv);    CHECK(mics[1].name == "BV 1");      CHECK(mics[1].channel == 2);   // the next free input
    CHECK(mics[0].colour == s.model().band().micRoles[0].colour);
    CHECK(mics[0].gainDb == 0.0f);  CHECK(mics[0].levelDb == 0.0f);
    CHECK_FALSE(mics[0].muted);  CHECK_FALSE(mics[0].tuneOffTonight);  CHECK_FALSE(mics[0].hasTune);
    CHECK(mics[0].delaySamples == 0);
    s.setMicInput(bv, 4);
    s.setMicGain(bv, 6.0f, "drag");  s.setMicGain(bv, 9.0f, "drag");
    CHECK(s.mics()[1].channel == 4);  CHECK(s.mics()[1].gainDb == 9.0f);
    s.commands().undo();
    CHECK(s.mics()[1].gainDb == 0.0f);                           // the drag was one step
}

TEST_CASE("adding a mic makes a role and an input in one step; removing it keeps the role", "[session-mics]") {
    DemoSession d; auto& s = *d.session;
    REQUIRE(s.addMic({}, "Lead vox"));
    CHECK(s.commands().undoWords() == "add mic");
    const auto id = s.mics()[0].roleId;
    CHECK(s.model().band().micRoles.size() == 1);
    s.commands().undo();
    CHECK(s.mics().empty());
    CHECK(s.model().band().micRoles.empty());                    // the role went with it: one step
    s.commands().redo();
    REQUIRE(s.removeMic(id));
    CHECK(s.mics().empty());
    CHECK(s.model().band().micRoles.size() == 1);                // the role and its songs' autotune stay for other rigs
    REQUIRE(s.addMic(id, {}));                                   // the band's mic, back on this rig
    CHECK(s.mics()[0].roleId == id);
    CHECK(s.model().band().micRoles.size() == 1);
    CHECK_FALSE(s.addMic(id, {}));                               // already on it
    s.enterShow();
    CHECK_FALSE(s.addMic({}, "BV 1"));                           // Show mode never writes the band folder
    CHECK_FALSE(s.removeMic(id));
}

TEST_CASE("a mic is heard stopped, at its gain and level, and its mute silences it", "[session-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto id = addMic(s, "Lead vox");
    const std::vector<float> input((std::size_t) kRate, 0.25f);
    CHECK(feed(s, input, 0, 4096).back() == Catch::Approx(0.25f).margin(1e-4));   // centred: exactly as it comes in
    s.setLevel(micLevel(id), -6.0f, "g");
    CHECK(s.model().rig(s.rigId())->inputs[0].levelDb == -6.0f);
    CHECK(s.level(micLevel(id)) == -6.0f);
    CHECK(feed(s, input, 0, 4096).back() == Catch::Approx(0.25f * model::dbToGain(-6.0f)).margin(1e-4));
    s.setMicGain(id, 6.0f, "g2");
    CHECK(feed(s, input, 0, 4096).back() == Catch::Approx(0.25f).margin(2e-3));
    s.setMute(micLevel(id), true);
    CHECK(s.mics()[0].muted);
    CHECK(feed(s, input, 0, 4096).back() == Catch::Approx(0.0f).margin(1e-4));
}

TEST_CASE("a mic's level in Show mode is for tonight only, and keeping tonight's changes makes it a command", "[session-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto id = addMic(s, "Lead vox");
    s.commands().clearHistory();
    s.enterShow();
    s.setLevel(micLevel(id), -9.0f, "g");
    CHECK(s.level(micLevel(id)) == -9.0f);
    CHECK(s.changedTonight(micLevel(id)));
    CHECK(s.mics()[0].levelDb == -9.0f);
    CHECK(s.model().rig(s.rigId())->inputs[0].levelDb == 0.0f);  // the band folder is untouched
    CHECK_FALSE(s.commands().canUndo());
    // A mic's send on an output moves tonight too, as a role's does.
    const LevelTarget send{LevelTarget::Kind::Mix, {}, {}, s.model().rig(s.rigId())->outputs[0].id, id};
    s.setLevel(send, -3.0f, "g");
    CHECK(s.level(send) == -3.0f);
    REQUIRE(s.leaveShow());
    CHECK(s.keepTonightChanges().isEmpty());
    CHECK(s.model().rig(s.rigId())->inputs[0].levelDb == -9.0f);
    CHECK(s.model().rig(s.rigId())->outputs[0].mix.at(id) == -3.0f);
    CHECK_FALSE(s.hasTonightChanges());
}

TEST_CASE("a mic muted in Show mode is still muted after a restart into the show, and never written", "[session-mics]") {
    DemoSession d; auto root = d.session->folder().root();
    const auto id = addMic(*d.session, "Lead vox");
    const LevelTarget mic{LevelTarget::Kind::Mic, {}, {}, {}, id};
    d.session->enterShow();
    d.session->setMute(mic, true);
    CHECK(d.session->muted(mic));
    CHECK(d.session->changedTonight(mic));
    CHECK(d.session->hasTonightChanges());
    d.session.reset();                                           // as if the app had closed mid-show
    d.session = std::make_unique<Session>(*d.settings, root);  d.session->setDevice(48000.0, 2);  d.settle();
    REQUIRE(d.session->mode() == Mode::Show);
    CHECK(d.session->muted(mic));                                // the show's memory mutes it again
    const std::vector<float> input((std::size_t) kRate, 0.25f);
    CHECK(feed(*d.session, input, 0, 8192).back() == 0.0f);      // and it is silent
    d.session->setMute(mic, false);                              // unmuted in the show: no longer one of tonight's changes
    CHECK_FALSE(d.session->changedTonight(mic));
    CHECK_FALSE(d.session->hasTonightChanges());

    d.session->setMute(mic, true);
    REQUIRE(d.session->leaveShow());
    CHECK(d.session->keepTonightChanges().isEmpty());            // nothing to write: a mic's mute is never a document's
    CHECK(d.session->muted(mic));                                // still muted, as kept
    d.session->enterShow();
    d.session->setMute(mic, false);
    d.session->setMute(mic, true);
    REQUIRE(d.session->leaveShow());
    d.session->dropTonightChanges();
    CHECK_FALSE(d.session->muted(mic));                          // dropped: live again
}

TEST_CASE("autotune off tonight is never kept nor written, and leaving the show clears it", "[session-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto id = addMic(s, "Lead vox");
    s.setTuneOffTonight(id, true);
    CHECK_FALSE(s.tuneOffTonight(id));                           // a show's switch: nothing in Edit mode
    s.enterShow();
    s.setTuneOffTonight(id, true);
    CHECK(s.tuneOffTonight(id));
    CHECK(s.mics()[0].tuneOffTonight);
    CHECK_FALSE(s.hasTonightChanges());                          // nothing to keep
    CHECK(s.settings().showMemory(s.folder().root()).tonightJson.isEmpty());   // nor remembered for a restart
    s.setTuneOffTonight(id, false);                              // a toggle: pressed again, it comes back
    CHECK_FALSE(s.tuneOffTonight(id));
    s.setTuneOffTonight(id, true);
    REQUIRE(s.leaveShow());
    CHECK_FALSE(s.tuneOffTonight(id));
    CHECK_FALSE(s.hasTonightChanges());
}

TEST_CASE("autotune is added, set, switched and applied to every song as one undo step each, in the user's words", "[session-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto id = addMic(s, "Lead vox");
    const auto first = d.setlist().entries[0].songId, second = d.setlist().entries[1].songId;
    CHECK_FALSE(s.autotune(first, id).has_value());
    REQUIRE(s.addAutotune(first, id));
    CHECK(s.commands().undoWords() == "add Autotune on Lead vox");
    auto doc = *s.autotune(first, id);
    doc.speedMs = 50.0;  s.setAutotune(first, id, doc, "drag");
    doc.speedMs = 80.0;  s.setAutotune(first, id, doc, "drag");
    CHECK(s.commands().undoWords() == "Autotune on Lead vox");
    CHECK(s.autotune(first, id)->speedMs == 80.0);
    // A new one starts from the song edited last, with this song's own key and scale.
    REQUIRE(s.addAutotune(second, id));
    CHECK(s.autotune(second, id)->speedMs == 80.0);
    REQUIRE(s.switchAutotune(second, id, false));
    CHECK(s.commands().undoWords() == "switch off Autotune on Lead vox");
    CHECK_FALSE(s.autotune(second, id)->on);
    doc.humanize = 40.0;  s.setAutotune(first, id, doc, "knob");
    REQUIRE(s.applyAutotuneToAll(first, id));
    CHECK(s.commands().undoWords() == "apply Autotune on Lead vox to every song");
    CHECK(s.autotune(second, id)->humanize == 40.0);
    REQUIRE(s.removeAutotune(second, id));
    CHECK(s.commands().undoWords() == "remove Autotune on Lead vox");
    CHECK_FALSE(s.autotune(second, id).has_value());
    s.enterShow();
    CHECK_FALSE(s.addAutotune(second, id));                      // Show mode never writes the band folder
    CHECK_FALSE(s.switchAutotune(first, id, false));
}

TEST_CASE("editing autotune while its song plays sends new SongTunes, heard at once", "[session-mics]") {
    // Sung 30 cents under B flat: Chromatic pulls it to B flat, C major to A.
    const double bFlat = 233.0819, a = 220.0;
    DemoSession d; auto& s = *d.session;
    const auto id = addMic(s, "Lead vox");
    const auto songId = d.setlist().entries[0].songId;
    REQUIRE(s.addAutotune(songId, id));
    auto doc = *s.autotune(songId, id);
    doc.scale = model::TuneScale::Chromatic;  doc.speedMs = 0.0;
    s.setAutotune(songId, id, doc, "g1");
    CHECK(s.mics()[0].delaySamples == model::micDelaySamples(s.model(), id, kRate));
    s.playSong(songId, 0.0);
    REQUIRE(s.now().playingSongId == songId);
    CHECK(s.mics()[0].hasTune);
    const auto voice = test::sungNote(kRate, bFlat * std::pow(2.0, -30.0 / 1200.0), 2.0);
    feed(s, voice, 0, 24576);
    REQUIRE(s.tuneReading(id).voiced);
    CHECK(test::centsBetween(s.tuneReading(id).correctedHz, bFlat) == Catch::Approx(0.0).margin(5.0));
    doc.key = 0;  doc.scale = model::TuneScale::Major;
    s.setAutotune(songId, id, doc, "g2");
    feed(s, voice, 24576, 12288);
    CHECK(test::centsBetween(s.tuneReading(id).correctedHz, a) == Catch::Approx(0.0).margin(5.0));
    std::uint64_t position = 0;
    std::vector<tune::TuneReading> history(64);
    CHECK(s.readTuneHistory(id, position, history.data(), 64) > 0);
}

TEST_CASE("an autotune knob step sends only new SongTunes: the song that plays and the cue are kept", "[session-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto id = addMic(s, "Lead vox");
    const auto songId = d.setlist().entries[0].songId;
    REQUIRE(s.addAutotune(songId, id));
    s.playSong(songId, 0.0);
    REQUIRE(s.now().playingSongId == songId);
    const std::vector<float> input(8192, 0.0f);
    feed(s, input, 0, 4096);
    const auto before = s.engine().status();
    REQUIRE(before.playingSerial != 0);
    const auto songsBuilt = s.preparedBuilds();
    const auto built = s.micsBuilt();
    auto doc = *s.autotune(songId, id);
    for (const double speed : {30.0, 40.0, 50.0}) {
        doc.speedMs = speed;
        s.setAutotune(songId, id, doc, "knob");
        feed(s, input, 4096, 1024);
    }
    REQUIRE(s.switchAutotune(songId, id, false));                // a switch is a setting too
    feed(s, input, 5120, 1024);
    const auto after = s.engine().status();
    CHECK(after.playingSerial == before.playingSerial);          // the same PreparedSong: not built again, not cued again
    CHECK(after.cuedSerial == before.cuedSerial);
    CHECK(after.songTime > before.songTime);                     // and it played on
    CHECK(s.preparedBuilds() == songsBuilt);                     // no song was built again for it
    CHECK(s.micsBuilt() == built);
}

TEST_CASE("a setting changes the chains that play; only a change of kinds or delay makes the mics again", "[session-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto id = addMic(s, "Lead vox");
    REQUIRE(s.addEffect(micChain(id), "eq"));
    CHECK(s.commands().undoWords() == "add EQ on Lead vox");
    CHECK(s.effects(micChain(id)).size() == 1);
    const auto* chain = s.liveChain(micChain(id));
    REQUIRE(chain != nullptr);
    const auto built = s.micsBuilt();
    REQUIRE(s.switchEffect(micChain(id), 0, false));
    CHECK(s.liveChain(micChain(id)) == chain);                   // a setting: into the chain that plays
    CHECK(s.micsBuilt() == built);
    const auto songId = d.setlist().entries[0].songId;
    REQUIRE(s.addAutotune(songId, id));                          // the mic now has a delay: made again
    CHECK(s.micsBuilt() == built + 1);
    auto doc = *s.autotune(songId, id);
    doc.speedMs = 100.0;
    s.setAutotune(songId, id, doc, "g");
    CHECK(s.micsBuilt() == built + 1);                           // settings only
    doc.voice = model::TuneVoice::Low;
    s.setAutotune(songId, id, doc, "g2");
    CHECK(s.micsBuilt() == built + 2);                           // Low's longer delay
    CHECK(s.mics()[0].delaySamples == model::micDelaySamples(s.model(), id, kRate));
    REQUIRE(s.addEffect(micChain(id), "gate"));
    CHECK(s.micsBuilt() == built + 3);
    CHECK(s.liveChain(micChain(id)) != nullptr);
}

TEST_CASE("an output that gets a mic plays its Limit's lookahead at 1 ms at most", "[session-mics]") {
    DemoSession d; auto& s = *d.session;
    const EffectsTarget out{{}, {}, {}, s.model().rig(s.rigId())->outputs[0].id};
    REQUIRE(s.addEffect(out, "limit"));                          // 1.5 ms by default
    REQUIRE(s.liveChain(out) != nullptr);
    CHECK(s.liveChain(out)->latencySamples() > 48);
    addMic(s, "Lead vox");
    s.advanceWithoutDevice(kBlock);                              // the chain takes its new settings at its next block
    CHECK(s.liveChain(out)->latencySamples() <= 48);
}

TEST_CASE("the device's round trip counts each buffer once, inside the driver's latencies", "[session-mics]") {
    // ASIO's latencies (as JUCE passes them on) already hold the buffer: an interface at 128 saying 160 in and 200 out
    // takes 360 samples there and back, not 360 plus two more buffers.
    CHECK(app::Session::deviceRoundTripSamples(128, 160, 200) == 360);
    CHECK(app::Session::deviceRoundTripSamples(128, 128, 128) == 256);
    // A driver that gives less than a buffer (0: none, or no device) is taken to take the buffer each way.
    CHECK(app::Session::deviceRoundTripSamples(512, 0, 0) == 1024);
    CHECK(app::Session::deviceRoundTripSamples(256, 300, 40) == 556);
}

TEST_CASE("mic to ears adds the device's round trip, the largest mic delay and the output chains", "[session-mics]") {
    DemoSession d; auto& s = *d.session;
    CHECK(s.micToEarsMs() == 0.0);                               // no mics
    const auto id = addMic(s, "Lead vox");
    // The demo device: 48 kHz, 512-sample buffers, no latency of its own reported: a buffer each way.
    CHECK(s.micToEarsMs() == Catch::Approx(2.0 * 512 / 48.0));
    REQUIRE(s.addAutotune(d.setlist().entries[0].songId, id));
    const int delay = model::micDelaySamples(s.model(), id, kRate);
    REQUIRE(delay > 0);
    CHECK(s.micToEarsMs() == Catch::Approx((2.0 * 512 + delay) / 48.0));
    CHECK(s.audioLoad() == 0.0);                                 // no device
    CHECK(s.dropouts() == 0);
}

TEST_CASE("the autotune page held open tunes the mic while stopped, in Edit mode only", "[session-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto id = addMic(s, "Lead vox");
    const auto songId = d.setlist().entries[0].songId;
    REQUIRE(s.addAutotune(songId, id));
    auto doc = *s.autotune(songId, id);
    doc.scale = model::TuneScale::Chromatic;  doc.speedMs = 0.0;
    s.setAutotune(songId, id, doc, "g");
    s.setEditFocus(songId);
    // Stopped, nothing but the mic comes out: the dry voice, then the tuned one while the page is open.
    const double bFlat = 233.0819, sung = bFlat * std::pow(2.0, -30.0 / 1200.0);
    const auto voice = test::sungNote(kRate, sung, 1.0);
    CHECK(test::centsBetween(pitchOf(feed(s, voice, 0, 16384)), sung) == Catch::Approx(0.0).margin(5.0));
    s.holdTuneOpen(id, true);
    CHECK(test::centsBetween(pitchOf(feed(s, voice, 16384, 16384)), bFlat) == Catch::Approx(0.0).margin(5.0));
    s.enterShow();                                               // a show lets go of it
    CHECK(test::centsBetween(pitchOf(feed(s, voice, 32768, 12288)), sung) == Catch::Approx(0.0).margin(5.0));
}

TEST_CASE("a gain drag changes the level of the mic that plays, without making the mics again", "[session-mics]") {
    DemoSession d; auto& s = *d.session;
    const auto id = addMic(s, "Lead vox");
    const std::vector<float> input((std::size_t) kRate, 0.25f);
    feed(s, input, 0, 4096);
    const auto built = s.micsBuilt();
    for (const float db : {1.0f, 3.0f, 6.0f}) s.setMicGain(id, db, "drag");
    CHECK(s.micsBuilt() == built);
    CHECK(feed(s, input, 0, 8192).back() == Catch::Approx(0.25f * model::dbToGain(6.0f)).margin(2e-3));
}
