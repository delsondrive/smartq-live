// The Song editor's parts: replacing a part's audio, removing a part and adding parts (the song-parts mockup), files
// dropped on the tracks, the status line that says what was done, and the "NEW AUDIO" label. SongEditorPage's, kept apart
// from its layout and its gestures.

#include <utility>

#include "model/JsonObject.h"
#include "model/SongImport.h"
#include "ui/AddPartsDialog.h"
#include "ui/Helpers.h"
#include "ui/PartLanes.h"
#include "ui/ReplaceAudioDialog.h"
#include "ui/SongEditorPage.h"
#include "ui/Veil.h"

namespace sqlive::ui {

namespace {

const juce::String kAudioFiles = "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.opus";
const juce::String kLonger = "It's ";                             // how the Replacing window's sentence says the song grew

const model::PartDoc* findPart(const app::Session& session, const juce::String& songId, const juce::String& partId) {
    const auto* song = session.model().song(songId);
    if (song == nullptr) return nullptr;
    for (const auto& part : song->parts)
        if (part.id == partId) return &part;
    return nullptr;
}

}  // namespace

void SongEditorPage::openPartsWindow(std::unique_ptr<juce::Component> dialog, int width, std::function<int()> height) {
    partsWindow_ = std::make_unique<Veil>(std::move(dialog), width, std::move(height));
    auto* host = getParentComponent();                            // the app shell, so the veil covers the top bar too
    partsWindow_->coverAndFollow(host != nullptr ? *host : *this);
}

// Asked from inside the dialog's own callbacks: hidden at once, deleted once that call has returned.
void SongEditorPage::closePartsWindow() {
    if (partsWindow_ == nullptr) return;
    closedWindow_ = std::move(partsWindow_);
    closedWindow_->setVisible(false);
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<SongEditorPage>(this)] {
        if (safe != nullptr) safe->closedWindow_.reset();
    });
    if (isShowing()) grabKeyboardFocus();
}

void SongEditorPage::replaceAudio(const juce::String& partId, const juce::File& file) {
    if (!editable() || partsWindow_ != nullptr || findPart(session_, songId_, partId) == nullptr) return;
    auto dialog = std::make_unique<ReplaceAudioDialog>(session_, songId_, partId, file);
    const auto safe = juce::Component::SafePointer<SongEditorPage>(this);
    dialog->onDone = [safe, songId = songId_, partId](bool ok, juce::String sentence) {
        if (safe == nullptr) return;
        safe->closePartsWindow();
        if (ok && songId == safe->songId_)
            if (const auto* part = findPart(safe->session_, songId, partId)) {
                const auto longer = sentence.fromFirstOccurrenceOf(" " + kLonger, false, false);
                safe->newAudio_[partId] = {part->file, longer.isNotEmpty() ? kLonger + longer : juce::String()};
            }
        safe->setStatus(sentence, ok, ok);
        safe->refresh(true);
    };
    dialog->onCancelled = [safe] {
        if (safe != nullptr) safe->closePartsWindow();
    };
    openPartsWindow(std::move(dialog), ReplaceAudioDialog::width, [] { return ReplaceAudioDialog::height; });
}

void SongEditorPage::chooseReplacement(const juce::String& partId) {
    const auto* part = findPart(session_, songId_, partId);
    if (!editable() || part == nullptr || partsWindow_ != nullptr) return;
    chooser_ = std::make_unique<juce::FileChooser>("Replace " + part->name + "'s audio", juce::File(), kAudioFiles);
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<SongEditorPage>(this), partId](const juce::FileChooser& chooser) {
                              if (safe != nullptr && chooser.getResult() != juce::File()) safe->replaceAudio(partId, chooser.getResult());
                          });
}

void SongEditorPage::askRemovePart(const juce::String& partId) {
    const auto* part = findPart(session_, songId_, partId);
    if (!editable() || part == nullptr || partsWindow_ != nullptr) return;
    const auto* song = session_.model().song(songId_);
    ask({"Remove " + part->name + " from " + song->title + "?", "Undo brings it back.", "Remove"},
        [safe = juce::Component::SafePointer<SongEditorPage>(this), songId = songId_, partId](bool yes) {
            if (safe != nullptr && yes && songId == safe->songId_)
                safe->run("part.remove", model::jsonObject({{"songId", songId}, {"partId", partId}}));
        });
}

