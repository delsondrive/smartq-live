#include "ui/ScreensMics.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "app/Session.h"
#include "model/JsonObject.h"

namespace sqlive::ui::screens {

namespace {

constexpr double kTwoPi = 6.283185307179586;

// A Smart Q EQ band: shape (smartq::dsp::Shape: Bell 0, LowShelf 1, HighShelf 2, LowCut 3), frequency, gain and Q.
juce::var eqBand(int shape, double hz, double gainDb, double q) {
    auto* b = new juce::DynamicObject();
    b->setProperty("shape", shape);  b->setProperty("freq", hz);  b->setProperty("gain", gainDb);  b->setProperty("q", q);
    b->setProperty("slope", 1);
    return juce::var(b);
}

// The mic's chain: each kind with the values given.
void addMicEffects(app::Session& session, const app::EffectsTarget& target,
                   std::initializer_list<std::pair<const char*, std::vector<std::pair<const char*, juce::var>>>> effects) {
    for (const auto& [kind, values] : effects) {
        if (!session.addEffect(target, kind)) continue;
        const int index = static_cast<int>(session.effects(target).size()) - 1;
        auto effect = session.effects(target)[static_cast<std::size_t>(index)];
        for (const auto& [name, value] : values) effect.values.set(juce::Identifier(name), value);
        session.setEffect(target, index, effect, "screens " + juce::String(kind));
    }
}

// A voice's EQ: the rumble cut below 100 Hz, a little presence at 3 kHz and air above 10 kHz.
juce::var voiceEq() {
    juce::Array<juce::var> bands;
    bands.add(eqBand(3, 100.0, 0.0, 0.71));
    bands.add(eqBand(0, 3000.0, 2.0, 0.8));
    bands.add(eqBand(2, 10000.0, 1.5, 0.71));
    return bands;
}

}  // namespace

DemoMics dressMics(app::Session& session, const juce::String& firstSongId, const juce::String& secondSongId) {
    auto& commands = session.commands();
    if (!commands.run("song.setInfo", model::jsonObject({{"songId", firstSongId}, {"key", "E minor"}})).ok
        || !commands.run("song.setInfo", model::jsonObject({{"songId", secondSongId}, {"key", "A minor"}})).ok)
        return {};
    DemoMics mics;
    const std::pair<const char*, const char*> made[] = {{"Lead vox", "ff8fd0"}, {"BV 1", "7fd6ff"}};
    for (const auto& [name, colour] : made) {
        if (!session.addMic({}, name)) return {};
        const auto id = session.mics().back().roleId;
        commands.run("micRole.set", model::jsonObject({{"roleId", id}, {"colour", colour}}));
        (mics.lead.isEmpty() ? mics.lead : mics.bv) = id;
    }
    const auto* rig = session.model().rig(session.rigId());
    if (rig == nullptr) return {};
    session.setMicGain(mics.lead, 4.0f, "screens gain lead");
    session.setMicGain(mics.bv, 6.5f, "screens gain bv");
    session.setLevel({app::LevelTarget::Kind::Mic, {}, {}, {}, mics.lead}, -2.0f, "screens level lead");
    session.setLevel({app::LevelTarget::Kind::Mic, {}, {}, {}, mics.bv}, -5.0f, "screens level bv");
    for (const auto& out : rig->outputs)
        for (const auto& id : {mics.lead, mics.bv})
            commands.run("mix.setLevel", model::jsonObject({{"rigId", session.rigId()}, {"outputId", out.id}, {"roleId", id}, {"db", 0.0}}));
    addMicEffects(session, {{}, {}, session.rigId(), {}, mics.lead},
                  {{"gate", {{"threshold", -50.0}, {"range", -12.0}}}, {"eq", {{"bands", voiceEq()}}}});
    addMicEffects(session, {{}, {}, session.rigId(), {}, mics.bv},
                  {{"gate", {{"threshold", -55.0}, {"range", -12.0}}}, {"eq", {{"bands", voiceEq()}}}, {"deess", {{"threshold", -30.0}}}});

    // The first song's Lead vox as the mockup's #autotune has it; the second song's from its own key, with BV 1's too.
    if (!session.addAutotune(firstSongId, mics.lead)) return {};
    auto lead = *session.autotune(firstSongId, mics.lead);
    lead.speedMs = 20.0;  lead.humanize = 15.0;  lead.toleranceCents = 10.0;  lead.vibrato = 80.0;
    session.setAutotune(firstSongId, mics.lead, lead, "screens autotune");
    if (!session.addAutotune(secondSongId, mics.lead) || !session.addAutotune(secondSongId, mics.bv)) return {};
    return mics;
}

DemoSinger::DemoSinger(app::Session& session) : session_(session) {}

void DemoSinger::sing(double seconds, const std::function<void()>& frame) {
    // The phrase: start and length in seconds, the note (MIDI), and how far off it is sung, in cents.
    struct Note { double start, length; int midi; double cents; };
    static constexpr Note kPhrase[] = {{0.00, 0.50, 59, -20.0}, {0.55, 0.55, 62, 15.0}, {1.15, 0.50, 64, -12.0},
                                       {1.70, 0.55, 62, 20.0},  {2.30, 0.60, 59, -15.0}, {2.95, 1.05, 57, 18.0}};
    constexpr double kPhraseSeconds = 4.0;
    auto& engine = session_.engine();
    const double rate = session_.sampleRate();
    const int block = std::max(1, std::min(512, engine.maxBlockFrames()));
    const int outs = std::max(1, session_.outputChannels());
    std::vector<float> voices[2], outBuffers[8];
    for (auto& v : voices) v.assign((std::size_t) block, 0.0f);
    std::vector<float*> outPointers;
    for (int c = 0; c < std::min(outs, 8); ++c) {
        outBuffers[c].assign((std::size_t) block, 0.0f);
        outPointers.push_back(outBuffers[c].data());
    }
    const float* in[2] = {voices[0].data(), voices[1].data()};
    const double gains[2] = {0.08, 0.025}, transpose[2] = {0.0, 3.0};

    const auto sample = [&](int voice, long long i) {
        const double t = std::fmod((double) i / rate, kPhraseSeconds);
        for (const auto& note : kPhrase) {
            const double into = t - note.start;
            if (into < 0.0 || into >= note.length) continue;
            double cents = note.cents;
            if (into < 0.08) cents -= 150.0 * (1.0 - into / 0.08);                      // slides in from below
            if (into > 0.5) cents += 25.0 * std::sin(kTwoPi * 5.5 * (into - 0.5));        // the vibrato, once held
            const double hz = 440.0 * std::pow(2.0, (note.midi + transpose[voice] - 69.0 + cents / 100.0) / 12.0);
            phase_[voice] = std::fmod(phase_[voice] + kTwoPi * hz / rate, kTwoPi);
            const double envelope = std::min({1.0, into / 0.02, (note.length - into) / 0.03});
            double v = 0.0;
            for (int k = 1; k <= 8 && hz * k < rate * 0.5; ++k) v += std::sin(phase_[voice] * k) / k;
            return (float) (gains[voice] * envelope * v);
        }
        return 0.0f;
    };

    const int perFrame = (int) std::lround(rate / 30.0);
    const int frames = (int) std::lround(seconds * 30.0);
    for (int f = 0; f < frames; ++f) {
        for (int done = 0; done < perFrame;) {
            const int n = std::min(block, perFrame - done);
            for (int voice = 0; voice < 2; ++voice)
                for (int i = 0; i < n; ++i) voices[voice][(std::size_t) i] = sample(voice, at_ + i);
            engine.process(in, 2, outPointers.data(), (int) outPointers.size(), n);
            at_ += n;
            done += n;
        }
        if (frame) frame();
    }
}

}  // namespace sqlive::ui::screens
