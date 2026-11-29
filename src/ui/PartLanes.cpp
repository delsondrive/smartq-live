#include "ui/PartLanes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "app/SongCache.h"
#include "model/JsonObject.h"
#include "model/SongAudio.h"
#include "ui/BarScale.h"
#include "ui/Format.h"
#include "ui/Helpers.h"
#include "ui/Theme.h"

namespace sqlive::ui {

using model::jsonObject;

namespace {

const juce::StringArray kSubdivisionNames{"none", "eighths", "triplets", "sixteenths"};   // engine::Subdivision's order

juce::Font smallFont() { return theme::font(theme::sizeSmall); }

void say(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& words, juce::Colour colour) {
    g.setColour(colour);
    g.setFont(smallFont());
    g.drawText(words, area, juce::Justification::centredLeft, true);
}

bool sameCurve(const std::vector<engine::AutoPoint>& a, const std::vector<engine::AutoPoint>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) { return x.at == y.at && x.db == y.db; });
}

}  // namespace

// ---- A part ------------------------------------------------------------------------------------------------------------

PartLane::PartLane(app::Session& session, juce::String songId, juce::String partId)
    : session_(session), songId_(std::move(songId)), partId_(std::move(partId)), automation_(session, songId_, partId_) {
    automation_.onSelect = [this](EditorSelection picked) {
        if (onSelect) onSelect(std::move(picked));
    };
    addChildComponent(automation_);
    refresh();
}

juce::String PartLane::subtitle() const {
    if (newAudio_) return "NEW AUDIO";
    return automation_.hasPoints() ? kAutomationWord : juce::String();
}

void PartLane::contextChanged() { automation_.setContext(scale(), tool(), snap(), &selection()); }

void PartLane::resized() { automation_.setBounds(getLocalBounds().reduced(0, waveInset)); }

void PartLane::readAutomation() {
    const auto* song = session_.model().song(songId_);
    if (song == nullptr) return;
    auto curve = automationCurve(automation_.state(), model::tempoMapOf(*song));
    if (sameCurve(curve, curve_)) return;
    curve_ = std::move(curve);
    built_ = false;
}

void PartLane::setMissing(bool missing) {
    if (missing == missing_) return;
    missing_ = missing;
    repaint();
}

void PartLane::setNewAudio(bool shown) {
    if (shown == newAudio_) return;
    newAudio_ = shown;
    if (auto* parent = getParentComponent()) parent->repaint();   // the header is drawn by the Timeline's body
    repaint();
}

void PartLane::setDrop(Drop drop, const juce::String& fileName) {
    const auto file = drop == Drop::Replace ? fileName : juce::String();
    if (drop == drop_ && file == dropFile_) return;
    const bool headerChanged = (drop == Drop::Dimmed) != (drop_ == Drop::Dimmed);
    drop_ = drop;
    dropFile_ = file;
    setAlpha(drop_ == Drop::Dimmed ? 0.35f : 1.0f);               // the mockup's .part.dimmed
    if (auto* parent = getParentComponent(); parent != nullptr && headerChanged) parent->repaint();   // the header, dimmed
    repaint();
}

juce::String PartLane::dropWords() const {
    if (drop_ != Drop::Replace) return {};
    return "Drop to replace " + name_ + "'s audio with " + juce::String::fromUTF8("\xe2\x80\x9c") + dropFile_
           + juce::String::fromUTF8("\xe2\x80\x9d");
}

void PartLane::paintOverChildren(juce::Graphics& g) {
    if (drop_ != Drop::Replace) return;
    // The mockup's .replace: 2 px in, a 2 px mint outline round a faint mint fill, the words in the middle.
    const auto box = getLocalBounds().toFloat().reduced(2.0f);
    g.setColour(theme::mint.withAlpha(0.12f));
    g.fillRoundedRectangle(box, 6.0f);
    g.setColour(theme::mint);
    g.drawRoundedRectangle(box.reduced(1.0f), 6.0f, 2.0f);
    g.setColour(theme::text);
    g.setFont(theme::font(theme::sizeBody, true));
    g.drawFittedText(dropWords(), box.toNearestInt().reduced(12, 0), juce::Justification::centred, 1, 0.9f);
}

