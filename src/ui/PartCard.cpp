#include "ui/PartCard.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <memory>

#include <juce_audio_formats/juce_audio_formats.h>

#include "model/JsonObject.h"
#include "ui/Format.h"
#include "ui/Helpers.h"
#include "ui/Theme.h"

namespace sqlive::ui {

namespace {

// The right-hand column's cards (.card, .row), as the SECTION card has them; the mockup's .file box and .buttons under them.
constexpr int kCardPadX = 12, kCardPadY = 10, kCapsHeight = 14, kCapsGap = 6, kCardRow = 30, kFieldHeight = 24;
constexpr int kNameWidth = 150, kChoiceWidth = 150, kLabelGap = 10;
constexpr int kFileGap = 8, kFileHeight = 44, kFilePadX = 10, kFilePadY = 6;
constexpr int kButtonsGap = 10, kButtonHeight = 28, kButtonGap = 8, kNoteGap = 8;

const juce::String kMissing = "The audio file is missing", kUnreadable = "The audio file couldn't be read";
const juce::String kNote = "Or drop a new file on its track. It keeps its level, pan, effects and automation.";

juce::Font bodyFont() { return theme::font(theme::sizeBody); }
juce::Font boldFont() { return theme::font(theme::sizeBody, true); }
juce::Font smallFont() { return theme::font(theme::sizeSmall); }

const model::PartDoc* findPart(const model::SongDoc& song, const juce::String& partId) {
    const auto part = std::find_if(song.parts.begin(), song.parts.end(), [&](const auto& p) { return p.id == partId; });
    return part != song.parts.end() ? &*part : nullptr;
}

// "48 kHz", "44.1 kHz".
juce::String rateWords(double rate) {
    const double khz = rate / 1000.0;
    const bool whole = std::abs(khz - std::round(khz)) < 0.05;
    return (whole ? juce::String(juce::roundToInt(khz)) : juce::String(khz, 1)) + " kHz";
}

juce::String channelWords(int channels) {
    return channels == 1 ? juce::String("Mono") : channels == 2 ? juce::String("Stereo") : juce::String(channels) + " channels";
}

// Everything but the file's facts; file is set to the part's file ({} when there is no such part).
PartCardState basicsOf(const app::Session& session, const juce::String& songId, const juce::String& partId, juce::File& file) {
    PartCardState state;
    file = {};
    const auto* song = session.model().song(songId);
    const auto* part = song != nullptr ? findPart(*song, partId) : nullptr;
    if (part == nullptr) return state;
    state.visible = true;
    state.title = "PART" + kDot + part->name.toUpperCase();
    state.name = part->name;
    state.roleId = part->roleId;
    state.fileName = part->file.fromLastOccurrenceOf("/", false, false);
    state.editable = session.mode() == app::Mode::Edit;
    file = session.folder().audioFile(*song, *part);
    return state;
}

// From the file's header: "Stereo · 3:42 · 48 kHz", or why there are none.
void readFacts(const juce::File& file, PartCardState& state) {
    state.missing = file == juce::File() || !file.existsAsFile();
    if (state.missing) {
        state.fileFacts = kMissing;
        return;
    }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->sampleRate <= 0.0) {
        state.fileFacts = kUnreadable;
        return;
    }
    const double seconds = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
    state.fileFacts = channelWords(static_cast<int>(reader->numChannels)) + kDot + formatTime(seconds) + kDot + rateWords(reader->sampleRate);
}

juce::TextLayout noteLayout(const juce::String& words, juce::Colour colour, int width) {
    juce::AttributedString text;
    text.append(words, smallFont(), colour);
    text.setWordWrap(juce::AttributedString::byWord);
    juce::TextLayout layout;
    layout.createLayout(text, static_cast<float>(std::max(1, width)));
    return layout;
}

}  // namespace

PartCardState makePartCardState(const app::Session& session, const juce::String& songId, const juce::String& partId) {
    juce::File file;
    auto state = basicsOf(session, songId, partId, file);
    if (state.visible) readFacts(file, state);
    return state;
}

