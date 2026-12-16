#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/EffectChain.h"
#include "engine/Engine.h"
#include "engine/LiveMics.h"
#include "engine/OfflineRender.h"
#include "engine/OutputEffects.h"
#include "tests/support/AllocGuard.h"
#include "tests/support/Songs.h"
#include "tests/support/Voices.h"
#include "tune/PitchShifter.h"

// The engine's live mics (Engine::setLiveMics, setSongTunes; EngineMics.cpp): the device's inputs through LiveMics every
// block, playing or stopped, added to the buses after the outputs' alignment delay and before their chains, with the
// playing song's autotune.

using namespace sqlive::engine;
using namespace sqlive::test;
namespace dsp = smartq::dsp;
namespace tune = sqlive::tune;

namespace {

using Channels = std::vector<std::vector<float>>;

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;

// Roles: 0 the parts, 1 the click, 2 the mic. Two stereo buses: the parts and the click on channels 0 and 1, the mic
// on 2 and 3, at `micGain`.
std::shared_ptr<const MixSetup> micMix(float micGain = 1.0f) {
    return std::make_shared<const MixSetup>(MixSetup{.buses = {{0, true, 1.0f}, {2, true, 1.0f}},
                                                     .roleCount = 3,
                                                     .clickRole = 1,
                                                     .gain = {1.0f, 0.0f, 1.0f, 0.0f, 0.0f, micGain}});
}

// The mic on input 0, role 2, with autotune (a Mid voice's delay) unless `plain`.
std::shared_ptr<LiveMics> oneMic(bool plain = false, int maxBlock = kBlock) {
    LiveMics::Mic m;
    m.inputChannel = 0;
    m.role = 2;
    m.delaySamples = plain ? 0 : tune::delayFor(tune::Voice::Mid, kRate);
    return LiveMics::make({m}, kRate, maxBlock);
}

std::shared_ptr<const SongTunes> tunesOf(tune::AutotuneSettings settings) {
    auto tunes = std::make_shared<SongTunes>();
    tunes->byMic[0] = settings;
    return tunes;
}

double flat(double hz, double cents) { return hz * std::pow(2.0, cents / 1200.0); }

double pitchAt(const std::vector<float>& x, std::size_t from, std::size_t length = 4096) {
    return measureHz(std::span<const float>(x).subspan(from, length), kRate);
}

dsp::LimitSettings limit(double ceilingDb) {
    dsp::LimitSettings s;
    s.ceilingDb = ceilingDb;
    return s;
}

std::size_t loudestIn(const std::vector<float>& x, std::size_t from, std::size_t to) {
    std::size_t at = from;
    for (std::size_t i = from; i < to; ++i)
        if (std::abs(x[i]) > std::abs(x[at])) at = i;
    return at;
}

// 2/4 at 480 BPM: a bar is 12000 samples. One mono part of `value`, `bars` bars, one-bar sections played in this
// arrangement, with `countInBars` of count-in and no click.
PreparedSong quickSong(const char* id, int bars, int countInBars, std::vector<std::uint16_t> arrangement, float value = 0.05f) {
    constexpr SamplePos kBar = 12000;
    auto song = prepareSong(id, TempoMap({{1, 1.0, 480.0, 2, 4}}), countInBars, 0, {{constantAudio(bars * kBar, value, NAN), 0}},
                            ClickSetup{.enabled = false}, kRate);
    song.sections.clear();
    for (int b = 0; b < bars; ++b) song.sections.push_back({b * kBar, (b + 1) * kBar});
    song.arrangement = std::move(arrangement);
    finishSections(song);
    return song;
}

}  // namespace

