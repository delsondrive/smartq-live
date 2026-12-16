#include "ui/fx/GatePage.h"

// Copied from Smart Q (smarteq_vst src/ui/GatePage.cpp) and changed further: Smart Q Live has no sidechain, so the row has no
// "Listens to" (the parameter is still there, and always This track).

#include <algorithm>

#include "ui/fx/ChainHost.h"
#include "ui/fx/Theme.h"

namespace smartq {

namespace {

// The history's scale, the threshold's whole range.
constexpr double kTopDb = 0.0, kBottomDb = ModuleHistory::scaleBottomDb(ModuleType::Gate);

// The gain line keeps this far inside the pane, top and bottom.
constexpr float kGainInset = 4.0f;

juce::Colour accent() { return theme::moduleAccent(ModuleType::Gate); }

}  // namespace

// ---- the history -----------------------------------------------------------------------------------------

class GatePage::GateHistory final : public HistoryPane {
public:
    GateHistory(ChainHost& processor, int slot)
        : HistoryPane(processor.apvts().getParameter(moduleParamId(slot, "threshold")), "Threshold", kTopDb, kBottomDb, accent()) {}

    float closingY() const noexcept { return yOfLevel(closingDb_); }

    // High while it's open, and low while it's shut by the whole range, whatever the range.
    float gainY(double reductionDb) const noexcept {
        const auto top = kTopInset + kGainInset, bottom = static_cast<float>(getHeight()) - kGainInset;
        return top + (bottom - top) * static_cast<float>(juce::jlimit(0.0, 1.0, reductionDb / std::max(1.0, -rangeDb_)));
    }

    void setClosingDb(double db) {
        if (db == closingDb_) return;
        closingDb_ = db;
        redrawKept();
    }

    void setRangeDb(double db) {
        if (db == rangeDb_) return;
        rangeDb_ = db;
        rebuild();
        ask();
    }

private:
    void rebuild() override {
        level_.clear();
        gain_.clear();
        if (history_ == nullptr || getWidth() <= 0) return;

        const auto bottom = static_cast<float>(getHeight());
        level_.startNewSubPath(0.0f, bottom);
        for (int i = 0; i < ModuleHistory::kColumns; ++i) {
            const auto& column = history_->column(i);
            const float x = xOfColumn(i);
            level_.lineTo(x, yOfLevel(static_cast<double>(column.levelDb)));
            const float y = gainY(static_cast<double>(column.reductionDb));
            if (i == 0)
                gain_.startNewSubPath(x, y);
            else
                gain_.lineTo(x, y);
        }
        level_.lineTo(static_cast<float>(getWidth()), bottom);
        level_.closeSubPath();
    }

    void paintMoving(juce::Graphics& g, float dim) const override {
        // A soft area, as under the EQ's spectrum, fading as it goes down.
        g.setGradientFill(juce::ColourGradient(theme::spectrumBefore.withAlpha(0.30f * dim), 0.0f, 0.0f, theme::spectrumBefore.withAlpha(0.10f * dim), 0.0f,
                                               static_cast<float>(getHeight()), false));
        g.fillPath(level_);
        g.setColour(accent().withAlpha(dim));
        g.strokePath(gain_, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void paintKeptLines(juce::Graphics& g, float dim) const override { dashed(g, closingY(), 1.0f, accent().withAlpha(0.28f * dim)); }

    juce::Path level_, gain_;
    double closingDb_ = kBottomDb, rangeDb_ = kBottomDb;
};

// ---- the page --------------------------------------------------------------------------------------------

GatePage::GatePage(ChainHost& processor, int slot)
    : HistoryPage(processor, slot, std::make_unique<GateHistory>(processor, slot),
                  {"threshold", "range", "attack", "hold", "release", "hysteresis"}),
      params_{lookupControlValues(processor.apvts(), slot)} {
    state_ = readings_.add({}, theme::textBright, 17.0f, true, 64);
    readings_.set(state_, "Open");

    row_->setTooltip("threshold", "Threshold: the level that opens the gate");
    row_->setTooltip("range", "Range: how far the gate turns the track down while it's shut");
    row_->setTooltip("attack", "Attack: how quickly it opens");
    row_->setTooltip("hold", "Hold: how long it stays open once the level has fallen below the threshold, less the hysteresis");
    row_->setTooltip("release", "Release: how quickly it shuts");
    row_->setTooltip("hysteresis", "Hysteresis: how far below the threshold the level must fall before the gate shuts, so that it doesn't chatter");

    followParameters(0.0);
}

GatePage::~GatePage() = default;

GatePage::GateHistory& GatePage::gateHistory() const noexcept { return static_cast<GateHistory&>(*history_); }
float GatePage::thresholdLineY() const noexcept { return history_->lineY(); }
float GatePage::closingLineY() const noexcept { return gateHistory().closingY(); }
float GatePage::gainLineY(double reductionDb) const noexcept { return gateHistory().gainY(reductionDb); }

void GatePage::followParameters(double) {
    const auto settings = params_.read();
    history_->setLineDb(settings.thresholdDb);
    gateHistory().setClosingDb(settings.thresholdDb - settings.hysteresisDb);
    gateHistory().setRangeDb(settings.rangeDb);
}

void GatePage::followReadings(double) {
    const bool running = historySource_ != nullptr && historySource_->audioRunning();
    const bool open = bypassed_ || !running || processor_.gateIsOpen(slot_);
    readings_.set(state_, open ? "Open" : "Shut");
    readings_.setColour(state_, open ? theme::textBright : accent());
}

}  // namespace smartq
