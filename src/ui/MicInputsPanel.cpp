#include "ui/MicInputsPanel.h"

#include <algorithm>
#include <cmath>

#include "app/AudioHost.h"
#include "model/JsonObject.h"
#include "model/Mics.h"
#include "ui/Format.h"
#include "ui/Helpers.h"
#include "ui/StripEffects.h"
#include "ui/Theme.h"

namespace sqlive::ui {

using model::jsonObject;

namespace {

// The mockup's CSS (#setup): .card (padding 10 12), .mic (a grid of 200 | 150 | 260 | 1fr | 40, gap 16, padding 8 10, a
// near-black field with a hairline, 8 px corners), .nm (14 px bold, a 10 px dot), .gain (the label, the number box, .hm a 8 px
// meter in a recess, .clip an 8 px dot), .minis (slots 5 apart), .big (26 px light, the number in mint semibold), .note (12 px dim).
constexpr int kPadX = 12, kPadY = 10, kHeadHeight = 28, kRowHeight = 44, kRowGap = 6, kRowPadX = 10, kColGap = 16;
constexpr int kNameWidth = 190, kInputWidth = 130, kGainWidth = 260, kMoreWidth = 32;
constexpr int kBoxWidth = 54, kBoxHeight = 22, kSlotWidth = 84, kSlotHeight = 22, kSlotGap = 5, kMaxSlots = 4;
constexpr int kBannerHeight = 40, kSummaryHeight = 62, kEmptyHeight = 24, kNoteHeight = 20;
constexpr float kGainMin = -24.0f, kGainMax = 24.0f, kDragDbPerPixel = 0.1f;
constexpr double kClipHoldMs = 1500.0, kMeterFall = 0.82;

const juce::String kAsioSentence = "Live mics need your interface's ASIO driver";
const juce::String kDirectMonitoring = "Turn off your interface's direct monitoring for these inputs, or singers hear themselves twice.";
const juce::String kNewMic = "New mic" + kEllipsis;

juce::Font captionFont() { return theme::tracked(theme::font(theme::sizeCaption, true), 0.8f); }
juce::Font noteFont() { return theme::font(theme::sizeSmall); }
juce::Font bigFont() { return theme::font(26.0f); }
juce::Font bigBoldFont() { return theme::font(26.0f, true); }

juce::String msText(double ms) { return juce::String(ms, 1) + " ms"; }
double msOf(double samples, double rate) { return rate > 0.0 ? 1000.0 * samples / rate : 0.0; }

// The meter's fill from a level, as the mockup's frac: 0 to 1 over -60 dB to +6 dB.
float meterFraction(float peak) {
    if (peak <= 0.0f) return 0.0f;
    const float db = juce::Decibels::gainToDecibels(peak, -60.0f);
    if (db <= -30.0f) return (db + 60.0f) / 30.0f * 0.15f;
    if (db <= 0.0f) return 0.15f + (db + 30.0f) / 30.0f * 0.6f;
    return 0.75f + std::min(db, 6.0f) / 6.0f * 0.25f;
}

}  // namespace

// ---- The state ---------------------------------------------------------------------------------------------------------

MicDeviceFacts micDeviceFacts(const app::AudioHost* host) {
    MicDeviceFacts facts;
    if (host == nullptr) return facts;
    facts.asio = host->inputsAvailable();
    facts.inputCount = host->deviceInputCount();
    facts.bufferSize = host->bufferSize();
    facts.inputLatencySamples = host->inputLatencySamples();
    facts.outputLatencySamples = host->outputLatencySamples();
    return facts;
}

MicInputsState makeMicInputsState(const app::Session& session, const app::AudioHost& host) {
    return makeMicInputsState(session, micDeviceFacts(&host));
}

MicInputsState makeMicInputsState(const app::Session& session, const MicDeviceFacts& device) {
    MicInputsState state;
    state.asio = device.asio;
    state.inputCount = device.inputCount;
    const auto* rig = session.model().rig(session.rigId());
    if (rig == nullptr) return state;
    state.bufferSize = device.bufferSize > 0 ? device.bufferSize : rig->bufferSize;
    // Without ASIO the rig's mics are still listed, so they can be removed (a rig's mics play only through ASIO, and the
    // pre-show check won't start the show with them on it); nothing else is offered.
    const auto mics = session.mics();
    for (const auto& mic : mics) {
        MicInputsState::Row row{mic.roleId, mic.name, mic.colour, mic.channel, mic.gainDb, {}};
        const app::EffectsTarget target{{}, {}, rig->id, {}, mic.roleId};
        const auto effects = session.effects(target);
        for (std::size_t i = 0; i < effects.size(); ++i) {
            const auto& effect = effects[i];
            const float down = effect.on ? std::max(0.0f, std::round(session.effectReductionDb(target, static_cast<int>(i)))) : 0.0f;
            row.effects.push_back({effect.kind, model::effectName(effect.kind), effect.on, down});
        }
        state.rows.push_back(std::move(row));
    }
    if (!device.asio) return state;
    for (const auto& role : session.model().band().micRoles) {
        const bool onRig = std::any_of(rig->inputs.begin(), rig->inputs.end(), [&](const model::InputDoc& i) { return i.roleId == role.id; });
        if (!onRig) state.addChoices.emplace_back(role.id, role.name);
    }
    state.canAdd = static_cast<int>(rig->inputs.size()) < model::kMaxMics;

    // Mic to ears as the session works it out (Session::deviceRoundTripSamples); its parts from the device's own numbers, the
    // chains' share being what is left. The driver's latencies already hold the buffers, so "input" and "output" name only
    // what each says beyond its buffer, and "buffers" the two buffers, each counted once.
    const double rate = rig->sampleRate;
    const double total = session.micToEarsMs();
    int delay = 0;
    for (const auto& mic : mics) delay = std::max(delay, mic.delaySamples);
    const double input = msOf(std::max(0, device.inputLatencySamples - state.bufferSize), rate);
    const double output = msOf(std::max(0, device.outputLatencySamples - state.bufferSize), rate);
    const double buffers = msOf(2.0 * state.bufferSize, rate), autotune = msOf(delay, rate);
    const double chains = total > 0.0 ? std::max(0.0, total - input - output - buffers - autotune) : 0.0;
    if (total > 0.0 && !state.rows.empty()) {
        state.micToEars = msText(total);
        juce::StringArray parts{"input " + juce::String(input, 1), "output " + juce::String(output, 1), "buffers " + juce::String(buffers, 1)};
        if (delay > 0) parts.add("autotune " + juce::String(autotune, 1));
        if (chains >= 0.05) parts.add("output effects " + juce::String(chains, 1));
        state.breakdown = parts.joinIntoString(kDot) + " ms";
    }
    if (!state.rows.empty() && state.bufferSize > 128)           // at 128 or below there is nothing to offer
        for (const int size : {128, 64})
            if (size < state.bufferSize) {
                // Only the buffers move, one each way, whether inside the driver's latencies or counted for them.
                const double ms = total + msOf(2.0 * (size - state.bufferSize), rate);
                state.offers.push_back({size, ms, "Switch to " + juce::String(size) + kDot + "about " + msText(ms)});
            }
    return state;
}

// ---- A row -------------------------------------------------------------------------------------------------------------

// The gain's number box: "+4.0". Drag it up and down (a tenth of a dB a pixel), or double-click and type a number.
class GainBox : public juce::Label {
public:
    GainBox() {
        setEditable(false, true, true);
        setJustificationType(juce::Justification::centred);
        setFont(theme::font(theme::sizeCaption, true));
        setColour(textColourId, theme::mint);
        setColour(backgroundColourId, juce::Colour(0xff08070a));
        setColour(outlineColourId, theme::hairline);
        setColour(textWhenEditingColourId, theme::text);
        setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff08070a));
        setColour(juce::TextEditor::highlightColourId, theme::mint.withAlpha(0.35f));
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        onTextChange = [this] {
            if (const auto typed = parseDb(getText(false))) {
                db = toTenth(juce::jlimit(kGainMin, kGainMax, *typed));
                if (onValue) onValue(db, juce::Uuid().toString());
            }
            show(db);
        };
    }

    void show(float value) {
        db = value;
        setText(formatStripDb(value), juce::dontSendNotification);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        started_ = db;
        gesture_ = juce::Uuid().toString();
        juce::Label::mouseDown(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (isBeingEdited() || e.mods.isPopupMenu() || e.getDistanceFromDragStartY() == 0) return;
        const float next = toTenth(juce::jlimit(kGainMin, kGainMax, started_ - static_cast<float>(e.getDistanceFromDragStartY()) * kDragDbPerPixel));
        if (next == db) return;
        show(next);
        if (onValue) onValue(next, gesture_);                      // one gesture: one undo step
    }

    std::function<void(float db, const juce::String& gestureId)> onValue;
    float db = 0.0f;

private:
    float started_ = 0.0f;
    juce::String gesture_;
};