PartCard::PartCard(app::Session& session) : session_(session), replace_("Replace audio" + kEllipsis) {
    name_.setFont(smallFont());
    name_.setIndents(8, 3);
    name_.onReturnKey = [this] { finishName(true); };
    name_.onEscapeKey = [this] { finishName(false); };
    name_.onFocusLost = [this] { finishName(true); };
    role_.onChange = [this](int item) { setRole(item); };
    role_.setPlaceholder("Choose a role");
    replace_.onClick = [this] {
        if (onReplace) onReplace();
    };
    remove_.onClick = [this] {
        if (onRemove) onRemove();
    };
    for (PillButton* button : {&replace_, &remove_}) button->setWantsKeyboardFocus(false);
    for (juce::Component* child : std::initializer_list<juce::Component*>{&label_, &name_, &role_, &replace_, &remove_})
        addAndMakeVisible(child);
}

void PartCard::show(const juce::String& songId, const juce::String& partId, bool editable) {
    if ((songId != songId_ || partId != partId_) && name_.hasKeyboardFocus(false)) finishName(true);   // to the part it was for
    juce::File file;
    auto next = basicsOf(session_, songId, partId, file);
    editable_ = editable;
    next.editable = next.editable && editable;
    // The file's header is read only when the part or its file is another one, never at every refresh.
    const auto key = songId + "\n" + partId + "\n" + file.getFullPathName();
    if (next.visible) {
        if (key != factsKey_) {
            readFacts(file, next);
            factsKey_ = key;
        } else {
            next.fileFacts = state_.fileFacts;
            next.missing = state_.missing;
        }
    } else {
        factsKey_.clear();
    }
    if (songId != songId_ || partId != partId_) warning_.clear();
    songId_ = songId;
    partId_ = partId;
    state_ = std::move(next);

    label_.setText(state_.title);
    if (!name_.hasKeyboardFocus(false)) name_.setText(state_.name, juce::dontSendNotification);
    name_.setReadOnly(!state_.editable);
    juce::StringArray names;
    std::vector<juce::Colour> colours;
    roleIds_.clear();
    int selected = -1;
    for (const auto& role : session_.model().band().roles) {
        if (role.kind != model::RoleKind::Part) continue;
        if (role.id == state_.roleId) selected = roleIds_.size();
        roleIds_.add(role.id);
        names.add(role.name);
        colours.push_back(role.colour);
    }
    role_.setItems(names, selected);
    role_.setDots(colours);
    role_.setEnabled(state_.editable);
    replace_.setVisible(state_.editable);
    remove_.setVisible(state_.editable);
    resized();
    repaint();
}

void PartCard::setMissing(bool missing) {
    if (!state_.visible || missing == state_.missing) return;
    factsKey_.clear();                                            // read the header again: the disk decides
    show(songId_, partId_, editable_);
}

void PartCard::setWarning(const juce::String& words) {
    if (words == warning_) return;
    warning_ = words;
    resized();
    repaint();
}

juce::String PartCard::note() const {
    if (!state_.editable) return {};
    return warning_.isNotEmpty() ? warning_ : kNote;
}

int PartCard::noteHeight(int width) const {
    const auto words = note();
    if (words.isEmpty()) return 0;
    return kNoteGap + static_cast<int>(std::ceil(noteLayout(words, theme::dim, width).getHeight()));
}

int PartCard::idealHeight() const {
    const int inner = std::max(1, getWidth() - 2 * kCardPadX);
    return 2 * kCardPadY + kCapsHeight + kCapsGap + 2 * kCardRow + kFileGap + kFileHeight
           + (state_.editable ? kButtonsGap + kButtonHeight : 0) + noteHeight(inner);
}

