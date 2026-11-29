// The Song editor's parts: replacing a part's audio, removing a part and adding parts (the song-parts mockup), the status
// line that says what was done, and the "NEW AUDIO" label. SongEditorPage's, kept apart from its layout and its gestures.

#include <utility>

#include "model/JsonObject.h"
#include "ui/AddPartsDialog.h"
#include "ui/Helpers.h"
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