void PartLane::refresh() {
    const auto* song = session_.model().song(songId_);
    if (song == nullptr) return;                                  // undone away: the page is about to hear
    const auto part = std::find_if(song->parts.begin(), song->parts.end(), [&](const auto& p) { return p.id == partId_; });
    if (part != song->parts.end()) {
        const auto* role = session_.model().role(part->roleId);
        name_ = part->name;
        colour_ = role != nullptr ? role->colour : theme::dim;
    }
    const auto state = session_.cache().state(songId_);
    loading_ = state == app::SongCache::State::Loading || state == app::SongCache::State::NotLoaded;
    progress_ = loading_ ? session_.cache().progress(songId_) : 0.0;
    auto loaded = session_.cache().loaded(songId_);
    if (loaded != loaded_ || song->audioStartSeconds != barOne_) {
        loaded_ = std::move(loaded);
        barOne_ = song->audioStartSeconds;
        built_ = false;
    }
    automation_.refresh();
    readAutomation();
    repaint();
}

void PartLane::paint(juce::Graphics& g) {
    if (scale() == nullptr) return;
    const auto words = getLocalBounds().reduced(10, 0);
    if (missing_) return say(g, words, "The audio file is missing", theme::caution);
    if (loading_) return say(g, words, "Loading" + kEllipsis + " " + juce::String(juce::roundToInt(progress_ * 100.0)) + "%", theme::dim);
    if (!built_) build();                                         // a pixel's columns: the summary is made already
    if (!hasWave_) return say(g, words, "The audio file couldn't be read", theme::caution);

    const float mid = static_cast<float>(getHeight()) * 0.5f;
    const float half = static_cast<float>(height - 2 * waveInset) * 0.5f;
    const float gain = peak_ > 1.0e-6f ? 0.9f * half / peak_ : 0.0f;
    // The mockup's canvas.wf: a 1.3 px bar every 2 px, at 75 % opacity, so a dense part keeps its texture. Each is drawn at
    // the level the automation gives there (silent: none), within the waveform's area.
    g.setColour(colour_.withMultipliedAlpha(drop_ == Drop::Replace ? 0.25f : 0.75f));   // faint under the Replace look
    const float highest = static_cast<float>(waveInset), lowest = static_cast<float>(height - waveInset);
    for (std::size_t x = 0; x < lo_.size(); x += 2) {
        float lo = lo_[x], hi = hi_[x];
        if (x + 1 < lo_.size() && !std::isnan(lo_[x + 1])) {     // the bar covers both pixels' columns
            lo = std::isnan(lo) ? lo_[x + 1] : std::min(lo, lo_[x + 1]);
            hi = std::isnan(hi) ? hi_[x + 1] : std::max(hi, hi_[x + 1]);
        }
        const float level = x < gain_.size() ? gain_[x] : 1.0f;
        if (std::isnan(lo) || level <= 0.0f) continue;
        // From the bar's top to its bottom, always through the centre line: a bar wholly above or below zero still
        // reaches it.
        const float top = std::max(highest, mid - hi * gain * level), bottom = std::min(lowest, mid - lo * gain * level);
        const float y = std::min(top, mid - 0.5f);
        g.fillRect(static_cast<float>(x), y, 1.3f, std::max(bottom, mid + 0.5f) - y);
    }
}

