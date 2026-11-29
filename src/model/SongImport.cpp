#include "model/SongImport.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include <juce_audio_formats/juce_audio_formats.h>

#include "model/AtomicFile.h"
#include "model/DocumentsJson.h"
#include "model/FileNames.h"
#include "model/Resampler.h"

namespace sqlive::model {

namespace {

// Lower-cased runs of letters and digits.
juce::StringArray wordsOf(const juce::String& text) {
    juce::StringArray words;
    juce::String word;
    for (auto c : text) {
        if (juce::CharacterFunctions::isLetterOrDigit(c)) {
            word << juce::String::charToString(juce::CharacterFunctions::toLowerCase(c));
        } else if (word.isNotEmpty()) {
            words.add(word);
            word.clear();
        }
    }
    if (word.isNotEmpty()) words.add(word);
    return words;
}

struct RoleWords { const char* role; std::initializer_list<const char*> words; };
const RoleWords kRoleWords[] = {
    {"keys", {"keys", "key", "piano", "pno", "rhodes", "wurli", "organ", "ep"}},
    {"synth", {"synth", "syn", "lead", "arp", "seq"}},
    {"guitars", {"gtr", "gtrs", "guitar", "guitars", "ac", "acoustic"}},
    {"bass", {"bass", "sub"}},
    {"drums", {"drums", "drum", "kit", "kick", "snare", "hats"}},
    {"perc", {"perc", "percussion", "shaker", "tamb", "tambourine", "conga", "loop", "loops"}},
    {"bvs", {"bv", "bvs", "bgv", "bgvs", "vox", "vocals", "choir"}},
    {"strings", {"strings", "str", "orch"}},
    {"fx", {"fx", "sfx", "riser", "impact", "ambience"}},
};

const Role* partRoleNamed(const BandDoc& band, const juce::String& lowerName) {
    for (const auto& r : band.roles)
        if (r.kind == RoleKind::Part && r.name.toLowerCase() == lowerName) return &r;
    return nullptr;
}

bool isMidiFile(const juce::File& f) { return f.hasFileExtension(".mid;.midi"); }

// Characters every name starts with, cut back to end at a separator (neither letter nor digit) and to leave something of every name.
int sharedLeadLength(const juce::StringArray& names) {
    if (names.size() < 2) return 0;
    int shared = names[0].length();
    for (const auto& n : names) {
        int i = 0;
        while (i < shared && i < n.length() && n[i] == names[0][i]) ++i;
        shared = i;
    }
    for (int len = shared; len > 0; --len) {
        if (juce::CharacterFunctions::isLetterOrDigit(names[0][len - 1])) continue;   // cut only at a separator
        bool leavesEveryName = true;
        for (const auto& n : names) leavesEveryName = leavesEveryName && n.substring(len).trim().isNotEmpty();
        if (leavesEveryName) return len;
    }
    return 0;
}

juce::Result writeConverted(juce::AudioFormatReader& reader, const juce::File& part, double targetRate,
                            const std::function<bool(double)>& keepGoing, const juce::String& sourceName) {
    const int channels = (int) reader.numChannels;
    std::unique_ptr<juce::OutputStream> stream = part.createOutputStream();
    if (stream == nullptr) return juce::Result::fail("Couldn't write " + part.getFileName() + ".");
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}
                                                  .withSampleRate(targetRate)
                                                  .withNumChannels(channels)
                                                  .withBitsPerSample(24));
    if (writer == nullptr) return juce::Result::fail("Couldn't write " + part.getFileName() + ".");

    const auto end = readAtRate(reader, channels, targetRate, keepGoing, [&](const juce::AudioBuffer<float>& block, int frames) {
        return writer->writeFromAudioSampleBuffer(block, 0, frames);
    });
    switch (end) {
        case ReadEnd::ReadFailed: return juce::Result::fail(sourceName + " couldn't be read to the end.");
        case ReadEnd::SinkFailed: return juce::Result::fail("Couldn't write " + part.getFileName() + ". Is the disk full?");
        case ReadEnd::Stopped: return juce::Result::fail("The import was stopped.");
        case ReadEnd::Done: break;
    }
    writer.reset();   // writes the header and closes the file
    return juce::Result::ok();
}

}  // namespace

bool hasAudioExtension(const juce::File& f) { return f.hasFileExtension(".wav;.aif;.aiff;.flac;.mp3;.ogg;.opus"); }

juce::String tooManyChannelsSentence(int channels) {
    return "This file has " + juce::String(channels) + " channels; a part can be mono or stereo.";
}

juce::String guessRoleId(const juce::String& fileStem, const BandDoc& band) {
    const auto words = wordsOf(fileStem);
    for (const auto& w : words)
        if (const auto* r = partRoleNamed(band, w)) return r->id;
    for (const auto& w : words)
        for (const auto& entry : kRoleWords)
            for (const auto* candidate : entry.words)
                if (w == candidate)
                    if (const auto* r = partRoleNamed(band, entry.role)) return r->id;
    return {};
}

