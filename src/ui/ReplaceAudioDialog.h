#pragma once

#include <atomic>
#include <functional>
#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Session.h"
#include "model/PartImport.h"
#include "ui/Widgets.h"

namespace sqlive::ui {

// A small window, "Replacing <part>'s audio…", a progress bar and Cancel (Esc too). It starts converting when made: the file
// is converted on its own thread, on a copy, at the band's rate; then model::commitReplacement swaps the part's file as one
// undo step on the message thread. A cancelled or failed conversion leaves nothing. In Show mode it converts nothing.
class ReplaceAudioDialog : public juce::Component, private juce::AsyncUpdater {
public:
    static constexpr int width = 420, height = 140;

    ReplaceAudioDialog(app::Session&, juce::String songId, juce::String partId, juce::File source);
    ~ReplaceAudioDialog() override;                               // stops and joins the conversion; what it wrote is deleted

    void cancel();                                                // stops the conversion (deleting what it wrote), then onCancelled
    bool replacing() const { return worker_ != nullptr; }

    // done: the status line's sentence ("Synth now plays “Synth v2.wav”. Its level, pan, effects and automation stay." plus,
    // when longer, " It's 7 s longer than the song's other parts: the song now ends 7 s later."), or why it couldn't; ok says
    // which. longerBySeconds: the whole seconds the song grew by (0 when it didn't), reported apart from the sentence so no one
    // has to read the number out of the words. Last thing it does: it may close the window. Always called later than the constructor.
    std::function<void(bool ok, juce::String sentence, double longerBySeconds)> onDone;
    static juce::String longerSentence(int seconds);              // "It's 7 s longer than the song's other parts: …"
    std::function<void()> onCancelled;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    class Converter;

    void handleAsyncUpdate() override;
    void finish();
    void stopConverting();

    app::Session& session_;
    const juce::String songId_, partId_;
    const juce::File source_;
    juce::String partName_, title_;
    juce::String refusal_;                                        // set when it converts nothing: said through onDone, later
    double shownProgress_ = 0.0;

    std::unique_ptr<Converter> worker_;
    std::atomic<double> progress_{0.0};
    std::atomic<bool> done_{false};

    PillButton cancel_{"Cancel"};
    juce::Rectangle<int> progressBar_;
};

}  // namespace sqlive::ui
