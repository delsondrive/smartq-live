#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/EffectChain.h"
#include "engine/LiveMics.h"
#include "engine/Meters.h"
#include "engine/MixSetup.h"
#include "tests/support/AllocGuard.h"
#include "tests/support/Voices.h"
#include "tune/PitchShifter.h"

// The engine's live mics (LiveMics): each mic's input through its gain, its chain and its autotune, its level and mute,
// then into each bus its mix row sends it to.

using namespace sqlive::engine;
using namespace sqlive::test;
namespace dsp = smartq::dsp;
namespace tune = sqlive::tune;

namespace {

using Channels = std::vector<std::vector<float>>;

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;

LiveMics::Mic micOn(int inputChannel, int role, int delaySamples = 0, std::shared_ptr<EffectChain> chain = nullptr) {
    LiveMics::Mic m;
    m.inputChannel = inputChannel;
    m.role = role;
    m.chain = std::move(chain);
    m.delaySamples = delaySamples;
    return m;
}

// One stereo bus on channels 0 and 1; role 0 to it at `gain`.
MixSetup oneBus(float gain = 1.0f) { return MixSetup{.buses = {{0, true, 1.0f}}, .roleCount = 1, .gain = {gain}}; }

// Plays `input` (one channel per device input) through the mics in blocks of `block`, each block's voices mixed into fresh
// output channels by `mix`.
Channels play(LiveMics& mics, const Channels& input, const MixSetup& mix, int outChannels, int block = kBlock,
              const SongTunes* playing = nullptr, bool songPlaying = false, BlockMeters* meters = nullptr) {
    const std::size_t frames = input.empty() ? 0 : input[0].size();
    Channels out(static_cast<std::size_t>(outChannels), std::vector<float>(frames, 0.0f));
    std::vector<const float*> in(input.size());
    std::vector<float*> o(out.size());
    for (std::size_t at = 0; at < frames; at += static_cast<std::size_t>(block)) {
        const int n = static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(block), frames - at));
        for (std::size_t c = 0; c < input.size(); ++c) in[c] = input[c].data() + at;
        for (std::size_t c = 0; c < out.size(); ++c) o[c] = out[c].data() + at;
        mics.process(in.data(), static_cast<int>(in.size()), n, playing, songPlaying, meters);
        mics.mixInto(o.data(), static_cast<int>(o.size()), n, mix);
    }
    return out;
}

Channels constant(std::size_t frames, float value, int channels = 1) {
    return Channels(static_cast<std::size_t>(channels), std::vector<float>(frames, value));
}

double pitchAt(const std::vector<float>& x, std::size_t from, std::size_t length = 4096) {
    return measureHz(std::span<const float>(x).subspan(from, length), kRate);
}

double flat(double hz, double cents) { return hz * std::pow(2.0, cents / 1200.0); }

}  // namespace

TEST_CASE("the mic meter slots come after the roles on the buses", "[mics]") {
    CHECK(meter::micInput(0) == meter::roleOnBus(kMaxRoles - 1, kMaxBuses - 1) + 1);
    CHECK(meter::micInput(kMaxMics - 1) + 1 == meter::mic(0));
    CHECK(meter::mic(kMaxMics - 1) == meter::kSlots - 1);
    CHECK(meter::kSlots == meter::kFirstRoleOnBus + kMaxRoles * kMaxBuses + 2 * kMaxMics);
    CHECK(meter::micInput(kMaxMics) == -1);
    CHECK(meter::mic(-1) == -1);
}

