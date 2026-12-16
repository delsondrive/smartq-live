#pragma once

#include <functional>

#include <juce_core/juce_core.h>

namespace sqlive::app { class Session; }

namespace sqlive::ui::screens {

// The live-mics pictures' demo data (Screens.cpp), kept here so Screens.cpp doesn't grow.

// The demo band's two mics as the live-mics mockup has them: Lead vox (pink, level -2 dB) on input 1 at +4 dB gain with a Gate
// and an EQ, BV 1 (blue, level -5 dB) on input 2 at +6.5 dB gain with a Gate, an EQ and a De-Ess, both sent to every output of
// the rig; the first song in E minor with autotune on Lead vox (speed 20 ms, humanize 15 %, tolerance 10 cents, vibrato 80 %),
// the second in A minor with autotune on both. Edit mode, as commands; the ids are "" when the band couldn't be dressed.
struct DemoMics {
    juce::String lead, bv;
    bool ok() const { return lead.isNotEmpty() && bv.isNotEmpty(); }
};
DemoMics dressMics(app::Session&, const juce::String& firstSongId, const juce::String& secondSongId);

// A made-up singer on the device's inputs 1 (Lead vox, about -14 dBFS) and 2 (BV 1, a third above and about -24 dBFS): a
// phrase of B3, D4, E4, D4, B3 and A3 in four seconds, each note sliding in from below, a little off pitch, and with a
// vibrato once held. Runs the engine straight from here (Engine::process with those inputs, as the device's callback
// would), `seconds` of it from where the phrase was left, in frames of a thirtieth of a second, each followed by frame().
// Nothing here runs on an audio thread: the pictures have none.
class DemoSinger {
public:
    explicit DemoSinger(app::Session&);
    void sing(double seconds, const std::function<void()>& frame);

private:
    app::Session& session_;
    long long at_ = 0;                                            // the phrase's next sample
    double phase_[2]{};
};

}  // namespace sqlive::ui::screens
