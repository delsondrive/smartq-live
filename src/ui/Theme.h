#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "model/Documents.h"
#include "model/MeaningColours.h"

namespace sqlive::theme {

// Smart Q Live's palette: the mockup's :root variables (docs/mockups/smart-q-live-mockups.html), which are Smart Q's.
// A warm near-black, quiet hairlines, and four accents with one job each: mint = now / ready, ember = next,
// caution (amber) = changed tonight / check this, danger (red) = broken.
inline const juce::Colour bg1{0xff0e0c11}, bg2{0xff17131b}, glow{0xff241b2c}, panel{0xff121016}, popup{0xff211b27};
inline const juce::Colour field{0x12ffffff}, hairline{0x1cffffff};
inline const juce::Colour text{0xfff5f2f6}, mid{0xffc9c2cf}, dim{0xff9a90a2};
// The accents are the model's meaning colours, aliased here.
inline const juce::Colour &ember = model::meaning::ember, &mint = model::meaning::mint, &danger = model::meaning::danger,
                          &caution = model::meaning::caution;
inline const juce::Colour onAccent{0xff0e0c11};                  // text on a mint or ember fill

// The MIDI message badges in the marker card. A CC is the mockup's --s-chorus; a note and a program have colours of their
// own, a blue and a violet: no section's, no device's in the Colour menu, and far in hue from mint, ember, caution and
// danger, so a note never reads as "playing now".
inline const juce::Colour badgeControl{0xffffc163}, badgeNote{0xff7f9dff}, badgeProgram{0xffd68cff};

// The effects (docs/mockups/effects.html): each kind's colour, as its slot's bar and its add menu's square have it (EQ mint,
// Dynamic --m-dyn, De-Ess --m-des, Width --m-wid, Transient --m-tra, Limit danger red; `mid` for a kind not known), and an
// output's (--out), as its strip and the effects window's header dot have it.
inline juce::Colour effectColour(const juce::String& kind) {
    if (kind == "eq") return mint;
    if (kind == "dynamic") return juce::Colour(0xffffc163);
    if (kind == "deess") return juce::Colour(0xffff8fb8);
    if (kind == "width") return juce::Colour(0xff8fb4ff);
    if (kind == "transient") return juce::Colour(0xffe9d568);
    if (kind == "limit") return danger;
    if (kind == "gate") return juce::Colour(0xff7fe0e8);   // the live-mics mockup's --m-gat
    return mid;
}
inline const juce::Colour outputColour{0xff8491ff};
// Autotune (docs/mockups/live-mics.html, --m-tun): the Tune button's edge and the autotune page's accent.
inline const juce::Colour tuneViolet{0xffb48cff};

// A field under the mouse (Smart Q's), and the faint line between table rows (the mockup's td border).
inline const juce::Colour fieldHover{0x20ffffff}, rowLine{0x0dffffff};

// The mockup's .veil behind a dialog: the app dimmed, and the dialog's deep shadow.
inline const juce::Colour veil = juce::Colour(5, 4, 7).withAlpha(0.7f), veilShadow = juce::Colours::black.withAlpha(0.7f);

// The mockup's font sizes, in CSS pixels: the page's 14, tables, buttons and chips 13, hints and pills 12,
// captions 11, tags 10.
inline constexpr float sizeBase = 14.0f, sizeBody = 13.0f, sizeSmall = 12.0f, sizeCaption = 11.0f, sizeTag = 10.0f;

// The mockup's corner radii: fields and dropdowns 6, buttons, chips and switches 8, panels 10.
inline constexpr float radiusField = 6.0f, radiusButton = 8.0f, radiusPanel = 10.0f;

// The UI's typeface: Segoe UI on Windows, the platform's sans-serif elsewhere.
inline juce::String typefaceName() {
#if JUCE_WINDOWS
    return "Segoe UI";
#else
    return juce::Font::getDefaultSansSerifFontName();
#endif
}

// The UI typeface at a size in CSS pixels (a point height, so 14 here is the mockup's 14px). Bold is the mockup's
// weight 600, Segoe UI Semibold, which is what its buttons, tabs and titles use.
// (juce::Font(float) and Font::getStringWidthFloat are deprecated; measure text with juce::GlyphArrangement::getStringWidth.)
inline juce::Font font(float size, bool bold = false) {
#if JUCE_WINDOWS
    return juce::Font(juce::FontOptions(typefaceName(), bold ? "Semibold" : "Regular", size).withPointHeight(size));
#else
    return juce::Font(juce::FontOptions(typefaceName(), size, bold ? juce::Font::bold : juce::Font::plain).withPointHeight(size));
#endif
}

// The UI typeface's weight 300 (Segoe UI Light), for the stage view's big figures; the regular weight elsewhere.
inline juce::Font light(float size) {
#if JUCE_WINDOWS
    return juce::Font(juce::FontOptions(typefaceName(), "Light", size).withPointHeight(size));
#else
    return font(size);
#endif
}

// A font with the CSS letter-spacing given in pixels.
inline juce::Font tracked(const juce::Font& f, float letterSpacing) {
    return f.withExtraKerningFactor(letterSpacing / f.getHeight());
}

// The app's background: the mockup's .app, a vertical gradient from bg1 to bg2 with an elliptical glow, 1200 by 500 px,
// centred above the top edge.
inline void paintAppBackground(juce::Graphics& g, juce::Rectangle<int> area) {
    const auto r = area.toFloat();
    g.setGradientFill(juce::ColourGradient::vertical(bg1, r.getY(), bg2, r.getBottom()));
    g.fillRect(r);

    const juce::Point<float> centre(r.getCentreX(), r.getY() - 0.1f * r.getHeight());
    juce::FillType glowFill(juce::ColourGradient(glow, centre, glow.withAlpha(0.0f), centre.translated(1200.0f, 0.0f), true));
    glowFill.transform = juce::AffineTransform::scale(1.0f, 500.0f / 1200.0f, centre.x, centre.y);
    g.setFillType(glowFill);
    g.fillRect(r);
}

// The one place a section's colour is worked out for the screen: its type's colour, or `mid` for no type or one the band
// doesn't have. A section type never has a meaning colour (the section commands refuse them), so a section never looks
// like "playing now" or "next".
inline juce::Colour sectionColour(const model::BandDoc& band, const juce::String& typeId) {
    if (typeId.isNotEmpty())
        for (const auto& type : band.sectionTypes)
            if (type.id == typeId) return type.colour;
    return mid;
}

// The mockup's .box and .card: the panel fill and a hairline border.
inline void paintPanel(juce::Graphics& g, juce::Rectangle<float> area, float radius = radiusPanel) {
    g.setColour(panel);
    g.fillRoundedRectangle(area, radius);
    g.setColour(hairline);
    g.drawRoundedRectangle(area.reduced(0.5f), radius, 1.0f);
}

}  // namespace sqlive::theme