// One mic's row: its name, input, gain with its meter and clip light, the chain's slots and "⋯".
class MicInputsPanel::RowControls : public juce::Component {
public:
    RowControls(MicInputsPanel& panel, int index) : panel_(panel), index_(index), more_(juce::String::fromUTF8("\xe2\x8b\xaf")) {
        for (auto* child : std::initializer_list<juce::Component*>{&input_, &gain_, &more_}) addAndMakeVisible(*child);
        input_.onChange = [this](int item) { panel_.chooseInput(index_, item + 1); };
        gain_.onValue = [this](float db, const juce::String& gesture) { panel_.setGain(index_, db, gesture); };
        more_.onClick = [this] { panel_.rowMenu(index_); };
        more_.setStyle(PillButton::Style::Plain);
        more_.setPadding(6);
        more_.setTooltip("Remove this mic input. The mic stays in the band, with its autotune.");
    }

    // Without ASIO only the remove is offered: the input, the gain and the chain wait for the driver.
    void set(const MicInputsState::Row& row, int inputs, bool editable, bool asio) {
        row_ = row;
        asio_ = asio;
        const int count = std::max({inputs, row.channel, 1});
        juce::StringArray items;
        for (int i = 1; i <= count; ++i) items.add("Input " + juce::String(i));
        if (items != input_.items() || input_.selected() != row.channel - 1) input_.setItems(items, row.channel - 1);
        if (!gain_.isBeingEdited()) gain_.show(row.gainDb);
        input_.setEnabled(editable && asio);
        gain_.setEnabled(editable && asio);
        more_.setEnabled(editable);
        repaint();
    }

