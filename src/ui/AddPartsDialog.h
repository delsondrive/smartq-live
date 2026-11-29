#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Session.h"
#include "model/PartImport.h"
#include "ui/Widgets.h"

namespace sqlive::ui {

// What the Add parts window shows (the song-parts mockup's #add), in its words.
struct AddPartsState {
    struct Row {
        juce::String file, name, role, length, note;
        // file: the dropped file's name. name: the part's. role: the role's name, "Choose a role" or "—" (left out).
        // length: "3:42" ("—" when it can't be read). note: the line under the row, "" for none.
        bool needsRole = false, leftOut = false, hasProblem = false;
        bool operator==(const Row&) const = default;
    };
    juce::String title;                                           // Add parts to “First Light”
    std::vector<Row> rows;
    juce::String waiting;                                         // "Pad needs a role.", "2 files need a role.", "" when ready
    juce::String midiNote;                                        // "MIDI files go with a new song: <file> was left out." or ""
    juce::String tooBig;                                          // tooBigWarning for the song with its new parts
    juce::String refused;                                         // "A song can have up to 128 parts." when it would pass it
    int adding = 0;                                               // how many will be added; the button is "Add N parts"
    bool canAdd = false;
    bool operator==(const AddPartsState&) const = default;
};

AddPartsState makeAddPartsState(const model::ImportPlan&, const app::Session&, const juce::String& songId,
                                const juce::String& midiNote);

// The mockup's #add: "Add parts to “<song>”", a line saying each file starts with the song, a table of the files (FILE,
// PART a name field, ROLE a choice, LENGTH, ADD a switch) with a note under a row when there is one, and a footer with
// what is still to answer (or "Undo takes the new parts back."), Cancel and "Add N parts". Files dropped on it are added.
//
// A view: it never touches the model or the band folder itself. Adding converts the kept files into the song's audio/
// folder with model::convertPartFiles on the dialog's own thread, on copies, with a progress bar and Cancel (Esc too); then
// model::commitAddedParts on the message thread adds them as one undo step. A cancelled or failed conversion leaves nothing.
class AddPartsDialog : public juce::Component,
                       public juce::FileDragAndDropTarget,
                       private juce::ChangeListener,
                       private juce::AsyncUpdater {
public:
    static constexpr int width = 820;                             // the mockup's .dialog

    AddPartsDialog(app::Session&, juce::String songId, juce::Array<juce::File> files);
    ~AddPartsDialog() override;                                   // stops and joins the conversion; what it wrote is deleted

    const AddPartsState& state() const { return state_; }
    const juce::String& songId() const { return songId_; }
    void setName(int row, const juce::String&);
    void setRole(int row, const juce::String& roleId);           // also switches on a file that was left out
    void setLeftOut(int row, bool);                              // a file that can't be read stays left out
    void addFiles(const juce::Array<juce::File>&);              // more files, or a folder of them
    void add();                                                   // converts on its own thread with a progress bar, then commits
    void cancel();                                                // stops a conversion (deleting what it wrote), then onCancelled
    bool adding() const { return worker_ != nullptr; }

    std::function<void(int added)> onAdded;                       // last thing it does: it may close the dialog
    std::function<void()> onCancelled;

    int idealHeight() const;                                      // everything shown without scrolling the table

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void fileDragEnter(const juce::StringArray&, int, int) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int, int) override;

private:
    class RowsBody;
    class Converter;

    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void handleAsyncUpdate() override;
    void refresh(bool force = true);                              // not forced: only when what it shows has changed
    void finish();                                                // the conversion ended: commit it, or say why it couldn't
    void stopConverting();                                        // joins the thread and deletes what it wrote
    int footerHeight() const;

    app::Session& session_;
    const juce::String songId_;
    juce::Array<juce::File> dropped_;                             // everything dropped so far, as dropped
    model::ImportPlan plan_;
    juce::String midiNote_;
    AddPartsState state_;
    juce::String problem_;                                        // why the last add failed, in danger
    bool filesOver_ = false;
    double shownProgress_ = 0.0;
    int laidOutHeight_ = 0;                                       // idealHeight() when the parent last laid it out

    std::unique_ptr<Converter> worker_;
    std::atomic<double> progress_{0.0};
    std::atomic<bool> done_{false};

    juce::Viewport rowsView_;
    std::unique_ptr<RowsBody> rows_;
    PillButton cancel_{"Cancel"}, add_{"Add parts", PillButton::Style::Primary};

    // Laid out by resized(), drawn by paint().
    juce::Rectangle<int> head_, table_, footer_, lines_, waiting_, progressBar_;
};

}  // namespace sqlive::ui