TEST_CASE("with no mics the engine renders bit for bit as before, through either process", "[engine][mics]") {
    // A song through an output Limit, rendered with no inputs, with inputs and no mics, and with a LiveMics of no mics.
    auto run = [](int how) {
        Engine e;
        e.prepare(kRate, kBlock);
        e.setMix(micMix());
        dsp::LimitSettings l = limit(-6.0);
        const std::vector<ModuleSettings> modules{l};
        e.setOutputEffects(OutputEffects::make({EffectChain::make(modules, kRate, kBlock, true), nullptr}, *micMix(), kBlock));
        if (how == 2) e.setLiveMics(LiveMics::make({}, kRate, kBlock));
        e.cue(share(testSong("a", 30000, 0.8f)));
        e.start();
        const std::vector<TimedAction> actions{{20000, [](Engine& en) { en.stop(); }}};
        if (how == 0) return renderOffline(e, 4, 40000, 300, actions);
        return renderOffline(e, Channels{sungNote(kRate, 220.0, 1.0)}, 4, 40000, 300, actions);
    };
    const auto before = run(0);
    CHECK(run(1) == before);
    CHECK(run(2) == before);
    CHECK(before[0][10000] != 0.0f);
}

TEST_CASE("a live mic is heard stopped and playing", "[engine][mics]") {
    Engine e;
    e.prepare(kRate, kBlock);
    auto mix = std::make_shared<const MixSetup>(
        MixSetup{.buses = {{0, true, 1.0f}}, .roleCount = 3, .clickRole = 1, .gain = {1.0f, 1.0f, 0.5f}});
    e.setMix(mix);
    CHECK(e.setLiveMics(oneMic(true)));
    const auto out = renderOffline(e, Channels{std::vector<float>(60000, 0.25f)}, 2, 60000, kBlock,
                                   {{10000, [](Engine& en) {
                                         en.cue(share(testSong("a", 30000, 0.5f)));
                                         en.start();
                                     }}});
    for (const std::size_t at : {std::size_t{5000}, std::size_t{50000}}) {   // stopped, before and after the song
        CAPTURE(at);
        CHECK(out[0][at] == 0.125f);
        CHECK(out[1][at] == 0.125f);
    }
    CHECK(out[0][20000] == 0.625f);                                           // with the song
    CHECK(out[1][20000] == 0.625f);
}

TEST_CASE("a mic skips the outputs' alignment delay", "[engine][mics]") {
    // A Limit on the first bus holds it back; the second, with no chain, is delayed to match. The parts arrive the Limit's
    // lookahead late on both; the mic only by each output's own chain: the lookahead on the first, nothing on the second.
    auto audio = std::make_shared<PartAudio>();
    audio->left.assign(4800, 0.0f);
    audio->left[1000] = 0.5f;
    const auto song = prepareSong("i", TempoMap{}, 0, 0, {{audio, 0}}, ClickSetup{.enabled = false}, kRate);
    auto mix = std::make_shared<const MixSetup>(
        MixSetup{.buses = {{0, true, 1.0f}, {2, true, 1.0f}}, .roleCount = 3, .clickRole = 1, .gain = {1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f}});
    dsp::LimitSettings l = limit(0.0);
    const std::vector<ModuleSettings> modules{l};
    auto fx = OutputEffects::make({EffectChain::make(modules, kRate, kBlock, true), nullptr}, *mix, kBlock);
    const int latency = fx->latencySamples();
    REQUIRE(latency > 0);
    REQUIRE(latency < 700);

    Engine e;
    e.prepare(kRate, kBlock);
    e.setMix(mix);
    e.setOutputEffects(fx);
    e.setLiveMics(oneMic(true));
    e.cue(share(song));
    e.start();
    std::vector<float> impulse(4800, 0.0f);
    impulse[2000] = 0.5f;
    const auto out = renderOffline(e, Channels{impulse}, 4, 4800, kBlock);
    for (std::size_t c = 0; c < 4; ++c) {
        CAPTURE(c);
        CHECK(loudestIn(out[c], 0, 1800) == static_cast<std::size_t>(1000 + latency));   // the parts
    }
    CHECK(loudestIn(out[0], 1800, 4800) == static_cast<std::size_t>(2000 + latency));   // the mic, through the Limit
    CHECK(loudestIn(out[1], 1800, 4800) == static_cast<std::size_t>(2000 + latency));
    CHECK(out[2][2000] == 0.5f);                                                        // the mic, at once
    CHECK(out[3][2000] == 0.5f);
}

