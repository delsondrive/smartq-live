#include "ui/MixerPage.h"

#include <algorithm>
#include <cmath>

#include "ui/Format.h"
#include "ui/Helpers.h"
#include "ui/OutputLabelPill.h"
#include "ui/Theme.h"

namespace sqlive::ui {

namespace {

// The mockup's CSS: .top (gap 14, padding 0 16), .tools, .content (padding 14 16), h4 (11 px bold, letter-spaced 0.8).
constexpr int kHeaderHeight = 46, kPadX = 16, kPadBottom = 14, kGap = 14, kControlHeight = 28;
constexpr int kListMaxWidth = 240, kLineMinWidth = 160;          // the output's line keeps at least this beside the switch

juce::Font hintFont() { return theme::font(theme::sizeSmall); }
juce::Font bodyFont() { return theme::font(theme::sizeBody); }
juce::Font capsFont() { return theme::tracked(theme::font(theme::sizeCaption, true), 0.8f); }

int ceilToInt(float x) { return static_cast<int>(std::ceil(x)); }

}  // namespace

const juce::String MixerPage::noOutputs = "No outputs yet. Add one in Setup.";

MixerPage::MixerPage(app::Session& session) : session_(session), panel_(session) {
    addChildComponent(panel_);
    addAndMakeVisible(levelsFor_);
    addChildComponent(levelsForList_);
    levelsFor_.onChange = [this](int index) {
        if (juce::isPositiveAndBelow(index, outputIds_.size())) chooseOutput(outputIds_[index]);
    };
    levelsForList_.onChange = levelsFor_.onChange;
    panel_.onStateChanged = [this] { applyPanelState(); };
    keepOffKeyboard(*this);
    session_.changes().addChangeListener(this);
    refresh(true);                                                // the rig's first output from the start
}

MixerPage::~MixerPage() { session_.changes().removeChangeListener(this); }

void MixerPage::chooseOutput(const juce::String& outputId) {
    outputId_ = outputId;
    refresh(true);
}

void MixerPage::changeListenerCallback(juce::ChangeBroadcaster*) { refresh(); }

void MixerPage::visibilityChanged() {
    if (isVisible() && !fresh_) refresh();
}

void MixerPage::refresh(bool force) {
    // Hidden, it waits until it is shown: the session's changes come 30 times a second while a song plays. Shown, a tick
    // with nothing new in it lays nothing out: the panel follows the session by itself (one makeMixerState a tick) and
    // tells the page when its state changes; the page itself only looks at the rig's outputs.
    if (!isVisible() && !force) {
        fresh_ = false;
        return;
    }
    const bool wasFresh = fresh_;
    fresh_ = true;

    juce::StringArray ids;
    if (const auto* rig = session_.model().rig(session_.rigId()))
        for (const auto& out : rig->outputs) ids.add(out.id);
    if (!ids.contains(outputId_)) outputId_ = ids.isEmpty() ? juce::String() : ids[0];   // none chosen yet, or gone

    bool layOut = ids != outputIds_;
    outputIds_ = ids;
    const bool any = outputId_.isNotEmpty();
    if (panel_.isVisible() != any) {
        panel_.setVisible(any);
        levelsFor_.setVisible(any);
        levelsForList_.setVisible(false);
        layOut = true;
    }
    // The panel is told only what it should show: a new output, or after the page was hidden. Its state, if that changes,
    // comes back through applyPanelState.
    if (any && (force || !wasFresh || outputId_ != panel_.outputId())) panel_.show({}, outputId_);
    if (layOut) layOutAgain();
}

void MixerPage::applyPanelState() {
    const auto& state = panel_.state();
    if (state.chosen == 0) {                                      // its output left the rig: the first one, or none
        refresh();
        return;
    }
    juce::StringArray options;
    for (std::size_t i = 1; i < state.options.size(); ++i) options.add(state.options[i].name);
    const int chosen = state.chosen - 1;
    const bool lineChanged = state.panelLabel != shownLine_.panelLabel || state.panelLabelKind != shownLine_.panelLabelKind
                             || state.panelChannels != shownLine_.panelChannels || state.panelText != shownLine_.panelText;
    if (options == options_ && chosen == shownChosen_ && !lineChanged) return;   // only the strips changed: the panel's own

    if (options != options_) {                                    // setItems forgets the hovered segment: only when they change
        options_ = options;
        levelsFor_.setItems(options, chosen);
        levelsForList_.setItems(options, chosen);
    } else {
        levelsFor_.setSelected(chosen);
        levelsForList_.setSelected(chosen);
    }
    shownChosen_ = chosen;
    shownLine_.panelLabel = state.panelLabel;
    shownLine_.panelLabelKind = state.panelLabelKind;
    shownLine_.panelChannels = state.panelChannels;
    shownLine_.panelText = state.panelText;
    layOutAgain();
}

juce::String MixerPage::headerLine() const {
    if (outputId_.isEmpty()) return {};
    juce::StringArray pieces;
    for (const auto& piece : {shownLine_.panelLabel, shownLine_.panelChannels, shownLine_.panelText})
        if (piece.isNotEmpty()) pieces.add(piece);
    return pieces.joinIntoString(kDot);
}

void MixerPage::tickMeters(double nowMs) { panel_.tickMeters(nowMs); }

void MixerPage::layOutAgain() {
    resized();
    repaint();
}

void MixerPage::resized() {
    ++layouts_done_;
    header_ = getLocalBounds().withHeight(kHeaderHeight);
    auto row = header_.reduced(kPadX, 0);
    const int centreY = header_.getCentreY();
    const auto place = [centreY](juce::Component& c, int x, int w) { c.setBounds(x, centreY - kControlHeight / 2, w, kControlHeight); };

    const auto content = getLocalBounds().withTrimmedTop(kHeaderHeight).withTrimmedBottom(kPadBottom).reduced(kPadX, 0);
    panel_.setBounds(content);
    empty_ = content;
    if (outputId_.isEmpty()) {
        levelsForLabel_ = line_ = {};
        return;
    }

    levelsForLabel_ = row.removeFromLeft(ceilToInt(widthOf(hintFont(), "Levels for")));
    row.removeFromLeft(kGap);
    // The switch when it fits beside the output's line, else a dropdown of the same options.
    const bool fits = levelsFor_.idealWidth() <= std::max(0, row.getWidth() - kGap - kLineMinWidth);
    levelsFor_.setVisible(fits);
    levelsForList_.setVisible(!fits);
    juce::Component& chooser = fits ? static_cast<juce::Component&>(levelsFor_) : levelsForList_;
    const int w = fits ? levelsFor_.idealWidth() : std::min({levelsForList_.idealWidth(), kListMaxWidth, row.getWidth()});
    place(chooser, row.getX(), w);
    row.removeFromLeft(std::min(row.getWidth(), w + kGap));
    line_ = row;
}

void MixerPage::paint(juce::Graphics& g) {
    if (outputId_.isEmpty()) {
        g.setColour(theme::mid);
        g.setFont(bodyFont());
        g.drawText(noOutputs, empty_, juce::Justification::centred, true);
        return;
    }
    g.setColour(theme::dim);
    g.setFont(hintFont());
    g.drawText("Levels for", levelsForLabel_, juce::Justification::centredLeft, false);

    // The output's line: "[In-ears] OUT 1/2 · What the headphones hears: no bvs. This mix is the same in every song."
    if (line_.isEmpty()) return;
    const auto area = line_.toFloat();
    float x = area.getX();
    const float right = area.getRight(), y = area.getY(), h = area.getHeight();
    if (shownLine_.panelLabel.isNotEmpty()) {
        const float pillWidth = outputLabelPillWidth(shownLine_.panelLabelKind);
        if (x + pillWidth > right) return;
        drawOutputLabelPill(g, shownLine_.panelLabelKind,
                            juce::Rectangle<float>(x, y + 0.5f * (h - kOutputLabelPillHeight), pillWidth, kOutputLabelPillHeight));
        x += pillWidth + 6.0f;
    }
    if (shownLine_.panelChannels.isNotEmpty() && x < right) {
        const auto caps = capsFont();
        const auto channels = shorten(shownLine_.panelChannels, caps, right - x);
        const float w = widthOf(caps, channels);
        g.setFont(caps);
        g.setColour(theme::dim);
        g.drawText(channels, juce::Rectangle<float>(x, y, w + 1.0f, h), juce::Justification::centredLeft, false);
        x += w;
    }
    if (shownLine_.panelText.isNotEmpty() && x < right) {
        const auto body = bodyFont();
        const auto text = shorten(kDot + shownLine_.panelText, body, right - x);
        g.setFont(body);
        g.setColour(theme::mid);
        g.drawText(text, juce::Rectangle<float>(x, y, right - x, h), juce::Justification::centredLeft, false);
    }
}

}  // namespace sqlive::ui
