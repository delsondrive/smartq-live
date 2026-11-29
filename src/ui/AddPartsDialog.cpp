#include "ui/AddPartsDialog.h"

#include <algorithm>
#include <initializer_list>
#include <utility>

#include "engine/PreparedSong.h"
#include "ui/Format.h"
#include "ui/Helpers.h"
#include "ui/NewSongDialog.h"
#include "ui/Theme.h"

namespace sqlive::ui {

namespace {

const juce::String kEmDash = juce::String::fromUTF8("\xe2\x80\x94");       // —
const juce::String kOpenQuote = juce::String::fromUTF8("\xe2\x80\x9c");    // “
const juce::String kCloseQuote = juce::String::fromUTF8("\xe2\x80\x9d");   // ”
const juce::String kChooseRole = "Choose a role";

// The mockup's CSS: .dialog (820 px, 12 px corners), .head (16 px above, 17 px bold), .sub (12 px below), th (7 px above
// and below, 10 px either side), td (8 px), .name, .dd, .tog and .foot (12 px above and below, 18 px either side).
constexpr float kRadius = 12.0f;
constexpr int kPadX = 18, kTitleTop = 16, kTitleHeight = 24, kSubHeight = 20, kSubBottom = 12;
constexpr int kHeaderHeight = kTitleTop + kTitleHeight + kSubHeight + kSubBottom;
constexpr int kTableInset = 8, kCellPad = 10, kHeadHeight = 29, kRowHeight = 40, kNoteHeight = 26, kFieldHeight = 26;
constexpr int kAddColumn = 64, kLengthColumn = 76, kRoleColumn = 184, kPartColumn = 196;
constexpr int kSwitchWidth = 34, kSwitchHeight = 18;
constexpr int kFooterPadY = 12, kButtonHeight = 30, kLineHeight = 20, kFooterGap = 10, kProgressHeight = 8;

juce::Font titleFont() { return theme::font(17.0f, true); }
juce::Font bodyFont() { return theme::font(theme::sizeBody); }
juce::Font smallFont() { return theme::font(theme::sizeSmall); }
juce::Font headFont() { return theme::tracked(theme::font(theme::sizeCaption, true), 0.8f); }

const model::Role* partRole(const model::BandDoc& band, const juce::String& roleId) {
    if (roleId.isEmpty()) return nullptr;
    for (const auto& r : band.roles)
        if (r.id == roleId && r.kind == model::RoleKind::Part) return &r;
    return nullptr;
}

juce::String addWords(int n) {
    if (n == 0) return "Add parts";
    return "Add " + juce::String(n) + (n == 1 ? " part" : " parts");
}

// The table's columns across a width: FILE, PART, ROLE, LENGTH and ADD, each from its x to the next one's.
struct Columns {
    int file = 0, part = 0, role = 0, length = 0, add = 0, end = 0;
};

Columns columnsFor(int width) {
    Columns c;
    c.end = width;
    c.add = std::max(0, c.end - kAddColumn);
    c.length = std::max(0, c.add - kLengthColumn);
    c.role = std::max(0, c.length - kRoleColumn);
    c.part = std::max(0, c.role - kPartColumn);
    return c;
}

int rowHeight(const AddPartsState::Row& row) { return kRowHeight + (row.note.isNotEmpty() ? kNoteHeight : 0); }

// A body that scrolls in its viewport: as wide as the viewport leaves it, and at least as tall.
void fit(juce::Viewport& view, juce::Component& body, int idealHeight) {
    const bool scrolls = idealHeight > view.getHeight();
    const int w = std::max(0, view.getWidth() - (scrolls ? view.getScrollBarThickness() : 0));
    body.setSize(w, std::max(idealHeight, view.getHeight()));
}

}  // namespace

// ---- State -------------------------------------------------------------------------------------------------------------

AddPartsState makeAddPartsState(const model::ImportPlan& plan, const app::Session& session, const juce::String& songId,
                                const juce::String& midiNote) {
    AddPartsState state;
    state.midiNote = midiNote;
    const auto& band = session.model().band();
    const auto* song = session.model().song(songId);
    state.title = "Add parts to " + kOpenQuote + (song != nullptr ? song->title : juce::String()) + kCloseQuote;

    model::SongDoc after = song != nullptr ? *song : model::SongDoc{};   // the song with its new parts, for its memory
    int needing = 0;
    juce::String firstNeeding;
    for (const auto& f : plan.files) {
        AddPartsState::Row row;
        row.file = f.file.getFileName();
        row.name = f.partName;
        row.hasProblem = f.problem.isNotEmpty();
        row.leftOut = f.leaveOut || row.hasProblem;
        row.length = row.hasProblem ? kEmDash : formatTime(f.seconds);
        const auto* role = partRole(band, f.roleId);
        row.needsRole = !row.leftOut && role == nullptr;
        if (row.leftOut) {
            row.role = kEmDash;
        } else if (row.needsRole) {
            row.role = kChooseRole;
            if (needing++ == 0) firstNeeding = row.name.trim().isNotEmpty() ? row.name.trim() : row.file;
        } else {
            row.role = role->name;
        }
        if (row.hasProblem)
            row.note = f.problem;
        else if (row.leftOut && model::looksLikeAClick(f.file.getFileNameWithoutExtension()))
            row.note = row.file + " looks like a click: left out, since the app makes its own. Switch it on to add it anyway.";
        if (!row.leftOut) {
            ++state.adding;
            model::PartDoc part;
            part.channels = f.channels;
            after.parts.push_back(part);
            after.lengthSeconds = std::max(after.lengthSeconds, f.seconds);
        }
        state.rows.push_back(row);
    }

    if (needing == 1) state.waiting = firstNeeding + " needs a role.";
    else if (needing > 1) state.waiting = juce::String(needing) + " files need a role.";
    else if (state.adding == 0) state.waiting = "Nothing to add yet.";

    if (song != nullptr && static_cast<int>(song->parts.size()) + state.adding > engine::kMaxParts)
        state.refused = "A song can have up to " + juce::String(engine::kMaxParts) + " parts.";
    if (song != nullptr && state.adding > 0) state.tooBig = tooBigWarning(after, session);
    state.canAdd = song != nullptr && needing == 0 && state.adding > 0 && state.refused.isEmpty();
    return state;
}

// ---- The conversion ----------------------------------------------------------------------------------------------------

// Converts copies of the plan into the song's audio/ folder. It touches only files: never the model, the band folder or the
// UI. It tells the dialog through its atomics and its AsyncUpdater.
class AddPartsDialog::Converter : public juce::Thread {
public:
    Converter(AddPartsDialog& dialog, model::ImportPlan plan, juce::File songFolder, double bandRate)
        : juce::Thread("Smart Q Live add parts"), dialog_(dialog), plan_(std::move(plan)), folder_(std::move(songFolder)),
          rate_(bandRate) {}