TEST_CASE("a mic reaches only the buses its row sends it to, at the mix level and trim", "[mics]") {
    // Three outputs: a stereo pair at 0.5, a mono one that doesn't get the mic, a stereo pair at 0.25 with a trim of 0.5.
    // The mic is role 1; role 0 goes everywhere, which the mic must not care about.
    const MixSetup mix{.buses = {{0, true, 1.0f}, {2, false, 1.0f}, {3, true, 0.5f}},
                       .roleCount = 2,
                       .gain = {1.0f, 1.0f, 1.0f, 0.5f, 0.0f, 0.25f}};
    auto mics = LiveMics::make({micOn(1, 1)}, kRate, kBlock);
    REQUIRE(mics->count() == 1);
    // The mic is on device input 2 (channel 1); input 1 has something else on it.
    Channels input{std::vector<float>(2048, 0.9f), std::vector<float>(2048, 0.5f)};

    Channels out(5, std::vector<float>(2048, 0.1f));   // what the backing already put there: the mic adds to it
    std::vector<const float*> in{input[0].data(), input[1].data()};
    std::vector<float*> o;
    for (auto& c : out) o.push_back(c.data());
    mics->process(in.data(), 2, 512, nullptr, false, nullptr);
    mics->mixInto(o.data(), 5, 512, mix);

    for (std::size_t i : {std::size_t{0}, std::size_t{100}, std::size_t{511}}) {
        CHECK(out[0][i] == 0.1f + 0.5f * 0.5f);
        CHECK(out[1][i] == 0.1f + 0.5f * 0.5f);
        CHECK(out[2][i] == 0.1f);
        CHECK(out[3][i] == 0.1f + 0.5f * 0.125f);
        CHECK(out[4][i] == 0.1f + 0.5f * 0.125f);
    }
}

TEST_CASE("a centre pan multiplies by exactly 1, an own pan places the voice by the balance law", "[mics]") {
    const auto input = constant(1024, 0.3f);
    MixSetup centred = oneBus(0.7f);
    centred.pan = {0};
    centred.panOwn = {1};
    MixSetup none = oneBus(0.7f);
    auto a = LiveMics::make({micOn(0, 0)}, kRate, kBlock);
    auto b = LiveMics::make({micOn(0, 0)}, kRate, kBlock);
    const auto withCentre = play(*a, input, centred, 2);
    const auto withNone = play(*b, input, none, 2);
    CHECK(withCentre == withNone);
    CHECK(withCentre[0][500] == 0.3f * 0.7f);
    CHECK(withCentre[1][500] == 0.3f * 0.7f);

    MixSetup right = oneBus(1.0f);
    right.pan = {50};
    right.panOwn = {1};
    auto c = LiveMics::make({micOn(0, 0)}, kRate, kBlock);
    const auto placed = play(*c, input, right, 2);
    const auto g = balanceGains(50);
    CHECK(placed[0][500] == Catch::Approx(0.3 * g.first).margin(1e-6));
    CHECK(placed[1][500] == Catch::Approx(0.3 * g.second).margin(1e-6));

    // A pan the output doesn't own (it follows the song, and a mic has no song pan) is centre; a mono bus ignores pan.
    MixSetup following = oneBus(1.0f);
    following.pan = {80};
    following.panOwn = {0};
    auto d = LiveMics::make({micOn(0, 0)}, kRate, kBlock);
    const auto centre = play(*d, input, following, 2);
    CHECK(centre[0][500] == 0.3f);
    CHECK(centre[1][500] == 0.3f);
}

TEST_CASE("mute and level glide over 10 ms", "[mics]") {
    auto mics = LiveMics::make({micOn(0, 0)}, kRate, kBlock);
    const MixSetup mix = oneBus();
    const auto ones = constant(480, 1.0f);

    // A level set before the first block is where the mic starts: no glide.
    mics->setLevel(0, 0.8f);
    auto out = play(*mics, ones, mix, 2);
    CHECK(out[0][0] == 0.8f);

    mics->setMuted(0, true);
    out = play(*mics, ones, mix, 2);
    CHECK(out[0][0] < 0.8f);
    CHECK(out[0][0] > 0.79f);
    CHECK(out[0][479] == Catch::Approx(0.8 * std::exp(-1.0)).margin(1e-4));   // one time constant
    out = play(*mics, constant(9600, 1.0f), mix, 2);
    CHECK(out[0][9599] == 0.0f);   // settled: exactly silent

    mics->setMuted(0, false);
    mics->setLevel(0, 0.5f);
    out = play(*mics, ones, mix, 2);
    CHECK(out[0][479] == Catch::Approx(0.5 * (1.0 - std::exp(-1.0))).margin(1e-4));
    out = play(*mics, constant(9600, 1.0f), mix, 2);
    CHECK(out[0][9599] == 0.5f);
}