    // The input meter and its clip light, from the mic's peak since the last frame.
    void meter(float peak, double nowMs) {
        shown_ = std::max(peak, shown_ * static_cast<float>(kMeterFall));
        if (peak >= 0.99f) clipUntil_ = nowMs + kClipHoldMs;
        const bool clip = nowMs < clipUntil_;
        if (clip != clip_ || std::abs(shown_ - painted_) > 0.004f) {
            clip_ = clip;
            painted_ = shown_;
            repaint(meterArea());
        }
    }
    bool clipLit() const { return clip_; }

    juce::Rectangle<int> slot(int i) const { return slots_.withX(slots_.getX() + i * (kSlotWidth + kSlotGap)).withWidth(kSlotWidth); }
    int visibleSlots() const { return std::min(kMaxSlots, std::max(0, (slots_.getWidth() + kSlotGap) / (kSlotWidth + kSlotGap))); }

    void resized() override {
        auto area = getLocalBounds().reduced(kRowPadX, 0);
        name_ = area.removeFromLeft(kNameWidth);
        area.removeFromLeft(kColGap);
        input_.setBounds(area.removeFromLeft(kInputWidth).withSizeKeepingCentre(kInputWidth, 28));
        area.removeFromLeft(kColGap);
        auto gain = area.removeFromLeft(kGainWidth);
        gain_label_ = gain.removeFromLeft(32);
        gain.removeFromLeft(4);
        gain_.setBounds(gain.removeFromLeft(kBoxWidth).withSizeKeepingCentre(kBoxWidth, kBoxHeight));
        gain.removeFromLeft(8);
        const auto clip = gain.removeFromRight(8).withSizeKeepingCentre(8, 8);
        clip_area_ = clip;
        gain.removeFromRight(8);
        meter_ = gain.withSizeKeepingCentre(gain.getWidth(), 8);
        area.removeFromLeft(kColGap);
        more_.setBounds(area.removeFromRight(kMoreWidth).withSizeKeepingCentre(kMoreWidth, 28));
        area.removeFromRight(kColGap);
        slots_ = area.withSizeKeepingCentre(area.getWidth(), kSlotHeight);
    }

