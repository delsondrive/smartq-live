#include "ui/RoutingGrid.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "app/AudioHost.h"
#include "engine/MixSetup.h"
#include "model/JsonObject.h"
#include "model/Mics.h"
#include "model/Routing.h"
#include "model/Units.h"
#include "ui/Format.h"
#include "ui/Helpers.h"
#include "ui/OutputLabelPill.h"
#include "ui/RoutingGridParts.h"
#include "ui/Theme.h"

namespace sqlive::ui {

using model::jsonObject;

namespace {

// The mockup's CSS: th and td (padding 7 8, 11 px bold letter-spaced th in dim, a hairline under th and a faint line
// under td), .grid-route th small (the output's name, 12 px semibold), .lbl-out (11 px bold, padding 1 7, 4 px corners),
// .bar4 (4 x 14, 2 px corners, 8 px after), .addl (12 px semibold mint), .hint (12 px dim), the footer (padding 10 12,
// gap 14). Each cell a 16 px checkbox (the .tog's field and hairline, 4 px corners; ticked: mint with a dark tick).
constexpr int kCellPadX = 8, kCellPadY = 7, kHeaderHeight = 66, kRowHeight = 32;
constexpr int kMinColumnWidth = 72, kMaxColumnWidth = 140, kMinNameWidth = 150, kMaxNameWidth = 240;
constexpr int kBarWidth = 4, kBarHeight = 14, kBarGap = 8;
constexpr float kBoxSize = 16.0f, kBoxCorner = 4.0f;
constexpr int kFooterHeight = 40, kFooterPadX = 12, kFooterGap = 14;
constexpr int kMessageMs = 4000;

const juce::String kCornerTitle = juce::String::fromUTF8("ROLE \xe2\x86\x93   OUTPUT MIX \xe2\x86\x92");   // ROLE ↓   OUTPUT MIX →
const juce::String kAddRole = "+ Add a role", kAddOutput = "+ Add an output", kOnePerRole = "One output per role";
const juce::String kHint = "Every song uses these mixes. Using personal mixers instead? Give each role an output of its own: ";

juce::Font nameFont() { return theme::font(theme::sizeBody, true); }
juce::Font headFont() { return theme::tracked(theme::font(theme::sizeCaption, true), 0.6f); }
juce::Font outputFont() { return theme::font(theme::sizeSmall, true); }
juce::Font smallFont() { return theme::font(theme::sizeSmall); }
juce::Font linkFont() { return theme::font(theme::sizeSmall, true); }

int ceilToInt(float x) { return static_cast<int>(std::ceil(x)); }

juce::String sampleRateText(double rate) {
    auto text = juce::String(rate / 1000.0, 1);
    return (text.endsWith(".0") ? text.dropLastCharacters(2) : text) + " kHz";
}

juce::String bufferText(int size) { return juce::String(size) + (size >= 512 ? juce::String::fromUTF8(" \xc2\xb7 safest") : juce::String()); }

}  // namespace

// ---- The state ---------------------------------------------------------------------------------------------------------

RoutingState makeRoutingState(const app::Session& session, const app::AudioHost* host) {
    RoutingState state;
    const auto& model = session.model();
    const bool connected = host != nullptr && host->isOpen();
    const int channels = connected ? host->outputChannels() : 0;
    state.connection = connected ? "Connected " + juce::String::fromUTF8("\xc2\xb7 ") + juce::String(channels)
                                       + (channels == 1 ? " output" : " outputs")
                                 : juce::String("Not connected");
    const auto* rig = model.rig(session.rigId());
    if (rig == nullptr) return state;

    state.rigName = rig->name;
    state.sampleRate = sampleRateText(rig->sampleRate);
    state.buffer = bufferText(rig->bufferSize);
    if (const auto* here = session.thisComputer(); here != nullptr && here->deviceName.isNotEmpty())
        state.device = here->deviceName + " (" + here->deviceType + ")";

    for (const auto& out : rig->outputs)
        state.columns.push_back({out.id, out.name, formatChannels(out.firstChannel, out.stereo), outputLabelName(out.label), out.label});

    // The click, then the cues, then the parts, each in the band's order.
    std::vector<const model::Role*> roles;
    for (const auto& role : model.band().roles)
        if (role.kind == model::RoleKind::Click) roles.push_back(&role);
    for (const auto& role : model.band().roles)
        if (role.kind == model::RoleKind::Cues) roles.push_back(&role);
    for (const auto& role : model.band().roles)
        if (role.kind == model::RoleKind::Part) roles.push_back(&role);
    for (const auto* role : roles) {
        RoutingState::Row row{role->id, role->name, role->kind == model::RoleKind::Click ? theme::ember : role->colour, {}};
        for (const auto& out : rig->outputs) {
            RoutingState::Cell cell;
            cell.allowed = model::mayRoute(role->kind, out.label);
            cell.whyNot = model::whyNot(role->kind, out.label);
            cell.sent = cell.allowed && out.mix.count(role->id) > 0;
            row.cells.push_back(cell);
        }
        state.rows.push_back(std::move(row));
    }

    // The rig's live mics after the parts: a "MICS" heading, then a row each in the rig's order. Mics go to Monitor and Foh
    // outputs only; the others say why, as the pre-show check does.
    if (!rig->inputs.empty()) {
        state.rows.push_back({{}, "MICS", {}, {}, true, false});
        for (const auto& input : rig->inputs) {
            const auto mic = std::find_if(model.band().micRoles.begin(), model.band().micRoles.end(),
                                          [&](const model::MicRoleDoc& m) { return m.id == input.roleId; });
            if (mic == model.band().micRoles.end()) continue;
            RoutingState::Row row{mic->id, mic->name, mic->colour, {}, false, true};
            for (const auto& out : rig->outputs) {
                RoutingState::Cell cell;
                cell.allowed = model::mayRouteMic(out.label);
                cell.whyNot = cell.allowed ? juce::String() : model::whyNot(model::RoleKind::Part, out.label);
                cell.sent = cell.allowed && out.mix.count(mic->id) > 0;
                row.cells.push_back(cell);
            }
            state.rows.push_back(std::move(row));
        }
    }

    const auto problems = model::checkRig(model.band(), *rig, channels);
    for (const bool blocks : {true, false})
        for (const auto& problem : problems)
            if (problem.blocksShow == blocks) state.problems.push_back(problem.message);
    state.blockingProblems = static_cast<int>(std::count_if(problems.begin(), problems.end(), [](const auto& p) { return p.blocksShow; }));
    return state;
}

// ---- The scrolling parts -----------------------------------------------------------------------------------------------

// A viewport that says when what it shows has moved, so the role names can follow the outputs up and down.
class RoutingGrid::FollowingViewport : public juce::Viewport {
public:
    std::function<void(const juce::Rectangle<int>&)> onMoved;
    void visibleAreaChanged(const juce::Rectangle<int>& area) override {
        if (onMoved) onMoved(area);
    }
};

// The outputs' columns: each header, then each role's checkbox. What the viewport scrolls.
class RoutingGrid::Body : public juce::Component, public juce::TooltipClient {
public:
    explicit Body(RoutingGrid& grid) : grid_(grid) {}