TEST_CASE("a mix cell that changes glides over 10 ms", "[mics]") {
    auto mics = LiveMics::make({micOn(0, 0)}, kRate, kBlock);
    auto out = play(*mics, constant(480, 1.0f), oneBus(1.0f), 2);
    CHECK(out[0][0] == 1.0f);   // the first mix is where the cells start
    out = play(*mics, constant(480, 1.0f), oneBus(0.0f), 2);
    CHECK(out[0][479] == Catch::Approx(std::exp(-1.0)).margin(1e-4));
    CHECK(out[1][479] == Catch::Approx(std::exp(-1.0)).margin(1e-4));
}

TEST_CASE("a mic past the device's inputs plays silence", "[mics]") {
    auto mics = LiveMics::make({micOn(4, 0), micOn(1, 0), micOn(-1, 0)}, kRate, kBlock);
    REQUIRE(mics->count() == 3);
    BlockMeters meters;
    // Two device inputs, the second null: none of the three mics has a signal.
    Channels input = constant(1024, 0.5f, 2);
    Channels out(2, std::vector<float>(1024, 0.0f));
    std::vector<const float*> in{input[0].data(), nullptr};
    std::vector<float*> o{out[0].data(), out[1].data()};
    mics->process(in.data(), 2, 512, nullptr, false, &meters);
    mics->mixInto(o.data(), 2, 512, oneBus());
    CHECK(std::all_of(out[0].begin(), out[0].end(), [](float s) { return s == 0.0f; }));
    CHECK(std::all_of(out[1].begin(), out[1].end(), [](float s) { return s == 0.0f; }));
    for (int m = 0; m < 3; ++m) CHECK(meters.micInput[static_cast<std::size_t>(m)] == 0.0f);

    // No inputs at all, and no output channels, are both fine.
    mics->process(nullptr, 0, 512, nullptr, false, &meters);
    mics->mixInto(nullptr, 0, 512, oneBus());
}

TEST_CASE("the dry voice keeps the mic's delay", "[mics]") {
    // An impulse: no pitch, so with the autotune on it passes as the delayed dry input too.
    Channels impulse = constant(4096, 0.0f);
    impulse[0][100] = 1.0f;
    const auto arrivesAt = [](const std::vector<float>& x, int at) {
        for (std::size_t i = 0; i < x.size(); ++i) {
            const float expected = static_cast<int>(i) == at ? 1.0f : 0.0f;
            if (std::abs(x[i] - expected) > 1e-4f) return false;
        }
        return true;
    };
    for (const bool active : {false, true}) {
        INFO((active ? "autotune on" : "autotune off"));
        auto mics = LiveMics::make({micOn(0, 0, 384)}, kRate, kBlock);
        CHECK(mics->delaySamples(0) == 384);
        if (active) mics->setTuneWhileStopped(0, true);
        const auto out = play(*mics, impulse, oneBus(), 2);
        CHECK(arrivesAt(out[0], 100 + 384));
    }
    // With no autotune on the mic, no delay.
    auto plain = LiveMics::make({micOn(0, 0)}, kRate, kBlock);
    CHECK(plain->delaySamples(0) == 0);
    CHECK(arrivesAt(play(*plain, impulse, oneBus(), 2)[0], 100));
}