    void paint(juce::Graphics& g) override {
        const auto box = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(juce::Colour(0xff17141c));
        g.fillRoundedRectangle(box, theme::radiusButton);
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.drawRoundedRectangle(box, theme::radiusButton, 1.0f);

        auto text = name_;
        const auto dot = text.removeFromLeft(10).withSizeKeepingCentre(10, 10);
        g.setColour(row_.colour);
        g.fillEllipse(dot.toFloat());
        text.removeFromLeft(8);
        g.setColour(theme::text);
        g.setFont(theme::font(14.0f, true));
        g.drawText(shorten(row_.name, theme::font(14.0f, true), static_cast<float>(text.getWidth())), text, juce::Justification::centredLeft, false);

        g.setColour(theme::dim);
        g.setFont(theme::font(theme::sizeSmall, true));
        g.drawText("Gain", gain_label_, juce::Justification::centredLeft, false);

        const auto well = meter_.toFloat();                       // .hm: a recess, filled to the level mint, then caution, then danger
        g.setColour(juce::Colour(0xff08070a));
        g.fillRoundedRectangle(well, 4.0f);
        const float width = well.getWidth() * std::min(1.0f, meterFraction(shown_));
        if (width > 0.0f) {
            juce::Graphics::ScopedSaveState saved(g);
            juce::Path clip;
            clip.addRoundedRectangle(well.withWidth(width), 4.0f);
            g.reduceClipRegion(clip);
            juce::ColourGradient gradient(theme::mint, well.getX(), 0.0f, theme::danger, well.getRight(), 0.0f, false);
            gradient.addColour(0.7, theme::mint);
            gradient.addColour(0.88, theme::caution);
            g.setGradientFill(gradient);
            g.fillRect(well);
        }
        g.setColour(clip_ ? theme::danger : juce::Colour(0xff3a3340));
        g.fillEllipse(clip_area_.toFloat());

        const int shown = visibleSlots();
        const int count = static_cast<int>(row_.effects.size());
        if (!asio_) g.beginTransparencyLayer(0.4f);                // waiting for the driver: dimmed, and a click does nothing
        for (int i = 0; i < std::min(count, shown); ++i) stripeffects::paintSlot(g, slot(i).toFloat(), row_.effects[static_cast<std::size_t>(i)], false, false);
        if (count < shown && asio_) stripeffects::paintEmptySlot(g, slot(count).toFloat(), true);
        if (!asio_) g.endTransparencyLayer();
    }

    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() || !asio_) return;
        const int shown = visibleSlots();
        for (int i = 0; i < shown; ++i)
            if (slot(i).contains(e.getPosition())) {
                panel_.clickSlot(index_, i);
                return;
            }
    }

    juce::Rectangle<int> meterArea() const { return meter_.getUnion(clip_area_).expanded(2); }

    MicInputsPanel& panel_;
    int index_;
    MicInputsState::Row row_;
    Choice input_;
    GainBox gain_;
    PillButton more_;
    juce::Rectangle<int> name_, gain_label_, meter_, clip_area_, slots_;
    float shown_ = 0.0f, painted_ = -1.0f;
    double clipUntil_ = 0.0;
    bool clip_ = false;
    bool asio_ = true;
};

