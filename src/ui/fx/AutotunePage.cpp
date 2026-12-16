#include "ui/fx/AutotunePage.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "app/Session.h"
#include "model/Mics.h"
#include "ui/Helpers.h"
#include "ui/LiveLookAndFeel.h"
#include "ui/Theme.h"

namespace sqlive::ui::fx {

namespace {

// The mockup's .actl: 178 px on #141117 under a hairline, 26 px in from either side, 28 between its groups; .colc's 7 px
// between lines; .seg's 3 px around and 6 px corners; .keys' 22 x 30 buttons 3 apart; .knob's 64 px dial; .tog's 34 x 18.
constexpr int kPadX = 26, kGap = 28, kLeastGap = 8, kLine = 7, kHeading = 14, kNote = 16;
constexpr int kRowHeight = 28, kKeyBox = 70, kKeyW = 22, kKeyH = 30, kKeyGap = 3;
constexpr int kDial = 64, kKnobWidth = 104, kSwitchW = 34, kSwitchH = 18, kApplyHeight = 30;
constexpr float kDragPixels = 200.0f;                 // a knob's whole range in a drag of this many pixels

const juce::Colour kControlsFill{0xff141117}, kDialRing{0xff2a2530}, kBlackKey{0xff0b0a0e};

juce::Font headingFont() { return theme::tracked(theme::font(theme::sizeCaption, true), 0.8f); }
juce::Font segmentFont() { return theme::font(theme::sizeBody, true); }
juce::Font noteFont() { return theme::font(theme::sizeSmall); }

juce::String newGesture() { return juce::Uuid().toString(); }

bool isBlack(int pitchClass) { return pitchClass == 1 || pitchClass == 3 || pitchClass == 6 || pitchClass == 8 || pitchClass == 10; }

std::vector<int> notesOf(std::uint16_t bits) {
    std::vector<int> notes;
    for (int pc = 0; pc < 12; ++pc)
        if ((bits & (1u << pc)) != 0) notes.push_back(pc);
    return notes;
}

constexpr std::array<TuneKnobInfo, 4> kKnobs{{
    {"SPEED", "0 = robotic", 0.0, 400.0, 20.0},
    {"HUMANIZE", "long notes", 0.0, 100.0, 0.0},
    {"TOLERANCE", "leave close notes", 0.0, 50.0, 0.0},
    {"VIBRATO", "kept", 0.0, 100.0, 100.0},
}};

}  // namespace

// ---- The arithmetic ----------------------------------------------------------------------------------------------------

const TuneKnobInfo& knobInfo(TuneKnob knob) { return kKnobs[(std::size_t) knob]; }

double knobValue(const model::AutotuneDoc& doc, TuneKnob knob) {
    switch (knob) {
        case TuneKnob::Speed: return doc.speedMs;
        case TuneKnob::Humanize: return doc.humanize;
        case TuneKnob::Tolerance: return doc.toleranceCents;
        case TuneKnob::Vibrato: return doc.vibrato;
    }
    return 0.0;
}

juce::String knobText(TuneKnob knob, double value) {
    const auto whole = juce::String((int) std::lround(value));
    switch (knob) {
        case TuneKnob::Speed: return whole + " ms";
        case TuneKnob::Tolerance: return whole + utf8(" \xc2\xa2");
        case TuneKnob::Humanize:
        case TuneKnob::Vibrato: return whole + " %";
    }
    return whole;
}

model::AutotuneDoc withKey(model::AutotuneDoc doc, int key) {
    doc.key = ((key % 12) + 12) % 12;
    return doc;
}

model::AutotuneDoc withScale(model::AutotuneDoc doc, model::TuneScale scale) {
    if (scale == model::TuneScale::Custom && doc.scale != model::TuneScale::Custom) doc.notes = notesOf(notesShown(doc));
    doc.scale = scale;
    return doc;
}

model::AutotuneDoc withNote(model::AutotuneDoc doc, int pitchClass, bool on) {
    auto bits = notesShown(doc);
    const auto bit = (std::uint16_t) (1u << (((pitchClass % 12) + 12) % 12));
    bits = on ? (std::uint16_t) (bits | bit) : (std::uint16_t) (bits & ~bit);
    doc.scale = model::TuneScale::Custom;
    doc.notes = notesOf(bits);
    return doc;
}

model::AutotuneDoc withKnob(model::AutotuneDoc doc, TuneKnob knob, double value) {
    const auto& info = knobInfo(knob);
    value = std::isfinite(value) ? juce::jlimit(info.minimum, info.maximum, value) : info.defaultValue;
    switch (knob) {
        case TuneKnob::Speed: doc.speedMs = value; break;
        case TuneKnob::Humanize: doc.humanize = value; break;
        case TuneKnob::Tolerance: doc.toleranceCents = value; break;
        case TuneKnob::Vibrato: doc.vibrato = value; break;
    }
    return doc;
}

juce::String scaleText(const model::AutotuneDoc& doc) {
    switch (doc.scale) {
        case model::TuneScale::Major: return pitchClassName(doc.key) + " major";
        case model::TuneScale::Minor: return pitchClassName(doc.key) + " minor";
        case model::TuneScale::Chromatic: return "Chromatic";
        case model::TuneScale::Custom: return "Custom";
    }
    return {};
}

juce::String tuneCardText(const model::AutotuneDoc& doc) { return scaleText(doc) + kDot + knobText(TuneKnob::Speed, doc.speedMs); }

juce::String songKeyNote(const juce::String& songKeyText) {
    const auto quoted = utf8("\xe2\x80\x9c") + songKeyText.trim() + utf8("\xe2\x80\x9d");
    if (model::parseSongKey(songKeyText).has_value()) return "From the song's key, " + quoted;
    if (songKeyText.trim().isEmpty()) return "The song has no key: choose one";
    return quoted + " isn't a key: choose one";
}

// ---- The controls --------------------------------------------------------------------------------------------------------

// The key's dropdown (the mockup's .dd): the key's name and a chevron; a click lists the twelve.
class AutotunePage::KeyBox : public juce::Component {
public:
    explicit KeyBox(AutotunePage& page) : page_(page) {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTitle("Key");
    }
    void setKey(int key) {
        if (key == key_) return;
        key_ = key;
        repaint();
    }
    void paint(juce::Graphics& g) override {
        const auto area = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(isMouseOver() ? theme::fieldHover : theme::field);
        g.fillRoundedRectangle(area, theme::radiusField);
        g.setColour(theme::hairline);
        g.drawRoundedRectangle(area, theme::radiusField, 1.0f);
        g.setColour(theme::text);
        g.setFont(theme::font(theme::sizeBase));
        g.drawText(pitchClassName(key_), getLocalBounds().reduced(10, 0), juce::Justification::centredLeft, false);
        drawChevron(g, {(float) getWidth() - 14.0f, (float) getHeight() / 2.0f}, theme::dim);
    }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!getLocalBounds().contains(e.getPosition())) return;
        juce::PopupMenu menu;
        for (int pc = 0; pc < 12; ++pc) menu.addItem(pc + 1, pitchClassName(pc), true, pc == key_);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                           [safe = juce::Component::SafePointer<AutotunePage>(&page_)](int chosen) {
                               if (safe != nullptr && chosen > 0) safe->setKey(chosen - 1);
                           });
    }

