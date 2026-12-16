#pragma once

#include <optional>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Session.h"

namespace sqlive::ui {

// What the mixer shows (the mockup's screen 10, drawn as docs/mockups/mixer-console.html), in its words: "This song" (how
// loud each part is in one song, and where it sits, for everyone), or one output's mix (how much of each role that output
// gets, and where it sits, in every song).
struct MixerState {
    struct Option {
        juce::String id, name;                                    // id "" = "This song"; otherwise an output id
        bool operator==(const Option&) const = default;
    };
    std::vector<Option> options;  int chosen = 0;                 // (not "Choice": that is the dropdown widget)

    // Where a strip's live meter comes from (app::MeterReader): a part of the playing song by its index in what the engine
    // plays, the click, the cues, or a role on an output's bus. None: nothing to show (another song than the one playing,
    // an output with no bus, a role the mix doesn't know).
    // Bus: what an output's bus sends to the interface, after the output's own effects (the output strip's).
    struct Meter {
        enum class Kind { None, Part, Click, Cues, RoleOnBus, Bus, MicInput, Mic };
        Kind kind = Kind::None;
        int index = -1, bus = -1;                                 // the part or role index; the bus for RoleOnBus and Bus; a mic's place in the rig's inputs for MicInput (what came in, before its gain) and Mic (its voice, after its chain and autotune)
        bool operator==(const Meter&) const = default;
    };

    // One effect in a strip's Effects box: its kind ("eq", "dynamic"…), its name ("EQ", "Dynamic"…), on or off, and how many
    // dB it is turning the audio down now, to the nearest whole dB (Session::effectReductionDb; 0 when nothing plays there).
    struct EffectSlot {
        juce::String kind, name;
        bool on = true;
        float reductionDb = 0.0f;
        bool operator==(const EffectSlot&) const = default;
    };

    struct Strip {
        app::LevelTarget target;
        juce::String name, value, footer;                         // value "-6.0", "0.0", "+3.0", "off"; footer "Wood block", "+2 dB tonight"
        juce::Colour colour;
        std::optional<float> db;                                  // the level now, tonight's changes included; nullopt = not sent
        bool muted = false, canMute = false, inEarsOnly = false, changedTonight = false, footerIsWarning = false;
        int group = 1;                                            // 0 = click and cues, 1 = parts, 2 = pad: a thin divider between groups
        // The pan bar: nullopt = none (Click and Cues on "This song": their pan lives on each output). On an output view
        // (linkable) a linked role shows "Follow" and carries 0, where an unlink starts.
        std::optional<int> pan;
        bool linkable = false, linked = false, panChangedTonight = false;
        // S: only part strips on "This song" in Edit mode. silencedBySolo: another part of the song is soloed and this one
        // isn't, so it is silent (its M a hollow red outline, its fader and pan dimmed, its meter empty).
        bool canSolo = false, soloed = false, silencedBySolo = false;
        Meter meter;
        // The Effects box (docs/mockups/effects.html, .rack): a part's chain in this song, or the output strip's own. nullopt:
        // no box (Click and Cues, the roles on an output view, everything in Show mode).
        std::optional<std::vector<EffectSlot>> effects;
        app::EffectsTarget effectsTarget;                         // where the box's chain is
        // A rig mic's strip (Song editor's mixer; the live-mics mockup's #strips): no pan and no S, the box is the rig's
        // ("RIG EFFECTS"), this song's Autotune stands where the pan would, and the input level shows under the name.
        // tune: nullopt = no autotune in this song ("+ Autotune"); key "Em", "C", "F#", "Chr", "Cust".
        bool mic = false;
        struct Tune {
            bool has = false, on = false;
            juce::String key;
            bool offTonight = false;                              // Show mode: this mic's autotune is off tonight (the compact Tune reads "TUNE OFF")
            bool operator==(const Tune&) const = default;
        };
        std::optional<Tune> tune;
        std::optional<Meter> inputMeter;                          // what comes in on the mic's input, before anything
        bool operator==(const Strip&) const = default;
    };
    std::vector<Strip> strips;
    // An output view's own strip, at the right after a divider: the output's name in its colour (theme::outputColour), its
    // trim on the fader (LevelTarget::Kind::OutputTrim), its bus's meter (what leaves for the interface, after its effects),
    // the footer "output · trim", and in Edit mode its Effects box. nullopt on "This song".
    std::optional<Strip> outputStrip;
    // An output view's header line, after the "Levels for" switch: the output's label as the label pill (panelLabelKind
    // gives the pill its colours), its channels ("OUT 1/2"), then the sentence. All "" on "This song".
    juce::String panelLabel, panelChannels, panelText;
    model::OutputLabel panelLabelKind = model::OutputLabel::Monitor;
    int bus = -1;                                                 // an output view: the output's bus (its strip's meter); else -1
    bool operator==(const MixerState&) const = default;
};

// The options are "This song" and each output of the chosen rig. An output id that isn't in the rig gives "This song".
// "This song": Click (the song's click offset in Edit mode, the band's click level in Show mode), Cues (the band's cue
// level, in either mode), then each part of the song with its song pan, and in Edit mode its S. An output: every role it
// may carry (model::mayRoute), click and cues first, in the band's order, each with its own pan there or "Follow" (linked);
// Pad has no strip in this stage. The link button is offered only in Edit mode. A strip changed tonight says how in its
// footer, as a warning: "+2 dB tonight", "muted tonight", "pan R 30 tonight". The meters: a part's only while its song is
// the one playing (and the click and cues with them); a role on an output whenever that output has a bus. In Edit mode each
// part strip has its Effects box and an output view's own strip (outputStrip) its chain's; never in Show mode.
MixerState makeMixerState(const app::Session&, const juce::String& songId, const juce::String& outputId);

}  // namespace sqlive::ui