// ---- The panel ---------------------------------------------------------------------------------------------------------

MicInputsPanel::MicInputsPanel(app::Session& session, const app::AudioHost* host)
    : session_(session), host_(host), meters_(session.meters()), add_("+ Add mic"), dismiss_("Not now"), switch_{PillButton("Switch to 128"), PillButton("Switch to 64")} {
    addAndMakeVisible(add_);
    addChildComponent(switch_[0]);
    addChildComponent(switch_[1]);
    addChildComponent(dismiss_);
    dismiss_.onClick = [this] { dismissBanner(); };
    add_.onClick = [this] { addMenu(); };
    switch_[0].onClick = [this] { switchBuffer(128); };
    switch_[1].onClick = [this] { switchBuffer(64); };
    keepOffKeyboard(*this);
    session_.changes().addChangeListener(this);
    refresh(true);
}

MicInputsPanel::~MicInputsPanel() {
    stopTimer();
    session_.changes().removeChangeListener(this);
}

bool MicInputsPanel::editable() const { return session_.mode() == app::Mode::Edit; }

MicDeviceFacts MicInputsPanel::facts() const { return device_ ? *device_ : micDeviceFacts(host_); }

void MicInputsPanel::overrideDevice(const MicDeviceFacts& facts) {
    device_ = facts;
    refresh(true);
}

void MicInputsPanel::changeListenerCallback(juce::ChangeBroadcaster*) { refresh(); }

void MicInputsPanel::visibilityChanged() {
    if (isVisible()) {
        dismissed_ = false;                                       // a new visit of the page offers it again
        refresh(true);
        startTimerHz(30);
    } else {
        stopTimer();
    }
}

void MicInputsPanel::timerCallback() {
    if (!shownWithParents(*this)) return;
    const double now = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        const auto peak = meters_.micInput(i);
        rows_[static_cast<std::size_t>(i)]->meter(std::max(peak.left, peak.right), now);
    }
}

int MicInputsPanel::heightFor(const MicInputsState& state, bool offering) const {
    int h = 2 * kPadY + kHeadHeight;
    const int rows = static_cast<int>(state.rows.size());
    if (!state.asio) return rows == 0 ? h : h + rows * kRowHeight + (rows - 1) * kRowGap;   // the rows, to remove
    h += rows == 0 ? kEmptyHeight : rows * kRowHeight + (rows - 1) * kRowGap;
    if (rows > 0) {
        if (offering && !state.offers.empty()) h += 10 + kBannerHeight;
        h += 14 + kSummaryHeight;
    }
    return h;
}

void MicInputsPanel::refresh(bool force) {
    // Hidden, it waits until it is shown: the session's changes come 30 times a second while a song plays.
    if (!force && !shownWithParents(*this)) {
        return;
    }
    auto next = makeMicInputsState(session_, facts());
    const bool same = next == state_;
    state_ = std::move(next);
    bool rebuilt = rows_.size() != state_.rows.size();
    if (rebuilt) {
        rows_.clear();
        for (int i = 0; i < static_cast<int>(state_.rows.size()); ++i) {
            rows_.push_back(std::make_unique<RowControls>(*this, i));
            addAndMakeVisible(*rows_.back());
        }
    }
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) rows_[static_cast<std::size_t>(i)]->set(state_.rows[static_cast<std::size_t>(i)], state_.inputCount, editable(), state_.asio);
    add_.setVisible(state_.asio);
    add_.setEnabled(editable() && state_.canAdd);
    for (int i = 0; i < 2; ++i) {
        const auto offer = std::find_if(state_.offers.begin(), state_.offers.end(), [&](const MicInputsState::Offer& o) { return o.bufferSize == (i == 0 ? 128 : 64); });
        switch_[i].setVisible(offering() && offer != state_.offers.end());
        if (offer != state_.offers.end()) switch_[i].setButtonText(offer->text);
        switch_[i].setEnabled(editable());
    }
    dismiss_.setVisible(offering());
    const int height = heightFor(state_, offering());
    if (height != height_) {
        height_ = height;
        if (onLayoutChanged) onLayoutChanged();
    }
    if (!same || rebuilt || force) {
        resized();
        repaint();
    }
    keepOffKeyboard(*this);
}

