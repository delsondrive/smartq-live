#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include "tests/support/AllocGuard.h"
#include "tests/support/Voices.h"
#include "tune/Autotune.h"
#include "tune/PitchShifter.h"

using namespace sqlive::tune;
using namespace sqlive::test;

namespace {

constexpr double kRate = 48000.0;

double shifted(double hz, double cents) { return hz * std::pow(2.0, cents / 1200.0); }
double noteHz(int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); }

void processInBlocks(Autotune& a, std::vector<float>& x, int block) {
    for (std::size_t at = 0; at < x.size(); at += static_cast<std::size_t>(block))
        a.process(x.data() + at, static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(block), x.size() - at)));
}

double pitchAt(const std::vector<float>& x, int from, int length = 4096) {
    return measureHz(std::span<const float>(x).subspan(static_cast<std::size_t>(from), static_cast<std::size_t>(length)), kRate);
}

// The widest swing of a sound's pitch around 220 Hz, in cents, over short windows from `from` to `to`.
double pitchSpread(const std::vector<float>& x, int from, int to) {
    constexpr int kWindow = 1536;
    double lowest = 1.0e9, highest = -1.0e9;
    for (int at = from; at + kWindow <= to; at += 240) {
        const double hz = pitchAt(x, at, kWindow);
        if (hz <= 0.0) return 1.0e9;
        const double cents = centsBetween(hz, 220.0);
        lowest = std::min(lowest, cents);
        highest = std::max(highest, cents);
    }
    return highest - lowest;
}

// The largest |x[n] - 2x[n-1] + x[n-2]|: a click shows as a jump in it.
double largestSecondDifference(std::span<const float> x) {
    double largest = 0.0;
    for (std::size_t n = 2; n < x.size(); ++n)
        largest = std::max(largest, std::abs(static_cast<double>(x[n]) - 2.0 * x[n - 1] + x[n - 2]));
    return largest;
}

// Two steady notes, each `secondsEach` long, the second straight after the first with no break in the wave (as
// sungNote's voice: harmonics 1 to 8 at 1/k).
std::vector<float> steppedNote(double firstHz, double secondHz, double secondsEach) {
    const int each = static_cast<int>(std::llround(secondsEach * kRate));
    std::vector<float> out(static_cast<std::size_t>(each) * 2);
    double phase = 0.0;
    for (int i = 0; i < 2 * each; ++i) {
        phase += kTwoPi * (i < each ? firstHz : secondHz) / kRate;
        if (phase > kTwoPi) phase -= kTwoPi;
        double v = 0.0;
        for (int k = 1; k <= 8; ++k) v += std::sin(phase * k) / k;
        out[static_cast<std::size_t>(i)] = static_cast<float>(0.2 * v);
    }
    return out;
}

// The input held back by `delay` samples, with silence before it.
double largestDifferenceFromDelayed(const std::vector<float>& out, const std::vector<float>& in, int delay) {
    double worst = 0.0;
    for (std::size_t n = 0; n < out.size(); ++n) {
        const float expected = n >= static_cast<std::size_t>(delay) ? in[n - static_cast<std::size_t>(delay)] : 0.0f;
        worst = std::max(worst, std::abs(static_cast<double>(out[n]) - expected));
    }
    return worst;
}

}  // namespace

TEST_CASE("a note sung 30 cents flat lands within 5 cents after the speed time", "[tune]") {
    Autotune a; a.prepare(48000, delayFor(Voice::Mid, 48000), 512);
    a.setSettings({.scale = Scale::Chromatic, .speedMs = 20}); a.setActive(true);
    auto x = sungNote(48000, 220.0 * std::pow(2.0, -30 / 1200.0), 1.0);
    a.process(x.data(), (int) x.size());
    CHECK(std::abs(centsBetween(measureHz(std::span(x).subspan(24000, 4096), 48000), 220.0)) < 5.0);
}

TEST_CASE("speed 0 snaps within 30 ms", "[tune]") {
    Autotune a;
    a.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
    a.setSettings({.scale = Scale::Chromatic, .speedMs = 0});
    a.setActive(true);
    auto x = sungNote(kRate, shifted(220.0, -30.0), 0.3);
    a.process(x.data(), (int) x.size());
    CHECK(std::abs(centsBetween(pitchAt(x, 1440, 2048), 220.0)) < 5.0);
}