void PartLane::build() {
    built_ = true;
    hasWave_ = false;
    lo_.clear();
    hi_.clear();
    if (loaded_ == nullptr || scale() == nullptr) return;
    const auto found = loaded_->waves.find(partId_);
    if (found == loaded_->waves.end()) return;
    hasWave_ = true;
    const auto& summary = found->second;
    const auto& scale = *this->scale();
    const int width = static_cast<int>(scale.width());
    const auto blocks = static_cast<std::int64_t>(summary.lo.size());
    const double rate = loaded_->sampleRate;
    peak_ = summary.peak;
    lo_.assign(static_cast<std::size_t>(std::max(0, width)), std::numeric_limits<float>::quiet_NaN());
    hi_ = lo_;
    gain_.assign(lo_.size(), 1.0f);
    if (!curve_.empty())                                          // at the middle of each 2 px bar
        for (std::size_t x = 0; x < gain_.size(); ++x) gain_[x] = automationGainAt(curve_, scale.secondsAtX(static_cast<float>(x) + 1.0f));
    constexpr double kBlock = app::WaveSummary::blockFrames;
    const auto frameAt = [&](float px) { return (scale.secondsAtX(px) + barOne_) * rate; };
    for (int x = 0; x < width; ++x) {
        const auto b0 = static_cast<std::int64_t>(std::floor(frameAt(static_cast<float>(x)) / kBlock));
        const auto b1 = std::max(static_cast<std::int64_t>(std::ceil(frameAt(static_cast<float>(x + 1)) / kBlock)), b0 + 1);
        float lo = std::numeric_limits<float>::max(), hi = std::numeric_limits<float>::lowest();
        for (auto b = std::max<std::int64_t>(0, b0); b < std::min(b1, blocks); ++b) {
            lo = std::min(lo, summary.lo[static_cast<std::size_t>(b)]);
            hi = std::max(hi, summary.hi[static_cast<std::size_t>(b)]);
        }
        if (lo <= hi) {
            lo_[static_cast<std::size_t>(x)] = lo;
            hi_[static_cast<std::size_t>(x)] = hi;
        }
    }
}

// Item ids: 1 Rename…, 2 Remove part…, 3 Replace audio…, 100 + i the band's i-th part role.
juce::PopupMenu PartLane::menu() const {
    const auto* song = session_.model().song(songId_);
    const model::PartDoc* part = nullptr;
    if (song != nullptr)
        for (const auto& p : song->parts)
            if (p.id == partId_) part = &p;
    const juce::String roleId = part != nullptr ? part->roleId : juce::String();
    const bool edit = session_.mode() == app::Mode::Edit && part != nullptr;
    juce::PopupMenu roles;
    int index = 0;
    for (const auto& role : session_.model().band().roles) {
        if (role.kind != model::RoleKind::Part) continue;
        roles.addItem(100 + index++, role.name, edit, role.id == roleId);
    }
    juce::PopupMenu menu;
    menu.addItem(1, "Rename" + kEllipsis, edit);
    menu.addSubMenu("Role", roles, edit);
    menu.addSeparator();
    menu.addItem(3, "Replace audio" + kEllipsis, edit);
    menu.addSeparator();
    juce::PopupMenu::Item remove("Remove part" + kEllipsis);
    remove.itemID = 2;
    remove.isEnabled = edit;
    remove.shortcutKeyDescription = "Del";
    remove.colour = theme::danger;
    menu.addItem(std::move(remove));
    return menu;
}