void MicInputsPanel::resized() {
    auto area = getLocalBounds().reduced(kPadX, kPadY);
    head_ = area.removeFromTop(kHeadHeight);
    add_.setBounds(head_.removeFromRight(add_.idealWidth()).withSizeKeepingCentre(add_.idealWidth(), 28));
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        rows_[i]->setBounds(area.removeFromTop(kRowHeight));
        area.removeFromTop(kRowGap);
    }
    if (!state_.asio || rows_.empty()) return;
    area.removeFromTop(10 - kRowGap);
    banner_ = {};
    if (offering()) {
        banner_ = area.removeFromTop(kBannerHeight);
        area.removeFromTop(4);
        auto buttons = banner_.reduced(10, 0);
        const int dw = dismiss_.idealWidth();
        dismiss_.setBounds(buttons.removeFromRight(dw).withSizeKeepingCentre(dw, 28));
        buttons.removeFromRight(8);
        for (int i = 1; i >= 0; --i) {
            const int w = switch_[i].idealWidth();
            switch_[i].setBounds(buttons.removeFromRight(w).withSizeKeepingCentre(w, 28));
            buttons.removeFromRight(8);
        }
    }
    area.removeFromTop(10);
    summary_ = area.removeFromTop(kSummaryHeight);
}

void MicInputsPanel::paint(juce::Graphics& g) {
    theme::paintPanel(g, getLocalBounds().toFloat());
    g.setColour(theme::dim);
    g.setFont(captionFont());
    const auto title = head_.removeFromLeft(static_cast<int>(std::ceil(widthOf(captionFont(), "MIC INPUTS"))) + 4);
    g.drawText("MIC INPUTS", title, juce::Justification::centredLeft, false);
    head_.removeFromLeft(10);
    g.setFont(noteFont());
    const auto note = message_.isNotEmpty() ? message_ : state_.asio ? juce::String("Live all the time, in Edit and Show mode. Up to " + juce::String(model::kMaxMics) + ".") : kAsioSentence;
    g.setColour(state_.asio && message_.isEmpty() ? theme::dim : theme::caution);   // a refusal, or the ASIO sentence, in caution
    g.drawText(shorten(note, noteFont(), static_cast<float>(std::max(0, head_.getWidth() - add_.getWidth() - 10))), head_, juce::Justification::centredLeft, false);
    if (!state_.asio) return;

    if (rows_.empty()) {
        g.setColour(theme::dim);
        g.setFont(noteFont());
        g.drawText("No mic inputs yet. A mic is a role of the band; its singer is heard through this rig's outputs.",
                   getLocalBounds().reduced(kPadX, kPadY).withTrimmedTop(kHeadHeight).withHeight(kEmptyHeight), juce::Justification::centredLeft, true);
        return;
    }
    if (!banner_.isEmpty()) {
        g.setColour(theme::caution.withAlpha(0.12f));
        g.fillRoundedRectangle(banner_.toFloat(), theme::radiusButton);
        g.setColour(theme::caution.withAlpha(0.5f));
        g.drawRoundedRectangle(banner_.toFloat().reduced(0.5f), theme::radiusButton, 1.0f);
        g.setColour(theme::caution);
        g.setFont(theme::font(theme::sizeBody));
        const int taken = switch_[0].isVisible() ? switch_[0].getX() : banner_.getRight();
        g.drawText(shorten("A live voice needs a small buffer: this rig runs at " + juce::String(state_.bufferSize) + ".", theme::font(theme::sizeBody),
                           static_cast<float>(std::max(0, taken - banner_.getX() - 20))),
                   banner_.withTrimmedLeft(12).withRight(taken - 8), juce::Justification::centredLeft, false);
    }

    // Mic to ears: the number with its parts to its right (the mockup's .big and .note), and at the right the direct monitoring
    // sentence in caution, in a block at most 440 wide.
    auto area = summary_;
    const auto right = area.removeFromRight(std::min(440, area.getWidth() / 2));
    auto left = area.withTrimmedRight(26);
    g.setColour(theme::dim);
    g.setFont(captionFont());
    g.drawText("Mic to ears", left.removeFromTop(16), juce::Justification::centredLeft, false);
    const auto value = state_.micToEars.isEmpty() ? juce::String::fromUTF8("\xe2\x80\x94") : state_.micToEars;
    const auto number = value.upToFirstOccurrenceOf(" ", false, false), unit = state_.micToEars.isEmpty() ? juce::String() : juce::String(" ms");
    auto big = left.removeFromTop(34);
    g.setColour(theme::mint);
    g.setFont(bigBoldFont());
    const int numberW = static_cast<int>(std::ceil(widthOf(bigBoldFont(), number)));
    g.drawText(number, big.removeFromLeft(numberW), juce::Justification::centredLeft, false);
    g.setColour(theme::text);
    g.setFont(bigFont());
    g.drawText(unit, big.removeFromLeft(static_cast<int>(std::ceil(widthOf(bigFont(), unit)))), juce::Justification::centredLeft, false);
    big.removeFromLeft(24);
    g.setColour(theme::dim);
    g.setFont(noteFont());
    g.drawText(shorten(state_.breakdown, noteFont(), static_cast<float>(big.getWidth())), big.withSizeKeepingCentre(big.getWidth(), kNoteHeight),
               juce::Justification::centredLeft, false);

    g.setColour(theme::caution);
    g.setFont(theme::font(theme::sizeBody));
    g.drawFittedText(kDirectMonitoring, right.withTrimmedTop(16), juce::Justification::topLeft, 3, 1.0f);   // wrapped, never squeezed
}