    void paint(juce::Graphics& g) override {
        const auto& state = grid_.state_;
        const int w = grid_.column_width_;
        const int rows = static_cast<int>(state.rows.size());

        g.setColour(theme::hairline);
        g.fillRect(0, kHeaderHeight - 1, getWidth(), 1);
        g.setColour(theme::rowLine);
        for (int r = 0; r < rows; ++r) g.fillRect(0, kHeaderHeight + (r + 1) * kRowHeight - 1, getWidth(), 1);

        for (int c = 0; c < static_cast<int>(state.columns.size()); ++c) {
            const auto& column = state.columns[static_cast<std::size_t>(c)];
            const auto head = juce::Rectangle<int>(c * w, 0, w, kHeaderHeight);
            if (hovered_.part == Part::Header && hovered_.column == c) {
                g.setColour(theme::field);
                g.fillRect(head.withTrimmedBottom(1));
            }
            auto inside = head.reduced(kCellPadX / 2, kCellPadY);
            g.setColour(theme::text);
            g.setFont(outputFont());
            const auto nameRow = inside.removeFromTop(16);
            g.drawText(shorten(column.name, outputFont(), static_cast<float>(nameRow.getWidth())), nameRow, juce::Justification::centred, false);
            inside.removeFromTop(2);
            const auto channelRow = inside.removeFromTop(14);
            g.setColour(theme::dim);
            g.setFont(headFont());
            g.drawText(shorten(column.channels, headFont(), static_cast<float>(channelRow.getWidth())), channelRow, juce::Justification::centred, false);
            inside.removeFromTop(4);
            const auto pillRow = inside.removeFromTop(static_cast<int>(kOutputLabelPillHeight)).toFloat();
            drawOutputLabelPill(g, column.kind,
                                pillRow.withSizeKeepingCentre(std::min(pillRow.getWidth(), outputLabelPillWidth(column.kind)), kOutputLabelPillHeight));

            for (int r = 0; r < rows; ++r)
                if (!state.rows[static_cast<std::size_t>(r)].heading) paintCell(g, state.rows[static_cast<std::size_t>(r)].cells[static_cast<std::size_t>(c)], r, c);
        }
    }