void PartLane::headerPressed(const juce::MouseEvent& e) {
    // The song and the part are looked up now: an undo can take either away before the page has heard.
    const auto* song = session_.model().song(songId_);
    if (song == nullptr) return;
    const auto part = std::find_if(song->parts.begin(), song->parts.end(), [&](const auto& p) { return p.id == partId_; });
    if (part == song->parts.end()) return;
    // A press selects the track (and its strip in the mixer under the tracks); the menu comes with a right-click, or a press
    // on a track already selected.
    const bool wasSelected = selection().kind == EditorSelection::Kind::Part && selection().id == partId_;
    if (onSelect) onSelect({EditorSelection::Kind::Part, {}, partId_});
    if (!wasSelected && !e.mods.isPopupMenu()) return;
    juce::StringArray roleIds;
    for (const auto& role : session_.model().band().roles)
        if (role.kind == model::RoleKind::Part) roleIds.add(role.id);
    menu().showMenuAsync(
        juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
        [safe = juce::Component::SafePointer<PartLane>(this), name = part->name, roleIds](int result) {
            if (safe == nullptr) return;
            const auto with = [safe](const char* key, const juce::var& value) {
                auto params = jsonObject({{"songId", safe->songId_}, {"partId", safe->partId_}});
                if (key != nullptr) params.getDynamicObject()->setProperty(key, value);
                return params;
            };
            if (result == 1) {
                askUserText(*safe, "Rename the part", name, "Rename", [safe, with](const juce::String& newName) {
                    if (safe != nullptr && newName.isNotEmpty()) safe->run(safe->session_, "part.set", with("name", newName));
                });
            } else if (result == 2) {
                if (safe->onRemove) safe->onRemove(safe->partId_);
            } else if (result == 3) {
                if (safe->onReplaceAudio) safe->onReplaceAudio(safe->partId_);
            } else if (result >= 100 && result - 100 < roleIds.size()) {
                safe->run(safe->session_, "part.set", with("roleId", roleIds[result - 100]));
            }
        });
}

// ---- The click ---------------------------------------------------------------------------------------------------------

ClickLane::ClickLane(app::Session& session, juce::String songId)
    : session_(session), songId_(std::move(songId)), automation_(session, songId_, "click") {
    automation_.onSelect = [this](EditorSelection picked) {
        if (onSelect) onSelect(std::move(picked));
    };
    addChildComponent(automation_);
    refresh();
}

juce::Colour ClickLane::dot() const { return theme::ember; }

juce::String ClickLane::subtitle() const { return automation_.hasPoints() ? kAutomationWord : juce::String(); }

void ClickLane::contextChanged() { automation_.setContext(scale(), tool(), snap(), &selection()); }

void ClickLane::resized() { automation_.setBounds(getLocalBounds().reduced(0, inset)); }

void ClickLane::refresh() {
    const auto* song = session_.model().song(songId_);
    if (song == nullptr) return;
    automation_.refresh();
    const bool on = song->click.enabled;
    const int subdivision = std::max(0, kSubdivisionNames.indexOf(song->click.subdivision));
    const int countIn = std::max(0, song->countInBars);
    if (on != on_ || subdivision != subdivision_ || countIn != countInBars_) built_ = false;
    on_ = on;
    subdivision_ = subdivision;
    countInBars_ = countIn;
    repaint();
}

void ClickLane::paint(juce::Graphics& g) {
    if (scale() == nullptr) return;
    if (!built_) build();
    const float mid = static_cast<float>(getHeight()) * 0.5f;
    for (const auto& tick : ticks_) {
        const float h = tick.kind == engine::ClickKind::Downbeat ? 24.0f : tick.kind == engine::ClickKind::Beat ? 12.0f : 6.0f;
        // Off, the click still sounds through the count-in, so only the count-in's ticks stay bright: those before it
        // (audio before bar 1 that is longer than the count-in) and those from bar 1 on are dimmed.
        g.setColour(on_ || tick.countIn ? theme::ember : theme::ember.withAlpha(0.35f));
        g.fillRect(tick.x, mid - h * 0.5f, 1.2f, h);
    }
}