    model::ConvertedParts result;                                 // read only once the thread has ended

    void run() override {
        result = model::convertPartFiles(plan_, folder_, rate_, [this](double progress) {
            dialog_.progress_ = progress;
            dialog_.triggerAsyncUpdate();
            return !threadShouldExit();
        });
        dialog_.done_ = true;
        dialog_.triggerAsyncUpdate();
    }

private:
    AddPartsDialog& dialog_;
    const model::ImportPlan plan_;
    const juce::File folder_;
    const double rate_;
};

// ---- The table's rows --------------------------------------------------------------------------------------------------

class AddPartsDialog::RowsBody : public juce::Component {
public:
    explicit RowsBody(AddPartsDialog& dialog) : dialog_(dialog) {}

    int idealHeight() const {
        int h = 0;
        for (const auto& row : dialog_.state_.rows) h += rowHeight(row);
        return h;
    }
    Columns columns() const { return columnsFor(getWidth()); }

    void update() {
        const auto& rows = dialog_.state_.rows;
        const bool busy = dialog_.adding();
        roleNames_.clear();
        roleIds_.clear();
        for (const auto& r : dialog_.session_.model().band().roles)
            if (r.kind == model::RoleKind::Part) {
                roleNames_.add(r.name);
                roleIds_.add(r.id);
            }

        while (widgets_.size() > rows.size()) widgets_.pop_back();
        while (widgets_.size() < rows.size()) {
            const int index = static_cast<int>(widgets_.size());
            RowWidgets w;
            w.name = std::make_unique<juce::TextEditor>();
            w.name->setFont(bodyFont());
            w.name->setIndents(8, 0);
            w.name->setJustification(juce::Justification::centredLeft);
            w.name->setEscapeAndReturnKeysConsumed(false);        // Esc reaches the dialog, which cancels
            w.name->onTextChange = [this, index] { dialog_.setName(index, widgets_[static_cast<std::size_t>(index)].name->getText()); };
            w.role = std::make_unique<Choice>();
            w.role->setPlaceholder(kChooseRole);
            w.role->onChange = [this, index](int item) {
                if (juce::isPositiveAndBelow(item, roleIds_.size())) dialog_.setRole(index, roleIds_[item]);
            };
            w.add = std::make_unique<Switch>();
            w.add->onChange = [this, index](bool on) { dialog_.setLeftOut(index, !on); };
            addAndMakeVisible(*w.name);
            addChildComponent(*w.role);
            addAndMakeVisible(*w.add);
            widgets_.push_back(std::move(w));
        }
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto& row = rows[i];
            auto& w = widgets_[i];
            if (w.name->getText() != row.name) w.name->setText(row.name, juce::dontSendNotification);
            w.name->setReadOnly(busy);
            w.name->setAlpha(row.leftOut ? 0.5f : 1.0f);
            w.role->setItems(roleNames_, row.needsRole ? -1 : roleNames_.indexOf(row.role));
            w.role->setNeedsAttention(row.needsRole);
            w.role->setEnabled(!busy);
            w.role->setVisible(!row.leftOut);
            w.add->setOn(!row.leftOut);
            w.add->setEnabled(!row.hasProblem && !busy);
        }
        resized();
        repaint();
    }