TEST_CASE("tolerance leaves notes inside it as sung", "[tune]") {
    Autotune a;
    a.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
    a.setSettings({.scale = Scale::Chromatic, .toleranceCents = 40});
    a.setActive(true);
    const double sung = shifted(220.0, -30.0);
    auto x = sungNote(kRate, sung, 1.0);
    a.process(x.data(), (int) x.size());
    CHECK(std::abs(centsBetween(pitchAt(x, 24000), sung)) < 3.0);
}

TEST_CASE("vibrato 0 flattens and 100 keeps a vibrato", "[tune]") {
    const auto input = sungNote(kRate, 220.0, 1.2, 50.0, 5.5);
    REQUIRE(pitchSpread(input, 19200, 52000) > 90.0);   // the measure sees the input's +/- 50 cents
    for (double vibrato : {0.0, 1.0}) {
        Autotune a;
        a.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
        a.setSettings({.scale = Scale::Chromatic, .vibrato = vibrato});
        a.setActive(true);
        auto x = input;
        a.process(x.data(), (int) x.size());
        const int d = a.delaySamples();
        const double spread = pitchSpread(x, 19200 + d, 52000 + d);
        INFO("vibrato " << vibrato << ": the output swings " << spread << " cents");
        if (vibrato == 0.0) CHECK(spread < 15.0);
        else CHECK(spread > 70.0);
    }
}

TEST_CASE("each scale pulls to its own notes", "[tune]") {
    struct Case {
        AutotuneSettings settings;
        double sungHz;
        double expectedHz;
    };
    const Case cases[] = {
        {{.key = 4, .scale = Scale::Minor}, shifted(220.0, 40.0), 220.0},                 // E minor: A3 +40 c -> A3
        {{.key = 0, .scale = Scale::Major}, shifted(noteHz(61), -20.0), noteHz(60)},      // C major: C#4 -20 c -> C4
        {{.scale = Scale::Custom, .notes = 1 << 4}, noteHz(53), noteHz(52)},              // only E: F3 -> E3
    };
    for (const Case& c : cases) {
        Autotune a;
        a.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
        a.setSettings(c.settings);
        a.setActive(true);
        auto x = sungNote(kRate, c.sungHz, 1.0);
        a.process(x.data(), (int) x.size());
        INFO("sung " << c.sungHz << " Hz, expected " << c.expectedHz << " Hz");
        CHECK(std::abs(centsBetween(pitchAt(x, 24000), c.expectedHz)) < 5.0);
    }
}

TEST_CASE("no octave jumps across each voice's range", "[tune]") {
    for (Voice voice : {Voice::Low, Voice::Mid, Voice::High}) {
        const VoiceRange range = rangeOf(voice);
        // Every semitone whose note, 20 cents off either way, is inside the range.
        int k = 0;
        for (int midi = (int) std::ceil(69.0 + 12.0 * std::log2(range.lowHz / 440.0) + 0.25);
             shifted(noteHz(midi), 20.0) < range.highHz * 0.99; ++midi, ++k) {
            const double cents = k % 2 == 0 ? 20.0 : -20.0;
            Autotune a;
            a.prepare(kRate, delayFor(voice, kRate), 512);
            a.setSettings({.scale = Scale::Chromatic, .voice = voice});
            a.setActive(true);
            auto x = sungNote(kRate, shifted(noteHz(midi), cents), 0.4);
            a.process(x.data(), (int) x.size());
            INFO("voice " << (int) voice << ", note " << midi << " sung " << cents << " cents off");
            CHECK(std::abs(centsBetween(pitchAt(x, 12000), noteHz(midi))) < 10.0);
        }
    }
}

TEST_CASE("noise and an \"s\" pass through as the delayed input", "[tune]") {
    const auto noise = whiteNoise(48000, 11);
    // An "s": silence, 0.3 s of hiss (noise with its lows taken away, faded in and out over 10 ms), silence.
    std::vector<float> hiss(36000, 0.0f);
    const auto source = whiteNoise(14400, 5);
    for (int i = 1; i < 14400; ++i) {
        const double edge = std::min({1.0, i / 480.0, (14400 - i) / 480.0});
        hiss[static_cast<std::size_t>(9600 + i)] =
            static_cast<float>(edge * edge * 0.5 * (source[static_cast<std::size_t>(i)] - source[static_cast<std::size_t>(i) - 1]));
    }
    for (Voice voice : {Voice::Low, Voice::Mid, Voice::High}) {
        for (const std::vector<float>* input : {&noise, static_cast<const std::vector<float>*>(&hiss)}) {
            Autotune a;
            a.prepare(kRate, delayFor(voice, kRate), 512);
            a.setSettings({.voice = voice});
            a.setActive(true);
            auto x = *input;
            a.process(x.data(), (int) x.size());
            INFO("voice " << (int) voice << (input == &noise ? ", noise" : ", an \"s\""));
            CHECK(largestDifferenceFromDelayed(x, *input, a.delaySamples()) < 1.0e-4);
        }
    }
}