private:
    AutotunePage& page_;
    int key_ = -1;
};

// A row of choices (the mockup's .seg.tun): the one chosen lit violet; a click on another picks it.
class AutotunePage::Segments : public juce::Component {
public:
    Segments(juce::StringArray labels, std::function<void(int)> pick) : labels_(std::move(labels)), pick_(std::move(pick)) {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    int idealWidth() const {
        int w = 6;
        for (const auto& label : labels_) w += widthInPixels(segmentFont(), label) + 24;
        return w;
    }
    void setChosen(int chosen) {
        if (chosen == chosen_) return;
        chosen_ = chosen;
        repaint();
    }
    int chosen() const noexcept { return chosen_; }
    juce::Rectangle<int> segment(int index) const {
        auto inner = getLocalBounds().reduced(3);
        for (int i = 0; i < labels_.size(); ++i) {
            const auto part = inner.removeFromLeft(widthInPixels(segmentFont(), labels_[i]) + 24);
            if (i == index) return part;
        }
        return {};
    }
    void paint(juce::Graphics& g) override {
        g.setColour(theme::field);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), theme::radiusButton);
        g.setFont(segmentFont());
        for (int i = 0; i < labels_.size(); ++i) {
            const auto part = segment(i);
            if (i == chosen_) {
                g.setColour(theme::tuneViolet.withAlpha(0.22f));
                g.fillRoundedRectangle(part.toFloat(), 6.0f);
            }
            g.setColour(i == chosen_ ? theme::text : theme::dim);
            g.drawText(labels_[i], part, juce::Justification::centred, false);
        }
    }
    void mouseUp(const juce::MouseEvent& e) override {
        for (int i = 0; i < labels_.size(); ++i)
            if (segment(i).contains(e.getPosition()) && i != chosen_ && pick_) {
                pick_(i);
                return;
            }
    }