bool looksLikeAClick(const juce::String& fileStem) {
    for (const auto& w : wordsOf(fileStem))
        if (w == "click" || w == "clk" || w == "metronome" || w == "guide" || w == "cue") return true;
    return false;
}

ImportPlan inspectFiles(const juce::Array<juce::File>& dropped, const BandDoc& band) {
    ImportPlan plan;
    juce::Array<juce::File> candidates;
    for (const auto& f : dropped) {
        if (f.isDirectory()) {
            if (plan.title.isEmpty()) plan.title = f.getFileName();
            candidates.addArray(f.findChildFiles(juce::File::findFiles, false));
        } else if (f.existsAsFile()) {
            candidates.add(f);
        }
    }
    if (plan.title.isEmpty() && ! candidates.isEmpty()) plan.title = candidates[0].getParentDirectory().getFileName();
    std::sort(candidates.begin(), candidates.end(),
              [](const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural(b.getFileName()) < 0; });

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    for (const auto& f : candidates) {
        if (f.getFileName().startsWithChar('.')) continue;   // hidden files, such as the "._" copies macOS leaves
        if (isMidiFile(f)) {
            if (plan.midiFile == juce::File()) plan.midiFile = f;
            continue;
        }
        ImportFile item;
        item.file = f;
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(f));
        if (reader != nullptr && reader->numChannels > 0 && reader->lengthInSamples > 0 && reader->sampleRate > 0.0) {
            if ((int) reader->numChannels > 2) {
                item.problem = tooManyChannelsSentence((int) reader->numChannels);
                item.leaveOut = true;
            }
            item.channels = (int) reader->numChannels;
            item.sampleRate = reader->sampleRate;
            item.seconds = (double) reader->lengthInSamples / reader->sampleRate;
        } else if (hasAudioExtension(f)) {
            item.problem = "This file couldn't be read as audio.";
            item.leaveOut = true;
        } else {
            continue;
        }
        plan.files.push_back(item);
    }

    juce::StringArray stems;
    for (const auto& item : plan.files) stems.add(item.file.getFileNameWithoutExtension());
    const int lead = sharedLeadLength(stems);
    for (size_t i = 0; i < plan.files.size(); ++i) {
        auto& item = plan.files[i];
        const auto& stem = stems[(int) i];
        item.partName = stem.substring(lead).trim();
        if (item.partName.isEmpty()) item.partName = stem;
        if (item.problem.isNotEmpty()) continue;
        if (looksLikeAClick(stem)) item.leaveOut = true;
        else item.roleId = guessRoleId(stem, band);
    }
    return plan;
}

