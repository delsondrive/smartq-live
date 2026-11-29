#pragma once

#include <functional>
#include <vector>

#include "model/CommandLayer.h"
#include "model/SongImport.h"

namespace sqlive::model {

struct ConvertedParts { juce::Result result = juce::Result::ok(); std::vector<PartDoc> parts;
                        std::vector<double> seconds; std::vector<juce::File> written; };
// Each kept file of the plan into songFolder/audio/ at bandRate. Any thread; touches no model. On failure or cancel
// everything it wrote is deleted and result says why. parts carry id "", name, roleId, file "audio/<name>.wav", channels.
ConvertedParts convertPartFiles(const ImportPlan&, const juce::File& songFolder, double bandRate,
                                const std::function<bool(double)>& keepGoing);
// Message thread: "part.add" for each, under one new coalesce key (one undo step). If one is refused, the ones added
// are undone and every written file deleted; the result says why.
juce::Result commitAddedParts(const ConvertedParts&, const juce::String& songId, CommandLayer&);

struct ConvertedFile { juce::Result result = juce::Result::ok(); juce::String file; int channels = 0;
                       double seconds = 0.0; juce::File written; };
// One file for a replace, named from partName. Any thread; on failure or cancel nothing is left.
ConvertedFile convertReplacement(const juce::File& source, const juce::String& partName, const juce::File& songFolder,
                                 double bandRate, const std::function<bool(double)>& keepGoing);
// Message thread: "part.setFile". If the song or part is gone (or the command is refused), the written file is deleted
// and the result says "That part no longer exists." (or the refusal).
juce::Result commitReplacement(const ConvertedFile&, const juce::String& songId, const juce::String& partId, CommandLayer&);
// The plan for an Add parts drop: inspectFiles, then MIDI files and folders' MIDI files dropped from it, with a note.
ImportPlan inspectPartFiles(const juce::Array<juce::File>&, const BandDoc&, juce::String& midiNote);

}  // namespace sqlive::model