TEST_CASE("the playing song's tunes change at once, and a seamless follow-on's from its first sample", "[engine][mics]") {
    // Sung 30 cents under B flat: Chromatic pulls it to B flat, C major to A. a starts on Chromatic and is edited to C
    // major as it plays; b, cued with Chromatic, follows seamlessly at 48000. Speed 0, so the pitch the tuned voice is
    // moved to (the mic's reading, one a hop) shows each switch within a hop or two.
    const double bFlat = 233.0819, a = 220.0;
    const auto chromatic = tune::AutotuneSettings{.scale = tune::Scale::Chromatic, .speedMs = 0};
    const auto cMajor = tune::AutotuneSettings{.key = 0, .scale = tune::Scale::Major, .speedMs = 0};
    Engine e;
    e.prepare(kRate, kBlock);
    e.setMix(micMix());
    auto mics = oneMic();
    e.setLiveMics(mics);
    const auto first = e.cue(share(testSong("a", 48000, 0.0f)));
    e.setSongTunes(first, tunesOf(chromatic));
    e.setFollowOn({FollowKind::Seamless, 0.0});
    e.start();
    const auto out = renderOffline(e, Channels{sungNote(kRate, flat(bFlat, -30.0), 1.5)}, 4, 72000, kBlock, {
        {10, [&](Engine& en) {
             const auto second = en.cue(share(testSong("b", 48000, 0.0f)));
             en.setSongTunes(second, tunesOf(chromatic));
         }},
        {12000, [&](Engine& en) { en.setSongTunes(first, tunesOf(cMajor)); }}});

    std::uint64_t position = 0;
    std::vector<tune::TuneReading> history(tune::Autotune::kHistory);
    const int count = mics->readHistory(0, position, history.data(), tune::Autotune::kHistory);
    REQUIRE(count >= 72000 / tune::PitchDetector::kHop - 1);
    const auto correctedAt = [&](int sample) {
        return static_cast<double>(history[static_cast<std::size_t>(sample / tune::PitchDetector::kHop)].correctedHz);
    };
    CHECK(centsBetween(correctedAt(11000), bFlat) == Catch::Approx(0.0).margin(5.0));   // a, as it started
    CHECK(centsBetween(correctedAt(12000 + 960), a) == Catch::Approx(0.0).margin(5.0)); // edited: within 20 ms
    CHECK(centsBetween(correctedAt(47800), a) == Catch::Approx(0.0).margin(5.0));
    CHECK(centsBetween(correctedAt(48000 + 960), bFlat) == Catch::Approx(0.0).margin(5.0));   // b: within 20 ms
    CHECK(centsBetween(pitchAt(out[2], 60000), bFlat) == Catch::Approx(0.0).margin(5.0));      // and heard
}

TEST_CASE("the mics give the same samples for any device block, the autotune switching at a start and a stop", "[engine][mics]") {
    // A sliding voice with vibrato; a song with autotune for the mic starts at 6000 (out of tune off), is stopped at
    // 30000 (its stop fade to 32400, then tune off again), and the mic plays on.
    const auto voice = sungNote(kRate, 250.0, 1.0, 30.0, 5.5, 200.0);
    auto run = [&](int block, bool tuned) {
        Engine e;
        e.prepare(kRate, kBlock);
        e.setMix(micMix(0.8f));
        e.setLiveMics(oneMic());
        return renderOffline(e, Channels{voice}, 4, 48000, block, {
            {6000, [&](Engine& en) {
                 const auto s = en.cue(share(testSong("a", 40000, 0.1f)));
                 if (tuned) en.setSongTunes(s, tunesOf({.scale = tune::Scale::Major, .speedMs = 10}));
                 en.start();
             }},
            {30000, [](Engine& en) { en.stop(); }}});
    };
    const auto reference = run(512, true);
    for (const int block : {1, 64, 128}) {
        CAPTURE(block);
        CHECK(run(block, true) == reference);
    }
    const auto dry = run(512, false);
    const auto differs = [&](std::size_t from, std::size_t to) {
        for (std::size_t i = from; i < to; ++i)
            if (dry[2][i] != reference[2][i]) return true;
        return false;
    };
    const int delay = tune::delayFor(tune::Voice::Mid, kRate);
    CHECK_FALSE(differs(0, 6000));                                  // before the start: the same dry voice
    CHECK(differs(6000, 30000));                                    // the song's autotune
    CHECK_FALSE(differs(static_cast<std::size_t>(32400 + 960 + 2 * delay + 128), 48000));   // faded back to dry
}