// ---- What the gestures do ----------------------------------------------------------------------------------------------

void MicInputsPanel::say(const juce::String& message) {
    if (message == message_) return;
    message_ = message;
    repaint();
}

void MicInputsPanel::dismissBanner() {
    dismissed_ = true;
    refresh(true);
}

bool MicInputsPanel::run(const juce::String& command, const juce::var& params) {
    if (!editable()) return false;
    const auto result = session_.commands().run(command, params);
    say(result.ok ? juce::String() : result.message);
    refresh(true);
    return result.ok;
}

void MicInputsPanel::addMic(const juce::String& existingRoleId) {
    if (!editable() || !state_.asio) return;
    if (existingRoleId.isEmpty()) {
        askUserText(*this, "New mic", {}, "Add", [safe = juce::Component::SafePointer<MicInputsPanel>(this)](const juce::String& name) {
            if (safe != nullptr) safe->addNewMic(name);
        });
        return;
    }
    const bool added = session_.addMic(existingRoleId, {});
    say(added ? juce::String() : "That mic can't be added: a rig has up to " + juce::String(model::kMaxMics) + " mics, each once.");
    refresh(true);
}

void MicInputsPanel::addNewMic(const juce::String& name) {
    if (!editable() || !state_.asio) return;
    if (name.trim().isEmpty()) {
        say("Give the mic a name.");
        return;
    }
    const bool added = session_.addMic({}, name.trim());
    say(added ? juce::String() : "That mic can't be added: a rig has up to " + juce::String(model::kMaxMics) + " mics.");
    refresh(true);
}