    juce::String getTooltip() override {
        const auto hit = hitAt(getMouseXYRelative());
        if (hit.part != Part::Cell) return {};
        const auto& cell = grid_.state_.rows[static_cast<std::size_t>(hit.row)].cells[static_cast<std::size_t>(hit.column)];
        return cell.allowed ? juce::String() : cell.whyNot;
    }

    void mouseMove(const juce::MouseEvent& e) override { setHovered(hitAt(e.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { setHovered({}); }

    void mouseDown(const juce::MouseEvent& e) override {
        pressed_ = hitAt(e.getPosition());
        if (pressed_.part == Part::Header) {
            const auto id = grid_.state_.columns[static_cast<std::size_t>(pressed_.column)].outputId;
            if (!e.mods.isPopupMenu() && grid_.onOutputPressed && grid_.onOutputPressed(id)) return;
            grid_.outputMenu(id, *this);
            pressed_ = {};
        }
        if (e.mods.isPopupMenu()) pressed_ = {};
    }

    // A click ticks or unticks the box: released on the cell it was pressed on.
    void mouseUp(const juce::MouseEvent& e) override {
        if (pressed_.part == Part::Cell && hitAt(e.getPosition()) == pressed_) grid_.clickCell(pressed_.row, pressed_.column);
        pressed_ = {};
    }

private:
    enum class Part { None, Header, Cell };
    struct Hit {
        Part part = Part::None;
        int row = -1, column = -1;
        bool operator==(const Hit&) const = default;
    };

    Hit hitAt(juce::Point<int> p) const {
        const auto& state = grid_.state_;
        const int w = grid_.column_width_;
        if (w <= 0 || p.x < 0 || p.y < 0) return {};
        const int column = p.x / w;
        if (column >= static_cast<int>(state.columns.size())) return {};
        if (p.y < kHeaderHeight) return {Part::Header, -1, column};
        const int row = (p.y - kHeaderHeight) / kRowHeight;
        const int rows = static_cast<int>(state.rows.size());
        if (row < rows && !state.rows[static_cast<std::size_t>(row)].heading) return {Part::Cell, row, column};
        return {};
    }

    void setHovered(const Hit& hit) {
        if (hit == hovered_) return;
        hovered_ = hit;
        const bool allowed = hit.part == Part::Cell
                             && grid_.state_.rows[static_cast<std::size_t>(hit.row)].cells[static_cast<std::size_t>(hit.column)].allowed;
        setMouseCursor(hit.part == Part::Header || allowed ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

    // A box in the cell's middle: empty (the field, a hairline) when the output doesn't get the role, mint with a dark tick
    // when it does, and only a faint outline when it can't (model::whyNot is its tooltip).
    void paintCell(juce::Graphics& g, const RoutingState::Cell& cell, int row, int column) {
        const auto area = grid_.cellBounds(row, column).toFloat();
        const bool hot = cell.allowed && hovered_.part == Part::Cell && hovered_.row == row && hovered_.column == column;
        if (hot) {
            g.setColour(theme::field);
            g.fillRect(area.withTrimmedBottom(1.0f));
        }
        const auto box = area.withSizeKeepingCentre(kBoxSize, kBoxSize);
        if (!cell.allowed) {
            g.setColour(juce::Colours::white.withAlpha(0.08f));
            g.drawRoundedRectangle(box.reduced(0.5f), kBoxCorner, 1.0f);
            return;
        }
        if (!cell.sent) {
            g.setColour(hot ? theme::fieldHover : theme::field);
            g.fillRoundedRectangle(box, kBoxCorner);
            g.setColour(hot ? theme::mint.withAlpha(0.55f) : theme::hairline);
            g.drawRoundedRectangle(box.reduced(0.5f), kBoxCorner, 1.0f);
            return;
        }
        g.setColour(theme::mint);
        g.fillRoundedRectangle(box, kBoxCorner);
        juce::Path tick;
        tick.startNewSubPath(box.getX() + 4.0f, box.getCentreY() + 0.5f);
        tick.lineTo(box.getX() + 7.0f, box.getBottom() - 4.5f);
        tick.lineTo(box.getRight() - 3.5f, box.getY() + 4.5f);
        g.setColour(theme::onAccent);
        g.strokePath(tick, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    RoutingGrid& grid_;
    Hit pressed_, hovered_;
};

// The role names, each with its colour bar; what the second viewport shows, level with the rows.
class RoutingGrid::Names : public juce::Component {
public:
    explicit Names(RoutingGrid& grid) : grid_(grid) {}

    void paint(juce::Graphics& g) override {
        const auto& state = grid_.state_;
        const int rows = static_cast<int>(state.rows.size());
        const int w = getWidth() - 2 * kCellPadX;
        g.setColour(theme::dim);
        g.setFont(headFont());
        g.drawText(shorten(kCornerTitle, headFont(), static_cast<float>(w)), kCellPadX, 0, w, kHeaderHeight, juce::Justification::centredLeft, false);
        g.setColour(theme::hairline);
        g.fillRect(0, kHeaderHeight - 1, getWidth(), 1);

        for (int r = 0; r < rows; ++r) {
            const auto row = juce::Rectangle<int>(0, kHeaderHeight + r * kRowHeight, getWidth(), kRowHeight);
            g.setColour(theme::rowLine);
            g.fillRect(row.withTop(row.getBottom() - 1));
            if (state.rows[static_cast<std::size_t>(r)].heading) {   // "MICS": a caption over the mic rows
                g.setColour(theme::dim);
                g.setFont(headFont());
                g.drawText(state.rows[static_cast<std::size_t>(r)].name, row.reduced(kCellPadX, 0), juce::Justification::bottomLeft, false);
                continue;
            }
            auto inside = row.reduced(kCellPadX, 0);
            g.setFont(nameFont());
            const auto& role = state.rows[static_cast<std::size_t>(r)];
            const auto bar = inside.removeFromLeft(kBarWidth).withSizeKeepingCentre(kBarWidth, kBarHeight);
            g.setColour(role.colour);
            g.fillRoundedRectangle(bar.toFloat(), 2.0f);
            inside.removeFromLeft(kBarGap);
            g.setColour(theme::text);
            g.drawText(shorten(role.name, nameFont(), static_cast<float>(inside.getWidth())), inside, juce::Justification::centredLeft, false);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        if (!e.mods.isPopupMenu()) return;
        const int row = (e.y - kHeaderHeight) / kRowHeight;
        if (e.y < kHeaderHeight || row >= static_cast<int>(grid_.state_.rows.size())) return;
        if (grid_.state_.rows[static_cast<std::size_t>(row)].heading || grid_.state_.rows[static_cast<std::size_t>(row)].mic) return;   // a mic is renamed in Mic inputs
        grid_.roleMenu(grid_.state_.rows[static_cast<std::size_t>(row)].roleId, *this);
    }

private:
    RoutingGrid& grid_;
};

// ---- The grid ----------------------------------------------------------------------------------------------------------

RoutingGrid::RoutingGrid(app::Session& session)
    : session_(session),
      viewport_(std::make_unique<FollowingViewport>()),
      names_viewport_(std::make_unique<FollowingViewport>()),
      body_(std::make_unique<Body>(*this)),
      names_(std::make_unique<Names>(*this)) {
    viewport_->setViewedComponent(body_.get(), false);
    viewport_->setScrollBarsShown(true, true);
    names_viewport_->setViewedComponent(names_.get(), false);
    names_viewport_->setScrollBarsShown(false, false, true, false);   // no bar of its own; the wheel still scrolls it
    viewport_->onMoved = [this](const juce::Rectangle<int>& area) { names_viewport_->setViewPosition(0, area.getY()); };
    names_viewport_->onMoved = [this](const juce::Rectangle<int>& area) {
        viewport_->setViewPosition(viewport_->getViewPositionX(), area.getY());
    };
    addAndMakeVisible(*names_viewport_);
    addAndMakeVisible(*viewport_);
    keepOffKeyboard(*this);
    session_.changes().addChangeListener(this);
    refresh(true);
}

RoutingGrid::~RoutingGrid() { session_.changes().removeChangeListener(this); }

const juce::Viewport& RoutingGrid::viewport() const { return *viewport_; }
const juce::Viewport& RoutingGrid::roleNames() const { return *names_viewport_; }

juce::Rectangle<int> RoutingGrid::cellBounds(int row, int column) const {
    return {column * column_width_, kHeaderHeight + row * kRowHeight, column_width_, kRowHeight};
}

bool RoutingGrid::editable() const { return session_.mode() == app::Mode::Edit; }

void RoutingGrid::changeListenerCallback(juce::ChangeBroadcaster*) { refresh(); }

void RoutingGrid::visibilityChanged() {
    if (isVisible() && !fresh_) refresh();
}

void RoutingGrid::refresh(bool force) {
    // Hidden, it waits until it is shown: the session's changes come 30 times a second while a song plays.
    if (!force && !shownWithParents(*this)) {
        fresh_ = false;
        return;
    }
    fresh_ = true;
    auto next = makeRoutingState(session_, nullptr);
    if (next == state_) return;
    state_ = std::move(next);
    layoutGrid();
    body_->repaint();
    names_->repaint();
}

void RoutingGrid::resized() {
    auto area = getLocalBounds().reduced(1);                      // inside the box's border
    footer_ = area.removeFromBottom(kFooterHeight);
    layoutGrid();

    auto row = footer_.reduced(kFooterPadX, 0);
    const auto take = [&row](const juce::String& text) {
        const auto r = row.removeFromLeft(std::min(row.getWidth(), ceilToInt(widthOf(linkFont(), text))));
        row.removeFromLeft(std::min(row.getWidth(), kFooterGap));
        return r;
    };
    add_role_ = take(kAddRole);
    add_output_ = take(kAddOutput);
    // The hint, cut to leave room for the link at its end.
    hint_ = row;
    const int linkWidth = std::min(row.getWidth(), ceilToInt(widthOf(linkFont(), kOnePerRole)));
    const auto hint = shorten(kHint, smallFont(), static_cast<float>(row.getWidth() - linkWidth));
    one_per_role_ = row.withTrimmedLeft(std::min(row.getWidth() - linkWidth, ceilToInt(widthOf(smallFont(), hint)))).withWidth(linkWidth);
    keepOffKeyboard(*this);                                       // the scroll bars, made again when the look changes
}

void RoutingGrid::layoutGrid() {
    auto area = getLocalBounds().reduced(1);
    area.removeFromBottom(kFooterHeight);
    const int columns = static_cast<int>(state_.columns.size()), rows = static_cast<int>(state_.rows.size());
    const int contentHeight = kHeaderHeight + rows * kRowHeight;

    // The role names' column: wide enough for the longest name, within limits, and never more than a third of the grid.
    float widest = widthOf(headFont(), kCornerTitle);
    for (const auto& row : state_.rows) widest = std::max(widest, widthOf(nameFont(), row.name) + kBarWidth + kBarGap);
    name_width_ = std::min({std::max(kMinNameWidth, ceilToInt(widest) + 2 * kCellPadX), kMaxNameWidth, std::max(0, area.getWidth() / 3)});
    const auto namesArea = area.removeFromLeft(name_width_);

    // The columns share the width, each 72 to 140 px; when 72 each doesn't fit, they scroll sideways.
    const int bar = viewport_->getScrollBarThickness();
    bool down = contentHeight > area.getHeight();
    int available = std::max(0, area.getWidth() - (down ? bar : 0));
    const bool across = columns * kMinColumnWidth > available;
    if (across && !down && contentHeight > area.getHeight() - bar) {
        down = true;
        available = std::max(0, area.getWidth() - bar);
    }
    column_width_ = across || columns == 0 ? kMinColumnWidth : juce::jlimit(kMinColumnWidth, kMaxColumnWidth, available / columns);
    viewport_->setBounds(area);
    body_->setSize(across ? columns * kMinColumnWidth : std::max(available, columns * column_width_), contentHeight);

    // As tall as what the outputs show, so both reach the same last row.
    names_viewport_->setBounds(namesArea.withHeight(viewport_->getViewHeight()));
    names_->setSize(name_width_, contentHeight);
    names_viewport_->setViewPosition(0, viewport_->getViewPositionY());
}

void RoutingGrid::paint(juce::Graphics& g) {
    theme::paintPanel(g, getLocalBounds().toFloat());

    const auto centred = juce::Justification::centredLeft;
    g.setFont(linkFont());
    g.setColour(theme::mint);
    g.drawText(kAddRole, add_role_, centred, false);
    g.drawText(kAddOutput, add_output_, centred, false);
    if (message_.isNotEmpty()) {
        g.setColour(theme::caution);
        g.setFont(smallFont());
        g.drawText(shorten(message_, smallFont(), static_cast<float>(hint_.getWidth())), hint_, centred, false);
        return;
    }
    const auto hintArea = hint_.withRight(one_per_role_.getX());
    g.setColour(theme::dim);
    g.setFont(smallFont());
    g.drawText(shorten(kHint, smallFont(), static_cast<float>(hintArea.getWidth())), hintArea, centred, false);
    g.setColour(theme::mint);
    g.setFont(linkFont());
    g.drawText(shorten(kOnePerRole, linkFont(), static_cast<float>(one_per_role_.getWidth())), one_per_role_, centred, false);
}

RoutingGrid::Link RoutingGrid::linkAt(juce::Point<int> p) const {
    if (add_role_.contains(p)) return Link::AddRole;
    if (add_output_.contains(p)) return Link::AddOutput;
    if (message_.isEmpty() && one_per_role_.contains(p)) return Link::OnePerRole;
    return Link::None;
}

void RoutingGrid::mouseMove(const juce::MouseEvent& e) {
    setMouseCursor(linkAt(e.getPosition()) != Link::None && editable() ? juce::MouseCursor::PointingHandCursor
                                                                        : juce::MouseCursor::NormalCursor);
}

void RoutingGrid::mouseExit(const juce::MouseEvent&) { setMouseCursor(juce::MouseCursor::NormalCursor); }

void RoutingGrid::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) return;
    switch (linkAt(e.getPosition())) {
    case Link::AddRole: askAddRole(); break;
    case Link::AddOutput: askAddOutput(); break;
    case Link::OnePerRole: askOneOutputPerRole(); break;
    case Link::None: break;
    }
}

// ---- Changes -----------------------------------------------------------------------------------------------------------

bool RoutingGrid::run(const juce::String& command, const juce::var& params, const juce::String& coalesceKey) {
    if (!editable()) return false;
    const auto result = session_.commands().run(command, params, coalesceKey);
    say(result.message);                                          // a refusal, or what was done besides; "" clears it
    refresh(true);
    return result.ok;
}

void RoutingGrid::say(const juce::String& message) {
    if (message == message_) {
        if (message.isNotEmpty()) startTimer(kMessageMs);
        return;
    }
    message_ = message;
    if (message_.isNotEmpty()) startTimer(kMessageMs);
    else stopTimer();
    repaint(footer_);
}

void RoutingGrid::timerCallback() {
    stopTimer();
    message_.clear();
    repaint(footer_);
}

const model::OutputDoc* RoutingGrid::output(const juce::String& outputId) const {
    if (const auto* rig = session_.model().rig(session_.rigId()))
        for (const auto& out : rig->outputs)
            if (out.id == outputId) return &out;
    return nullptr;
}

std::optional<float> RoutingGrid::sentLevel(const juce::String& outputId, const juce::String& roleId) const {
    if (const auto* out = output(outputId))
        if (const auto sent = out->mix.find(roleId); sent != out->mix.end()) return sent->second;
    return std::nullopt;
}

void RoutingGrid::setLevel(const juce::String& outputId, const juce::String& roleId, std::optional<float> db, const juce::String& key) {
    run("mix.setLevel", jsonObject({{"rigId", session_.rigId()}, {"outputId", outputId}, {"roleId", roleId}, {"db", db ? juce::var(*db) : juce::var()}}),
        key);
}

void RoutingGrid::clickCell(int row, int column) {
    if (!editable() || !juce::isPositiveAndBelow(row, static_cast<int>(state_.rows.size()))
        || !juce::isPositiveAndBelow(column, static_cast<int>(state_.columns.size())))
        return;
    if (state_.rows[static_cast<std::size_t>(row)].heading) return;
    const auto& cell = state_.rows[static_cast<std::size_t>(row)].cells[static_cast<std::size_t>(column)];
    if (!cell.allowed) {                                          // never offered: the command would refuse it too
        say(cell.whyNot);
        return;
    }
    const auto outputId = state_.columns[static_cast<std::size_t>(column)].outputId;
    const auto roleId = state_.rows[static_cast<std::size_t>(row)].roleId;
    setLevel(outputId, roleId, sentLevel(outputId, roleId) ? std::nullopt : std::optional<float>(0.0f), {});
}

void RoutingGrid::setOutputChannels(const juce::String& outputId, int firstChannel, bool stereo) {
    run("output.set",
        jsonObject({{"rigId", session_.rigId()}, {"outputId", outputId}, {"firstChannel", firstChannel}, {"stereo", stereo}}));
}

void RoutingGrid::setOutputLabel(const juce::String& outputId, model::OutputLabel label) {
    run("output.set", jsonObject({{"rigId", session_.rigId()}, {"outputId", outputId}, {"label", labelKey(label)}}));
}

// Each part in stereo from output 1/2 on, then the click in mono after them, each an in-ear output with only its own role
// in its mix, but for the click's, which carries the cues too: they never get an output of their own, and never none. One
// key for every command, so one undo takes it all back. Refused before anything changes when the rig can't have that many
// outputs; should a command still refuse, what was done is undone, so the rig is never left half-replaced.
void RoutingGrid::oneOutputPerRole() {
    const auto* rig = session_.model().rig(session_.rigId());
    if (!editable() || rig == nullptr) return;
    const auto rigId = rig->id;
    std::vector<juce::String> old;
    for (const auto& out : rig->outputs) old.push_back(out.id);
    std::vector<model::Role> roles;
    for (const bool parts : {true, false})
        for (const auto& role : session_.model().band().roles)
            if (role.kind == (parts ? model::RoleKind::Part : model::RoleKind::Click)) roles.push_back(role);
    juce::StringArray cueRoles;                                   // copied: each command builds the documents again
    for (const auto& role : session_.model().band().roles)
        if (role.kind == model::RoleKind::Cues) cueRoles.add(role.id);
    if (roles.size() > static_cast<std::size_t>(engine::kMaxBuses)) {
        say("One output per role needs " + juce::String(static_cast<int>(roles.size())) + " outputs, and a rig can have up to "
            + juce::String(engine::kMaxBuses) + ".");
        return;
    }

    const auto key = juce::Uuid().toString();
    auto& commands = session_.commands();
    bool changed = false;
    const auto step = [&](const juce::String& name, const juce::var& params) {
        const auto result = commands.run(name, params, key);
        changed = changed || result.ok;
        return result;
    };
    const auto refused = [&] {
        for (const auto& id : old)
            if (const auto r = step("output.remove", jsonObject({{"rigId", rigId}, {"outputId", id}})); !r.ok) return r.message;
        int channel = 1;
        for (const auto& role : roles) {
            const bool stereo = role.kind == model::RoleKind::Part;
            const auto added = step("output.add", jsonObject({{"rigId", rigId}, {"name", role.name}, {"firstChannel", channel},
                                                          {"stereo", stereo}, {"label", "monitor"}}));
            if (!added.ok) return added.message;
            if (const auto r = step("mix.setLevel", jsonObject({{"rigId", rigId}, {"outputId", added.value}, {"roleId", role.id}, {"db", 0.0f}}));
                !r.ok)
                return r.message;
            if (role.kind == model::RoleKind::Click)
                for (const auto& cues : cueRoles)
                    if (const auto r = step("mix.setLevel", jsonObject({{"rigId", rigId}, {"outputId", added.value}, {"roleId", cues},
                                                                        {"db", 0.0f}}));
                        !r.ok)
                        return r.message;
            channel += stereo ? 2 : 1;
        }
        return juce::String();
    }();
    if (refused.isNotEmpty() && changed) commands.undo();        // every step shares the key: one undo is all of them
    say(refused);
    refresh(true);
}

}  // namespace sqlive::ui