private:
    juce::StringArray labels_;
    std::function<void(int)> pick_;
    int chosen_ = -1;
};

// The twelve note buttons (the mockup's .keys), from the key up: the scale's lit violet, the black keys darker. A click
// switches that note, which makes the scale Custom.
class AutotunePage::NoteKeys : public juce::Component {
public:
    explicit NoteKeys(AutotunePage& page) : page_(page) { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    static int idealWidth() { return 12 * kKeyW + 11 * kKeyGap; }
    void set(int key, std::uint16_t notes) {
        if (key == key_ && notes == notes_) return;
        key_ = key;
        notes_ = notes;
        repaint();
    }
    int pitchClassAt(int place) const { return (key_ + place) % 12; }
    juce::Rectangle<int> keyArea(int place) const { return {place * (kKeyW + kKeyGap), 0, kKeyW, kKeyH}; }
    void paint(juce::Graphics& g) override {
        g.setFont(theme::font(9.5f, true));
        for (int place = 0; place < 12; ++place) {
            const int pc = pitchClassAt(place);
            const bool on = (notes_ & (1u << pc)) != 0;
            const auto area = keyArea(place).toFloat().reduced(0.5f);
            g.setColour(on ? theme::tuneViolet.withAlpha(isBlack(pc) ? 0.28f : 0.18f) : isBlack(pc) ? kBlackKey : theme::field);
            g.fillRoundedRectangle(area, 4.0f);
            g.setColour(on ? theme::tuneViolet.withAlpha(0.6f) : theme::hairline);
            g.drawRoundedRectangle(area, 4.0f, 1.0f);
            g.setColour(on ? theme::text : theme::dim);
            g.drawText(pitchClassName(pc), keyArea(place).withTrimmedBottom(2), juce::Justification::centredBottom, false);
        }
    }
    void mouseUp(const juce::MouseEvent& e) override {
        for (int place = 0; place < 12; ++place)
            if (keyArea(place).contains(e.getPosition())) {
                const int pc = pitchClassAt(place);
                page_.setNote(pc, (notes_ & (1u << pc)) == 0);
                return;
            }
    }

private:
    AutotunePage& page_;
    int key_ = 0;
    std::uint16_t notes_ = 0;
};

// A knob (the mockup's .knob): the dial with its value, the caption and the hint under it. A drag up or down turns it, one
// gesture from press to release; a double-click sets it back to its default.
class AutotunePage::Knob : public juce::Component {
public:
    Knob(AutotunePage& page, TuneKnob knob) : page_(page), knob_(knob) {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        setTitle(knobInfo(knob).name);
    }
    void setValue(double value) {
        if (value == value_) return;
        value_ = value;
        repaint();
    }
    void paint(juce::Graphics& g) override {
        const auto& info = knobInfo(knob_);
        const auto dial = juce::Rectangle<float>((float) (getWidth() - kDial) / 2.0f, 0.0f, (float) kDial, (float) kDial);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2c2632), dial.getCentreX(), dial.getY() + dial.getHeight() * 0.4f,
                                               juce::Colour(0xff18151c), dial.getCentreX(), dial.getBottom() + 8.0f, true));
        g.fillEllipse(dial.reduced(1.5f));
        // The ring, and on it the value in violet from the dial's start.
        const auto ring = dial.reduced(1.5f);
        constexpr float start = -2.356f, sweep = 4.712f;   // -135° to +135°
        juce::Path track, lit;
        track.addCentredArc(ring.getCentreX(), ring.getCentreY(), ring.getWidth() / 2.0f, ring.getHeight() / 2.0f, 0.0f, 0.0f,
                            juce::MathConstants<float>::twoPi, true);
        g.setColour(kDialRing);
        g.strokePath(track, juce::PathStrokeType(3.0f));
        const float share = (float) ((value_ - info.minimum) / std::max(1.0e-9, info.maximum - info.minimum));
        lit.addCentredArc(ring.getCentreX(), ring.getCentreY(), ring.getWidth() / 2.0f, ring.getHeight() / 2.0f, 0.0f, start,
                          start + sweep * juce::jlimit(0.0f, 1.0f, share), true);
        g.setColour(theme::tuneViolet);
        g.strokePath(lit, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(theme::text);
        g.setFont(theme::font(theme::sizeBody, true));
        g.drawText(knobText(knob_, value_), dial.toNearestInt(), juce::Justification::centred, false);

        auto below = getLocalBounds().withTrimmedTop(kDial + 6);
        g.setColour(theme::dim);
        g.setFont(theme::tracked(theme::font(theme::sizeCaption, true), 0.6f));
        g.drawText(info.name, below.removeFromTop(15), juce::Justification::centredTop, false);
        g.setFont(theme::font(10.5f));
        g.drawText(info.hint, below.removeFromTop(15), juce::Justification::centredTop, false);
    }
    void mouseDown(const juce::MouseEvent&) override {
        startValue_ = value_;
        page_.beginGesture();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        const auto& info = knobInfo(knob_);
        const double moved = -(double) e.getDistanceFromDragStartY() / kDragPixels * (info.maximum - info.minimum);
        page_.setKnob(knob_, std::round(startValue_ + moved));
    }
    void mouseUp(const juce::MouseEvent&) override { page_.endGesture(); }
    void mouseDoubleClick(const juce::MouseEvent&) override {
        page_.beginGesture();
        page_.setKnob(knob_, knobInfo(knob_).defaultValue);
        page_.endGesture();
    }

