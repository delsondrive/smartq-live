#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/MeterReader.h"
#include "app/Session.h"
#include "ui/MixerState.h"
#include "ui/Widgets.h"

namespace sqlive::app {
class AudioHost;
}

namespace sqlive::ui {

// What the device says that Mic inputs needs, apart from the session: ASIO open (the only driver that opens inputs and outputs
// as one device at a small buffer), its inputs, the buffer it runs, and its own input and output delays.
struct MicDeviceFacts {
    bool asio = false;
    int inputCount = 0, bufferSize = 0, inputLatencySamples = 0, outputLatencySamples = 0;
};
MicDeviceFacts micDeviceFacts(const app::AudioHost*);             // nullptr (tests, screenshots): no ASIO

// What Setup's Mic inputs section shows (the mockup's #setup MIC INPUTS box), for the rig chosen now. Without ASIO the
// rig's mics are still listed (to be removed: they play only through ASIO), but nothing else: no choices, canAdd false,
// no mic to ears or offers.
struct MicInputsState {
    struct Row {
        juce::String roleId, name;
        juce::Colour colour;
        int channel = 1;                                          // the device input, 1-based
        float gainDb = 0.0f;
        std::vector<MixerState::EffectSlot> effects;              // the rig's chain for this mic
        bool operator==(const Row&) const = default;
    };
    // The rig's buffer smaller than it is, as "Switch to 128" offers: the buffer and what mic to ears would be at it.
    struct Offer {
        int bufferSize = 0;
        double ms = 0.0;
        juce::String text;                                        // "Switch to 128 \xc2\xb7 about 10.2 ms"
        bool operator==(const Offer&) const = default;
    };
    std::vector<Row> rows;                                        // in the rig's input order
    std::vector<std::pair<juce::String, juce::String>> addChoices;   // band mic roles not on this rig: id, name
    bool canAdd = false;                                          // ASIO, and fewer than 4 mics
    bool asio = false;
    juce::String micToEars;                                       // "9.6 ms"; "" with no device or no mic
    juce::String breakdown;                                       // "input 1.3 \xc2\xb7 output 1.3 \xc2\xb7 buffers 5.3 \xc2\xb7 autotune 2.8 ms ..."
    int inputCount = 0;                                           // the device's inputs, for the input choice
    int bufferSize = 0;                                           // the buffer running (the rig's when no device is open)
    std::vector<Offer> offers;                                    // 128 then 64, each below bufferSize
    bool operator==(const MicInputsState&) const = default;
};

MicInputsState makeMicInputsState(const app::Session&, const MicDeviceFacts&);
MicInputsState makeMicInputsState(const app::Session&, const app::AudioHost&);

// The Mic inputs box: under the rig row. Each row has the mic's name and colour, its input (a choice of the device's), the
// gain (a number box: drag it, or double-click and type; -24 to +24 dB) with the input meter and the clip light, and the rig
// chain's slots, each opening the effects window on that mic (onOpenEffects, index -1 to add one). "+ Add mic" offers the
// band's mics not on this rig, then "New mic…" (asks a name); a row's "⋯" removes the mic input (the role stays). Under the
// rows "Mic to ears" with its parts, and the direct monitoring sentence in caution. Without ASIO the box says "Live mics
// need your interface's ASIO driver" and lists the rig's mics only to remove them (their input, gain and chain dimmed).
// Adding the first mic with a buffer above 128 shows a banner with "Switch to 128" and
// "Switch to 64" and what each gives; choosing runs rig.set bufferSize (the page opens the device again, onBufferChosen).
//
// Every change is a command in Edit mode only. It refreshes on Session::changes() while shown, and the meters at 30 Hz. It
// never takes the keyboard (but the gain box while it is typed into).
class MicInputsPanel : public juce::Component, private juce::ChangeListener, private juce::Timer {
public:
    MicInputsPanel(app::Session&, const app::AudioHost*);
    ~MicInputsPanel() override;

    const MicInputsState& state() const { return state_; }
    int idealHeight() const { return height_; }                   // what the box needs now; onLayoutChanged when it moves
    void overrideDevice(const MicDeviceFacts& facts);            // for tests: the device as these facts say, not the host's
    void refreshNow() { refresh(true); }

    // What the gestures do (also the tests' way in).
    void addMic(const juce::String& existingRoleId);              // "" asks for a new mic's name
    void addNewMic(const juce::String& name);
    void removeMic(const juce::String& roleId);
    void chooseInput(int row, int channel);
    void setGain(int row, float db, const juce::String& gestureId);
    void switchBuffer(int size);                                  // the banner's choice
    bool offering() const { return !dismissed_ && !state_.offers.empty(); }   // the banner is up: a mic, a buffer above 128, not dismissed
    void dismissBanner();                                         // "Not now": gone for this visit of the page
    juce::String lastMessage() const { return message_; }

    std::function<void(const app::EffectsTarget&, int index)> onOpenEffects;
    std::function<void()> onBufferChosen;                         // after rig.set bufferSize: the page opens the device again
    std::function<void()> onLayoutChanged;                        // the box's height changed

    PillButton& addButton() { return add_; }                     // for tests
    PillButton& switchButton(int i) { return switch_[i]; }         // for tests: 0 = 128, 1 = 64
    PillButton& dismissButton() { return dismiss_; }              // for tests
    int rowCount() const { return static_cast<int>(rows_.size()); }
    struct RowOffers {                                            // for tests: what a row lets you do now
        bool input = false, gain = false, slots = false, remove = false;
    };
    RowOffers rowOffers(int row) const;
    juce::Rectangle<int> slotBounds(int row, int slot) const;     // for tests: in the panel; slot = the chain's place, the one after the last is "+"
    void clickSlot(int row, int slot);                            // what a click on it does


    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    class RowControls;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refresh(bool force = false);
    bool editable() const;
    void say(const juce::String& message);
    bool run(const juce::String& command, const juce::var& params);
    void addMenu();
    void rowMenu(int row);
    MicDeviceFacts facts() const;
    int heightFor(const MicInputsState&, bool offering) const;

    app::Session& session_;
    const app::AudioHost* host_;
    std::optional<MicDeviceFacts> device_;
    MicInputsState state_;
    app::MeterReader meters_;
    PillButton add_;
    PillButton switch_[2];                                        // the banner's choices: 128, then 64
    PillButton dismiss_;
    juce::ScopedMessageBox box_;
    std::vector<std::unique_ptr<RowControls>> rows_;
    bool dismissed_ = false;
    int height_ = 0;
    juce::String message_;
    juce::Rectangle<int> head_, banner_, summary_;
};

}  // namespace sqlive::ui