void MicInputsPanel::removeMic(const juce::String& roleId) {
    if (!editable()) return;                                      // with or without ASIO: the way to take the mics off
    say(session_.removeMic(roleId) ? juce::String() : "That mic can't be removed now.");
    refresh(true);
}

void MicInputsPanel::chooseInput(int row, int channel) {
    if (!editable() || !state_.asio || !juce::isPositiveAndBelow(row, static_cast<int>(state_.rows.size()))) {
        refresh(true);
        return;
    }
    session_.setMicInput(state_.rows[static_cast<std::size_t>(row)].roleId, channel);
    say({});
    refresh(true);
}

void MicInputsPanel::setGain(int row, float db, const juce::String& gestureId) {
    if (!editable() || !state_.asio || !juce::isPositiveAndBelow(row, static_cast<int>(state_.rows.size()))) return;
    session_.setMicGain(state_.rows[static_cast<std::size_t>(row)].roleId, juce::jlimit(kGainMin, kGainMax, db), gestureId);
    say({});
    refresh(true);
}

void MicInputsPanel::switchBuffer(int size) {
    const auto* rig = session_.model().rig(session_.rigId());
    if (rig == nullptr || !run("rig.set", jsonObject({{"rigId", rig->id}, {"bufferSize", size}}))) return;
    refresh(true);
    if (onBufferChosen) onBufferChosen();
}

juce::Rectangle<int> MicInputsPanel::slotBounds(int row, int slot) const {
    if (!juce::isPositiveAndBelow(row, static_cast<int>(rows_.size()))) return {};
    const auto& r = *rows_[static_cast<std::size_t>(row)];
    return r.slot(slot).translated(r.getX(), r.getY());
}

MicInputsPanel::RowOffers MicInputsPanel::rowOffers(int row) const {
    if (!juce::isPositiveAndBelow(row, static_cast<int>(rows_.size()))) return {};
    const auto& r = *rows_[static_cast<std::size_t>(row)];
    return {r.input_.isEnabled(), r.gain_.isEnabled(), r.asio_, r.more_.isEnabled()};
}

void MicInputsPanel::clickSlot(int row, int slot) {
    if (!state_.asio || !juce::isPositiveAndBelow(row, static_cast<int>(state_.rows.size())) || !onOpenEffects) return;
    const auto& mic = state_.rows[static_cast<std::size_t>(row)];
    const bool filled = slot >= 0 && slot < static_cast<int>(mic.effects.size());
    onOpenEffects(app::EffectsTarget{{}, {}, session_.rigId(), {}, mic.roleId}, filled ? slot : -1);
}

void MicInputsPanel::addMenu() {
    if (!editable() || !state_.canAdd) return;
    juce::PopupMenu menu;
    int id = 1;
    for (const auto& choice : state_.addChoices) menu.addItem(id++, choice.second);
    if (!state_.addChoices.empty()) menu.addSeparator();
    menu.addItem(id, kNewMic);
    const auto choices = state_.addChoices;
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&add_),
                       [safe = juce::Component::SafePointer<MicInputsPanel>(this), choices](int result) {
                           if (safe == nullptr || result <= 0) return;
                           if (result <= static_cast<int>(choices.size())) safe->addMic(choices[static_cast<std::size_t>(result) - 1].first);
                           else safe->addMic({});
                       });
}

void MicInputsPanel::rowMenu(int row) {
    if (!editable() || !juce::isPositiveAndBelow(row, static_cast<int>(state_.rows.size()))) return;
    juce::PopupMenu menu;
    menu.addItem(1, "Remove this mic input");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(rows_[static_cast<std::size_t>(row)].get()),
                       [safe = juce::Component::SafePointer<MicInputsPanel>(this), id = state_.rows[static_cast<std::size_t>(row)].roleId](int result) {
                           if (safe != nullptr && result == 1) safe->removeMic(id);
                       });
}

}  // namespace sqlive::ui
