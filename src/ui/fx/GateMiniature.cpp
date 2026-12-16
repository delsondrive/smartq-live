#include "ui/fx/GateMiniature.h"

#include <algorithm>
#include <array>

#include "ui/fx/ChainHost.h"
#include "ui/fx/ModuleHistory.h"
#include "ui/fx/Theme.h"

namespace smartq {

namespace {

constexpr float kDimmed = 0.4f;
constexpr float kLineThickness = 1.6f;
constexpr double kTopDb = 0.0, kBottomDb = ModuleHistory::scaleBottomDb(ModuleType::Gate);  // the threshold's whole range

// The add menu's picture, in a 168 x 44 frame: phrases and the gaps between them, the gate open through each phrase and shut in the
// gaps, and its threshold.
constexpr float kFrameWidth = 168.0f, kFrameHeight = 44.0f;
constexpr float kGainTop = 5.0f, kGainBottom = 40.0f, kSampleThreshold = 28.0f;
constexpr std::array<juce::Point<float>, 18> kSampleLevel{{{0, 36}, {10, 12}, {22, 8}, {34, 14}, {44, 34}, {52, 40}, {60, 41}, {70, 40}, {78, 16},
                                                           {90, 6}, {104, 12}, {116, 30}, {124, 40}, {134, 41}, {144, 40}, {152, 18}, {162, 10}, {168, 14}}};
constexpr std::array<juce::Point<float>, 12> kSampleGain{
    {{0, 40}, {8, 40}, {8, 5}, {46, 5}, {46, 40}, {76, 40}, {76, 5}, {120, 5}, {120, 40}, {150, 40}, {150, 5}, {168, 5}}};

bool sameLines(const dsp::GateSettings& a, const dsp::GateSettings& b) noexcept { return a.thresholdDb == b.thresholdDb && a.rangeDb == b.rangeDb; }

}  // namespace

GateMiniature::GateMiniature(ChainHost& processor, int slot, MiniatureData data) {
    params_ = GateParams{lookupControlValues(processor.apvts(), slot)};
    sample_ = data == MiniatureData::Sample;
    if (data == MiniatureData::Automatic) {
        const auto chain = processor.chain();
        sample_ = std::find(chain.begin(), chain.end(), slot) == chain.end();
    }
    settings_ = params_.read();
}

bool GateMiniature::update(double) {
    if (sample_) return false;  // it is a picture

    bool moved = false;
    const auto settings = params_.read();
    if (!sameLines(settings, settings_)) moved = true;
    settings_ = settings;

    const unsigned version = history_ != nullptr ? history_->version() : 0;
    if (version != seenVersion_) {
        seenVersion_ = version;
        moved = true;
    }
    if (moved) repaint();
    return moved;
}

void GateMiniature::paint(juce::Graphics& g) {
    const auto area = getLocalBounds().toFloat();
    if (area.getWidth() < 2.0f) return;
    const float dim = isDimmed() ? kDimmed : 1.0f;
    const auto accent = theme::moduleAccent(ModuleType::Gate);
    const auto inFrame = [&](juce::Point<float> at) {
        return juce::Point<float>{area.getX() + at.x / kFrameWidth * area.getWidth(), area.getY() + at.y / kFrameHeight * area.getHeight()};
    };
    const auto yOfLevel = [&](double db) {
        return area.getBottom() - area.getHeight() * static_cast<float>(juce::jlimit(0.0, 1.0, (db - kBottomDb) / (kTopDb - kBottomDb)));
    };

    juce::Path level, gain;
    float thresholdY = 0.0f;
    if (sample_) {
        level.startNewSubPath(inFrame({0.0f, kFrameHeight}));
        for (const auto& at : kSampleLevel) level.lineTo(inFrame(at));
        level.lineTo(inFrame({kFrameWidth, kFrameHeight}));
        level.closeSubPath();
        gain.startNewSubPath(inFrame(kSampleGain.front()));
        for (const auto& at : kSampleGain) gain.lineTo(inFrame(at));
        thresholdY = inFrame({0.0f, kSampleThreshold}).y;
    } else {
        // No finer than a point for every two pixels, each with the most that happened in its share of the columns. The gain is high
        // while it's open, and low while it's shut by its whole range.
        const auto gainY = [&](double reductionDb) {
            const double shut = juce::jlimit(0.0, 1.0, reductionDb / std::max(1.0, -settings_.rangeDb));
            return inFrame({0.0f, kGainTop + static_cast<float>(shut) * (kGainBottom - kGainTop)}).y;
        };
        const int points = juce::jlimit(2, ModuleHistory::kColumns, juce::roundToInt(area.getWidth() * 0.5f));
        level.startNewSubPath(area.getBottomLeft());
        int next = 0;
        for (int i = 0; i < points; ++i) {
            const float x = area.getX() + area.getWidth() * static_cast<float>(i) / static_cast<float>(points - 1);
            float levelDb = ModuleHistory::kFloorDb, reductionDb = 0.0f;
            if (history_ != nullptr) {
                for (const int end = (i + 1) * ModuleHistory::kColumns / points; next < end; ++next) {
                    const auto& column = history_->column(next);
                    levelDb = std::max(levelDb, column.levelDb);
                    reductionDb = std::max(reductionDb, column.reductionDb);
                }
            }
            level.lineTo(x, yOfLevel(static_cast<double>(levelDb)));
            if (i == 0)
                gain.startNewSubPath(x, gainY(static_cast<double>(reductionDb)));
            else
                gain.lineTo(x, gainY(static_cast<double>(reductionDb)));
        }
        level.lineTo(area.getBottomRight());
        level.closeSubPath();
        thresholdY = juce::jlimit(area.getY() + 1.0f, area.getBottom() - 1.0f, yOfLevel(settings_.thresholdDb));
    }

    g.setColour(theme::spectrumBefore.withAlpha(0.30f * dim));
    g.fillPath(level);

    juce::Path threshold;
    threshold.startNewSubPath(area.getX(), thresholdY);
    threshold.lineTo(area.getRight(), thresholdY);
    const std::array<float, 2> dashes{3.0f, 3.0f};
    juce::Path dashed;
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, threshold, dashes.data(), static_cast<int>(dashes.size()));
    g.setColour(accent.withAlpha(0.5f * dim));
    g.fillPath(dashed);

    g.setColour(accent.withAlpha(dim));
    g.strokePath(gain, juce::PathStrokeType(kLineThickness, juce::PathStrokeType::mitered, juce::PathStrokeType::square));
}

}  // namespace smartq