    void resized() override {
        const auto c = columns();
        int y = 0;
        const auto& rows = dialog_.state_.rows;
        for (std::size_t i = 0; i < widgets_.size() && i < rows.size(); ++i) {
            auto& w = widgets_[i];
            const int fieldY = y + (kRowHeight - kFieldHeight) / 2;
            w.name->setBounds(c.part + kCellPad, fieldY, std::max(0, c.role - c.part - 2 * kCellPad), kFieldHeight);
            w.role->setBounds(c.role + kCellPad, fieldY, std::max(0, c.length - c.role - 2 * kCellPad), kFieldHeight);
            w.add->setBounds(c.add + kCellPad, y + (kRowHeight - kSwitchHeight) / 2,
                             std::min(kSwitchWidth, std::max(0, c.end - c.add - 2 * kCellPad)), kSwitchHeight);
            y += rowHeight(rows[i]);
        }
    }

    void paint(juce::Graphics& g) override {
        const auto c = columns();
        const auto& rows = dialog_.state_.rows;
        int y = 0;
        for (const auto& row : rows) {
            const auto cell = [&](int from, int to) {
                return juce::Rectangle<int>(from + kCellPad, y, std::max(0, to - from - 2 * kCellPad), kRowHeight).toFloat();
            };
            const float alpha = row.leftOut ? 0.5f : 1.0f;        // tr.out td

            g.setColour(theme::dim.withMultipliedAlpha(alpha));  // td.fn
            g.setFont(smallFont());
            const auto fileArea = cell(c.file, c.part);
            g.drawText(shorten(row.file, smallFont(), fileArea.getWidth()), fileArea, juce::Justification::centredLeft, false);

            g.setColour(theme::mid.withMultipliedAlpha(alpha));
            g.setFont(bodyFont());
            if (row.leftOut) g.drawText(row.role, cell(c.role, c.length), juce::Justification::centredLeft, false);
            const auto lengthArea = cell(c.length, c.add);
            g.drawText(shorten(row.length, bodyFont(), lengthArea.getWidth()), lengthArea, juce::Justification::centredLeft, false);

            if (row.note.isNotEmpty()) {
                g.setColour(theme::rowLine);
                g.fillRect(0, y + kRowHeight - 1, getWidth(), 1);
                const auto note = juce::Rectangle<int>(c.file + kCellPad, y + kRowHeight, std::max(0, c.end - 2 * kCellPad), kNoteHeight - 4).toFloat();
                g.setColour(row.hasProblem ? theme::danger : theme::dim);
                g.setFont(smallFont());
                g.drawText(shorten(row.note, smallFont(), note.getWidth()), note, juce::Justification::centredLeft, false);
            }
            y += rowHeight(row);
            g.setColour(theme::rowLine);
            g.fillRect(0, y - 1, getWidth(), 1);
        }
    }

private:
    struct RowWidgets {
        std::unique_ptr<juce::TextEditor> name;
        std::unique_ptr<Choice> role;
        std::unique_ptr<Switch> add;
    };