void PartCard::resized() {
    rowLabels_.clear();
    auto inner = getLocalBounds().reduced(kCardPadX, kCardPadY);
    const int innerWidth = inner.getWidth();
    label_.setBounds(inner.removeFromTop(std::min(kCapsHeight, inner.getHeight())));
    inner.removeFromTop(std::min(kCapsGap, inner.getHeight()));
    const auto row = [this, &inner](const juce::String& label, juce::Component& control, int width) {
        auto r = inner.removeFromTop(std::min(kCardRow, inner.getHeight()));
        const int w = std::min(width, r.getWidth());
        control.setBounds(r.removeFromRight(w).withSizeKeepingCentre(w, std::min(kFieldHeight, r.getHeight())));
        r.removeFromRight(std::min(kLabelGap, r.getWidth()));
        rowLabels_.push_back({r, label});
    };
    row("Name", name_, kNameWidth);
    row("Role", role_, kChoiceWidth);
    inner.removeFromTop(std::min(kFileGap, inner.getHeight()));
    fileBox_ = inner.removeFromTop(std::min(kFileHeight, inner.getHeight()));
    if (state_.editable) {
        inner.removeFromTop(std::min(kButtonsGap, inner.getHeight()));
        auto buttons = inner.removeFromTop(std::min(kButtonHeight, inner.getHeight()));
        for (PillButton* button : {&replace_, &remove_}) {
            const int w = std::min(button->idealWidth(), buttons.getWidth());
            button->setBounds(buttons.removeFromLeft(w));
            buttons.removeFromLeft(std::min(kButtonGap, buttons.getWidth()));
        }
    }
    const int noteRoom = noteHeight(innerWidth);
    note_ = noteRoom > 0 ? inner.removeFromTop(std::min(noteRoom, inner.getHeight())).withTrimmedTop(kNoteGap) : juce::Rectangle<int>();
}

void PartCard::paint(juce::Graphics& g) {
    theme::paintPanel(g, getLocalBounds().toFloat());
    g.setFont(bodyFont());
    g.setColour(theme::mid);
    for (const auto& [area, words] : rowLabels_) g.drawText(words, area, juce::Justification::centredLeft, false);

    // The mockup's .file: a darker box, the file's name bright and semibold, its facts small and dim under it.
    if (!fileBox_.isEmpty()) {
        const auto box = fileBox_.toFloat();
        g.setColour(juce::Colours::black.withAlpha(0.25f));
        g.fillRoundedRectangle(box, 8.0f);
        g.setColour(juce::Colours::white.withAlpha(0.06f));
        g.drawRoundedRectangle(box.reduced(0.5f), 8.0f, 1.0f);
        auto text = fileBox_.reduced(kFilePadX, kFilePadY);
        const auto top = text.removeFromTop(text.getHeight() / 2);
        g.setColour(theme::text);
        g.setFont(boldFont());
        g.drawText(shorten(state_.fileName, boldFont(), static_cast<float>(top.getWidth())), top, juce::Justification::centredLeft, false);
        g.setColour(state_.missing || state_.fileFacts == kUnreadable ? theme::caution : theme::dim);
        g.setFont(smallFont());
        g.drawText(shorten(state_.fileFacts, smallFont(), static_cast<float>(text.getWidth())), text, juce::Justification::centredLeft, false);
    }
    if (!note_.isEmpty()) noteLayout(note(), warning_.isNotEmpty() ? theme::caution : theme::dim, note_.getWidth()).draw(g, note_.toFloat());
}

// ---- Edits -------------------------------------------------------------------------------------------------------------

bool PartCard::run(const juce::var& params) {
    if (!state_.editable || session_.mode() != app::Mode::Edit) return false;
    const auto result = session_.commands().run("part.set", params);
    if (!result.ok) tellUser(message_, *this, result.message);
    show(songId_, partId_, state_.editable);
    return result.ok;
}

void PartCard::setName(const juce::String& name) {
    const auto trimmed = name.trim();
    if (trimmed.isEmpty() || trimmed == state_.name) return;
    run(model::jsonObject({{"songId", songId_}, {"partId", partId_}, {"name", trimmed}}));
}

void PartCard::setRole(int index) {
    if (index < 0 || index >= roleIds_.size() || roleIds_[index] == state_.roleId) return;
    run(model::jsonObject({{"songId", songId_}, {"partId", partId_}, {"roleId", roleIds_[index]}}));
}

void PartCard::finishName(bool keep) {
    if (name_.isReadOnly()) return;
    const auto text = name_.getText();
    if (keep && text.trim().isNotEmpty() && text.trim() != state_.name) setName(text);
    else name_.setText(state_.name, juce::dontSendNotification);
}

}  // namespace sqlive::ui