TEST_CASE("silence stays silence", "[tune]") {
    Autotune a;
    a.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
    a.setSettings({.speedMs = 0});
    a.setActive(true);
    std::vector<float> x(48000, 0.0f);
    a.process(x.data(), (int) x.size());
    CHECK(std::all_of(x.begin(), x.end(), [](float v) { return v == 0.0f; }));
}

TEST_CASE("the delay is the declared one and at most the spec's", "[tune]") {
    CHECK(delayFor(Voice::Mid, kRate) <= 240);
    CHECK(delayFor(Voice::High, kRate) <= 240);
    CHECK(delayFor(Voice::Low, kRate) <= 384);

    for (Voice voice : {Voice::Low, Voice::Mid, Voice::High}) {
        Autotune a;
        a.prepare(kRate, delayFor(voice, kRate), 512);
        a.setSettings({.voice = voice});
        a.setActive(true);
        REQUIRE(a.delaySamples() == delayFor(voice, kRate));
        std::vector<float> x(4800, 0.0f);
        x[1000] = 1.0f;
        const auto in = x;
        a.process(x.data(), (int) x.size());
        INFO("voice " << (int) voice);
        CHECK(x[static_cast<std::size_t>(1000 + a.delaySamples())] == 1.0f);
        CHECK(largestDifferenceFromDelayed(x, in, a.delaySamples()) == 0.0);
    }

    // The shifter on its own: at ratio 1 an impulse comes out exactly its delay later.
    PitchShifter s;
    s.prepare(kRate, 240);
    std::vector<float> out(2000);
    for (int n = 0; n < 2000; ++n) out[static_cast<std::size_t>(n)] = s.process(n == 100 ? 1.0f : 0.0f, 1.0, 218.0);
    for (int n = 0; n < 2000; ++n) CHECK(out[static_cast<std::size_t>(n)] == (n == 340 ? 1.0f : 0.0f));
}

TEST_CASE("the delay is the same on a moved note and an unmoved one", "[tune]") {
    // Silence, a note 30 cents flat that the autotune moves, silence.
    std::vector<float> in(4800, 0.0f);
    const auto note = sungNote(kRate, shifted(220.0, -30.0), 0.4);
    in.insert(in.end(), note.begin(), note.end());
    in.resize(in.size() + 9600, 0.0f);
    const AutotuneSettings settings{.scale = Scale::Chromatic, .speedMs = 0};

    Autotune a;
    a.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
    a.setSettings(settings);
    a.setActive(true);
    auto x = in;
    a.process(x.data(), (int) x.size());
    REQUIRE(std::abs(centsBetween(pitchAt(x, 4800 + 9600), 220.0)) < 5.0);   // it was moved

    auto first = [](const std::vector<float>& v) {
        return (int) (std::find_if(v.begin(), v.end(), [](float s) { return std::abs(s) > 0.01f; }) - v.begin());
    };
    auto last = [](const std::vector<float>& v) {
        return (int) (v.rend() - std::find_if(v.rbegin(), v.rend(), [](float s) { return std::abs(s) > 0.01f; })) - 1;
    };
    const int d = a.delaySamples();
    const double halfPeriod = 0.5 * kRate / 220.0;
    CHECK(std::abs(first(x) - (first(in) + d)) <= halfPeriod + 3.0);
    CHECK(std::abs(last(x) - (last(in) + d)) <= halfPeriod + 3.0);

    // The dry voice of an autotune that isn't on is the input held back by exactly the same delay.
    Autotune b;
    b.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
    b.setSettings(settings);
    auto y = in;
    b.process(y.data(), (int) y.size());
    CHECK(b.delaySamples() == d);
    CHECK(largestDifferenceFromDelayed(y, in, d) == 0.0);
}