    AddPartsDialog& dialog_;
    juce::StringArray roleNames_, roleIds_;
    std::vector<RowWidgets> widgets_;
};

// ---- The dialog --------------------------------------------------------------------------------------------------------

AddPartsDialog::AddPartsDialog(app::Session& session, juce::String songId, juce::Array<juce::File> files)
    : session_(session), songId_(std::move(songId)), rows_(std::make_unique<RowsBody>(*this)) {
    setWantsKeyboardFocus(true);

    rowsView_.setViewedComponent(rows_.get(), false);
    rowsView_.setScrollBarsShown(true, false);
    rowsView_.setScrollBarThickness(10);

    cancel_.onClick = [this] { cancel(); };
    add_.onClick = [this] { add(); };

    for (juce::Component* child : std::initializer_list<juce::Component*>{&rowsView_, &cancel_, &add_}) addAndMakeVisible(child);

    session_.changes().addChangeListener(this);
    addFiles(files);
    refresh();
}

AddPartsDialog::~AddPartsDialog() {
    session_.changes().removeChangeListener(this);
    stopConverting();
}

void AddPartsDialog::setName(int row, const juce::String& name) {
    if (adding() || !juce::isPositiveAndBelow(row, static_cast<int>(plan_.files.size()))) return;
    plan_.files[static_cast<std::size_t>(row)].partName = name;
    refresh();
}

void AddPartsDialog::setRole(int row, const juce::String& roleId) {
    if (adding() || !juce::isPositiveAndBelow(row, static_cast<int>(plan_.files.size()))) return;
    auto& file = plan_.files[static_cast<std::size_t>(row)];
    if (file.problem.isNotEmpty()) return;                        // a file that can't be read is always left out
    file.roleId = roleId;
    file.leaveOut = false;
    refresh();
}

void AddPartsDialog::setLeftOut(int row, bool leftOut) {
    if (adding() || !juce::isPositiveAndBelow(row, static_cast<int>(plan_.files.size()))) return;
    auto& file = plan_.files[static_cast<std::size_t>(row)];
    if (file.problem.isNotEmpty()) return;
    file.leaveOut = leftOut;
    refresh();
}

void AddPartsDialog::addFiles(const juce::Array<juce::File>& files) {
    if (adding()) return;
    for (const auto& f : files) dropped_.addIfNotAlreadyThere(f);
    juce::String note;
    auto next = model::inspectPartFiles(dropped_, session_.model().band(), note);
    // The answers already given for a file stay: its part's name, its role, and whether it is left out.
    for (auto& f : next.files)
        for (const auto& old : plan_.files)
            if (old.file == f.file && f.problem.isEmpty() && old.problem.isEmpty()) {
                f.partName = old.partName;
                f.roleId = old.roleId;
                f.leaveOut = old.leaveOut;
            }
    plan_ = std::move(next);
    midiNote_ = note;
    problem_.clear();
    refresh();
}

void AddPartsDialog::add() {
    if (adding() || !state_.canAdd || session_.mode() != app::Mode::Edit) return;
    const auto folder = session_.folder().songFolder(songId_);
    if (folder == juce::File()) {
        problem_ = "Couldn't find this song's folder.";
        refresh();
        return;
    }
    auto plan = plan_;                                            // the thread works on copies
    for (auto& f : plan.files) {
        f.partName = f.partName.trim();
        if (f.partName.isEmpty()) f.partName = f.file.getFileNameWithoutExtension();
    }
    problem_.clear();
    done_ = false;
    progress_ = 0.0;
    shownProgress_ = 0.0;
    worker_ = std::make_unique<Converter>(*this, std::move(plan), folder, session_.model().band().sampleRate);
    worker_->startThread();
    refresh();
}

void AddPartsDialog::cancel() {
    stopConverting();
    refresh();
    if (onCancelled) onCancelled();
}