TEST_CASE("autotune is on while a song with settings plays, or tune while stopped, never with tune off", "[mics]") {
    const auto note = sungNote(kRate, flat(220.0, -30.0), 1.0);
    const Channels input{note};
    SongTunes withTune;
    withTune.byMic[0] = tune::AutotuneSettings{.scale = tune::Scale::Chromatic, .speedMs = 20};
    SongTunes withoutTune;

    struct Case {
        const char* what;
        const SongTunes* playing;
        bool songPlaying, whileStopped, off, heldDry;
        bool corrected;
    };
    const Case cases[] = {
        {"a song with settings playing", &withTune, true, false, false, false, true},
        {"stopped, with the song still given", &withTune, false, false, false, false, false},
        {"a song without settings for this mic", &withoutTune, true, false, false, false, false},
        {"no song", nullptr, true, false, false, false, false},
        {"stopped, tune while stopped", nullptr, false, true, false, false, true},
        {"a song without settings, tune while stopped", &withoutTune, true, true, false, false, true},
        {"a song with settings, tune off", &withTune, true, false, true, false, false},
        {"tune while stopped, tune off", nullptr, false, true, true, false, false},
        {"a song with settings, held without effects", &withTune, true, false, false, true, false},
    };
    for (const Case& c : cases) {
        INFO(c.what);
        auto mics = LiveMics::make({micOn(0, 0, tune::delayFor(tune::Voice::Mid, kRate))}, kRate, kBlock);
        mics->setTuneSettings(0, tune::AutotuneSettings{.scale = tune::Scale::Chromatic, .speedMs = 20});
        mics->setTuneWhileStopped(0, c.whileStopped);
        mics->setTuneOff(0, c.off);
        mics->setHeldDry(0, c.heldDry);
        const auto out = play(*mics, input, oneBus(), 2, kBlock, c.playing, c.songPlaying);
        const double cents = centsBetween(pitchAt(out[0], 24000), 220.0);
        if (c.corrected) CHECK(std::abs(cents) < 5.0);
        else CHECK(cents == Catch::Approx(-30.0).margin(3.0));
    }
}

TEST_CASE("a song's tuned voice fading out at its stop keeps the song's target", "[mics]") {
    // Sung 30 cents under B flat: the song's C major pulls it to A, the page's Chromatic (the default) would pull it to B
    // flat. The 20 ms fade back to the dry voice after the song stops plays the song's settings, so the pitch the tuned
    // voice is moved to never jumps towards B flat.
    const double sung = flat(233.0819, -30.0);
    const auto note = sungNote(kRate, sung, 1.5);
    const std::size_t stop = 48000;
    const Channels playingPart{std::vector<float>(note.begin(), note.begin() + static_cast<std::ptrdiff_t>(stop))};
    const Channels stoppedPart{std::vector<float>(note.begin() + static_cast<std::ptrdiff_t>(stop), note.end())};
    SongTunes song;
    song.byMic[0] = tune::AutotuneSettings{.key = 0, .scale = tune::Scale::Major, .speedMs = 20};
    auto mics = LiveMics::make({micOn(0, 0, tune::delayFor(tune::Voice::Mid, kRate))}, kRate, kBlock);
    play(*mics, playingPart, oneBus(), 2, kBlock, &song, true);
    play(*mics, stoppedPart, oneBus(), 2, kBlock, &song, false);

    std::uint64_t position = 0;
    std::vector<tune::TuneReading> history(tune::Autotune::kHistory);
    const int count = mics->readHistory(0, position, history.data(), tune::Autotune::kHistory);
    const int stopHop = static_cast<int>(stop) / tune::PitchDetector::kHop;
    REQUIRE(count > stopHop + 100);
    CHECK(centsBetween(history[static_cast<std::size_t>(stopHop - 1)].correctedHz, 220.0) == Catch::Approx(0.0).margin(5.0));
    for (int h = stopHop; h < count; ++h) {
        const auto& r = history[static_cast<std::size_t>(h)];
        if (!r.voiced) continue;
        CAPTURE(h);
        REQUIRE(centsBetween(r.correctedHz, 220.0) == Catch::Approx(0.0).margin(5.0));
    }
}