void SongEditorPage::addParts(const juce::Array<juce::File>& files) {
    if (!editable() || partsWindow_ != nullptr || files.isEmpty()) return;
    auto dialog = std::make_unique<AddPartsDialog>(session_, songId_, files);
    auto* d = dialog.get();
    const auto safe = juce::Component::SafePointer<SongEditorPage>(this);
    d->onAdded = [safe](int added) {
        if (safe == nullptr) return;
        safe->closePartsWindow();
        safe->setStatus("Added " + juce::String(added) + (added == 1 ? " part." : " parts."), true, true);
        safe->refresh(true);
    };
    d->onCancelled = [safe] {
        if (safe != nullptr) safe->closePartsWindow();
    };
    openPartsWindow(std::move(dialog), AddPartsDialog::width, [d] { return d->idealHeight(); });
}

void SongEditorPage::chooseFilesToAdd() {
    if (!editable() || partsWindow_ != nullptr) return;
    chooser_ = std::make_unique<juce::FileChooser>("Add parts", juce::File(), kAudioFiles);
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [safe = juce::Component::SafePointer<SongEditorPage>(this)](const juce::FileChooser& chooser) {
                              if (safe != nullptr && !chooser.getResults().isEmpty()) safe->addParts(chooser.getResults());
                          });
}

AddPartsDialog* SongEditorPage::addPartsDialog() const {
    return partsWindow_ != nullptr ? dynamic_cast<AddPartsDialog*>(&partsWindow_->content()) : nullptr;
}

// ---- Files dropped on the tracks ---------------------------------------------------------------------------------------

void SongEditorPage::updateAddRow() {
    if (addRow_ == nullptr) return;
    const int before = addRow_->laneHeight();
    addRow_->setShown(editable());
    if (addRow_->laneHeight() != before) timeline_.resized();
}

SongEditorPage::HeldFiles SongEditorPage::held(const juce::StringArray& files) const {
    if (files == heldFiles_) return heldCount_;
    const auto isAudio = [](const juce::File& f) { return !f.getFileName().startsWithChar('.') && model::hasAudioExtension(f); };
    HeldFiles count;
    int alone = 0;
    for (const auto& path : files) {
        if (!juce::File::isAbsolutePath(path)) continue;
        const juce::File f(path);
        if (f.isDirectory()) {                                    // as inspectFiles reads a folder: the files directly in it
            for (const auto& child : f.findChildFiles(juce::File::findFiles, false))
                if (isAudio(child)) ++count.audio;
        } else if (isAudio(f)) {
            ++count.audio;
            ++alone;
            count.single = f;
        }
    }
    if (alone != 1 || count.audio != 1) count.single = juce::File();
    heldFiles_ = files;
    heldCount_ = count;
    return count;
}

PartLane* SongEditorPage::partLaneAt(juce::Point<int> point) const {
    const auto& view = timeline_.viewport();
    const auto shown = getLocalArea(&view, view.getLocalBounds());
    if (!shown.contains(point)) return nullptr;
    for (auto* lane : partLanes_) {
        const auto track = getLocalArea(lane, lane->getLocalBounds()).withLeft(shown.getX());   // its name too
        if (track.contains(point)) return lane;
    }
    return nullptr;
}

SongEditorPage::DropTarget SongEditorPage::dropTargetAt(const juce::StringArray& files, juce::Point<int> point) const {
    if (!editable() || partsWindow_ != nullptr || !timeline_.isVisible() || !timeline_.getBounds().contains(point)) return DropTarget::None;
    const auto count = held(files);
    if (count.audio == 0) return DropTarget::None;
    return count.single != juce::File() && partLaneAt(point) != nullptr ? DropTarget::Replace : DropTarget::Add;
}

bool SongEditorPage::isInterestedInFileDrag(const juce::StringArray& files) {
    return editable() && partsWindow_ == nullptr && held(files).audio > 0;
}

void SongEditorPage::fileDragEnter(const juce::StringArray& files, int x, int y) { showDrop(files, {x, y}); }
void SongEditorPage::fileDragMove(const juce::StringArray& files, int x, int y) { showDrop(files, {x, y}); }
void SongEditorPage::fileDragExit(const juce::StringArray&) { clearDrop(); }