TEST_CASE("switching and fast changes make no click", "[tune]") {
    const int d = delayFor(Voice::Mid, kRate);
    // The output's sharpest bend over [from, to) of the input's time against the input's own over the same span.
    auto check = [d](const std::vector<float>& in, const std::vector<float>& out, int from, int to) {
        const double input = largestSecondDifference(std::span<const float>(in).subspan(static_cast<std::size_t>(from), static_cast<std::size_t>(to - from)));
        const double output = largestSecondDifference(std::span<const float>(out).subspan(static_cast<std::size_t>(from + d), static_cast<std::size_t>(to - from)));
        INFO("input " << input << ", output " << output);
        CHECK(output <= 1.5 * input);
    };

    SECTION("on and off mid-note") {
        Autotune a;
        a.prepare(kRate, d, 512);
        a.setSettings({.scale = Scale::Chromatic});
        const auto in = sungNote(kRate, shifted(220.0, -30.0), 1.0);
        auto out = in;
        a.process(out.data(), 14400);
        a.setActive(true);
        a.process(out.data() + 14400, 14400);
        a.setActive(false);
        a.process(out.data() + 28800, (int) out.size() - 28800);
        REQUIRE(std::abs(centsBetween(pitchAt(out, 20000), 220.0)) < 5.0);   // tuned while on
        check(in, out, 9600, 43000);
    }
    SECTION("a settings change mid-note") {
        Autotune a;
        a.prepare(kRate, d, 512);
        a.setSettings({.scale = Scale::Chromatic});
        a.setActive(true);
        const auto in = sungNote(kRate, shifted(220.0, -30.0), 1.0);
        auto out = in;
        a.process(out.data(), 19200);
        a.setSettings({.scale = Scale::Custom, .notes = 1 << 8, .speedMs = 0});   // now pulled to G#, at once
        a.process(out.data() + 19200, (int) out.size() - 19200);
        REQUIRE(std::abs(centsBetween(pitchAt(out, 38400), noteHz(56))) < 5.0);
        check(in, out, 9600, 43000);
    }
    SECTION("a one-semitone step") {
        Autotune a;
        a.prepare(kRate, d, 512);
        a.setSettings({.scale = Scale::Chromatic});
        a.setActive(true);
        const auto in = steppedNote(shifted(220.0, -20.0), shifted(noteHz(58), -20.0), 0.5);
        auto out = in;
        a.process(out.data(), (int) out.size());
        REQUIRE(std::abs(centsBetween(pitchAt(out, 40000), noteHz(58))) < 5.0);
        check(in, out, 14400, 33600);
    }
}

TEST_CASE("a legato step to a note sung differently is pulled in at the speed", "[tune]") {
    // A3 sung 20 cents flat, then straight on to Bb3 sung 10 cents sharp: the vibrato default (100 %) keeps the swing
    // around the average, but the new note must not inherit the old note's average.
    const double bFlat = noteHz(58);
    const auto in = steppedNote(shifted(220.0, -20.0), shifted(bFlat, 10.0), 0.5);
    for (double speedMs : {20.0, 0.0}) {
        Autotune a;
        a.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
        a.setSettings({.scale = Scale::Chromatic, .speedMs = speedMs});
        a.setActive(true);
        auto out = in;
        a.process(out.data(), (int) out.size());
        const int step = 24000 + a.delaySamples();   // where the step comes out

        double worst = -1.0e9;
        for (int at = step; at + 1536 <= step + 9600; at += 240) worst = std::max(worst, centsBetween(pitchAt(out, at, 1536), bFlat));
        const double settled = centsBetween(pitchAt(out, step + (speedMs > 0.0 ? 4800 : 1440), 2048), bFlat);
        INFO("speed " << speedMs << " ms: furthest above Bb3 " << worst << " c, settled at " << settled << " c");
        CHECK(worst < 10.0 + 3.0);              // never more out of tune than sung
        CHECK(std::abs(settled) < 5.0);         // within 5 speeds, or 30 ms at speed 0
    }
}