TEST_CASE("prepare drops the mics and every song's tunes, through the garbage queue", "[engine][mics]") {
    Engine e;
    e.prepare(kRate, kBlock);
    e.setMix(micMix());
    auto mics = oneMic(true);
    auto playingTunes = tunesOf({});
    auto cuedTunes = tunesOf({});
    const std::weak_ptr<LiveMics> watchMics = mics;
    const std::weak_ptr<const SongTunes> watchPlaying = playingTunes, watchCued = cuedTunes;
    e.setLiveMics(std::move(mics));
    const auto a = e.cue(share(testSong("a", 48000, 0.0f)));
    e.setSongTunes(a, std::move(playingTunes));
    e.start();
    const auto b = e.cue(share(testSong("b", 48000, 0.0f)));
    e.setSongTunes(b, std::move(cuedTunes));
    renderOffline(e, Channels{std::vector<float>(1024, 0.5f)}, 4, 1024, kBlock);
    e.collectGarbage();
    REQUIRE_FALSE(watchMics.expired());
    REQUIRE_FALSE(watchPlaying.expired());
    REQUIRE_FALSE(watchCued.expired());

    e.prepare(kRate, kBlock);   // the device restarts
    CHECK_FALSE(watchMics.expired());   // not freed by prepare itself: through the garbage queue
    e.collectGarbage();
    CHECK(watchMics.expired());
    CHECK(watchPlaying.expired());
    CHECK(watchCued.expired());
    const auto out = renderOffline(e, Channels{std::vector<float>(1024, 0.5f)}, 4, 1024, kBlock);
    CHECK(out[2][500] == 0.0f);   // no mic until the control thread sends them again
}

TEST_CASE("setting the mics or a song's tunes says when the command queue was full", "[engine][mics]") {
    Engine full;
    full.prepare(kRate, kBlock);
    bool taken = true;
    for (int i = 0; i < 100000 && taken; ++i) taken = full.setLiveMics(nullptr);
    CHECK_FALSE(taken);
    CHECK_FALSE(full.setSongTunes(1, nullptr));
    Engine fresh;
    fresh.prepare(kRate, kBlock);
    CHECK(fresh.setSongTunes(1, nullptr));
    CHECK(fresh.setLiveMics(nullptr));
}

TEST_CASE("the mics publish their input and strip meters", "[engine][mics]") {
    Engine e;
    e.prepare(kRate, kBlock);
    e.setMix(micMix());
    auto mics = oneMic(true);
    mics->setLevel(0, 0.5f);
    e.setLiveMics(mics);
    renderOffline(e, Channels{std::vector<float>(2048, -0.4f)}, 4, 2048, kBlock);
    const MeterPeak input = e.takePeak(meter::micInput(0));
    const MeterPeak strip = e.takePeak(meter::mic(0));
    CHECK(input.left == Catch::Approx(0.4f));
    CHECK(input.right == Catch::Approx(0.4f));
    CHECK(strip.left == Catch::Approx(0.2f));
    CHECK(strip.right == Catch::Approx(0.2f));
    CHECK(e.takePeak(meter::mic(0)) == MeterPeak{});   // taken
}