void SongEditorPage::filesDropped(const juce::StringArray& files, int x, int y) {
    const auto target = dropTargetAt(files, {x, y});
    auto* lane = target == DropTarget::Replace ? partLaneAt({x, y}) : nullptr;
    const auto partId = lane != nullptr ? lane->partId() : juce::String();
    const auto single = held(files).single;
    clearDrop();
    if (target == DropTarget::Replace && partId.isNotEmpty()) {
        replaceAudio(partId, single);
    } else if (target == DropTarget::Add) {
        juce::Array<juce::File> dropped;                          // as dropped: the window says what it leaves out, and why
        for (const auto& path : files)
            if (juce::File::isAbsolutePath(path)) dropped.add(juce::File(path));
        addParts(dropped);
    }
}

void SongEditorPage::showDrop(const juce::StringArray& files, juce::Point<int> point) {
    const auto target = dropTargetAt(files, point);
    const auto* over = target == DropTarget::Replace ? partLaneAt(point) : nullptr;
    const auto fileName = held(files).single.getFileName();
    for (auto* lane : partLanes_)
        lane->setDrop(target == DropTarget::None ? PartLane::Drop::None : lane == over ? PartLane::Drop::Replace : PartLane::Drop::Dimmed,
                      fileName);
    if (addRow_ != nullptr) {
        const int before = addRow_->laneHeight();
        addRow_->setRoom(timeline_.viewport().getViewHeight());
        if (target == DropTarget::Add) {
            const int n = held(files).audio;
            addRow_->setWords(true, "Drop to add " + juce::String(n) + (n == 1 ? " part to " : " parts to ") + state_.title,
                              "You choose their roles before anything is added.");
        } else {
            addRow_->setWords(false, {}, target == DropTarget::Replace ? "Or drop it here to add it as a new part." : juce::String());
        }
        if (addRow_->laneHeight() != before) timeline_.resized();
        if (target == DropTarget::Add && dropShown_ != DropTarget::Add) timeline_.scrollToLane(*addRow_);   // the drop zone in sight
    }
    dropShown_ = target;
}

void SongEditorPage::clearDrop() {
    for (auto* lane : partLanes_) lane->setDrop(PartLane::Drop::None);
    if (addRow_ != nullptr) {
        const int before = addRow_->laneHeight();
        addRow_->setWords(false, {}, {});
        if (addRow_->laneHeight() != before) timeline_.resized();
    }
    dropShown_ = DropTarget::None;
}

bool SongEditorPage::newAudioShown(const juce::String& partId) const {
    const auto found = newAudio_.find(partId);
    if (found == newAudio_.end()) return false;
    const auto* part = findPart(session_, songId_, partId);
    return part != nullptr && part->file == found->second.file;   // undone: the old audio, no label
}

// Undo is offered only while the step the message is about is still the last one done: any other change since (on
// another page, to another song or to the band) would make it undo something else.
bool SongEditorPage::statusUndoShown() const {
    const auto& commands = session_.commands();
    return status_.undo && editable() && commands.canUndo() && commands.changeCount() == status_.mark;
}

void SongEditorPage::undoFromStatus() {
    if (!statusUndoShown()) return;
    const auto result = session_.commands().undo();
    if (!result.ok) tellUser(dialog_, *this, result.message);
    setStatus({}, true, false);
    refresh(true);
}

void SongEditorPage::setStatus(const juce::String& words, bool ok, bool undo) {
    const auto* song = session_.model().song(songId_);
    status_ = {};
    if (words.isNotEmpty() && song != nullptr) status_ = {words, songId_, ok, undo, session_.commands().changeCount(), *song};
    repaint(footer_);
}

void SongEditorPage::clearParts() {
    status_ = {};
    newAudio_.clear();
    repaint(footer_);
}

void SongEditorPage::ask(const Question& question, std::function<void(bool yes)> then) {
    if (askHook) {
        askHook(question, std::move(then));
        return;
    }
    dialog_ = juce::AlertWindow::showScopedAsync(juce::MessageBoxOptions()
                                                     .withIconType(juce::MessageBoxIconType::NoIcon)
                                                     .withAssociatedComponent(this)
                                                     .withTitle(question.title)
                                                     .withMessage(question.message)
                                                     .withButton(question.yes)
                                                     .withButton("Cancel"),
                                                 [then = std::move(then)](int answer) { then(answer == 1); });
}

void SongEditorPage::mouseMove(const juce::MouseEvent& e) {
    setMouseCursor(statusUndo_.contains(e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void SongEditorPage::mouseExit(const juce::MouseEvent&) { setMouseCursor(juce::MouseCursor::NormalCursor); }

void SongEditorPage::mouseDown(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu() && statusUndo_.contains(e.getPosition())) undoFromStatus();
}

}  // namespace sqlive::ui