TEST_CASE("the reading and the history follow the mic's autotune", "[mics]") {
    auto mics = LiveMics::make({micOn(0, 0, tune::delayFor(tune::Voice::Mid, kRate)), micOn(0, 0)}, kRate, kBlock);
    mics->setTuneWhileStopped(0, true);
    play(*mics, Channels{sungNote(kRate, flat(220.0, -30.0), 0.5)}, oneBus(), 2);
    const auto reading = mics->reading(0);
    CHECK(reading.voiced);
    CHECK(centsBetween(reading.sungHz, 220.0) == Catch::Approx(-30.0).margin(5.0));
    std::uint64_t position = 0;
    std::vector<tune::TuneReading> history(64);
    CHECK(mics->readHistory(0, position, history.data(), 64) == 64);
    CHECK(position == 64);
    // The mic with no autotune has nothing to read, and a mic out of range neither.
    CHECK_FALSE(mics->reading(1).voiced);
    position = 0;
    CHECK(mics->readHistory(1, position, history.data(), 64) == 0);
    CHECK(mics->readHistory(7, position, history.data(), 64) == 0);
    CHECK(mics->delaySamples(7) == 0);
}

TEST_CASE("the mics give the same samples for any block split", "[mics]") {
    // A voice that slides, with vibrato, through a gate and an EQ and an autotune that moves it, panned on a stereo bus and
    // sent to a mono one.
    const auto voice = sungNote(kRate, 250.0, 0.6, 30.0, 5.5, 200.0);
    MixSetup mix{.buses = {{0, true, 1.0f}, {2, false, 0.8f}}, .roleCount = 1, .gain = {0.9f, 0.6f}, .pan = {-30, 0}, .panOwn = {1, 0}};
    SongTunes tunes;
    tunes.byMic[0] = tune::AutotuneSettings{.scale = tune::Scale::Major, .speedMs = 10};
    const auto run = [&](int block) {
        EqSettings eq;
        eq.bands[0] = {.enabled = true, .shape = dsp::Shape::Bell, .frequencyHz = 1000.0, .gainDb = 4.0, .q = 1.0};
        dsp::GateSettings gate;
        gate.thresholdDb = -50.0;
        const std::vector<ModuleSettings> modules{gate, eq};
        auto chain = EffectChain::make(modules, kRate, kBlock, false);
        LiveMics::Mic m = micOn(0, 0, tune::delayFor(tune::Voice::Mid, kRate), chain);
        m.gain = 1.5f;
        auto mics = LiveMics::make({m}, kRate, kBlock);
        mics->setLevel(0, 0.7f);
        return play(*mics, Channels{voice}, mix, 3, block, &tunes, true);
    };
    const auto reference = run(512);
    // The autotune moved it (down to B, 246.94 Hz, 21 cents below): over a whole vibrato cycle (about 180 ms), the
    // output's pitch against the input's at the same moments.
    const auto delay = static_cast<std::size_t>(tune::delayFor(tune::Voice::Mid, kRate));
    double moved = 0.0;
    int windows = 0;
    for (std::size_t at = 16000; at < 16000 + 8727; at += 240, ++windows)
        moved += centsBetween(pitchAt(reference[0], at + delay, 1536), pitchAt(voice, at, 1536));
    INFO("moved " << moved / windows << " cents");
    CHECK(moved / windows < -15.0);
    for (const int block : {1, 64, 128}) {
        INFO("block " << block);
        CHECK(run(block) == reference);
    }
}

TEST_CASE("each mic raises its input meter and its strip meter", "[mics]") {
    LiveMics::Mic loud = micOn(0, 0);
    loud.gain = 2.0f;
    auto mics = LiveMics::make({loud, micOn(1, 0)}, kRate, kBlock);
    mics->setLevel(0, 0.25f);
    mics->setMuted(1, true);
    BlockMeters meters;
    Channels input{std::vector<float>(512, 0.4f), std::vector<float>(512, -0.3f)};
    play(*mics, input, oneBus(), 2, kBlock, nullptr, false, &meters);
    CHECK(meters.micInput[0] == Catch::Approx(0.8f));   // after the gain, before anything
    CHECK(meters.mic[0] == Catch::Approx(0.2f));        // after the level
    CHECK(meters.micInput[1] == Catch::Approx(0.3f));
    CHECK(meters.mic[1] == 0.0f);                       // muted
    meters.clearPeaks();
    CHECK(meters.micInput[0] == 0.0f);
    CHECK(meters.mic[0] == 0.0f);
}

