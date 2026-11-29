#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <vector>

#include "model/BandModel.h"

namespace sqlive::model {

struct CommandResult {
    bool ok = false; juce::String message; juce::var value;
    static CommandResult success(juce::var value = {}, juce::String message = {});
    static CommandResult failure(juce::String message);
};

// Every edit to the band goes through here as a named command; undo and redo replay the model's before/after texts.
// Not re-entrant: a handler must not call run, undo or redo.
class CommandLayer {
public:
    using Handler = std::function<CommandResult(BandModel&, const juce::var& params)>;

    explicit CommandLayer(BandModel&);

    void registerCommand(const juce::String& name, Handler);
    bool hasCommand(const juce::String& name) const;
    // words: what the step does in the user's own words ("pan Keys"), for the undo tip; a step merged into the one before
    // it (the same coalesceKey) keeps that one's words.
    CommandResult run(const juce::String& name, const juce::var& params, const juce::String& coalesceKey = {},
                      const juce::String& words = {});

    bool canUndo() const;  bool canRedo() const;
    juce::String undoName() const;  juce::String redoName() const;      // the command's name, "" when there is none
    juce::String undoWords() const; juce::String redoWords() const;     // the words run was given, "" when none (or no step)
    // Names the last step again, in the user's words, when it is the one coalesced under that key: a gesture that turned out to
    // do more than its first command said (a run of arrows that moved a level and a pan). False, and nothing changed, else.
    bool nameLastStep(const juce::String& coalesceKey, const juce::String& words);
    CommandResult undo();  CommandResult redo();
    void clearHistory();
    void clearRedo();                                           // a step just undone that must never be redone

    // The one guard on changing the band: asked before every run, undo and redo with the command's name (for an undo or a
    // redo, the name of the step it takes back or makes again). A sentence it gives refuses it, plainly, and nothing
    // changes. Session sets one that refuses every command while in Show mode, which never changes the band folder.
    using Guard = std::function<juce::String(const juce::String& command)>;
    void setGuard(Guard);

    std::function<void(const std::vector<DocKey>& changed)> onChanged;  // after a run, undo or redo that changed something
    // The run, undo or redo that changed something last: its command's name and how. Set before onChanged is called, so a
    // listener can tell an undo of a command from the command itself.
    struct Step {
        enum class How { Run, Undo, Redo };
        juce::String name; How how = How::Run;
    };
    const Step& lastStep() const noexcept { return last_step_; }
    // How many runs, undos and redos have changed something, and history clears, since it was made: the same number means
    // the undo stack's top is the same step (a view that offers to undo one step checks it has not moved on).
    std::uint64_t changeCount() const noexcept { return change_count_; }

    const BandModel& model() const noexcept { return band_model_; }

private:
    struct Entry { juce::String name, coalesceKey, words; std::vector<BandModel::Change> changes; };
    void apply(const std::vector<BandModel::Change>&, bool useAfter);
    void notify(const std::vector<BandModel::Change>&);

    static constexpr size_t kMaxSteps = 200;

    BandModel& band_model_;
    std::map<juce::String, Handler> handlers_;
    std::deque<Entry> undo_stack_, redo_stack_;
    Step last_step_;
    std::uint64_t change_count_ = 0;
    Guard guard_;
};

}  // namespace sqlive::model