namespace {

// A note scooped into from below: the furthest the output goes above both the note and the sung pitch, in cents,
// window by window over the first 0.5 s of the input's time (from 20 ms on: at speed 0 the snap onto the note at the
// onset is a splice that a window across it reads a few cents either way); the furthest the pitch aimed for (the
// reading's corrected pitch, hop by hop) goes past them; and where the output has settled at 0.4 s.
struct Scoop {
    double worstPast;
    double worstAimedPast;
    double settled;
};

Scoop scoopInto(const AutotuneSettings& settings, double noteHz, double fromCents, double glideSeconds) {
    const auto in = sungNote(kRate, noteHz, 0.6, 0.0, 5.5, fromCents, glideSeconds);
    Autotune a;
    a.prepare(kRate, delayFor(settings.voice, kRate), 512);
    a.setSettings(settings);
    a.setActive(true);
    auto out = in;
    processInBlocks(a, out, 256);
    const int d = a.delaySamples();
    Scoop s{-1.0e9, -1.0e9, 0.0};
    for (int at = 960; at + 1536 <= 24000; at += 120) {
        const double sungHz = pitchAt(in, at, 1536), outHz = pitchAt(out, at + d, 1536);
        if (sungHz <= 0.0 || outHz <= 0.0) continue;
        s.worstPast = std::max(s.worstPast, centsBetween(outHz, noteHz) - std::max(0.0, centsBetween(sungHz, noteHz)));
    }
    s.settled = centsBetween(pitchAt(out, 19200 + d, 2048), noteHz);
    std::uint64_t position = 0;
    std::vector<TuneReading> history(Autotune::kHistory);
    const int n = a.readHistory(position, history.data(), (int) history.size());
    for (int i = 0; i < n; ++i) {
        const TuneReading& r = history[static_cast<std::size_t>(i)];
        if (!r.voiced) continue;
        s.worstAimedPast = std::max(s.worstAimedPast, centsBetween(r.correctedHz, noteHz) - std::max(0.0, centsBetween(r.sungHz, noteHz)));
    }
    return s;
}

}  // namespace

TEST_CASE("a 150-cent scoop into a note never goes more than 5 cents past the note or the sung pitch", "[tune]") {
    // The vibrato default (100 %) keeps the swing around the voice's average: a scoop must not be read as one.
    struct Case {
        const char* name;
        Scale scale;
        int key;
        double noteHz;
    };
    for (const Case& c : {Case{"A3, chromatic", Scale::Chromatic, 0, 220.0},
                          Case{"E4 in C major", Scale::Major, 0, noteHz(64)},
                          Case{"E4 in E minor (the screenshot singer)", Scale::Minor, 4, noteHz(64)}}) {
        for (double glideSeconds : {0.08, 0.06}) {
            for (double speedMs : {20.0, 0.0}) {
                const Scoop s = scoopInto({.key = c.key, .scale = c.scale, .speedMs = speedMs}, c.noteHz, -150.0, glideSeconds);
                INFO(c.name << ", over " << glideSeconds * 1000 << " ms, speed " << speedMs << " ms: furthest past "
                            << s.worstPast << " c, aimed " << s.worstAimedPast << " c, settled at " << s.settled << " c");
                CHECK(s.worstPast < 5.0);
                CHECK(s.worstAimedPast < 1.0);
                CHECK(std::abs(s.settled) < 5.0);
            }
        }
    }
}

TEST_CASE("a 100-cent scoop into a note with no scale note a semitone below never overshoots it", "[tune]") {
    // Into E4 from Eb4 in C major: Eb is not in the scale, so the note chosen does not change on the way.
    for (double speedMs : {20.0, 0.0}) {
        const Scoop s = scoopInto({.key = 0, .scale = Scale::Major, .speedMs = speedMs}, noteHz(64), -100.0, 0.06);
        INFO("speed " << speedMs << " ms: furthest past " << s.worstPast << " c, aimed " << s.worstAimedPast << " c, settled at " << s.settled << " c");
        CHECK(s.worstPast < 5.0);
        CHECK(s.worstAimedPast < 1.0);
        CHECK(std::abs(s.settled) < 5.0);
    }
}

TEST_CASE("a target note replaces the scale", "[tune]") {
    Autotune a;
    a.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
    a.setSettings({.key = 0, .scale = Scale::Major});
    a.setActive(true);
    a.setTarget(64);
    auto x = sungNote(kRate, 220.0, 2.0);
    a.process(x.data(), 48000);
    CHECK(std::abs(centsBetween(pitchAt(x, 24000), noteHz(64))) < 5.0);   // E4

    a.clearTarget();
    a.process(x.data() + 48000, 48000);
    CHECK(std::abs(centsBetween(pitchAt(x, 72000), 220.0)) < 5.0);        // back to the scale's A3
}

TEST_CASE("formant off still lands the note", "[tune]") {
    Autotune a;
    a.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
    a.setSettings({.scale = Scale::Chromatic, .formant = false});
    a.setActive(true);
    auto x = sungNote(kRate, shifted(220.0, -30.0), 1.0);
    a.process(x.data(), (int) x.size());
    CHECK(std::abs(centsBetween(pitchAt(x, 24000), 220.0)) < 5.0);
}

