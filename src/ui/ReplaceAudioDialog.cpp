#include "ui/ReplaceAudioDialog.h"

#include <cmath>
#include <utility>

#include "ui/Format.h"
#include "ui/Helpers.h"
#include "ui/Theme.h"

namespace sqlive::ui {

namespace {

const juce::String kOpenQuote = juce::String::fromUTF8("\xe2\x80\x9c");    // “
const juce::String kCloseQuote = juce::String::fromUTF8("\xe2\x80\x9d");   // ”

constexpr float kRadius = 12.0f;
constexpr int kPadX = 18, kTitleTop = 16, kTitleHeight = 24, kBarTop = 22, kProgressHeight = 8, kButtonHeight = 30;

}  // namespace

// Converts a copy of the source into the song's audio/ folder. It touches only files: never the model, the band folder or the
// UI. It tells the window through its atomics and its AsyncUpdater.
class ReplaceAudioDialog::Converter : public juce::Thread {
public:
    Converter(ReplaceAudioDialog& dialog, juce::File source, juce::String partName, juce::File songFolder, double bandRate)
        : juce::Thread("Smart Q Live replace audio"), dialog_(dialog), source_(std::move(source)),
          partName_(std::move(partName)), folder_(std::move(songFolder)), rate_(bandRate) {}

    model::ConvertedFile result;                                  // read only once the thread has ended

    void run() override {
        result = model::convertReplacement(source_, partName_, folder_, rate_, [this](double progress) {
            dialog_.progress_ = progress;
            dialog_.triggerAsyncUpdate();
            return !threadShouldExit();
        });
        dialog_.done_ = true;
        dialog_.triggerAsyncUpdate();
    }

private:
    ReplaceAudioDialog& dialog_;
    const juce::File source_;
    const juce::String partName_;
    const juce::File folder_;
    const double rate_;
};

ReplaceAudioDialog::ReplaceAudioDialog(app::Session& session, juce::String songId, juce::String partId, juce::File source)
    : session_(session), songId_(std::move(songId)), partId_(std::move(partId)), source_(std::move(source)) {
    setWantsKeyboardFocus(true);
    cancel_.onClick = [this] { cancel(); };
    addAndMakeVisible(cancel_);

    const auto* song = session_.model().song(songId_);
    const model::PartDoc* part = nullptr;
    if (song != nullptr)
        for (const auto& p : song->parts)
            if (p.id == partId_) part = &p;
    if (part != nullptr) partName_ = part->name;
    title_ = "Replacing " + partName_ + "'s audio" + kEllipsis;
    setSize(width, height);

    if (session_.mode() != app::Mode::Edit) {
        refusal_ = "Replacing audio is for Edit mode.";
    } else if (part == nullptr) {
        refusal_ = "That part no longer exists.";
    } else if (session_.folder().songFolder(songId_) == juce::File()) {
        refusal_ = "Couldn't find this song's folder.";
    }
    if (refusal_.isNotEmpty()) {
        triggerAsyncUpdate();                                     // said later, when the caller has set onDone
        return;
    }
    worker_ = std::make_unique<Converter>(*this, source_, partName_, session_.folder().songFolder(songId_),
                                          session_.model().band().sampleRate);
    worker_->startThread();
}

ReplaceAudioDialog::~ReplaceAudioDialog() {
    stopConverting();
    cancelPendingUpdate();
}

void ReplaceAudioDialog::cancel() {
    stopConverting();
    refusal_.clear();
    cancelPendingUpdate();
    if (onCancelled) onCancelled();
}

void ReplaceAudioDialog::stopConverting() {
    if (worker_ == nullptr) return;
    worker_->signalThreadShouldExit();
    worker_->waitForThreadToExit(-1);                             // a cancelled conversion stops within a block
    const auto converted = std::move(worker_->result);
    worker_.reset();
    cancelPendingUpdate();
    // A conversion stopped or failed has deleted what it wrote; one that finished just before it was stopped has not.
    converted.written.deleteFile();
}

void ReplaceAudioDialog::handleAsyncUpdate() {
    if (worker_ == nullptr) {
        if (refusal_.isEmpty()) return;
        const auto why = std::exchange(refusal_, juce::String());
        if (onDone) onDone(false, why, 0.0);
        return;
    }
    if (done_) {
        finish();
        return;
    }
    shownProgress_ = progress_;
    repaint(progressBar_.expanded(0, 4));
}

void ReplaceAudioDialog::finish() {
    worker_->waitForThreadToExit(-1);                             // it has set done_ and is returning
    const auto converted = std::move(worker_->result);
    worker_.reset();
    const auto say = [this](bool ok, const juce::String& sentence, double longer = 0.0) {
        if (onDone) onDone(ok, sentence, longer);
    };
    if (converted.result.failed()) {                              // it deleted what it wrote; the sentence is already final
        say(false, converted.result.getErrorMessage());
        return;
    }
    // The length it would grow the song by, compared before the commit moves it.
    const auto* song = session_.model().song(songId_);
    const double grows = song != nullptr ? converted.seconds - song->lengthSeconds : 0.0;
    const auto committed = model::commitReplacement(converted, songId_, partId_, session_.commands());
    if (committed.failed()) {                                     // the file was deleted
        say(false, committed.getErrorMessage());
        return;
    }
    auto sentence = partName_ + " now plays " + kOpenQuote + source_.getFileName() + kCloseQuote
                    + ". Its level, pan, effects and automation stay.";
    const int longer = static_cast<int>(std::lround(grows));
    if (longer >= 1) sentence << " " << longerSentence(longer);
    say(true, sentence, longer >= 1 ? static_cast<double>(longer) : 0.0);
}

juce::String ReplaceAudioDialog::longerSentence(int seconds) {
    const auto n = juce::String(seconds);
    return "It's " + n + " s longer than the song's other parts: the song now ends " + n + " s later.";
}

void ReplaceAudioDialog::resized() {
    auto area = getLocalBounds().reduced(kPadX, 0);
    auto bottom = area.removeFromBottom(kButtonHeight + 16);
    cancel_.setBounds(bottom.removeFromRight(cancel_.idealWidth()).withHeight(kButtonHeight));
    area.removeFromTop(kTitleTop + kTitleHeight + kBarTop);
    progressBar_ = area.removeFromTop(kProgressHeight);
}

void ReplaceAudioDialog::paint(juce::Graphics& g) {
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(theme::popup);
    g.fillRoundedRectangle(bounds, kRadius);
    g.setColour(theme::hairline);
    g.drawRoundedRectangle(bounds.reduced(0.5f), kRadius, 1.0f);

    const auto title = juce::Rectangle<int>(kPadX, kTitleTop, getWidth() - 2 * kPadX, kTitleHeight).toFloat();
    g.setColour(theme::text);
    g.setFont(theme::font(17.0f, true));
    g.drawText(shorten(title_, theme::font(17.0f, true), title.getWidth()), title, juce::Justification::centredLeft, false);

    const auto bar = progressBar_.toFloat();
    g.setColour(theme::field);
    g.fillRoundedRectangle(bar, bar.getHeight() / 2.0f);
    g.setColour(theme::mint);
    g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * static_cast<float>(juce::jlimit(0.0, 1.0, shownProgress_))),
                           bar.getHeight() / 2.0f);
}

bool ReplaceAudioDialog::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey) {
        cancel();
        return true;
    }
    return false;
}

}  // namespace sqlive::ui