juce::Result convertToBandWav(const juce::File& source, const juce::File& target, double targetRate,
                              const std::function<bool(double progress)>& keepGoing) {
    const auto sourceName = source.getFileName();
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
    if (reader == nullptr) return juce::Result::fail(sourceName + " couldn't be read as audio.");
    if (reader->numChannels == 0 || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return juce::Result::fail(sourceName + " has no audio in it.");
    if (targetRate <= 0.0) return juce::Result::fail("The band's sample rate isn't set.");

    if (! target.getParentDirectory().createDirectory())
        return juce::Result::fail("Couldn't make the folder for " + target.getFileName() + ".");
    const auto part = target.getSiblingFile(target.getFileName() + ".part");
    part.deleteFile();

    auto result = writeConverted(*reader, part, targetRate, keepGoing, sourceName);
    if (result.wasOk() && ! moveRetrying(part, target))
        result = juce::Result::fail("Couldn't put " + target.getFileName() + " in place.");
    if (result.failed()) part.deleteFile();
    return result;
}

juce::String importTitle(const ImportPlan& plan) {
    return plan.title.trim().isNotEmpty() ? plan.title.trim() : juce::String("Untitled");
}

std::vector<const ImportFile*> keptFiles(const ImportPlan& plan) {
    std::vector<const ImportFile*> kept;
    for (const auto& f : plan.files)
        if (! f.leaveOut && f.problem.isEmpty()) kept.push_back(&f);
    return kept;
}

juce::Result convertKeptFiles(const std::vector<const ImportFile*>& kept, const juce::File& audioDir, double rate,
                              const std::function<bool(double progress)>& keepGoing,
                              const std::function<void(const ImportFile&, const juce::File& target)>& onConverted) {
    double totalSeconds = 0.0;
    for (const auto* f : kept) totalSeconds += f->seconds;
    double secondsDone = 0.0;
    for (size_t i = 0; i < kept.size(); ++i) {
        const auto& f = *kept[i];
        // Each file's share of the progress is its length, or an equal share when no lengths are known.
        const double before = totalSeconds > 0.0 ? secondsDone / totalSeconds : (double) i / (double) kept.size();
        const double share = totalSeconds > 0.0 ? f.seconds / totalSeconds : 1.0 / (double) kept.size();
        const auto target = uniqueChild(audioDir, safeFileName(f.partName), ".wav");
        auto converted = convertToBandWav(f.file, target, rate, [&](double p) { return keepGoing(before + p * share); });
        if (converted.failed()) return converted;
        secondsDone += f.seconds;
        onConverted(f, target);
    }
    return juce::Result::ok();
}

ConvertedSong convertSongFiles(const ImportPlan& plan, const juce::File& dir, double rate,
                               const std::function<bool(double progress)>& keepGoing) {
    const auto fail = [](const juce::String& why) { return ConvertedSong{juce::Result::fail(why), {}, {}}; };
    if (dir == juce::File()) return fail("Couldn't make a folder for the song in the band folder.");
    // Never into a folder that holds something already: on failure everything in it is deleted.
    if (dir.exists() && (! dir.isDirectory() || dir.getNumberOfChildFiles(juce::File::findFilesAndDirectories) > 0))
        return fail("The folder " + dir.getFullPathName() + " is already in use.");
    const auto giveUp = [&dir](juce::Result why) {
        dir.deleteRecursively();
        return ConvertedSong{why, {}, {}};
    };

    const auto kept = keptFiles(plan);
    if (kept.empty()) return giveUp(juce::Result::fail("There is nothing to import."));

    SongDoc song;
    song.id = newId();
    song.title = importTitle(plan);
    song.tempo = {TempoPointDoc{}};
    song.tempo[0].bpm = 120.0;

    if (! dir.createDirectory()) return giveUp(juce::Result::fail("Couldn't make a folder for the song in the band folder."));
    const auto audioDir = dir.getChildFile("audio");
    if (! audioDir.createDirectory()) return giveUp(juce::Result::fail("Couldn't make the song's audio folder."));

    const auto converted = convertKeptFiles(kept, audioDir, rate, keepGoing, [&](const ImportFile& f, const juce::File& target) {
        PartDoc part;
        part.id = newId();
        part.name = f.partName;
        part.file = "audio/" + target.getFileName();
        part.roleId = f.roleId;
        part.channels = f.channels;
        song.parts.push_back(part);
        song.lengthSeconds = std::max(song.lengthSeconds, f.seconds);
    });
    if (converted.failed()) return giveUp(converted);
    return {juce::Result::ok(), std::move(song), dir, plan.midiFile};
}

ImportResult commitImportedSong(ConvertedSong converted, BandFolder& folder, CommandLayer& commands, const MidiImportChoice* choice) {
    if (converted.result.failed()) {
        if (converted.folder != juce::File()) converted.folder.deleteRecursively();
        return {converted.result, {}, {}};
    }
    const auto id = converted.song.id;
    if (! folder.adoptSongFolder(id, converted.folder)) {
        converted.folder.deleteRecursively();
        return {juce::Result::fail("Couldn't add the song's folder to the band folder."), {}, {}};
    }
    // The MIDI file is read here, on the message thread, just before the song goes in.
    const bool withMidi = choice != nullptr && converted.midiFile != juce::File();
    MidiFileContent midi;
    const bool midiRead = withMidi && readMidiFile(converted.midiFile, midi).wasOk();
    const auto step = juce::Uuid().toDashedString();             // fresh, so the song can't merge into an older step

    auto* params = new juce::DynamicObject();
    juce::var holder(params);
    params->setProperty("song", toVar(converted.song));
    auto added = commands.run("song.add", holder, step);
    if (! added.ok) {
        folder.forgetSongFolder(id);
        converted.folder.deleteRecursively();
        return {juce::Result::fail(added.message), {}, {}};
    }
    if (! withMidi) return {juce::Result::ok(), id, {}};
    if (! midiRead) return {juce::Result::ok(), id, "The MIDI file couldn't be read, so the song was added without it."};

    auto* midiParams = new juce::DynamicObject();
    juce::var midiHolder(midiParams);
    midiParams->setProperty("songId", id);
    midiParams->setProperty("content", toVar(midi));
    midiParams->setProperty("choice", toVar(*choice));
    auto imported = commands.run("song.importMidi", midiHolder, step);
    if (! imported.ok) return {juce::Result::ok(), id, "The song was added without its MIDI file. " + imported.message};
    return {juce::Result::ok(), id, {}};
}

ImportResult importSong(const ImportPlan& plan, BandFolder& folder, CommandLayer& commands,
                        const std::function<bool(double progress)>& keepGoing, const MidiImportChoice* choice) {
    const auto dir = folder.reserveSongFolder(importTitle(plan));
    return commitImportedSong(convertSongFiles(plan, dir, commands.model().band().sampleRate, keepGoing), folder, commands, choice);
}

}  // namespace sqlive::model