TEST_CASE("the mics allocate and free nothing on the audio thread", "[mics]") {
    dsp::GateSettings gate;
    const std::vector<ModuleSettings> modules{gate};
    auto mics = LiveMics::make({micOn(0, 0, tune::delayFor(tune::Voice::Low, kRate), EffectChain::make(modules, kRate, kBlock, false)),
                                micOn(1, 0, 0, nullptr)},
                               kRate, kBlock);
    const auto note = sungNote(kRate, 180.0, 0.5, 20.0);
    Channels input{note, note};
    Channels out(2, std::vector<float>(note.size(), 0.0f));
    SongTunes tunes;
    tunes.byMic[0] = tune::AutotuneSettings{.voice = tune::Voice::Low};
    BlockMeters meters;
    const MixSetup mix = oneBus(0.8f);
    std::vector<const float*> in(2);
    std::vector<float*> o(2);
    {
        AllocGuard guard;
        for (std::size_t at = 0; at + kBlock <= note.size(); at += kBlock) {
            for (std::size_t c = 0; c < 2; ++c) {
                in[c] = input[c].data() + at;
                o[c] = out[c].data() + at;
            }
            const bool songPlaying = at < note.size() / 2;
            if (at == 4096) {
                mics->setTuneWhileStopped(0, true);
                mics->setTuneSettings(0, tune::AutotuneSettings{.scale = tune::Scale::Minor});
                mics->setLevel(1, 0.5f);
                mics->setTuneOff(0, true);
                mics->setHeldDry(0, true);
            }
            mics->process(in.data(), 2, kBlock, &tunes, songPlaying, &meters);
            mics->mixInto(o.data(), 2, kBlock, mix);
        }
    }
    CHECK(allocationCount() == 0);
    CHECK(deallocationCount() == 0);
}

TEST_CASE("setGain changes the input gain, glided, without making the mic again", "[mics]") {
    auto mics = LiveMics::make({micOn(0, 0)}, kRate, kBlock);
    const Channels input = constant(4800, 0.25f);
    const auto before = play(*mics, input, oneBus(), 2);
    CHECK(before[0].back() == Catch::Approx(0.25f));
    mics->setGain(0, 2.0f);
    const auto after = play(*mics, input, oneBus(), 2);
    CHECK(after[0].back() == Catch::Approx(0.5f).margin(1e-3));
    CHECK(after[0][0] < 0.3f);                                   // glided, not a step
    // Whatever the block size, the same samples come out.
    auto a = LiveMics::make({micOn(0, 0)}, kRate, kBlock), b = LiveMics::make({micOn(0, 0)}, kRate, kBlock);
    play(*a, input, oneBus(), 2, 1);
    play(*b, input, oneBus(), 2, 128);
    a->setGain(0, 0.5f);
    b->setGain(0, 0.5f);
    CHECK(play(*a, input, oneBus(), 2, 1) == play(*b, input, oneBus(), 2, 128));
}

TEST_CASE("setGain allocates and frees nothing", "[mics]") {
    auto mics = LiveMics::make({micOn(0, 0)}, kRate, kBlock);
    Channels input = constant(kBlock, 0.25f);
    Channels out(2, std::vector<float>(kBlock, 0.0f));
    const float* in[1] = {input[0].data()};
    float* o[2] = {out[0].data(), out[1].data()};
    const MixSetup mix = oneBus();
    mics->process(in, 1, kBlock, nullptr, false, nullptr);
    {
        AllocGuard guard;
        mics->setGain(0, 3.0f);
        mics->process(in, 1, kBlock, nullptr, false, nullptr);
        mics->mixInto(o, 2, kBlock, mix);
    }
    CHECK(allocationCount() == 0);
    CHECK(deallocationCount() == 0);
}