TEST_CASE("a mic raises its role meter on each watched bus it reaches, for its strip on an output's page", "[engine][mics]") {
    Engine e;
    e.prepare(kRate, kBlock);
    e.setMix(micMix(0.5f));                                       // the mic reaches bus 1 at 0.5, never bus 0
    auto mics = oneMic(true);
    e.setLiveMics(mics);
    e.watchBus(0);
    e.watchBus(1);                                                // measured from the next block
    renderOffline(e, Channels{std::vector<float>(2048, -0.4f)}, 4, 2048, kBlock);
    const MeterPeak onBus = e.takePeak(meter::roleOnBus(2, 1));
    CHECK(onBus.left == Catch::Approx(0.2f));
    CHECK(onBus.right == Catch::Approx(0.2f));
    CHECK(e.takePeak(meter::roleOnBus(2, 0)) == MeterPeak{});    // a bus it doesn't reach stays still

    // Through the output's own pan on a stereo bus, each side as it is sent there.
    auto panned = std::make_shared<MixSetup>(*micMix(0.5f));
    panned->pan = {0, 0, 0, 0, 0, 100};                           // role 2 on bus 1, hard right
    panned->panOwn = {0, 0, 0, 0, 0, 1};
    e.setMix(panned);
    renderOffline(e, Channels{std::vector<float>(4096, -0.4f)}, 4, 4096, kBlock);
    (void) e.takePeak(meter::roleOnBus(2, 1));                    // the glide to the new pan
    renderOffline(e, Channels{std::vector<float>(2048, -0.4f)}, 4, 2048, kBlock);
    const MeterPeak right = e.takePeak(meter::roleOnBus(2, 1));
    CHECK(right.left < 0.01f);
    CHECK(right.right > 0.19f);
}

TEST_CASE("process with mics allocates and frees nothing", "[engine][mics]") {
    dsp::GateSettings gate;
    const std::vector<ModuleSettings> modules{gate};
    LiveMics::Mic m;
    m.inputChannel = 0;
    m.role = 2;
    m.delaySamples = tune::delayFor(tune::Voice::Low, kRate);
    m.chain = EffectChain::make(modules, kRate, kBlock, false);
    auto first = LiveMics::make({m}, kRate, kBlock);
    m.chain = EffectChain::make(modules, kRate, kBlock, false);
    auto second = LiveMics::make({m}, kRate, kBlock);
    const std::weak_ptr<LiveMics> watchFirst = first;
    auto editedTunes = tunesOf({.scale = tune::Scale::Minor, .voice = tune::Voice::Low});
    auto bTunes = tunesOf({.key = 3, .scale = tune::Scale::Major});

    Engine e;
    e.prepare(kRate, kBlock);
    e.setMix(micMix());
    dsp::LimitSettings l = limit(-3.0);
    const std::vector<ModuleSettings> limitModules{l};
    e.setOutputEffects(OutputEffects::make({EffectChain::make(limitModules, kRate, kBlock, true), nullptr}, *micMix(), kBlock));
    e.setLiveMics(std::move(first));
    const auto a = e.cue(share(quickSong("a", 2, 1, {})));
    e.setSongTunes(a, tunesOf({.voice = tune::Voice::Low}));
    e.setFollowOn({FollowKind::Seamless, 0.0});
    e.start();
    const auto b = e.cue(share(quickSong("b", 2, 0, {})));

    const auto note = sungNote(kRate, 180.0, 2.0, 20.0);
    std::vector<float> l0(kBlock), r0(kBlock), l1(kBlock), r1(kBlock);
    float* out[4] = {l0.data(), r0.data(), l1.data(), r1.data()};
    const int blocks = static_cast<int>(note.size()) / kBlock;
    e.watchBus(1);                                                // the mic's meter on an output's page too
    PlayState atStop = PlayState::Stopped, afterStop = PlayState::Playing;
    {
        AllocGuard guard;
        for (int i = 0; i < blocks; ++i) {
            if (i == 10) e.setSongTunes(a, editedTunes);          // the playing song's, edited
            if (i == 20) e.setSongTunes(b, bTunes);               // the cued song's
            if (i == 60) e.setLiveMics(second);                   // the rig's mics rebuilt
            if (i == 100) e.stop();                               // in b (a ends near block 70, b near 117): the stop fade
            const float* in[1] = {note.data() + static_cast<std::ptrdiff_t>(i) * kBlock};
            e.process(in, 1, out, 4, kBlock);
            if (i == 99) atStop = e.status().state;
            if (i == 100) afterStop = e.status().state;
        }
    }
    CHECK(allocationCount() == 0);
    CHECK(deallocationCount() == 0);
    CHECK(atStop == PlayState::Playing);                          // still playing when stopped
    CHECK(afterStop == PlayState::Stopping);                      // the fade ran under the guard
    CHECK(e.status().state == PlayState::Stopped);
    CHECK_FALSE(watchFirst.expired());   // not freed on the audio thread
    e.collectGarbage();
    CHECK(watchFirst.expired());
}