TEST_CASE("a NaN or an infinity in the input is heard as silence and the tune carries on", "[tune]") {
    Autotune a;
    a.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
    a.setSettings({.scale = Scale::Chromatic});
    a.setActive(true);
    auto x = sungNote(kRate, shifted(220.0, -30.0), 1.0);
    x[12000] = std::numeric_limits<float>::quiet_NaN();
    x[12001] = std::numeric_limits<float>::infinity();
    x[12002] = -std::numeric_limits<float>::infinity();
    a.process(x.data(), (int) x.size());
    CHECK(std::all_of(x.begin(), x.end(), [](float v) { return std::isfinite(v); }));
    CHECK(std::abs(centsBetween(pitchAt(x, 36000), 220.0)) < 5.0);
}

TEST_CASE("the reading and the history follow the voice", "[tune]") {
    Autotune a;
    a.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
    a.setSettings({.scale = Scale::Chromatic, .speedMs = 0});
    a.setActive(true);
    const double sung = shifted(220.0, -30.0);
    auto x = sungNote(kRate, sung, 0.5);
    a.process(x.data(), (int) x.size());

    const TuneReading now = a.reading();
    REQUIRE(now.voiced);
    CHECK(std::abs(centsBetween(now.sungHz, sung)) < 5.0);
    CHECK(std::abs(centsBetween(now.correctedHz, 220.0)) < 5.0);

    std::vector<TuneReading> history(Autotune::kHistory + 100);
    std::uint64_t position = 0;
    const int n = a.readHistory(position, history.data(), (int) history.size());
    CHECK(n == 24000 / PitchDetector::kHop);   // one entry per hop
    CHECK(position == static_cast<std::uint64_t>(n));
    CHECK_FALSE(history[0].voiced);            // nothing heard yet at the first hop
    CHECK(history[static_cast<std::size_t>(n) - 1].voiced);
    CHECK(a.readHistory(position, history.data(), (int) history.size()) == 0);

    // A reader that falls more than the ring behind skips to what is still there.
    std::vector<float> quiet(static_cast<std::size_t>(Autotune::kHistory + 200) * PitchDetector::kHop, 0.0f);
    a.process(quiet.data(), (int) quiet.size());
    const int caughtUp = a.readHistory(position, history.data(), (int) history.size());
    CHECK(caughtUp <= Autotune::kHistory);
    CHECK(position == static_cast<std::uint64_t>(n + Autotune::kHistory + 200));
    CHECK_FALSE(history[static_cast<std::size_t>(caughtUp) - 1].voiced);
}

TEST_CASE("autotune gives the same samples for any block split", "[tune]") {
    auto x = sungNote(kRate, 247.0, 0.5, 30.0, 5.5, 200.0);
    const auto hiss = whiteNoise(9600, 9);
    x.insert(x.end(), hiss.begin(), hiss.end());
    const auto next = sungNote(kRate, 180.0, 0.4, 0.0, 5.5, -150.0);
    x.insert(x.end(), next.begin(), next.end());
    x.resize(x.size() - 7);   // an odd length

    std::vector<float> first;
    for (int block : {1, 37, 64, 512}) {
        Autotune a;
        a.prepare(kRate, delayFor(Voice::Mid, kRate), 512);
        a.setSettings({.scale = Scale::Major, .speedMs = 10, .humanize = 0.5, .vibrato = 0.5});
        a.setActive(true);
        auto out = x;
        processInBlocks(a, out, block);
        if (first.empty()) first = out;
        INFO("blocks of " << block);
        CHECK(out == first);
    }
}

TEST_CASE("autotune allocates nothing after prepare", "[tune]") {
    Autotune a;
    a.prepare(kRate, delayFor(Voice::Low, kRate), 512);
    auto x = sungNote(kRate, 150.0, 1.0, 30.0);
    std::vector<TuneReading> history(256);
    std::uint64_t position = 0;
    {
        AllocGuard guard;
        a.setSettings({.scale = Scale::Major});
        a.setActive(true);
        for (std::size_t at = 0; at + 128 <= x.size(); at += 128) {
            if (at == 9600) a.setSettings({.scale = Scale::Minor, .formant = false});
            if (at == 19200) a.setTarget(60);
            if (at == 28800) {
                a.clearTarget();
                a.setSettings({.voice = Voice::Low});
            }
            if (at == 38400) a.setActive(false);
            a.process(x.data() + at, 128);
            (void) a.reading();
            (void) a.readHistory(position, history.data(), (int) history.size());
        }
    }
    CHECK(allocationCount() == 0);
    CHECK(deallocationCount() == 0);
}