void AddPartsDialog::stopConverting() {
    if (worker_ == nullptr) return;
    worker_->signalThreadShouldExit();
    worker_->waitForThreadToExit(-1);                             // a cancelled conversion stops within a block
    const auto converted = std::move(worker_->result);
    worker_.reset();
    cancelPendingUpdate();
    // A conversion stopped or failed has deleted what it wrote; one that finished just before it was stopped has not.
    for (const auto& f : converted.written) f.deleteFile();
}

void AddPartsDialog::handleAsyncUpdate() {
    if (worker_ == nullptr) return;
    if (done_) {
        finish();
        return;
    }
    shownProgress_ = progress_;
    repaint(footer_);
}

void AddPartsDialog::finish() {
    worker_->waitForThreadToExit(-1);                             // it has set done_ and is returning
    const auto converted = std::move(worker_->result);
    worker_.reset();
    if (converted.result.failed()) {                              // it deleted what it wrote
        problem_ = converted.result.getErrorMessage();
        refresh();
        return;
    }
    // Refused (Show mode now, the song gone, past 128 parts): undone, and the files deleted.
    const auto committed = model::commitAddedParts(converted, songId_, session_.commands());
    if (committed.failed()) {
        problem_ = committed.getErrorMessage();
        refresh();
        return;
    }
    refresh();
    if (onAdded) onAdded(static_cast<int>(converted.parts.size()));   // last: it may close the dialog
}

void AddPartsDialog::changeListenerCallback(juce::ChangeBroadcaster*) { refresh(false); }

void AddPartsDialog::refresh(bool force) {
    auto next = makeAddPartsState(plan_, session_, songId_, midiNote_);
    const bool busy = adding();
    const bool canPress = next.canAdd && !busy && session_.mode() == app::Mode::Edit;
    // The session's changes come 30 times a second while a song plays: only what changes what it shows goes further.
    if (!force && next == state_ && canPress == add_.isEnabled()) return;
    state_ = std::move(next);
    add_.setButtonText(addWords(state_.adding));
    add_.setEnabled(canPress);
    add_.setVisible(!busy);
    rows_->update();
    if (idealHeight() != laidOutHeight_) {                        // its parent (the veil) sizes it from idealHeight()
        laidOutHeight_ = idealHeight();
        if (auto* parent = getParentComponent()) parent->resized();
    }
    resized();
    repaint();
}

int AddPartsDialog::footerHeight() const {
    int lines = 0;
    for (const auto* text : {&problem_, &state_.refused, &state_.tooBig, &state_.midiNote}) lines += text->isNotEmpty() ? 1 : 0;
    return 2 * kFooterPadY + kButtonHeight + lines * kLineHeight;
}

int AddPartsDialog::idealHeight() const {
    return kHeaderHeight + kHeadHeight + std::max(kRowHeight, rows_->idealHeight()) + footerHeight();
}

void AddPartsDialog::resized() {
    auto area = getLocalBounds();
    head_ = area.removeFromTop(kHeaderHeight);

    // The footer: its messages above a row of what is still to answer (or the progress bar), Cancel and Add N parts.
    footer_ = area.removeFromBottom(footerHeight());
    auto foot = footer_.reduced(kPadX, kFooterPadY);
    lines_ = foot.removeFromTop(std::max(0, foot.getHeight() - kButtonHeight));
    auto buttons = foot;
    add_.setBounds(buttons.removeFromRight(adding() ? 0 : std::min(add_.idealWidth(), buttons.getWidth())));
    if (!adding()) buttons.removeFromRight(kFooterGap);
    cancel_.setBounds(buttons.removeFromRight(std::min(cancel_.idealWidth(), buttons.getWidth())));
    buttons.removeFromRight(kFooterGap);
    if (adding()) {
        progressBar_ = buttons.withSizeKeepingCentre(buttons.getWidth(), kProgressHeight);
        waiting_ = {};
    } else {
        progressBar_ = {};
        waiting_ = buttons;
    }

    // The table: its head, then the rows (scrolling when the dialog is too short for them).
    table_ = area.reduced(kTableInset, 0);
    rowsView_.setBounds(table_.withTrimmedTop(kHeadHeight));
    fit(rowsView_, *rows_, rows_->idealHeight());
}

