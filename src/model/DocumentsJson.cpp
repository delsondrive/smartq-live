#include "model/DocumentsJson.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "model/DocumentsJsonDetail.h"
#include "model/Effects.h"
#include "model/FileNames.h"
#include "model/Mics.h"
#include "model/Units.h"

namespace sqlive::model {

juce::String newId() { return juce::Uuid().toDashedString(); }
juce::String idInText(const juce::String& text) { return juce::JSON::parse(text).getProperty("id", {}).toString(); }

namespace {

using namespace detail;

// ---------------------------------------------------------------------------------------------------------------------
// Writing

const EnumName kRoleKinds[] = {
    {(int) RoleKind::Part, "part"}, {(int) RoleKind::Click, "click"}, {(int) RoleKind::Cues, "cues"}, {(int) RoleKind::Pad, "pad"}};
const EnumName kTransitions[] = {
    {(int) TransitionKind::Stop, "stop"}, {(int) TransitionKind::Gap, "gap"}, {(int) TransitionKind::Seamless, "seamless"},
    {(int) TransitionKind::Crossfade, "crossfade"}};
const EnumName kPlayModes[] = {{(int) PlayMode::SongBySong, "songBySong"}, {(int) PlayMode::Continuous, "continuous"}};
const EnumName kLabels[] = {{(int) OutputLabel::Monitor, "monitor"}, {(int) OutputLabel::Foh, "foh"},
                            {(int) OutputLabel::Timecode, "timecode"}, {(int) OutputLabel::Unused, "unused"}};
const EnumName kTuneScales[] = {{(int) TuneScale::Major, "major"}, {(int) TuneScale::Minor, "minor"},
                                 {(int) TuneScale::Chromatic, "chromatic"}, {(int) TuneScale::Custom, "custom"}};
const EnumName kTuneVoices[] = {{(int) TuneVoice::Low, "low"}, {(int) TuneVoice::Mid, "mid"}, {(int) TuneVoice::High, "high"}};

juce::var write(const Role& r) {
    auto o = startObject();
    put(o, "id", r.id); put(o, "name", r.name); put(o, "kind", nameOf(kRoleKinds, r.kind));
    put(o, "colour", r.colour.toDisplayString(false).toLowerCase());
    return finish(o, r.extra);
}
juce::var write(const EffectDoc&);
juce::var write(const MicRoleDoc& m) {
    auto o = startObject();
    put(o, "id", m.id); put(o, "name", m.name); put(o, "colour", m.colour.toDisplayString(false).toLowerCase());
    return finish(o, m.extra);
}
juce::var write(const InputDoc& d) {
    auto o = startObject();
    put(o, "roleId", d.roleId); put(o, "channel", d.channel); put(o, "gainDb", (double) d.gainDb); put(o, "levelDb", (double) d.levelDb);
    put(o, "effects", arrayOf(d.effects, [](const EffectDoc& e) { return write(e); }));
    return finish(o, d.extra);
}
juce::var write(const AutotuneDoc& a) {
    auto o = startObject();
    put(o, "on", a.on); put(o, "key", noteName(a.key)); put(o, "scale", nameOf(kTuneScales, a.scale));
    juce::Array<juce::var> notes;
    for (const int n : a.notes) notes.add(noteName(n));
    put(o, "notes", notes);
    put(o, "speedMs", a.speedMs); put(o, "humanize", a.humanize); put(o, "toleranceCents", a.toleranceCents);
    put(o, "vibrato", a.vibrato); put(o, "voice", nameOf(kTuneVoices, a.voice)); put(o, "formant", a.formant);
    return finish(o, a.extra);
}

juce::var write(const TempoPointDoc& t) {
    auto o = startObject();
    put(o, "bar", t.bar); put(o, "beat", t.beat); put(o, "bpm", t.bpm);
    put(o, "numerator", t.numerator); put(o, "denominator", t.denominator);
    return finish(o, t.extra);
}
juce::var write(const ClickDoc& c) {
    auto o = startObject();
    put(o, "enabled", c.enabled); put(o, "offsetDb", (double) c.offsetDb); put(o, "sound", c.sound); put(o, "subdivision", c.subdivision);
    put(o, "accentDownbeat", c.accentDownbeat);
    return finish(o, c.extra);
}
juce::var write(const EffectDoc& e) {
    auto o = startObject();
    put(o, "kind", e.kind); put(o, "on", e.on);
    for (int i = 0; i < e.values.size(); ++i) put(o, e.values.getName(i).toString().toRawUTF8(), e.values.getValueAt(i));
    return finish(o, e.extra);
}
juce::var write(const PartDoc& p) {
    auto o = startObject();
    put(o, "id", p.id); put(o, "name", p.name); put(o, "file", p.file); put(o, "roleId", p.roleId);
    put(o, "gainDb", (double) p.gainDb); put(o, "mute", p.mute); put(o, "channels", p.channels);
    if (p.pan != 0) put(o, "pan", p.pan);                          // centre is not written: a file from before pan stays as it was
    if (! p.effects.empty()) put(o, "effects", arrayOf(p.effects, [](const EffectDoc& e) { return write(e); }));
    return finish(o, p.extra);
}
juce::var write(const Transition& t) {
    auto o = startObject();
    put(o, "kind", nameOf(kTransitions, t.kind)); put(o, "seconds", t.seconds);
    return finish(o, t.extra);
}
juce::var write(const SetlistEntry& e) {
    auto o = startObject();
    put(o, "id", e.id); put(o, "songId", e.songId); put(o, "transition", write(e.transition));
    writeSections(o, e);
    return finish(o, e.extra);
}
juce::var write(const OutputDoc& d) {
    auto o = startObject();
    put(o, "id", d.id); put(o, "name", d.name); put(o, "firstChannel", d.firstChannel); put(o, "stereo", d.stereo);
    put(o, "label", nameOf(kLabels, d.label)); put(o, "trimDb", (double) d.trimDb);
    auto mix = startObject();
    for (auto& [role, db] : d.mix) mix->setProperty(juce::Identifier(role), (double) db);
    put(o, "mix", juce::var(mix.get()));
    if (! d.effects.empty()) put(o, "effects", arrayOf(d.effects, [](const EffectDoc& e) { return write(e); }));
    if (! d.pan.empty()) {                                         // every role following the song is not written
        auto pan = startObject();
        for (auto& [role, value] : d.pan) pan->setProperty(juce::Identifier(role), value);
        put(o, "pan", juce::var(pan.get()));
    }
    return finish(o, d.extra);
}
juce::var write(const ComputerBinding& c) {
    auto o = startObject();
    put(o, "deviceType", c.deviceType); put(o, "deviceName", c.deviceName);
    writeMidi(o, c);
    return finish(o, c.extra);
}

// ---------------------------------------------------------------------------------------------------------------------
// Reading

void read(Reader& r, Role& out, std::set<juce::String>& seen) {
    out.id = r.id(seen); out.name = r.text("name");
    out.kind = r.choice("kind", RoleKind::Part, kRoleKinds);
    out.colour = r.colour("colour", juce::Colour());
    out.extra = r.rest();
}
void read(Reader&, EffectDoc&);
void read(Reader& r, MicRoleDoc& out, std::set<juce::String>& seen) {
    out.id = r.id(seen); out.name = r.text("name");
    out.colour = r.colour("colour", juce::Colour());
    out.extra = r.rest();
}
// At most kMaxMics inputs; a channel is 1 to 1024, a gain -24 to 24 dB, the level as any fader.
void read(Reader& r, InputDoc& out) {
    out.roleId = r.text("roleId"); out.channel = r.whole("channel", 1, 1, 1024);
    out.gainDb = (float) r.number("gainDb", 0.0, -24.0, 24.0); out.levelDb = r.db("levelDb", 0.0f);
    r.list("effects", out.effects, [](Reader& c, EffectDoc& e) { read(c, e); });
    out.extra = r.rest();
}
void read(Reader& r, AutotuneDoc& out) {
    out.on = r.flag("on", true);
    const auto key = r.text("key", "C");
    out.key = noteIndex(key);
    if (out.key < 0) { r.note(r.where("key") + " is \"" + key + "\", which is not a note, so C is used."); out.key = 0; }
    out.scale = r.choice("scale", TuneScale::Chromatic, kTuneScales);
    const auto given = r.value("notes");
    if (given.isArray()) {
        std::set<int> sorted;
        for (int i = 0; i < given.size(); ++i) {
            const int n = given[i].isString() ? noteIndex(given[i].toString()) : -1;
            if (n >= 0) sorted.insert(n);
            else r.note(r.where("notes") + "[" + juce::String(i) + "] is not a note, so it is dropped.");
        }
        out.notes.assign(sorted.begin(), sorted.end());
    } else if (! given.isVoid()) {
        r.note(r.where("notes") + " is not a list, so no note is used.");
    }
    out.speedMs = r.number("speedMs", 20.0, 0.0, 400.0); out.humanize = r.number("humanize", 0.0, 0.0, 100.0);
    out.toleranceCents = r.number("toleranceCents", 0.0, 0.0, 50.0); out.vibrato = r.number("vibrato", 100.0, 0.0, 100.0);
    out.voice = r.choice("voice", TuneVoice::Mid, kTuneVoices); out.formant = r.flag("formant", true);
    out.extra = r.rest();
}
void read(Reader& r, TempoPointDoc& out) {
    out.bar = r.whole("bar", 1, 1, kMaxBar); out.beat = r.number("beat", 1.0, 1.0, kMaxBeat); out.bpm = r.number("bpm", 120.0, 20.0, 400.0);
    out.numerator = r.whole("numerator", 4, 1, 32, true);
    const double dens[] = {1, 2, 4, 8, 16};
    out.denominator = (int) r.oneOf("denominator", 4.0, dens);
    out.extra = r.rest();
}
void read(Reader& r, ClickDoc& out) {
    out.enabled = r.flag("enabled", true); out.offsetDb = r.db("offsetDb", 0.0f); out.sound = r.text("sound", "wood");
    out.subdivision = r.text("subdivision", "none"); out.accentDownbeat = r.flag("accentDownbeat", true);
    out.extra = r.rest();
}
// Every setting the kind has, as Smart Q defines it; a missing one is its default, a wrong one is noted and takes it. Anything else
// (and all of an unknown kind) is kept in extra.
void read(Reader& r, EffectDoc& out) {
    out.kind = r.text("kind"); out.on = r.flag("on", true);
    const auto known = defaultEffect(out.kind);
    for (int i = 0; i < known.values.size(); ++i) {
        const auto name = known.values.getName(i).toString();
        const auto* key = name.toRawUTF8();
        const auto& def = known.values.getValueAt(i);
        if (name == "bands") {
            juce::Array<juce::var> bands;
            const auto given = r.value(key);
            if (given.isArray())
                for (int b = 0; b < given.size(); ++b) {
                    if (given[b].getDynamicObject() != nullptr) bands.add(given[b]);
                    else r.note(r.where(key) + "[" + juce::String(b) + "] is not an object, so it is dropped.");
                }
            else if (! given.isVoid()) r.note(r.where(key) + " is not a list, so no band is used.");
            out.values.set(known.values.getName(i), juce::var(bands));
        } else if (def.isBool()) {
            out.values.set(known.values.getName(i), r.flag(key, (bool) def));
        } else if (def.isInt()) {
            out.values.set(known.values.getName(i), r.whole(key, (int) def, -1000000, 1000000));
        } else {
            out.values.set(known.values.getName(i), r.number(key, (double) def, -1.0e9, 1.0e9));
        }
    }
    out.extra = r.rest();
}
void read(Reader& r, PartDoc& out, std::set<juce::String>& seen) {
    out.id = r.id(seen); out.name = r.text("name"); out.file = r.text("file"); out.roleId = r.text("roleId");
    if (out.file.isNotEmpty() && ! isPathInsideFolder(out.file)) {
        r.note(r.where("file") + " points outside the song's folder, so it is ignored.");
        out.file = {};
    }
    out.gainDb = r.db("gainDb", 0.0f); out.mute = r.flag("mute", false); out.channels = r.whole("channels", 2, 1, 2);
    out.pan = r.whole("pan", 0, kMinPan, kMaxPan);
    r.list("effects", out.effects, [](Reader& c, EffectDoc& e) { read(c, e); });
    out.extra = r.rest();
}
void read(Reader& r, Transition& out) {
    out.kind = r.choice("kind", TransitionKind::Stop, kTransitions); out.seconds = r.number("seconds", 0.0, 0.0, 60.0);
    out.extra = r.rest();
}
void read(Reader& r, SetlistEntry& out, std::set<juce::String>& seen) {
    out.id = r.id(seen); out.songId = r.text("songId");
    r.object("transition", [&](Reader& t) { read(t, out.transition); });
    readSections(r, out);
    out.extra = r.rest();
}
void read(Reader& r, OutputDoc& out, std::set<juce::String>& seen) {
    out.id = r.id(seen); out.name = r.text("name");
    out.firstChannel = r.whole("firstChannel", 1, 1, 1024); out.stereo = r.flag("stereo", true);
    if (! r.has("label")) r.note(r.where("label") + " is missing, so the output is marked as not used.");
    out.label = r.choice("label", OutputLabel::Unused, kLabels);
    out.trimDb = r.db("trimDb", 0.0f);
    r.list("effects", out.effects, [](Reader& c, EffectDoc& e) { read(c, e); });
    r.members("mix", [&](const juce::String& role, const juce::var& v, const juce::String& at) {
        if (! isNumber(v)) { r.note(at + " is not a number, so it is left out."); return; }
        out.mix[role] = clampDb((float) (double) v);
    });
    r.members("pan", [&](const juce::String& role, const juce::var& v, const juce::String& at) {
        if (! isNumber(v)) { r.note(at + " is not a number, so the role follows the song."); return; }
        const double x = std::round((double) v), limited = std::clamp(x, (double) kMinPan, (double) kMaxPan);
        if (limited != x)
            r.note(at + " is " + juce::String(x) + ", outside " + juce::String(kMinPan) + " to " + juce::String(kMaxPan) + ", so "
                   + juce::String(limited) + " is used.");
        out.pan[role] = (int) limited;
    });
    out.extra = r.rest();
}
void read(Reader& r, ComputerBinding& out) {
    out.deviceType = r.text("deviceType"); out.deviceName = r.text("deviceName");
    readMidi(r, out);
    out.extra = r.rest();
}

// The top of a document: checks it is an object, notes a newer version, and leaves "version" out of the extras.
bool open(const juce::var& v, Reader& r, ParseNotes& notes) {
    if (! r.valid()) return false;
    r.skip("version");
    auto ver = v.getProperty("version", juce::var());
    if (isNumber(ver) && (int) ver > kSchemaVersion)
        notes.notes.add("This file was written by a newer version of Smart Q Live (format " + juce::String((int) ver)
                        + "), so only the parts this version knows are read; the rest is kept.");
    return true;
}

template <typename Item> void readIdList(Reader& r, const char* key, std::vector<Item>& out) {
    std::set<juce::String> seen;
    r.list(key, out, [&](Reader& c, Item& item) { read(c, item, seen); });
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------

juce::var toVar(const BandDoc& b) {
    auto o = startObject(true);
    put(o, "id", b.id); put(o, "name", b.name); put(o, "sampleRate", b.sampleRate);
    auto levels = startObject();
    put(levels, "clickDb", (double) b.clickDb); put(levels, "cuesDb", (double) b.cuesDb); put(levels, "padDb", (double) b.padDb);
    put(o, "levels", juce::var(levels.get()));
    put(o, "roles", arrayOf(b.roles, [](const Role& r) { return write(r); }));
    if (! b.micRoles.empty()) put(o, "micRoles", arrayOf(b.micRoles, [](const MicRoleDoc& m) { return write(m); }));
    writeMidi(o, b);
    writeSections(o, b);
    return finish(o, b.extra);
}
bool fromVar(const juce::var& v, BandDoc& out, ParseNotes& notes) {
    Reader r(v, {}, notes);
    if (! open(v, r, notes)) return false;
    out = BandDoc{};
    out.id = r.id(); out.name = r.text("name");
    const double rates[] = {44100, 48000, 88200, 96000};
    out.sampleRate = r.oneOf("sampleRate", 48000.0, rates);
    r.object("levels", [&](Reader& l) {
        out.clickDb = l.db("clickDb", out.clickDb); out.cuesDb = l.db("cuesDb", out.cuesDb); out.padDb = l.db("padDb", out.padDb);
    });
    readIdList(r, "roles", out.roles);
    readIdList(r, "micRoles", out.micRoles);
    if (out.micRoles.size() > (size_t) kMaxMics) {
        r.note(r.where("micRoles") + " has more than " + juce::String(kMaxMics) + " mics, so the first " + juce::String(kMaxMics) + " are used.");
        out.micRoles.resize((size_t) kMaxMics);
    }
    readMidi(r, out);
    readSections(r, out);
    out.extra = r.rest();
    return true;
}

juce::var toVar(const SongDoc& s) {
    auto o = startObject(true);
    put(o, "id", s.id); put(o, "title", s.title); put(o, "key", s.key); put(o, "countInBars", s.countInBars);
    put(o, "audioStartSeconds", s.audioStartSeconds); put(o, "lengthSeconds", s.lengthSeconds);
    put(o, "tempo", arrayOf(s.tempo, [](const TempoPointDoc& t) { return write(t); }));
    put(o, "click", write(s.click));
    put(o, "parts", arrayOf(s.parts, [](const PartDoc& p) { return write(p); }));
    if (! s.autotune.empty()) {
        auto tunes = startObject();
        for (auto& [mic, doc] : s.autotune) tunes->setProperty(juce::Identifier(mic), write(doc));
        put(o, "autotune", juce::var(tunes.get()));
    }
    writeMidi(o, s);
    writeSections(o, s);
    return finish(o, s.extra);
}
bool fromVar(const juce::var& v, SongDoc& out, ParseNotes& notes) {
    Reader r(v, {}, notes);
    if (! open(v, r, notes)) return false;
    out = SongDoc{};
    out.id = r.id(); out.title = r.text("title"); out.key = r.text("key");
    out.countInBars = r.whole("countInBars", 0, 0, 8);
    out.audioStartSeconds = r.number("audioStartSeconds", 0.0, 0.0, kMaxAudioStartSeconds);
    out.lengthSeconds = r.number("lengthSeconds", 0.0, 0.0, 1.0e7);
    r.list("tempo", out.tempo, [](Reader& c, TempoPointDoc& t) { read(c, t); });
    if (out.tempo.empty()) {
        if (v.getProperty("tempo", juce::var()).isArray()) notes.notes.add("tempo has no entries, so 120 bpm in 4/4 is used.");
        out.tempo = {TempoPointDoc{}};
    }
    r.object("click", [&](Reader& c) { read(c, out.click); });
    readIdList(r, "parts", out.parts);
    r.members("autotune", [&](const juce::String& mic, const juce::var& value, const juce::String& at) {
        if (value.getDynamicObject() == nullptr) { r.note(at + " is not an object, so it is left out."); return; }
        Reader c(value, at, notes);
        AutotuneDoc a;
        read(c, a);
        out.autotune[mic] = std::move(a);
    });
    readMidi(r, out);
    readSections(r, out);
    out.extra = r.rest();
    return true;
}

juce::var toVar(const SetlistDoc& s) {
    auto o = startObject(true);
    put(o, "id", s.id); put(o, "name", s.name); put(o, "playMode", nameOf(kPlayModes, s.playMode));
    put(o, "entries", arrayOf(s.entries, [](const SetlistEntry& e) { return write(e); }));
    return finish(o, s.extra);
}
bool fromVar(const juce::var& v, SetlistDoc& out, ParseNotes& notes) {
    Reader r(v, {}, notes);
    if (! open(v, r, notes)) return false;
    out = SetlistDoc{};
    out.id = r.id(); out.name = r.text("name");
    out.playMode = r.choice("playMode", PlayMode::SongBySong, kPlayModes);
    readIdList(r, "entries", out.entries);
    out.extra = r.rest();
    return true;
}

juce::var toVar(const RigDoc& g) {
    auto o = startObject(true);
    put(o, "id", g.id); put(o, "name", g.name); put(o, "sampleRate", g.sampleRate); put(o, "bufferSize", g.bufferSize);
    put(o, "outputs", arrayOf(g.outputs, [](const OutputDoc& d) { return write(d); }));
    if (! g.inputs.empty()) put(o, "inputs", arrayOf(g.inputs, [](const InputDoc& d) { return write(d); }));
    auto computers = startObject();
    for (auto& [name, binding] : g.computers) computers->setProperty(juce::Identifier(name), write(binding));
    put(o, "computers", juce::var(computers.get()));
    writeMidi(o, g);
    return finish(o, g.extra);
}
bool fromVar(const juce::var& v, RigDoc& out, ParseNotes& notes) {
    Reader r(v, {}, notes);
    if (! open(v, r, notes)) return false;
    out = RigDoc{};
    out.id = r.id(); out.name = r.text("name");
    const double rates[] = {44100, 48000, 88200, 96000};
    out.sampleRate = r.oneOf("sampleRate", 48000.0, rates);
    const double buffers[] = {64, 128, 256, 512, 1024, 2048};
    out.bufferSize = (int) r.oneOf("bufferSize", 512.0, buffers);
    readIdList(r, "outputs", out.outputs);
    r.list("inputs", out.inputs, [](Reader& c, InputDoc& d) { read(c, d); });
    if (out.inputs.size() > (size_t) kMaxMics) {
        r.note(r.where("inputs") + " has more than " + juce::String(kMaxMics) + " mics, so the first " + juce::String(kMaxMics) + " are used.");
        out.inputs.resize((size_t) kMaxMics);
    }
    r.members("computers", [&](const juce::String& name, const juce::var& value, const juce::String& at) {
        if (value.getDynamicObject() == nullptr) { r.note(at + " is not an object, so it is left out."); return; }
        Reader c(value, at, notes);
        ComputerBinding b;
        read(c, b);
        out.computers[name] = std::move(b);
    });
    readMidi(r, out);
    out.extra = r.rest();
    return true;
}

}  // namespace sqlive::model

namespace sqlive::model {

juce::var toVar(const AutotuneDoc& a) { return write(a); }
bool fromVar(const juce::var& v, AutotuneDoc& out, ParseNotes& notes) {
    Reader r(v, {}, notes);
    if (! r.valid()) return false;
    out = AutotuneDoc{};
    read(r, out);
    return true;
}

juce::var toVar(const EffectDoc& e) { return write(e); }
bool fromVar(const juce::var& v, EffectDoc& out, ParseNotes& notes) {
    Reader r(v, {}, notes);
    if (! r.valid()) return false;
    out = EffectDoc{};
    read(r, out);
    return true;
}

}  // namespace sqlive::model
