#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

#include "tests/support/AllocGuard.h"
#include "tests/support/Voices.h"
#include "tune/PitchDetector.h"

using namespace sqlive::tune;
using namespace sqlive::test;

namespace {

constexpr double kRate = 48000.0;

void pushInBlocks(PitchDetector& d, const std::vector<float>& x, int block) {
    for (std::size_t at = 0; at < x.size(); at += static_cast<std::size_t>(block))
        d.push(x.data() + at, static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(block), x.size() - at)));
}

}  // namespace

TEST_CASE("the helper measures what it makes", "[tune]") {
    auto x = sungNote(kRate, 220.0, 0.5);
    CHECK(std::abs(centsBetween(measureHz(x, kRate), 220.0)) < 1.0);
}

TEST_CASE("the detector finds a sung note within 5 cents", "[tune]") {
    for (auto [voice, hz] : {std::pair{Voice::Low, 98.0}, {Voice::Mid, 220.0}, {Voice::High, 660.0}}) {
        PitchDetector d;
        d.prepare(48000, voice);
        auto x = sungNote(48000, hz, 0.5);
        d.push(x.data(), (int) x.size());
        REQUIRE(d.current().voiced);
        CHECK(std::abs(centsBetween(d.current().hz, hz)) < 5.0);
    }
}

TEST_CASE("the detector makes no octave mistakes across each voice's range", "[tune]") {
    for (Voice voice : {Voice::Low, Voice::Mid, Voice::High}) {
        const VoiceRange range = rangeOf(voice);
        // Every semitone from just above the range's low end to just under its high end.
        for (double hz = range.lowHz * 1.0005; hz < range.highHz * 0.99; hz *= std::pow(2.0, 1.0 / 12.0)) {
            PitchDetector d;
            d.prepare(kRate, voice);
            auto x = sungNote(kRate, hz, 0.4);
            d.push(x.data(), (int) x.size());
            INFO("voice " << (int) voice << " at " << hz << " Hz");
            REQUIRE(d.current().voiced);
            CHECK(std::abs(centsBetween(d.current().hz, hz)) < 50.0);
        }
    }
}

TEST_CASE("the detector follows vibrato and a glide", "[tune]") {
    PitchDetector d;
    d.prepare(kRate, Voice::Mid);
    auto x = sungNote(kRate, 330.0, 1.0, 40.0, 5.5, 200.0);
    int voiced = 0, off = 0;
    for (std::size_t at = 0; at < x.size(); at += 64) {
        d.push(x.data() + at, 64);
        if (at < 9600) continue;   // the first 200 ms: the history is filling and the glide is under way
        if (d.current().voiced) ++voiced;
        const double t = (double) (at + 64) / kRate;
        const double actual = 330.0 * std::pow(2.0, 40.0 * std::sin(kTwoPi * 5.5 * t) / 1200.0);
        if (!d.current().voiced || std::abs(centsBetween(d.current().hz, actual)) > 60.0) ++off;
    }
    CHECK(voiced > 0);
    CHECK(off < 10);
}

TEST_CASE("noise and silence are not voiced", "[tune]") {
    for (Voice voice : {Voice::Low, Voice::Mid, Voice::High}) {
        PitchDetector d;
        d.prepare(kRate, voice);
        auto noise = whiteNoise(48000, 7);
        int voiced = 0;
        for (std::size_t at = 0; at + 64 <= noise.size(); at += 64) {
            d.push(noise.data() + at, 64);
            if (d.current().voiced) ++voiced;
        }
        CHECK(voiced == 0);

        d.reset();
        std::vector<float> zeros(4800, 0.0f);
        d.push(zeros.data(), (int) zeros.size());
        CHECK_FALSE(d.current().voiced);
    }
}

TEST_CASE("a quiet note is not voiced", "[tune]") {
    PitchDetector d;
    d.prepare(kRate, Voice::Mid);
    auto x = sungNote(kRate, 220.0, 0.5);
    for (float& v : x) v *= 0.002f;   // a few dB under -50 dBFS
    d.push(x.data(), (int) x.size());
    CHECK_FALSE(d.current().voiced);
}

TEST_CASE("the detector gives the same estimate for any block split", "[tune]") {
    auto x = sungNote(kRate, 247.0, 0.5, 30.0);
    x.resize(24001);
    PitchEstimate first;
    bool haveFirst = false;
    for (int block : {1, 37, 64, 512}) {
        PitchDetector d;
        d.prepare(kRate, Voice::Mid);
        pushInBlocks(d, x, block);
        REQUIRE(d.current().voiced);
        if (!haveFirst) {
            first = d.current();
            haveFirst = true;
        }
        CHECK(d.current().hz == first.hz);
        CHECK(d.current().confidence == first.confidence);
        CHECK(d.current().voiced == first.voiced);
    }
}

TEST_CASE("reset starts the count again", "[tune]") {
    auto x = sungNote(kRate, 247.0, 0.3);
    PitchDetector a, b;
    a.prepare(kRate, Voice::Mid);
    b.prepare(kRate, Voice::Mid);
    auto other = sungNote(kRate, 150.0, 0.1);
    a.push(other.data(), 1001);
    a.reset();
    CHECK_FALSE(a.current().voiced);
    a.push(x.data(), (int) x.size());
    b.push(x.data(), (int) x.size());
    CHECK(a.current().hz == b.current().hz);
}

TEST_CASE("the detector allocates nothing after prepare", "[tune]") {
    PitchDetector d;
    d.prepare(kRate, Voice::Low);
    auto x = sungNote(kRate, 120.0, 0.3);
    {
        AllocGuard guard;
        for (std::size_t at = 0; at + 100 <= x.size(); at += 100) d.push(x.data() + at, 100);
        d.reset();
        d.push(x.data(), 500);
        (void) d.current();
    }
    CHECK(allocationCount() == 0);
    CHECK(deallocationCount() == 0);
}