void AddPartsDialog::paint(juce::Graphics& g) {
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(theme::popup);
    g.fillRoundedRectangle(bounds, kRadius);
    g.setColour(theme::hairline);
    g.drawRoundedRectangle(bounds.reduced(0.5f), kRadius, 1.0f);
    g.fillRect(1, footer_.getY(), getWidth() - 2, 1);
    if (filesOver_) {                                             // files held over it: they will be added to the table
        g.setColour(theme::mint.withAlpha(0.8f));
        g.drawRoundedRectangle(bounds.reduced(1.0f), kRadius, 2.0f);
    }

    // The head and the line under it.
    {
        auto head = head_.reduced(kPadX, 0);
        head.removeFromTop(kTitleTop);
        g.setColour(theme::text);
        g.setFont(titleFont());
        const auto title = head.removeFromTop(kTitleHeight).toFloat();
        g.drawText(shorten(state_.title, titleFont(), title.getWidth()), title, juce::Justification::centredLeft, false);
        g.setColour(theme::dim);
        g.setFont(bodyFont());
        const auto sub = head.removeFromTop(kSubHeight).toFloat();
        g.drawText(shorten("Each file becomes a part that starts with the song, like its other parts.", bodyFont(), sub.getWidth()),
                   sub, juce::Justification::centredLeft, false);
    }

    // The table's head.
    {
        const auto c = rows_->columns();
        const int x0 = rowsView_.getX(), headY = table_.getY();
        g.setColour(theme::dim);
        g.setFont(headFont());
        const auto column = [&](const juce::String& text, int from, int to) {
            g.drawText(text, x0 + from + kCellPad, headY, std::max(0, to - from - 2 * kCellPad), kHeadHeight - 1,
                       juce::Justification::centredLeft, true);
        };
        column("FILE", c.file, c.part);
        column("PART", c.part, c.role);
        column("ROLE", c.role, c.length);
        column("LENGTH", c.length, c.add);
        column("ADD", c.add, c.end);
        g.setColour(theme::hairline);
        g.fillRect(table_.getX(), headY + kHeadHeight - 1, table_.getWidth(), 1);
    }

    // The footer's messages.
    {
        auto lines = lines_.toFloat();
        const auto line = [&](const juce::String& text, juce::Colour colour) {
            if (text.isEmpty()) return;
            g.setColour(colour);
            g.setFont(smallFont());
            const auto area = lines.removeFromTop(static_cast<float>(kLineHeight));
            g.drawText(shorten(text, smallFont(), area.getWidth()), area, juce::Justification::centredLeft, false);
        };
        line(problem_, theme::danger);
        line(state_.refused, theme::danger);
        line(state_.tooBig, theme::caution);
        line(state_.midiNote, theme::dim);
    }

    if (adding()) {                                               // the progress bar
        const auto bar = progressBar_.toFloat();
        g.setColour(theme::field);
        g.fillRoundedRectangle(bar, bar.getHeight() / 2.0f);
        g.setColour(theme::mint);
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * static_cast<float>(juce::jlimit(0.0, 1.0, shownProgress_))),
                               bar.getHeight() / 2.0f);
        return;
    }

    // .foot .grow: what is still to answer, in caution, or what Undo does.
    const auto area = waiting_.toFloat();
    const bool waiting = state_.waiting.isNotEmpty();
    const auto words = waiting ? state_.waiting : juce::String("Undo takes the new parts back.");
    g.setColour(waiting ? theme::caution : theme::dim);
    g.setFont(smallFont());
    g.drawText(shorten(words, smallFont(), area.getWidth()), area, juce::Justification::centredLeft, false);
}

bool AddPartsDialog::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey) {
        cancel();
        return true;
    }
    return false;
}

bool AddPartsDialog::isInterestedInFileDrag(const juce::StringArray& files) {
    return !adding() && !files.isEmpty() && session_.mode() == app::Mode::Edit;
}

void AddPartsDialog::fileDragEnter(const juce::StringArray&, int, int) {
    filesOver_ = true;
    repaint();
}

void AddPartsDialog::fileDragExit(const juce::StringArray&) {
    filesOver_ = false;
    repaint();
}

void AddPartsDialog::filesDropped(const juce::StringArray& files, int, int) {
    filesOver_ = false;
    juce::Array<juce::File> dropped;
    for (const auto& path : files) dropped.add(juce::File(path));
    addFiles(dropped);
    repaint();
}

}  // namespace sqlive::ui
