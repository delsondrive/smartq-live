#include "ui/fx/AutotuneMiniature.h"

#include <array>

#include "ui/Theme.h"

namespace sqlive::ui::fx {

namespace {

// The mockup's picture, in its 240 x 58 frame.
constexpr float kFrameWidth = 240.0f, kFrameHeight = 58.0f;
constexpr std::array<juce::Point<float>, 8> kCorrected{
    {{4, 40}, {40, 40}, {46, 30}, {96, 30}, {102, 22}, {150, 22}, {156, 34}, {236, 34}}};
// The sung line's points and the control points between them (the mockup's Q and T curve, as quadratics).
constexpr std::array<juce::Point<float>, 15> kSung{{{4, 43}, {20, 36}, {40, 41}, {60, 46}, {70, 31}, {80, 16}, {98, 28}, {116, 40},
                                                   {126, 24}, {136, 8}, {152, 20}, {168, 32}, {180, 36}, {192, 40}, {236, 33}}};

}  // namespace

void AutotuneMiniature::paint(juce::Graphics& g) {
    const auto area = getLocalBounds().toFloat();
    if (area.getWidth() < 2.0f) return;
    const float dim = isDimmed() ? 0.4f : 1.0f;
    const auto at = [&](juce::Point<float> p) {
        return juce::Point<float>{area.getX() + p.x / kFrameWidth * area.getWidth(), area.getY() + p.y / kFrameHeight * area.getHeight()};
    };

    juce::Path corrected;
    corrected.startNewSubPath(at(kCorrected.front()));
    for (size_t i = 1; i < kCorrected.size(); ++i) corrected.lineTo(at(kCorrected[i]));
    g.setColour(theme::tuneViolet.withAlpha(dim));
    g.strokePath(corrected, juce::PathStrokeType(2.0f));

    juce::Path sung;
    sung.startNewSubPath(at(kSung.front()));
    for (size_t i = 1; i + 1 < kSung.size(); i += 2) sung.quadraticTo(at(kSung[i]), at(kSung[i + 1]));
    g.setColour(theme::ember.withAlpha(0.8f * dim));
    g.strokePath(sung, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

}  // namespace sqlive::ui::fx