void ClickLane::build() {
    built_ = true;
    ticks_.clear();
    const auto& scale = *this->scale();
    // The ticks at a millisecond's precision, which is far finer than a pixel.
    constexpr double kRate = 1000.0;
    const auto from = static_cast<engine::SamplePos>(std::llround(scale.startSeconds() * kRate));
    const auto to = static_cast<engine::SamplePos>(std::llround(scale.endSeconds() * kRate));
    const auto subdivision = static_cast<engine::Subdivision>(juce::jlimit(0, 3, subdivision_));
    // The count-in is [-its length, 0), as prepareSong's countInStart; it is empty with no count-in.
    const auto countInStart = static_cast<engine::SamplePos>(std::llround(scale.tempo().secondsAt({1 - countInBars_, 1.0}) * kRate));
    for (const auto& tick : engine::buildClickTicks(scale.tempo(), kRate, from, to, subdivision))
        ticks_.push_back({scale.xAtSeconds(static_cast<double>(tick.at) / kRate), tick.kind, tick.at >= countInStart && tick.at < 0});
}

// ---- The "+ Add parts" row ---------------------------------------------------------------------------------------------

int AddPartsLane::laneHeight() const {
    if (!shown_) return 0;
    return hot_ ? juce::jlimit(hotMinimum, hotHeight, room_) : height;
}

void AddPartsLane::setShown(bool shown) {
    shown_ = shown;
    setVisible(shown);                                            // the Timeline shows every lane it is given
    if (!shown) hot_ = false;
}

void AddPartsLane::setRoom(int tracksHeight) { room_ = tracksHeight; }

void AddPartsLane::setWords(bool hot, const juce::String& headline, const juce::String& line) {
    hot = hot && shown_;
    if (hot == hot_ && headline == headline_ && line == line_) return;
    hot_ = hot;
    headline_ = headline;
    line_ = line;
    repaint();
}

void AddPartsLane::mouseUp(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu() && getLocalBounds().contains(e.getPosition()) && e.mouseWasClicked() && onClick) onClick();
}

void AddPartsLane::paint(juce::Graphics& g) {
    const auto area = getLocalBounds().toFloat().reduced(static_cast<float>(sideMargin), static_cast<float>(margin));
    if (area.isEmpty()) return;
    constexpr float radius = 8.0f;
    if (hot_) {
        g.setColour(theme::mint.withAlpha(0.08f));
        g.fillRoundedRectangle(area, radius);
    }
    juce::Path outline, dashed;
    const float stroke = hot_ ? 2.0f : 1.0f;
    outline.addRoundedRectangle(area.reduced(stroke / 2.0f), radius);
    const float dashes[] = {6.0f, 4.0f};
    juce::PathStrokeType(stroke).createDashedStroke(dashed, outline, dashes, 2);
    g.setColour(hot_ ? theme::mint : theme::mint.withAlpha(0.4f));
    g.fillPath(dashed);

    if (hot_) {                                                   // the two lines, one over the other, in the middle
        const auto big = theme::font(17.0f, true), small = theme::font(theme::sizeBase);
        const float total = big.getHeight() + 4.0f + small.getHeight();
        auto text = area.reduced(14.0f, 0.0f).withSizeKeepingCentre(area.getWidth() - 28.0f, total);
        g.setColour(theme::mint);
        g.setFont(big);
        g.drawFittedText(headline(), text.removeFromTop(big.getHeight()).toNearestInt(), juce::Justification::centred, 1, 0.9f);
        text.removeFromTop(4.0f);
        g.setColour(theme::mid);
        g.setFont(small);
        g.drawFittedText(line(), text.toNearestInt(), juce::Justification::centred, 1, 0.9f);
        return;
    }
    auto text = area.reduced(14.0f, 0.0f);
    const auto bold = theme::font(theme::sizeBody, true), body = theme::font(theme::sizeBody);
    const float w = std::min(text.getWidth(), std::ceil(widthOf(bold, headline())));
    g.setColour(theme::mint);
    g.setFont(bold);
    g.drawText(headline(), text.removeFromLeft(w), juce::Justification::centredLeft, false);
    text.removeFromLeft(std::min(10.0f, text.getWidth()));
    g.setColour(theme::dim);
    g.setFont(body);
    g.drawText(shorten(line(), body, text.getWidth()), text, juce::Justification::centredLeft, false);
}

}  // namespace sqlive::ui