private:
    AutotunePage& page_;
    const TuneKnob knob_;
    double value_ = -1.0, startValue_ = 0.0;
};

// A switch with its words (the mockup's .tog): mint with its knob on the right when on, a quiet field when off.
class AutotunePage::Switch : public juce::Component {
public:
    Switch(juce::String words, std::function<void(bool)> flip) : words_(std::move(words)), flip_(std::move(flip)) {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTitle(words_);
    }
    int idealWidth() const { return kSwitchW + 8 + widthInPixels(theme::font(theme::sizeSmall, true), words_) + 2; }
    void setOn(bool on) {
        if (on == on_) return;
        on_ = on;
        repaint();
    }
    void paint(juce::Graphics& g) override {
        const auto pill = juce::Rectangle<float>(0.0f, (float) (getHeight() - kSwitchH) / 2.0f, (float) kSwitchW, (float) kSwitchH);
        g.setColour(on_ ? theme::mint : theme::field);
        g.fillRoundedRectangle(pill, kSwitchH / 2.0f);
        if (!on_) {
            g.setColour(theme::hairline);
            g.drawRoundedRectangle(pill.reduced(0.5f), kSwitchH / 2.0f, 1.0f);
        }
        const float knob = 14.0f;
        const float x = on_ ? pill.getRight() - 2.0f - knob : pill.getX() + 2.0f;
        g.setColour(on_ ? theme::onAccent : theme::dim);
        g.fillEllipse(x, pill.getY() + 2.0f, knob, knob);
        g.setColour(theme::mid);
        g.setFont(theme::font(theme::sizeSmall, true));
        g.drawText(words_, getLocalBounds().withTrimmedLeft(kSwitchW + 8), juce::Justification::centredLeft, false);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (getLocalBounds().contains(e.getPosition()) && flip_) flip_(!on_);
    }

private:
    juce::String words_;
    std::function<void(bool)> flip_;
    bool on_ = false;
};

