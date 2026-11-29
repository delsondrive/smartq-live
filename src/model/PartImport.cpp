#include "model/PartImport.h"

#include <memory>

#include <juce_audio_formats/juce_audio_formats.h>

#include "model/FileNames.h"

namespace sqlive::model {

namespace {

const juce::String kUnreadable = "This file couldn't be read as audio.";

void deleteAll(const std::vector<juce::File>& files) { for (const auto& f : files) f.deleteFile(); }

juce::var paramsOf(std::initializer_list<std::pair<const char*, juce::var>> items) {
    auto* o = new juce::DynamicObject();
    juce::var holder(o);
    for (const auto& [k, v] : items) o->setProperty(k, v);
    return holder;
}

}  // namespace

ConvertedParts convertPartFiles(const ImportPlan& plan, const juce::File& songFolder, double rate,
                                const std::function<bool(double)>& keepGoing) {
    ConvertedParts out;
    const auto giveUp = [&out](juce::Result why) {
        deleteAll(out.written);
        return ConvertedParts{why, {}, {}, {}};
    };
    const auto kept = keptFiles(plan);
    if (kept.empty()) return giveUp(juce::Result::fail("There is nothing to add."));

    const auto audioDir = songFolder.getChildFile("audio");
    if (! audioDir.createDirectory()) return giveUp(juce::Result::fail("Couldn't make the song's audio folder."));

    const auto converted = convertKeptFiles(kept, audioDir, rate, keepGoing, [&](const ImportFile& f, const juce::File& target) {
        out.written.push_back(target);
        PartDoc part;
        part.name = f.partName;
        part.roleId = f.roleId;
        part.file = "audio/" + target.getFileName();
        part.channels = f.channels;
        out.parts.push_back(part);
        out.seconds.push_back(f.seconds);
    });
    if (converted.failed()) return giveUp(converted);
    return out;
}

juce::Result commitAddedParts(const ConvertedParts& converted, const juce::String& songId, CommandLayer& commands) {
    if (converted.result.failed()) { deleteAll(converted.written); return converted.result; }
    const auto step = juce::Uuid().toDashedString();             // fresh: all the parts are one undo step
    bool anyAdded = false;
    for (size_t i = 0; i < converted.parts.size(); ++i) {
        const auto& p = converted.parts[i];
        const auto added = commands.run("part.add",
            paramsOf({{"songId", songId}, {"name", p.name}, {"roleId", p.roleId}, {"file", p.file},
                      {"channels", p.channels}, {"seconds", i < converted.seconds.size() ? converted.seconds[i] : 0.0}}),
            step);
        if (! added.ok) {
            // Undo can't fail here: the step just added is the last command and nothing has run in between on this thread.
            if (anyAdded) { commands.undo(); commands.clearRedo(); }
            deleteAll(converted.written);
            return juce::Result::fail(added.message);
        }
        anyAdded = true;
    }
    return juce::Result::ok();
}

ConvertedFile convertReplacement(const juce::File& source, const juce::String& partName, const juce::File& songFolder,
                                 double rate, const std::function<bool(double)>& keepGoing) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
    if (reader == nullptr || reader->numChannels == 0 || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return {juce::Result::fail(kUnreadable), {}, 0, 0.0, {}};
    if (reader->numChannels > 2)
        return {juce::Result::fail(tooManyChannelsSentence((int) reader->numChannels)), {}, 0, 0.0, {}};
    const int channels = (int) reader->numChannels;
    const double seconds = (double) reader->lengthInSamples / reader->sampleRate;
    reader.reset();

    const auto target = uniqueChild(songFolder.getChildFile("audio"), safeFileName(partName), ".wav");
    const auto converted = convertToBandWav(source, target, rate, keepGoing);
    if (converted.failed()) {
        // The conversion reads the file again: one that has gone unreadable since says the same sentence.
        return {converted.getErrorMessage().endsWith("couldn't be read as audio.") ? juce::Result::fail(kUnreadable) : converted,
                {}, 0, 0.0, {}};
    }
    return {juce::Result::ok(), "audio/" + target.getFileName(), channels, seconds, target};
}

juce::Result commitReplacement(const ConvertedFile& converted, const juce::String& songId, const juce::String& partId,
                               CommandLayer& commands) {
    if (converted.result.failed()) { converted.written.deleteFile(); return converted.result; }
    const auto done = commands.run("part.setFile",
        paramsOf({{"songId", songId}, {"partId", partId}, {"file", converted.file},
                  {"channels", converted.channels}, {"seconds", converted.seconds}}));
    if (! done.ok) {
        converted.written.deleteFile();
        return juce::Result::fail(done.message);
    }
    return juce::Result::ok();
}

ImportPlan inspectPartFiles(const juce::Array<juce::File>& dropped, const BandDoc& band, juce::String& midiNote) {
    auto plan = inspectFiles(dropped, band);
    midiNote = plan.midiFile != juce::File()
                   ? "MIDI files go with a new song: " + plan.midiFile.getFileName() + " was left out."
                   : juce::String();
    plan.midiFile = {};
    return plan;
}

}  // namespace sqlive::model