// A plain button (the mockup's .btn), drawn as the window's own.
class AutotunePage::Button : public juce::Button {
public:
    explicit Button(const juce::String& words) : juce::Button(words) { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    int idealWidth() const { return widthInPixels(theme::font(theme::sizeBody, true), getButtonText()) + 26; }
    void paintButton(juce::Graphics& g, bool hot, bool down) override {
        LiveLookAndFeel::fillButton(g, getLocalBounds().toFloat(), theme::field, theme::hairline, hot, down);
        g.setColour(hot ? theme::text : theme::mid);
        g.setFont(theme::font(theme::sizeBody, true));
        g.drawText(getButtonText(), getLocalBounds().reduced(12, 0), juce::Justification::centred, false);
    }
};

// ---- The page ------------------------------------------------------------------------------------------------------------

AutotunePage::AutotunePage(app::Session& session, juce::String songId, juce::String micRoleId)
    : session_(session), songId_(std::move(songId)), roleId_(std::move(micRoleId)),
      graph_(std::make_unique<PitchGraph>(session, roleId_)), key_(std::make_unique<KeyBox>(*this)),
      scale_(std::make_unique<Segments>(juce::StringArray{"Major", "Minor", "Chromatic", "Custom"},
                                        [this](int i) { setScale(static_cast<model::TuneScale>(i)); })),
      voice_(std::make_unique<Segments>(juce::StringArray{"Low", "Mid", "High"},
                                        [this](int i) { setVoice(static_cast<model::TuneVoice>(i)); })),
      notes_(std::make_unique<NoteKeys>(*this)),
      formant_(std::make_unique<Switch>("Keep his character", [this](bool on) { setFormant(on); })),
      apply_(std::make_unique<Button>(utf8("Apply to every song\xe2\x80\xa6"))) {
    setOpaque(true);
    addAndMakeVisible(*graph_);
    for (juce::Component* c : {static_cast<juce::Component*>(key_.get()), static_cast<juce::Component*>(scale_.get()),
                               static_cast<juce::Component*>(notes_.get()), static_cast<juce::Component*>(voice_.get()),
                               static_cast<juce::Component*>(formant_.get()), static_cast<juce::Component*>(apply_.get())})
        addAndMakeVisible(*c);
    for (auto knob : {TuneKnob::Speed, TuneKnob::Humanize, TuneKnob::Tolerance, TuneKnob::Vibrato}) {
        knobs_.push_back(std::make_unique<Knob>(*this, knob));
        addAndMakeVisible(*knobs_.back());
    }
    apply_->setTooltip("Copies all but key and scale to this mic's autotune in every song that has one");
    apply_->onClick = [this] { askApplyToAll(); };
    confirm = [this](const juce::String& question, std::function<void()> yes) {
        dialog_ = juce::AlertWindow::showScopedAsync(juce::MessageBoxOptions()
                                                         .withIconType(juce::MessageBoxIconType::NoIcon)
                                                         .withAssociatedComponent(this)
                                                         .withTitle(question)
                                                         .withMessage("Copies all but key and scale. One undo step.")
                                                         .withButton("Apply")
                                                         .withButton("Cancel"),
                                                     [yes = std::move(yes)](int result) {
                                                         if (result == 1) yes();
                                                     });
    };
    refresh();
}

AutotunePage::~AutotunePage() = default;

void AutotunePage::refresh() {
    const auto* song = session_.model().song(songId_);
    if (const auto doc = session_.autotune(songId_, roleId_)) state_.doc = *doc;
    state_.songKeyText = song != nullptr ? song->key : juce::String();
    graph_->setScale(state_.doc);
    show();
    repaint();
}

void AutotunePage::show() {
    const auto& doc = state_.doc;
    key_->setKey(doc.key);
    scale_->setChosen(static_cast<int>(doc.scale));
    notes_->set(doc.key, notesShown(doc));
    for (std::size_t i = 0; i < knobs_.size(); ++i) knobs_[i]->setValue(knobValue(doc, static_cast<TuneKnob>(i)));
    voice_->setChosen(static_cast<int>(doc.voice));
    formant_->setOn(doc.formant);
}

void AutotunePage::send(const model::AutotuneDoc& doc, const juce::String& gestureId) {
    if (!session_.autotune(songId_, roleId_).has_value()) return;   // gone meanwhile: nothing to edit
    session_.setAutotune(songId_, roleId_, doc, gestureId);
    refresh();
}

void AutotunePage::setKey(int key) { send(withKey(state_.doc, key), newGesture()); }
void AutotunePage::setScale(model::TuneScale scale) { send(withScale(state_.doc, scale), newGesture()); }
void AutotunePage::setNote(int pitchClass, bool on) { send(withNote(state_.doc, pitchClass, on), newGesture()); }

void AutotunePage::setVoice(model::TuneVoice voice) {
    auto doc = state_.doc;
    doc.voice = voice;
    send(doc, newGesture());
}

void AutotunePage::setFormant(bool on) {
    auto doc = state_.doc;
    doc.formant = on;
    send(doc, newGesture());
}

void AutotunePage::beginGesture() { gesture_ = newGesture(); }
void AutotunePage::endGesture() { gesture_.clear(); }

void AutotunePage::setKnob(TuneKnob knob, double value) {
    const auto doc = withKnob(state_.doc, knob, value);
    if (doc == state_.doc) return;
    send(doc, gesture_.isNotEmpty() ? gesture_ : newGesture());
}

void AutotunePage::askApplyToAll() {
    if (!confirm) return;
    juce::String name;
    for (const auto& mic : session_.model().band().micRoles)
        if (mic.id == roleId_) name = mic.name;
    confirm("Apply " + name + "'s autotune to every song?",
            [safe = juce::Component::SafePointer<AutotunePage>(this)] {
                if (safe != nullptr) safe->session_.applyAutotuneToAll(safe->songId_, safe->roleId_);
            });
}

void AutotunePage::update(double) { graph_->step(); }

// ---- Layout and drawing ----------------------------------------------------------------------------------------------------

void AutotunePage::resized() {
    auto area = getLocalBounds();
    auto row = area.removeFromBottom(controlsHeight);
    graph_->setBounds(area);

    // The groups' widths, and the gaps between them shared out of what is left (28 each, less when narrow).
    const int segmentsWidth = scale_->idealWidth();
    const int keyWidth = std::max(kKeyBox + 8 + segmentsWidth, NoteKeys::idealWidth());
    const int voiceWidth = std::max(voice_->idealWidth(), formant_->idealWidth());
    const int applyWidth = std::max(apply_->idealWidth(), widthInPixels(noteFont(), "Copies all but key and scale") + 2);
    const int fixed = keyWidth + 4 * kKnobWidth + voiceWidth + applyWidth;
    const int inner = row.getWidth() - 2 * kPadX;
    const int gap = juce::jlimit(kLeastGap, kGap, (inner - fixed) / 6);
    row = row.reduced(kPadX, 0);

    // KEY · SCALE: the heading, the dropdown and the scale's choices, the note buttons, where the key came from.
    const int keyHeight = kHeading + kLine + kRowHeight + kLine + kKeyH + kLine + kNote;
    keyColumn_ = row.removeFromLeft(keyWidth).withSizeKeepingCentre(keyWidth, keyHeight);
    auto key = keyColumn_.withTrimmedTop(kHeading + kLine);
    auto line = key.removeFromTop(kRowHeight);
    key_->setBounds(line.removeFromLeft(kKeyBox));
    line.removeFromLeft(8);
    scale_->setBounds(line.removeFromLeft(segmentsWidth));
    key.removeFromTop(kLine);
    notes_->setBounds(key.removeFromTop(kKeyH).withWidth(NoteKeys::idealWidth()));
    row.removeFromLeft(gap);

    // The knobs.
    const int knobHeight = kDial + 6 + 30;
    for (auto& knob : knobs_) {
        knob->setBounds(row.removeFromLeft(kKnobWidth).withSizeKeepingCentre(kKnobWidth, knobHeight));
        row.removeFromLeft(gap);
    }

    // VOICE and FORMANT.
    const int voiceHeight = kHeading + kLine + kRowHeight + 6 + kHeading + kLine + kSwitchH;
    voiceColumn_ = row.removeFromLeft(voiceWidth).withSizeKeepingCentre(voiceWidth, voiceHeight);
    auto voice = voiceColumn_.withTrimmedTop(kHeading + kLine);
    voice_->setBounds(voice.removeFromTop(kRowHeight).withWidth(voice_->idealWidth()));
    voice.removeFromTop(6 + kHeading + kLine);
    formant_->setBounds(voice.removeFromTop(kSwitchH).withWidth(formant_->idealWidth()));

    // On the right: Apply to every song…, and what it does under it.
    // (The width is worked out first: removeFromRight shrinks row before the arguments of what follows it are read.)
    const int applyColumnWidth = std::min(applyWidth, std::max(0, row.getWidth()));
    applyColumn_ = row.removeFromRight(applyColumnWidth).withSizeKeepingCentre(applyColumnWidth, kApplyHeight + kLine + kNote);
    apply_->setBounds(applyColumn_.withHeight(kApplyHeight).withTrimmedLeft(std::max(0, applyColumn_.getWidth() - apply_->idealWidth())));
}

void AutotunePage::paint(juce::Graphics& g) {
    const auto controls = getLocalBounds().removeFromBottom(controlsHeight);
    g.fillAll(juce::Colour(0xff0f0d12));
    g.setColour(kControlsFill);
    g.fillRect(controls);
    g.setColour(theme::hairline);
    g.fillRect(controls.withHeight(1));

    g.setColour(theme::dim);
    g.setFont(headingFont());
    g.drawText(utf8("KEY \xc2\xb7 SCALE"), keyColumn_.withHeight(kHeading), juce::Justification::centredLeft, false);
    g.drawText("VOICE", voiceColumn_.withHeight(kHeading), juce::Justification::centredLeft, false);
    g.drawText("FORMANT", voiceColumn_.withTrimmedTop(kHeading + kLine + kRowHeight + 6).withHeight(kHeading),
               juce::Justification::centredLeft, false);
    g.setFont(noteFont());
    g.drawText(songKeyNote(state_.songKeyText), keyColumn_.withTrimmedTop(keyColumn_.getHeight() - kNote),
               juce::Justification::centredLeft, true);
    g.drawText("Copies all but key and scale", applyColumn_.withTrimmedTop(applyColumn_.getHeight() - kNote),
               juce::Justification::centredRight, true);
}

}  // namespace sqlive::ui::fx
