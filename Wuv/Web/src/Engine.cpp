// Wuv web: the engine the page talks to. It holds the open documents (Wuv's own AudioDocument), the clipboard, the
// effects being edited, the player, and runs every change to the audio as a job on a worker thread, so the page
// never freezes. The logic of each command follows Wuv/Source/UI/MainComponent.cpp (keep them in step); only the
// dialogs and the drawing are the page's.
//
// Calls from the page (main thread) are quick: document state, selection, peaks, spectrogram strips, player and
// effect settings. Anything that changes audio goes through startJob(json); the page polls jobState().
#include <vector>
#include <map>
#include <thread>
#include <optional>
#include <functional>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <EffectsCore/Dsp.h>   // (fx::RealFFT for the spectrum)
#include <emscripten.h>
#include <emscripten/heap.h>
#include <malloc.h>
#include <emscripten/bind.h>
#include <emscripten/val.h>
#include <emscripten/webaudio.h>

// AudioDocument keeps its undo budget private (4 GB on the Mac); the browser has far less memory, so the engine sets
// it. Access only: nothing about the class's layout changes.
#define private public
#include "AudioDocument.h"
#include "Text.h"
#undef private

#include "EditOps.h"
#include "PeakCache.h"
#include "FileIO.h"
#include "Process.h"
#include "Loudness.h"
#include "Analysis.h"
#include "Effects.h"
#include "Chain.h"
#include "Progress.h"
#include "SavePresets.h"
#include "Breaths.h"
#include "EdgeClicks.h"
#include "Presets.h"
#include "RoomTone.h"
#include "Restoration.h"
#include "PitchTime.h"
#include "Generate.h"
#include "Ranges.h"
#include "Markers.h"
#include "Batch.h"
#include "LevelWatch.h"
#include "TimeFormat.h"
#include "WebPlayer.h"
#include "Json.h"

using namespace wuv;
using emscripten::val;

namespace
{
// ------------------------------------------------------------------------------------------------ JSON helpers
using Var = json::Value;
Var obj() { return Var::makeRecord(); }
Var list() { return Var::makeList(); }
void put (Var& o, const char* k, Var v) { o.set (k, std::move (v)); }
std::string toJson (const Var& v) { return v.write(); }
Var parse (const std::string& s) { return Var::read (s); }
double num (const Var& o, const char* k, double def = 0) { const auto& v = o[k]; return v.isNull() ? def : v.toNumber (def); }
std::string str (const Var& o, const char* k) { return o[k].toText(); }
bool flag (const Var& o, const char* k, bool def = false) { const auto& v = o[k]; return v.isNull() ? def : v.toFlag (def); }
// "12.50" -> "12.5", "100.00" -> "100"
std::string trimmedNumber (double v)
{
    auto t = text::fixed (v, 2);
    while (! t.empty() && t.back() == '0') t.pop_back();
    if (! t.empty() && t.back() == '.') t.pop_back();
    return t;
}
Var fin (double v) { return std::isfinite (v) ? Var (v) : Var(); }   // -inf -> null

Var selToVar (const Selection& s)
{
    auto o = obj();
    put (o, "start", (double) s.start); put (o, "end", (double) s.end); put (o, "mask", s.channelMask);
    return o;
}
Selection varToSel (const Var& v)
{
    Selection s;
    s.start = (int64) num (v, "start"); s.end = (int64) num (v, "end"); s.channelMask = (int) num (v, "mask", -1);
    return s;
}
Var markersToVar (const Markers& m)
{
    auto a = Var::makeList();
    for (const auto& k : m)
    {
        auto o = obj();
        put (o, "id", k.id); put (o, "position", (double) k.position); put (o, "length", (double) k.length); put (o, "name", k.name);
        a.append (o);
    }
    return a;
}
Markers varToMarkers (const Var& v)
{
    Markers m;
    if (v.isList())
        for (const auto& o : v.elements())
            m.push_back ({ (int) num (o, "id"), (int64) num (o, "position"), (int64) num (o, "length"), str (o, "name") });
    return m;
}

// ------------------------------------------------------------------------------------------------ documents
struct Doc
{
    int id = 0;
    std::unique_ptr<AudioDocument> d;
    DocGuard guard;
    PeakCache peaks;
    int peaksBuiltAt = -1;
    bool temporary = false;            // a recording not saved yet
    int roomMatchedDepth = -1;         // 0.32.0: the undo depth right after a room-matched chain
    std::string roomMatchedName;
    void rebuildPeaks()
    {
        if (peaksBuiltAt == d->changeCount()) return;
        peaks.build (d->audio(), peaksBuiltAt < 0 ? 0 : d->firstChangedSample());
        peaksBuiltAt = d->changeCount();
    }
};
std::map<int, std::unique_ptr<Doc>> docs;      // touched by the main thread only
std::vector<std::unique_ptr<Doc>> jobNewDocs;   // made by a job; moved into docs when the page collects the job
std::atomic<int> nextDocId { 1 }, untitledCount { 0 };
Doc* findDoc (int id) { auto it = docs.find (id); return it == docs.end() ? nullptr : it->second.get(); }

size_t undoBudget = (size_t) 512 << 20;   // set by the page from the memory it may use

Buffer clipboard;
double clipboardRate = 48000.0;
std::shared_ptr<const NoiseProfile> noiseProfile;
std::shared_ptr<Effect> lastEffect;
bool lastTail = false;

std::unique_ptr<UserPresets> userPresets;
UserPresets& presets()
{
    if (userPresets == nullptr) userPresets = std::make_unique<UserPresets> (std::filesystem::path ("/persist/Presets.xml"));
    return *userPresets;
}
std::atomic<int> presetsChanged { 0 };

Buffer pendingPcm;   // filled by the page (allocPcm), then adopted by a job
Buffer exportPcm;    // handed to the page (AAC encoding)
double exportRate = 0;

WebPlayer player;

// ------------------------------------------------------------------------------------------------ jobs
struct JobState
{
    std::thread thread;
    std::atomic<bool> running { false }, finished { false };
    std::atomic<float> progress { -1.0f };
    std::string result;
    std::string what;
    RenderProgress render;   // (Mac 1.0.2: the chain's step, for the page's progress window)
};
JobState job;

Var errorResult (const std::string& message) { auto o = obj(); put (o, "error", message); return o; }

// (Mac 1.0.17, the owner) the click of starting / stopping a recording at either end: cut before it's shown (one undo
// step); what was cut goes back with the result as a note
void trimEdges (Doc& doc, Var& res, const std::string& name)
{
    const auto t = trimEdgeClicks (*doc.d);
    if (! t.any()) return;
    doc.rebuildPeaks();
    auto n = obj();
    put (n, "title", "Start / stop clicks" + (name.empty() ? std::string() : " - " + name));
    put (n, "text", t.text (doc.d->sampleRate()));
    put (res, "note", n);
}

// (on the job thread)
Doc& newDocument (Buffer audio, double rate, const std::string& title, const std::string& format, int bits, bool isFloat)
{
    auto doc = std::make_unique<Doc>();
    doc->id = nextDocId++;
    doc->d = std::make_unique<AudioDocument> (std::move (audio), rate);
    doc->d->maxUndoBytes = undoBudget;
    if (! title.empty()) doc->d->file = std::filesystem::path ("/files") / title;
    else doc->d->untitledName = "Untitled " + std::to_string (++untitledCount);
    doc->d->formatName = ! format.empty() ? format : std::string ("WAV");
    doc->d->bitsPerSample = bits;
    doc->d->floatingPoint = isFloat;
    doc->rebuildPeaks();
    jobNewDocs.push_back (std::move (doc));
    return *jobNewDocs.back();
}

// The range an operation works on, run through fn as one undo step (several ranges: each on its own)
Var processRange (Doc& doc, const std::string& name, const std::function<void (Buffer&, int)>& fn, bool needsRange = false)
{
    auto& d = *doc.d;
    if (needsRange && ! d.selection.hasRange()) return errorResult ("Select the part to " + text::lower (name) + " first");
    auto res = obj();
    if (d.hasSeveralRanges())
    {
        const auto ranges = d.selectedRanges();
        {
            ScopedDocGuard g (doc.guard);
            processRanges (d, name, ranges, fn);
        }
        put (res, "status", name + ": " + std::to_string (ranges.size()) + " ranges");
        return res;
    }
    const auto range = d.rangeOrAll();
    if (range.length() <= 0) return res;
    Buffer part = copyRange (d.audio(), range.start, range.length());
    fn (part, range.channelMask);
    const auto keep = d.selection;
    ScopedDocGuard g (doc.guard);
    d.replace (name, range.start, range.length(), std::move (part), keep);
    return res;
}

void wholeFile (Doc& doc, const std::string& name, Buffer audio, double rate)
{
    auto& d = *doc.d;
    auto sel = d.selection;
    const double ratio = rate / d.sampleRate();
    sel.start = (int64) std::llround ((double) sel.start * ratio);
    sel.end = (int64) std::llround ((double) sel.end * ratio);
    sel.channelMask = -1;
    ScopedDocGuard g (doc.guard);
    d.replaceAll (name, std::move (audio), rate, sel);
}

// MainComponent::applyEffect
Var applyEffect (Doc& doc, const Effect& fx, bool withTail)
{
    auto& d = *doc.d;
    auto res = obj();
    if (d.hasSeveralRanges())
    {
        const double rate = d.sampleRate();
        const auto ranges = d.selectedRanges();
        ScopedDocGuard g (doc.guard);
        int rangeNumber = 0;
        const int rangeCount = (int) ranges.size();
        processRanges (d, fx.displayName(), ranges, [&fx, rate, &rangeNumber, rangeCount] (Buffer& b, int)
        {
            reportRenderStep (++rangeNumber, rangeCount, "range " + std::to_string (rangeNumber));
            Buffer out = renderEffect (fx, b, rate, false);
            for (int c = 0; c < b.numChannels(); ++c) b.copyIn (c, 0, out, c, 0, std::min (b.numFrames(), out.numFrames()));
        });
        put (res, "status", (fx.displayName()) + ": " + std::to_string (ranges.size()) + " ranges");
        return res;
    }
    const auto range = d.rangeOrAll();
    const int64 len = range.length();
    if (len <= 0) return res;
    const Buffer input = copyRange (d.audio(), range.start, len);
    Buffer out = renderEffect (fx, input, d.sampleRate(), withTail);
    const int64 tailLen = out.numFrames() - len;
    const int64 following = std::min (tailLen, d.numSamples() - range.end);
    const int channels = d.numChannels();
    const Buffer after = copyRange (d.audio(), range.end, following);
    for (int c = 0; c < channels; ++c)
        out.addIn (c, (int) len, after, c, 0, (int) following);
    if (! range.allChannels (channels) && range.channelMask != -1)
    {
        const Buffer original = copyRange (d.audio(), range.start, len + following);
        for (int c = 0; c < channels; ++c)
        {
            if ((range.channelMask >> c) & 1) continue;
            out.clear (c, 0, out.numFrames());
            out.copyIn (c, 0, original, c, 0, original.numFrames());
        }
    }
    Selection after2 = d.selection;
    {
        ScopedDocGuard g (doc.guard);
        d.replace (fx.displayName(), range.start, len + following, std::move (out), after2);
    }
    if (tailLen > 0) put (res, "status", (fx.displayName()) + ": tail of " + text::fixed ((double) tailLen / d.sampleRate(), 1) + " s");
    return res;
}

// Mac 1.0.9: what Breath Reduction did (alone or as chain steps), for Notes
void addBreathNotes (Var& res, const Effect& fx)
{
    std::vector<const Effect*> list;
    if (auto* c = dynamic_cast<const EffectChain*> (&fx)) { for (const auto& s : c->steps()) if (s.on && s.effect->name() == "Breath Reduction") list.push_back (s.effect.get()); }
    else if (fx.name() == "Breath Reduction") list.push_back (&fx);
    if (list.empty()) return;
    auto notes = res["notes"].isList() ? res["notes"] : Var::makeList();
    for (const auto* b : list)
    {
        const auto found = breathFindingsOf (*b);
        if (! found.measured) continue;
        auto n = obj();
        put (n, "title", "Breath Reduction - what it did");
        put (n, "text", found.text (b->get (0) >= 0.5f ? std::string ("replaced with room tone")
                                                      : "reduced by " + std::to_string ((int) std::lround (b->get (1))) + " dB over room tone")
                        + "\nUndo (Cmd-Z) and Redo to hear the difference.");
        notes.append (n);
    }
    put (res, "notes", notes);
}

// MainComponent::applyChainNow: the Room Tone Analysis reports go to Notes
Var applyChain (Doc& doc, const EffectChain& c, bool withTail)
{
    std::vector<std::pair<std::shared_ptr<Effect>, int>> rooms;
    for (const auto& s : c.steps())
        if (s.on && s.effect->name() == "Room Tone Analysis") rooms.push_back ({ s.effect, roomReportOf (*s.effect).generation });
    auto res = applyEffect (doc, c, withTail);
    auto notes = Var::makeList();
    auto twoMic = c.twoMicResult;   // (Mac 1.2.0: shared with the copy that rendered)
    if (twoMic && twoMic->used)
    {   // both sides' reports in one note; the page then asks whether to bring the voices together
        put (res, "status", std::string ("Two microphones: each side treated as its own recording"));
        auto n = obj();
        put (n, "title", "Two microphones - what it did");
        put (n, "text", twoMic->text() + "\nUndo (Cmd-Z) and Redo to hear the difference.");
        notes.append (n);
        if (twoMic->spread == TwoMicSpread::keep)
        {
            auto t = obj();
            put (t, "ceiling", (double) twoMic->ceilingDb);
            put (t, "mono", text::containsIgnoringCase (c.chainName, "podcast"));   // (the owner: podcasts end up mono)
            put (res, "twoMics", t);
        }
        rooms.clear();
    }
    for (const auto& [fx, before] : rooms)
    {
        const auto report = roomReportOf (*fx);
        if (report.generation == before) continue;
        std::string line = "Room Tone Analysis: " + report.tuning.shortText();
        if (report.measured)
            line << "; room tone " << text::fixed (report.influence.roomAfter - report.influence.roomBefore, 1) << " dB, voice "
                 << text::fixed (report.influence.voiceAfter - report.influence.voiceBefore, 1) << " dB";
        put (res, "status", line);
        auto n = obj();
        put (n, "title", "Room Tone Analysis - what it did");
        put (n, "text", (c.eqApplied ? eqBlock (*c.eqApplied) + "\n\nDETAILS\n" : std::string()) + report.text() + "\nUndo (Cmd-Z) and Redo to hear the difference.");   // (Mac 1.2.2: the EQ first)
        notes.append (n);
    }
    if (notes.size() > 0) put (res, "notes", notes);
    if (c.eqShapes && ! c.eqShapes->empty())   // (Mac 2026-12-17: the Spectrum panel's curves, 64 points from 30 Hz to 20 kHz)
    {
        auto shapes = obj();
        put (shapes, "twoSides", c.eqShapes->twoSides);
        auto sides = Var::makeList();
        for (int s = 0; s < (c.eqShapes->twoSides ? 2 : 1); ++s)
        {
            auto side = obj();
            for (bool post : { false, true })
            {
                auto l = Var::makeList();
                for (float v : c.eqShapes->curve (s, post, 64, 30.0, 20000.0)) l.append (Var ((double) std::round (v * 100.0f) / 100.0));
                put (side, post ? "post" : "pre", l);
            }
            sides.append (side);
        }
        put (shapes, "sides", sides);
        put (res, "eqCurves", shapes);
    }
    if (doc.d->canUndo() && ! rooms.empty())
    {
        doc.roomMatchedDepth = doc.d->undoDepth();
        doc.roomMatchedName = doc.d->undoName();
    }
    return res;
}

// Mac 1.0.4: what Apply's job does first - a Noise Reduction (alone or in a chain) with no profile gets one estimated
// from the audio it will clean (the captured one, if any, was set when the effect was made)
void estimateNoiseProfile (Doc& doc, Effect& fx)
{
    if (! needsNoiseProfile (fx)) return;
    reportRenderStep (0, 0, "Estimating the noise profile");
    const auto r = doc.d->rangeOrAll();
    if (r.length() <= 0) return;
    fillMissingNoiseProfiles (fx, copyRange (doc.d->audio(), r.start, r.length()), doc.d->sampleRate(), r.channelMask);
}

// Noise Reduction: the captured profile, or one estimated from the quietest moments of what it will clean
void prepareNoiseProfile (Doc* doc, Effect& fx)
{
    if (fx.name() != "Noise Reduction") return;
    auto p = noiseProfile;
    if (p == nullptr && doc != nullptr)
    {
        const auto r = doc->d->rangeOrAll();
        if (r.length() > 0) p = captureNoiseProfile (copyRange (doc->d->audio(), r.start, r.length()), doc->d->sampleRate(), r.channelMask, true);
    }
    if (p != nullptr) setNoiseProfile (fx, p);
}

std::string statisticsText (AudioDocument& d)
{
    const auto sel = d.selection;
    const auto r = d.rangeOrAll();
    std::string t;
    t << (sel.hasRange() ? "Selection: " : "Whole file: ") << formatTime (r.length(), d.sampleRate()) << " (" << r.length() << " samples)\n\n";
    for (int c = 0; c < d.numChannels(); ++c)
    {
        const auto lv = measure (d.audio(), r.start, r.length(), 1 << c);
        double sum = 0.0;
        const float* p = d.audio().readChannel (c, (int) r.start);
        for (int64 i = 0; i < r.length(); ++i) sum += p[i];
        const double dc = r.length() > 0 ? sum / (double) r.length() : 0.0;
        const std::string name = d.numChannels() == 2 ? (c == 0 ? "Left" : "Right") : d.numChannels() == 1 ? "Mono" : "Channel " + std::to_string (c + 1);
        t << name << ":  peak " << (lv.peak > 0 ? text::fixed (toDb (lv.peak), 2) + " dBFS" : std::string ("-inf"))
          << ",  RMS " << (lv.rms > 0 ? text::fixed (toDb (lv.rms), 2) + " dB" : std::string ("-inf"))
          << ",  DC offset " << text::fixed (dc * 100.0, 3) << " %\n";
    }
    const double lufs = integratedLufs (d.audio(), d.sampleRate(), r.start, r.length());
    {
        const auto rep = loudnessReport (d.audio(), d.sampleRate(), r.start, r.length(), r.channelMask);
        t << "True peak: " << (std::isfinite (rep.truePeakDb) ? text::fixed (rep.truePeakDb, 2) + " dBTP" : std::string ("-inf"))
          << (rep.clippedSamples > 0 ? ",  " + std::to_string (rep.clippedSamples) + " samples at full scale (clipping)" : std::string (",  no clipping"))
          << "\nLoudness range: " << text::fixed (rep.range, 1) << " LU   (Analyze > Loudness for the full report)\n";
    }
    t << "\nIntegrated loudness: " << (std::isfinite (lufs) ? text::fixed (lufs, 1) + " LUFS" : std::string ("-inf")) << "\n";
    {
        const auto acx = acxCheck (copyRange (d.audio(), r.start, r.length()), d.sampleRate());
        auto mark = [] (bool ok) { return std::string (ok ? "OK  " : "NO  "); };
        t << "\nAudiobook check (ACX / Audible): " << (acx.passes() ? "passes" : "does not pass") << "\n"
          << mark (acx.rmsOk) << "RMS " << text::fixed (acx.rmsDb, 1) << " dB (needs -23 to -18)\n"
          << mark (acx.peakOk) << "Peak " << text::fixed (acx.peakDb, 1) << " dBFS (needs -3 or lower)\n"
          << mark (acx.noiseOk) << "Noise floor " << (acx.noiseFloorDb > -199 ? text::fixed (acx.noiseFloorDb, 1) : std::string ("-inf"))
          << " dB (needs -60 or lower)\n";
        if (acx.digitalSilence) t << "Note: the quietest part is digital silence; ACX wants room tone between phrases.\n";
        if (! acx.passes()) t << "Fix: Normalize to \"Audiobook (ACX)\", then the Limiter's \"Audiobook ACX\" preset; Noise Reduction for the floor.\n";
    }
    return t;
}

SaveOptions saveOptionsFrom (const Var& o)
{
    SaveOptions s;
    s.kind = kindForName (str (o, "format"));
    s.bitsPerSample = (int) num (o, "bits", 24);
    s.dither = flag (o, "dither", true);
    s.mp3Vbr = flag (o, "mp3Vbr");
    s.mp3Bitrate = (int) num (o, "mp3Bitrate", 256);
    s.mp3VbrQuality = (int) num (o, "mp3VbrQuality", 2);
    s.aacBitrate = (int) num (o, "aacBitrate", 256);
    s.sampleRate = num (o, "sampleRate", 0);
    return s;
}

std::shared_ptr<Effect> effectFromVar (const Var& v);   // below

// ------------------------------------------------------------------------------------------------ the jobs
Var runJob (const Var& j)
{
    const auto cmd = str (j, "cmd");
    auto res = obj();

    // --- not tied to an open document ---
    if (cmd == "open")
    {
        const std::filesystem::path f (str (j, "path"));
        auto loaded = loadAudioFile (f);
        std::error_code ec;
        std::filesystem::remove (f, ec);
        if (! loaded.ok()) return errorResult ((loaded.error));
        auto& doc = newDocument (std::move (loaded.audio), loaded.sampleRate, str (j, "name"), (loaded.formatName),
                                 loaded.bitsPerSample, loaded.floatingPoint);
        doc.d->loadMarkers (loaded.markers);
        trimEdges (doc, res, str (j, "name"));
        put (res, "doc", doc.id);
        return res;
    }
    if (cmd == "adoptPcm")
    {
        if (pendingPcm.numFrames() == 0) return errorResult ("No audio");
        auto& doc = newDocument (std::move (pendingPcm), num (j, "rate", 48000), str (j, "name"), str (j, "format"),
                                 (int) num (j, "bits", 24), flag (j, "float"));
        pendingPcm = {};
        doc.temporary = flag (j, "temporary");
        trimEdges (doc, res, str (j, "name"));
        put (res, "doc", doc.id);
        return res;
    }
    if (cmd == "pasteNew")
    {
        if (clipboard.numFrames() == 0) return errorResult ("The clipboard is empty");
        put (res, "doc", newDocument (clipboard, clipboardRate, {}, "WAV", 24, false).id);
        return res;
    }
    if (cmd == "generateNew")
    {
        GenerateOptions o;
        o.type = (Waveform) (int) num (j, "type"); o.frequency = num (j, "frequency", 1000); o.toFrequency = num (j, "toFrequency", 20000);
        o.levelDb = (float) num (j, "level", -18); o.seconds = num (j, "seconds", 5);
        put (res, "doc", newDocument (generate (o, 48000.0, 2), 48000.0, {}, "WAV", 24, false).id);
        return res;
    }
    if (cmd == "batchFile")
    {
        BatchSettings s;
        if (j["chain"].isRecord())
        {
            // a chain by name: factory or the user's
            const auto name = str (j["chain"], "name");
            for (const auto& c : factoryChains()) if (c.name == name) s.chain = c;
            if (! s.chain) for (const auto& c : presets().chains()) if (c.name == name) s.chain = c;
        }
        s.normalizeMode = (int) num (j, "normalizeMode", -1);
        s.normalizeTarget = (float) num (j, "normalizeTarget", -16);
        s.save = saveOptionsFrom (j["save"]);
        s.folder = "/out/batch";
        std::filesystem::create_directories (s.folder);
        s.suffix = str (j, "suffix");
        const std::filesystem::path src (str (j, "path"));
        auto r = processFile (src, s, &presets());
        std::error_code ec;
        std::filesystem::remove (src, ec);
        put (res, "written", r.written.string());
        put (res, "name", r.written.filename().string());
        put (res, "seconds", r.seconds);
        put (res, "lufs", fin (r.lufsAfter));
        if (! r.error.empty()) put (res, "error", r.error);
        return res;
    }

    auto* doc = findDoc ((int) num (j, "doc"));
    if (doc == nullptr) return errorResult ("No document");
    auto& d = *doc->d;
    const auto sel = d.selection;

    if (cmd == "undo" || cmd == "redo")
    {
        ScopedDocGuard g (doc->guard);
        if (cmd == "undo") d.undo(); else d.redo();
    }
    else if (cmd == "copy" || cmd == "cut" || cmd == "delete")
    {
        if (cmd != "delete")
        {
            if (d.hasSeveralRanges())
            {
                const auto ranges = d.selectedRanges();
                clipboard = joinRanges (d.audio(), ranges);
                clipboardRate = d.sampleRate();
                if (cmd == "copy") { put (res, "status", "Copied " + std::to_string (ranges.size()) + " ranges, joined (" + formatTime (clipboard.numFrames(), d.sampleRate()) + ")"); return res; }
                ScopedDocGuard g (doc->guard);
                deleteRanges (d, "Cut", ranges);
                return res;
            }
            if (! sel.hasRange()) return res;
            Buffer part = copyRange (d.audio(), sel.start, sel.length());
            if (! sel.allChannels (d.numChannels()))
            {
                const int ch = (sel.channelMask & 1) ? 0 : 1;
                Buffer mono (1, part.numFrames());
                mono.copyIn (0, 0, part, ch, 0, part.numFrames());
                part = std::move (mono);
            }
            clipboard = std::move (part);
            clipboardRate = d.sampleRate();
            if (cmd == "copy") { put (res, "status", "Copied " + formatTime (sel.length(), d.sampleRate())); return res; }
        }
        if (d.hasSeveralRanges())
        {
            const auto ranges = d.selectedRanges();
            for (const auto& r : ranges)
                if (! r.allChannels (d.numChannels()))
                    return errorResult ("One of the ranges is a single channel: one channel can't be shorter than the other. Use Silence for it, or select both channels.");
            ScopedDocGuard g (doc->guard);
            deleteRanges (d, "Delete", ranges);
            put (res, "status", "Deleted " + std::to_string (ranges.size()) + " ranges");
            return res;
        }
        if (! sel.hasRange()) return res;
        if (! sel.allChannels (d.numChannels()))
        {
            processRange (*doc, cmd == "cut" ? "Cut (silenced one channel)" : "Silence", [] (Buffer& b, int mask)
            {
                for (int c = 0; c < b.numChannels(); ++c) if ((mask >> c) & 1) b.clear (c, 0, b.numFrames());
            });
            put (res, "status", "One channel selected: silenced instead of removed");
            return res;
        }
        ScopedDocGuard g (doc->guard);
        d.replace (cmd == "cut" ? "Cut" : "Delete", sel.start, sel.length(), {}, { sel.start, sel.start, -1 });
    }
    else if (cmd == "paste" || cmd == "pasteMix")
    {
        if (clipboard.numFrames() == 0) return errorResult ("The clipboard is empty");
        Buffer clip = clipboardRate != d.sampleRate() ? resample (clipboard, clipboardRate, d.sampleRate()) : clipboard;
        if (clipboardRate != d.sampleRate()) put (res, "status", "Pasted audio resampled from " + text::fixed (clipboardRate, 0) + " Hz");
        clip = conformChannels (clip, d.numChannels());
        const auto at = sel.start;
        if (cmd == "paste")
        {
            const auto len = (int64) clip.numFrames();
            ScopedDocGuard g (doc->guard);
            d.replace ("Paste", at, sel.hasRange() ? sel.length() : 0, std::move (clip), { at, at + len, -1 });
        }
        else
        {
            const auto overlap = std::min<int64> ((int64) clip.numFrames(), d.numSamples() - at);
            Buffer segment = copyRange (d.audio(), at, overlap);
            mixInto (segment, 0, clip, (float) num (j, "clipDb"), (float) num (j, "existingDb"));
            const auto len = (int64) segment.numFrames();
            ScopedDocGuard g (doc->guard);
            d.replace ("Paste Mix", at, overlap, std::move (segment), { at, at + len, -1 });
        }
    }
    else if (cmd == "crop")
    {
        if (! sel.hasRange()) return res;
        ScopedDocGuard g (doc->guard);
        d.replaceAll ("Crop", copyRange (d.audio(), sel.start, sel.length()), d.sampleRate(), { 0, sel.length(), -1 },
                      markersAfterCrop (d.markers(), sel.start, sel.length()));
    }
    else if (cmd == "silence")
    {
        return processRange (*doc, "Silence", [] (Buffer& b, int mask)
        {
            for (int c = 0; c < b.numChannels(); ++c) if (mask == -1 || ((mask >> c) & 1)) b.clear (c, 0, b.numFrames());
        }, true);
    }
    else if (cmd == "insertSilence")
    {
        const double seconds = num (j, "seconds", 1);
        if (seconds <= 0) return res;
        const auto len = (int64) std::llround (seconds * d.sampleRate());
        const auto at = sel.start;
        ScopedDocGuard g (doc->guard);
        d.replace ("Insert Silence", at, 0, silence (d.numChannels(), len), { at, at + len, -1 });
    }
    else if (cmd == "generate")
    {
        GenerateOptions o;
        o.type = (Waveform) (int) num (j, "type"); o.frequency = num (j, "frequency", 1000); o.toFrequency = num (j, "toFrequency", 20000);
        o.levelDb = (float) num (j, "level", -18); o.seconds = num (j, "seconds", 5);
        const bool replaceSel = sel.hasRange();
        if (replaceSel) o.seconds = (double) sel.length() / d.sampleRate();
        const auto name = "Generate " + waveformNames()[(int) o.type];
        auto audio = generate (o, d.sampleRate(), d.numChannels());
        const auto len = (int64) audio.numFrames();
        if (replaceSel)
        {
            audio.resize (audio.numChannels(), (int) sel.length(), true);
            if (! sel.allChannels (d.numChannels()) && sel.channelMask != -1)
            {
                const auto original = copyRange (d.audio(), sel.start, sel.length());
                for (int c = 0; c < d.numChannels(); ++c)
                    if (! ((sel.channelMask >> c) & 1)) audio.copyIn (c, 0, original, c, 0, original.numFrames());
            }
            ScopedDocGuard g (doc->guard);
            d.replace (name, sel.start, sel.length(), std::move (audio), sel);
        }
        else
        {
            ScopedDocGuard g (doc->guard);
            d.replace (name, sel.start, 0, std::move (audio), { sel.start, sel.start + len, -1 });
        }
    }
    else if (cmd == "gain")
    {
        const double db = num (j, "db");
        return processRange (*doc, "Gain " + text::fixed (db, 1) + " dB", [db] (Buffer& b, int m) { applyGain (b, m, (float) db); });
    }
    else if (cmd == "normalize")
    {
        const int mode = (int) num (j, "mode");
        const float target = (float) num (j, "target", -1);
        const double rate = d.sampleRate();
        float applied = 0.0f;
        processRange (*doc, "Normalize", [&] (Buffer& b, int m)
        {
            applied = mode == 1 ? loudnessNormalizeGainDb (b, rate, m, target)
                    : mode == 2 ? rmsNormalizeGainDb (b, m, target)
                                : peakNormalizeGainDb (b, m, target);
            applyGain (b, m, applied);
        });
        std::string msg = "Normalized: " + std::string (applied >= 0 ? "+" : "") + text::fixed (applied, 2) + " dB";
        if (mode != 0)
        {
            const auto r2 = d.rangeOrAll();
            const float pk = toDb (measure (d.audio(), r2.start, r2.length(), r2.channelMask).peak);
            const float limit = mode == 2 ? -3.0f : -1.0f;
            if (pk > limit)
                msg << " - peaks now reach " << text::fixed (pk, 1) << " dBFS" << (pk > 0.0f ? " (clipping)" : "")
                    << ": run the Limiter (preset " << (mode == 2 ? "Audiobook ACX" : "Podcast or Mastering") << ")";
        }
        put (res, "status", msg);
    }
    else if (cmd == "fadeIn" || cmd == "fadeOut")
    {
        const bool in = cmd == "fadeIn";
        const auto curve = (FadeCurve) (int) num (j, "curve", 3);
        return processRange (*doc, in ? "Fade In" : "Fade Out", [in, curve] (Buffer& b, int m) { applyFade (b, m, in, curve); }, true);
    }
    else if (cmd == "reverse") return processRange (*doc, "Reverse", [] (Buffer& b, int m) { wuv::reverse (b, m); });
    else if (cmd == "invert") return processRange (*doc, "Invert", [] (Buffer& b, int m) { wuv::invert (b, m); });
    else if (cmd == "dcOffset") return processRange (*doc, "Remove DC Offset", [] (Buffer& b, int m) { removeDcOffset (b, m); });
    else if (cmd == "resample")
    {
        const double rate = num (j, "rate");
        if (rate <= 0 || rate == d.sampleRate()) return res;
        auto out = wuv::resample (d.audio(), d.sampleRate(), rate);
        wholeFile (*doc, "Resample to " + text::fixed (rate, 0) + " Hz", std::move (out), rate);
    }
    else if (cmd == "channels")
    {
        const auto how = str (j, "how");
        const std::map<std::string, std::pair<ChannelConversion, const char*>> table {
            { "toMono", { ChannelConversion::toMono, "To Mono" } }, { "toStereo", { ChannelConversion::toStereo, "To Stereo" } },
            { "swap", { ChannelConversion::swap, "Swap Channels" } }, { "leftOnly", { ChannelConversion::leftOnly, "Keep Left" } },
            { "rightOnly", { ChannelConversion::rightOnly, "Keep Right" } } };
        auto it = table.find (how);
        if (it == table.end()) return errorResult ("Unknown channel change");
        wholeFile (*doc, it->second.second, convertChannels (d.audio(), it->second.first), d.sampleRate());
    }
    else if (cmd == "statistics")
    {
        put (res, "text", statisticsText (d));
        put (res, "title", "Statistics - " + d.title());
        return res;
    }
    else if (cmd == "loudness")
    {
        const auto r = d.rangeOrAll();
        const auto rep = loudnessReport (d.audio(), d.sampleRate(), r.start, r.length(), r.channelMask);
        put (res, "integrated", fin (rep.integrated)); put (res, "range", rep.range);
        put (res, "momentaryMax", fin (rep.momentaryMax)); put (res, "shortTermMax", fin (rep.shortTermMax));
        put (res, "samplePeak", fin (rep.samplePeakDb)); put (res, "truePeak", fin (rep.truePeakDb)); put (res, "rms", fin (rep.rmsDb));
        put (res, "clipped", (double) rep.clippedSamples); put (res, "seconds", rep.seconds); put (res, "curveStep", rep.curveStep);
        auto curve = Var::makeList();
        for (auto v : rep.shortTermCurve) curve.append (fin (v));
        put (res, "curve", curve);
        const auto acx = acxCheck (copyRange (d.audio(), r.start, r.length()), d.sampleRate());
        auto a = obj();
        put (a, "rms", acx.rmsDb); put (a, "peak", acx.peakDb); put (a, "noise", acx.noiseFloorDb);
        put (a, "rmsOk", acx.rmsOk); put (a, "peakOk", acx.peakOk); put (a, "noiseOk", acx.noiseOk);
        put (a, "digitalSilence", acx.digitalSilence); put (a, "passes", acx.passes());
        put (res, "acx", a);
        put (res, "selection", sel.hasRange());
        return res;
    }
    else if (cmd == "spectrum")
    {
        const auto r = d.rangeOrAll();
        const int order = (int) num (j, "fftOrder", 13);
        const int mask = (int) num (j, "mask", r.channelMask);
        const auto spec = averageSpectrum (d.audio(), d.sampleRate(), r.start, r.length(), mask, order);
        auto a = Var::makeList();
        for (auto v : spec) a.append (std::isfinite (v) ? v : -200.0f);
        put (res, "db", a);
        put (res, "rate", d.sampleRate());
        put (res, "fftSize", 1 << order);
        return res;
    }
    else if (cmd == "markBreaths")   // Mac 1.0.9: Breath Reduction's Mark Them - a region on each breath and mouth noise
    {
        auto fx = effectFromVar (j["effect"]);
        if (fx == nullptr) return errorResult ("No such effect");
        auto& d = *doc->d;
        const auto range = d.rangeOrAll();
        if (range.length() <= 0) return obj();
        reportRenderStep (0, 0, "Finding breaths");
        const auto found = findBreaths (copyRange (d.audio(), range.start, range.length()), d.sampleRate(), breathOptionsOf (*fx));
        {
            ScopedDocGuard g (doc->guard);
            d.setMarkers ("Mark Breaths", markersForBreaths (d.markers(), found, range.start));
        }
        auto res = obj();
        put (res, "status", found.events.empty() ? std::string ("Breath Reduction: nothing found to treat")
                            : found.markedText());
        return res;
    }
    else if (cmd == "captureNoise")
    {
        if (! sel.hasRange()) return errorResult ("Select some noise first");
        noiseProfile = captureNoiseProfile (copyRange (d.audio(), sel.start, sel.length()), d.sampleRate(), sel.channelMask, false);
        if (noiseProfile == nullptr)
            return errorResult ("Select a little more: at least " + text::fixed (SpectralDenoiser::fftSize / d.sampleRate() * 1000.0, 0) + " ms of noise only.");
        put (res, "status", "Noise profile captured from " + text::fixed (noiseProfile->seconds, 1) + " s: now select what to clean and open Noise Reduction");
    }
    else if (cmd == "applyEffect")
    {
        auto fx = effectFromVar (j["effect"]);
        if (fx == nullptr) return errorResult ("No such effect");
        const bool tail = flag (j, "tail");
        estimateNoiseProfile (*doc, *fx);   // (Mac 1.0.4: here on the job thread, behind the progress window)
        lastEffect = std::shared_ptr<Effect> (cloneEffect (*fx));
        lastTail = tail;
        auto res = [&] { if (auto* c = dynamic_cast<EffectChain*> (fx.get())) return applyChain (*doc, *c, tail); return applyEffect (*doc, *fx, tail); }();
        addBreathNotes (res, *fx);
        return res;
    }
    else if (cmd == "narrowVoices")   // Mac 1.2.0: after a chain treated two microphones - mono or narrower, its own step
    {
        auto fx = createNarrowVoicesEffect (flag (j, "mono") ? TwoMicSpread::centre : TwoMicSpread::narrow, (float) num (j, "ceiling", -1.0));
        return applyEffect (*doc, *fx, false);
    }
    else if (cmd == "repeat")
    {
        if (lastEffect == nullptr) return errorResult ("No effect to repeat");
        estimateNoiseProfile (*doc, *lastEffect);
        if (auto* c = dynamic_cast<EffectChain*> (lastEffect.get())) return applyChain (*doc, *c, lastTail);
        return applyEffect (*doc, *lastEffect, lastTail);
    }
    else if (cmd == "timeStretch")
    {
        const int how = (int) num (j, "how");
        const double percent = num (j, "percent", 100);
        if (d.hasSeveralRanges()) return errorResult ("Time Stretch and Change Speed work on one range at a time: click to keep just one.");
        const auto range = d.rangeOrAll();
        if (! range.allChannels (d.numChannels()) && range.channelMask != -1)
            return errorResult ("One channel can't be made longer or shorter than the other: select both channels.");
        if (std::abs (percent - 100.0) < 1e-6 || range.length() <= 0) return res;
        const double rate = d.sampleRate();
        const Buffer input = copyRange (d.audio(), range.start, range.length());
        const int64 newLength = (int64) std::llround ((double) range.length() * percent / 100.0);
        Buffer out = how == 0 ? stretchAudio (input, rate, newLength, 0.0, false) : changeSpeed (input, rate, 100.0 / percent);
        const int64 outLength = out.numFrames();
        const std::string pct = trimmedNumber (percent) + " %";
        {
            ScopedDocGuard g (doc->guard);
            d.replace (((how == 0 ? "Time Stretch " : "Change Speed ") + pct), range.start, range.length(), std::move (out),
                       { range.start, range.start + outLength, -1 }, true);
        }
        std::string msg;
        msg << (how == 0 ? "Time stretched to " : "Speed changed: length ") << pct << " (" << formatTime (outLength, rate) << ")";
        if (how == 1)
        {
            const double st = speedToSemitones (100.0 / percent);
            msg << ", pitch " << (st >= 0 ? "+" : "") << text::fixed (st, 2) << " semitones";
        }
        put (res, "status", msg);
    }
    else if (cmd == "save")
    {
        auto o = saveOptionsFrom (j);
        o.markers = d.markers();
        const std::filesystem::path f (str (j, "path"));
        std::error_code ec;
        std::filesystem::create_directories (f.parent_path(), ec);
        const auto error = saveAudioFile (d.audio(), d.sampleRate(), f, o);
        if (! error.empty()) return errorResult ((error));
        put (res, "path", f.string());
        std::string note;
        const bool hasRegions = std::any_of (d.markers().begin(), d.markers().end(), [] (const Marker& m) { return m.isRegion(); });
        if (! d.markers().empty() && ! keepsMarkers (o.kind)) note = " - " + (nameFor (o.kind)) + " files can't hold markers: they weren't saved in it";
        else if (hasRegions && ! keepsRegions (o.kind)) note = " - AIFF keeps markers, not regions: each region was saved as a marker at its start";
        put (res, "note", note);
        return res;
    }
    else if (cmd == "exportPcm")   // for AAC: at most 2 channels and 48 kHz, as Wuv's AAC writer does
    {
        Buffer audio = d.numChannels() > 2 ? conformChannels (d.audio(), 2) : Buffer (d.audio());
        double rate = num (j, "sampleRate", 0) > 0 ? num (j, "sampleRate", 0) : d.sampleRate();
        if (rate > 48000.0) rate = std::lround (rate) % 11025 == 0 ? 44100.0 : 48000.0;
        if (rate != d.sampleRate()) audio = resample (audio, d.sampleRate(), rate);
        exportPcm = std::move (audio);
        exportRate = rate;
        put (res, "rate", rate);
        put (res, "channels", exportPcm.numChannels());
        put (res, "frames", (double) exportPcm.numFrames());
        return res;
    }
    else if (cmd == "exportRegions")
    {
        auto o = saveOptionsFrom (j);
        std::vector<std::string> errors;
        const std::filesystem::path folder ("/out/regions");
        std::error_code ec;
        std::filesystem::remove_all (folder, ec);
        std::filesystem::create_directories (folder, ec);
        const auto files = exportRegions (d.audio(), d.sampleRate(), d.markers(), folder, str (j, "baseName"), o, errors);
        auto list = Var::makeList();
        for (const auto& f : files) list.append ((f.string()));
        put (res, "files", list);
        if (! errors.empty()) put (res, "error", text::join (errors, "\n"));
        return res;
    }
    else if (cmd == "chainEstimate")   // before previewing a chain: Normalize's gain, the Room Tone Analysis
    {
        auto fx = effectFromVar (j["effect"]);
        auto* c = dynamic_cast<EffectChain*> (fx.get());
        if (c == nullptr) return res;
        const auto r = d.rangeOrAll();
        const auto len = std::min<int64> (r.length(), (int64) (d.sampleRate() * 30.0));
        c->estimateForPreview (copyRange (d.audio(), r.start, len), d.sampleRate(), flag (j, "room", true));
    }
    else if (cmd == "chainAnalyse")   // a Room Tone Analysis step's Analyse button
    {
        auto fx = effectFromVar (j["effect"]);
        auto* c = dynamic_cast<EffectChain*> (fx.get());
        if (c == nullptr) return res;
        const auto r = d.rangeOrAll();
        c->tuneFromRoomTone ((int) num (j, "step"), copyRange (d.audio(), r.start, r.length()), d.sampleRate());
        for (const auto& s : c->steps())
            if (s.effect->name() == "Room Tone Analysis")
            {
                const auto report = roomReportOf (*s.effect);
                if (report.generation > 0)
                {
                    auto n = obj();
                    put (n, "title", "Room Tone Analysis");
                    put (n, "text", report.text());
                    put (res, "note", n);
                }
            }
    }
    else return errorResult ("Unknown command " + cmd);
    return res;
}

void finishJobThread()
{
    if (job.thread.joinable()) job.thread.join();
}

// ------------------------------------------------------------------------------------------------ effects
std::map<int, std::shared_ptr<Effect>> effects;
int nextEffectId = 1;

int keepEffect (std::shared_ptr<Effect> fx)
{
    const int id = nextEffectId++;
    effects[id] = std::move (fx);
    return id;
}
std::shared_ptr<Effect> effectById (int id) { auto it = effects.find (id); return it == effects.end() ? nullptr : it->second; }
std::shared_ptr<Effect> effectFromVar (const Var& v) { return effectById ((int) v.toNumber (-1)); }

Var effectToVar (const Effect& fx)
{
    auto o = obj();
    put (o, "name", fx.name());
    put (o, "displayName", fx.displayName());
    put (o, "summary", fx.summary());
    put (o, "note", fx.note());
    put (o, "tail", fx.tailSeconds());
    auto params = Var::makeList();
    for (size_t i = 0; i < fx.params().size(); ++i)
    {
        const auto& p = fx.params()[i];
        auto q = obj();
        put (q, "name", p.name); put (q, "unit", p.unit); put (q, "min", p.min); put (q, "max", p.max); put (q, "def", p.def);
        put (q, "skewCentre", p.skewCentre); put (q, "decimals", p.decimals);
        auto ch = Var::makeList();
        for (const auto& c : p.choices) ch.append ((c));
        put (q, "choices", ch);
        put (q, "value", fx.get ((int) i));
        put (q, "text", fx.valueText ((int) i));
        params.append (q);
    }
    put (o, "params", params);
    // its response, for the curve (EQs and filters)
    if (fx.magnitudeAt (1000.0, 48000.0) >= 0)
    {
        auto curve = Var::makeList();
        for (int i = 0; i <= 200; ++i)
        {
            const double hz = 20.0 * std::pow (1000.0, i / 200.0);   // 20 Hz .. 20 kHz
            const double m = fx.magnitudeAt (hz, 48000.0);
            curve.append (m > 0 ? 20.0 * std::log10 (m) : -100.0);
        }
        put (o, "curve", curve);
    }
    return o;
}

Var presetsToVar (const std::string& effectName)
{
    auto a = Var::makeList();
    for (const auto& p : factoryPresets (effectName)) { auto o = obj(); put (o, "name", p.name); put (o, "group", p.group); a.append (o); }
    for (const auto& p : presets().forEffect (effectName)) { auto o = obj(); put (o, "name", p.name); put (o, "group", "Yours"); put (o, "user", true); a.append (o); }
    return a;
}

Var chainToVar (const EffectChain& c)
{
    auto o = effectToVar (c);
    put (o, "chainName", c.chainName);
    const auto steps = c.steps();
    const auto tuned = stepsTunedByRoomTone (steps);
    auto a = Var::makeList();
    for (size_t i = 0; i < steps.size(); ++i)
    {
        const auto& s = steps[i];
        auto q = obj();
        put (q, "name", s.effect->name());
        put (q, "on", s.on);
        put (q, "preset", s.preset);
        put (q, "summary", s.effect->summary());
        put (q, "tunedByRoom", (bool) tuned[i]);
        put (q, "isTuned", ! s.untuned.empty());
        a.append (q);
    }
    put (o, "steps", a);
    return o;
}
} // namespace

// ================================================================================================ the page's API
namespace api
{
// --- memory ---
void setUndoBudget (double bytes)
{
    undoBudget = (size_t) std::max (64.0 * 1048576.0, bytes);
    for (auto& [id, doc] : docs) doc->d->maxUndoBytes = undoBudget;
}
double heapSize() { return (double) emscripten_get_heap_size(); }
// What the engine's memory holds right now (the heap only grows; freed memory is reused)
double memoryUsed() { return (double) mallinfo().uordblks; }
double audioBytes()
{
    double total = 0;
    for (auto& [id, doc] : docs)
    {
        total += (double) doc->d->numChannels() * (double) doc->d->numSamples() * 4.0;
        for (const auto& e : doc->d->undoStack)
            total += (double) (e.removed.numChannels() * e.removed.numFrames() + e.inserted.numChannels() * e.inserted.numFrames()) * 4.0;
        for (const auto& e : doc->d->redoStack)
            total += (double) (e.removed.numChannels() * e.removed.numFrames() + e.inserted.numChannels() * e.inserted.numFrames()) * 4.0;
    }
    return total + (double) clipboard.numChannels() * clipboard.numFrames() * 4.0;
}

// --- jobs ---
bool startJob (std::string json)
{
    if (job.running.load()) return false;
    finishJobThread();
    job.finished = false;
    job.running = true;
    job.result.clear();
    auto request = parse (json);
    job.what = str (request, "cmd");
    job.render.set (0, 0, {});
    job.thread = std::thread ([request]
    {
        const ScopedRenderProgress reporting (&job.render);
        Var r;
        r = runJob (request);
        // the peaks follow the audio
        for (auto& [id, doc] : docs)
        {
            if (doc->peaksBuiltAt == doc->d->changeCount()) continue;
            ScopedDocGuard g (doc->guard);
            doc->rebuildPeaks();
        }
        job.result = toJson (r);
        job.finished = true;
        job.running = false;
    });
    return true;
}
std::string jobState()
{
    auto o = obj();
    put (o, "running", job.running.load());
    put (o, "finished", job.finished.load());
    put (o, "what", job.what);
    {
        const auto now = job.render.now();
        put (o, "step", now.step);
        put (o, "steps", now.steps);
        put (o, "stepName", now.name);
    }
    if (job.finished.load())
    {
        finishJobThread();
        for (auto& doc : jobNewDocs) { const int id = doc->id; docs[id] = std::move (doc); }
        jobNewDocs.clear();
        put (o, "result", parse (job.result));
        job.finished = false;
    }
    return toJson (o);
}

// --- documents ---
std::string docInfo (int id)
{
    auto* doc = findDoc (id);
    if (doc == nullptr) return "null";
    if (! doc->guard.tryRead()) return "{\"busy\":true}";
    auto& d = *doc->d;
    auto o = obj();
    put (o, "id", id);
    put (o, "title", d.title());
    put (o, "rate", d.sampleRate());
    put (o, "channels", d.numChannels());
    put (o, "length", (double) d.numSamples());
    put (o, "format", d.formatName);
    put (o, "bits", d.bitsPerSample);
    put (o, "float", d.floatingPoint);
    put (o, "dirty", d.isDirty());
    put (o, "temporary", doc->temporary);
    put (o, "canUndo", d.canUndo()); put (o, "undoName", d.undoName());
    put (o, "canRedo", d.canRedo()); put (o, "redoName", d.redoName());
    put (o, "undoDepth", d.undoDepth());
    put (o, "changes", d.changeCount());
    put (o, "selection", selToVar (d.selection));
    auto extras = Var::makeList();
    for (const auto& s : d.extraRanges()) extras.append (selToVar (s));
    put (o, "extraRanges", extras);
    auto ranges = Var::makeList();
    for (const auto& s : d.selectedRanges()) ranges.append (selToVar (s));
    put (o, "ranges", ranges);
    put (o, "markers", markersToVar (d.markers()));
    put (o, "roomMatched", doc->roomMatchedDepth >= 0 && d.canUndo() && d.undoDepth() == doc->roomMatchedDepth && d.undoName() == doc->roomMatchedName);
    put (o, "roomMatchedName", doc->roomMatchedName);
    doc->guard.endRead();
    return toJson (o);
}
bool closeDoc (int id)
{
    auto* doc = findDoc (id);
    if (doc == nullptr) return true;
    if (job.running.load()) return false;   // a job may be using it
    if (player.document() == doc->d.get()) { player.stop(); player.setDocument (nullptr, nullptr); }
    docs.erase (id);
    return true;
}
void setTitle (int id, std::string title, std::string format, int bits, bool isFloat)
{
    if (auto* doc = findDoc (id))
    {
        doc->d->file = std::filesystem::path ("/files") / title;
        if (! format.empty()) doc->d->formatName = format;
        if (bits > 0) { doc->d->bitsPerSample = bits; doc->d->floatingPoint = isFloat; }
    }
}
void markSaved (int id) { if (auto* doc = findDoc (id)) { doc->d->markSaved(); doc->temporary = false; } }

// (waits for an edit landing rather than dropping the click: edits hold the guard only while they swap the audio)
void setSelection (int id, double start, double end, int mask)
{
    auto* doc = findDoc (id);
    if (doc == nullptr) return;
    ScopedDocGuard g (doc->guard);
    doc->d->setSelection ({ (int64) start, (int64) end, mask });
}
void setExtraRanges (int id, std::string json)
{
    auto* doc = findDoc (id);
    if (doc == nullptr) return;
    std::vector<Selection> r;
    const auto parsed = parse (json);
    for (const auto& v : parsed.elements()) r.push_back (varToSel (v));
    ScopedDocGuard g (doc->guard);
    doc->d->setExtraRanges (std::move (r));
}
// A change to the markers only (add, move, rename, delete): one undo step; quick, so not a job
void setMarkers (int id, std::string name, std::string json)
{
    auto* doc = findDoc (id);
    if (doc == nullptr) return;
    ScopedDocGuard g (doc->guard);
    doc->d->setMarkers (name, varToMarkers (parse (json)));
}
void addRegionsFromRanges (int id)
{
    auto* doc = findDoc (id);
    if (doc == nullptr) return;
    ScopedDocGuard g (doc->guard);
    regionsFromRanges (*doc->d, doc->d->selectedRanges());
}
double zeroCrossing (int id, double pos, int mask, double maxDistance)
{
    auto* doc = findDoc (id);
    if (doc == nullptr || ! doc->guard.tryRead()) return pos;
    const auto r = nearestZeroCrossing (doc->d->audio(), (int64) pos, mask, (int64) maxDistance);
    doc->guard.endRead();
    return (double) r;
}

// min / max pairs for `width` pixel columns from `start`, `spp` samples per pixel (NaN where there's no audio)
std::vector<float> peakData;
val peaks (int id, int channel, double start, double spp, int width)
{
    peakData.assign ((size_t) width * 2, std::numeric_limits<float>::quiet_NaN());
    auto* doc = findDoc (id);
    if (doc != nullptr && doc->guard.tryRead())
    {
        const auto& audio = doc->d->audio();
        const int64 n = audio.numFrames();
        if (channel < audio.numChannels())
            for (int x = 0; x < width; ++x)
            {
                const int64 s0 = (int64) std::floor (start + x * spp), s1 = (int64) std::floor (start + (x + 1) * spp);
                if (s1 <= 0 || s0 >= n) continue;
                const auto mm = doc->peaks.get (audio, channel, std::max<int64> (0, s0), std::min<int64> (n, std::max (s1, s0 + 1)));
                peakData[(size_t) x * 2] = mm.min;
                peakData[(size_t) x * 2 + 1] = mm.max;
            }
        doc->guard.endRead();
    }
    else peakData.clear();   // busy: the page keeps what it drew
    return val (emscripten::typed_memory_view (peakData.size(), peakData.data()));
}
std::vector<float> sampleData;
val samples (int id, int channel, double start, int count)
{
    sampleData.assign ((size_t) std::max (0, count), 0.0f);
    auto* doc = findDoc (id);
    if (doc != nullptr && doc->guard.tryRead())
    {
        const auto& audio = doc->d->audio();
        const int64 n = audio.numFrames();
        if (channel < audio.numChannels())
            for (int i = 0; i < count; ++i)
            {
                const int64 at = (int64) start + i;
                sampleData[(size_t) i] = at >= 0 && at < n ? audio.sampleAt (channel, (int) at) : 0.0f;
            }
        doc->guard.endRead();
    }
    else sampleData.clear();
    return val (emscripten::typed_memory_view (sampleData.size(), sampleData.data()));
}
// The pencil: samples [start, start + count) of a channel replaced by the given ones, one undo step
void redrawSamples (int id, int channel, double start, std::string json)
{
    auto* doc = findDoc (id);
    if (doc == nullptr) return;
    auto& d = *doc->d;
    const auto parsed = parse (json);
    const auto& a = parsed.elements();
    if (a.empty()) return;
    const int64 at = (int64) start, len = std::min<int64> ((int64) a.size(), d.numSamples() - at);
    if (at < 0 || len <= 0) return;
    Buffer part = copyRange (d.audio(), at, len);
    for (int i = 0; i < (int) len; ++i) part.setSampleAt (channel, i, (float) a[(size_t) i].toNumber());
    ScopedDocGuard g (doc->guard);
    d.replace ("Pencil", at, len, std::move (part), d.selection);
    doc->rebuildPeaks();
}

// The spectrogram: columns [x0, x1) of a w x h RGBA image (MainComponent's SpectrogramPainter::render, per strip)
std::vector<uint8_t> specData;
val spectrogram (int id, int channel, double viewStart, double spp, int w, int h, int x0, int x1, int fftOrder, double floorDb, bool logFrequency)
{
    x0 = std::clamp (x0, 0, w); x1 = std::clamp (x1, x0, w);
    const int cols = x1 - x0;
    specData.assign ((size_t) cols * (size_t) h * 4, 0);
    auto colourFor = [] (float t, uint8_t* px)
    {
        struct Stop { float at; uint32_t rgb; };
        static const Stop stops[] = { { 0.0f, 0x0d0e11 }, { 0.25f, 0x2a1846 }, { 0.5f, 0x1d6e74 }, { 0.68f, 0x2fbfa5 },
                                      { 0.85f, 0xffb547 }, { 1.0f, 0xfff3d6 } };
        t = std::clamp (t, 0.0f, 1.0f);
        size_t i = 1;
        while (i < std::size (stops) - 1 && t > stops[i].at) ++i;
        const float k = std::clamp ((t - stops[i - 1].at) / (stops[i].at - stops[i - 1].at), 0.0f, 1.0f);
        for (int c = 0; c < 3; ++c)
        {
            const int sh = 16 - 8 * c;
            const float a = (float) ((stops[i - 1].rgb >> sh) & 0xff), b = (float) ((stops[i].rgb >> sh) & 0xff);
            px[c] = (uint8_t) std::lround (a + (b - a) * k);
        }
        px[3] = 255;
    };
    for (int x = 0; x < cols; ++x) for (int y = 0; y < h; ++y) colourFor (0.0f, &specData[((size_t) y * cols + x) * 4]);
    auto* doc = findDoc (id);
    if (doc == nullptr || cols == 0 || h <= 0 || ! doc->guard.tryRead())
        return val (emscripten::typed_memory_view (specData.size(), specData.data()));
    const auto& audio = doc->d->audio();
    const int64 n = doc->d->numSamples();
    if (n > 0 && channel < audio.numChannels())
    {
        constexpr double minLogHz = 30.0;
        const int order = std::clamp (fftOrder, 8, 15), size = 1 << order, bins = size / 2 + 1;
        static std::map<int, std::unique_ptr<fx::RealFFT>> ffts;
        auto& fft = ffts[order];
        if (fft == nullptr) fft = std::make_unique<fx::RealFFT> (order);
        std::vector<float> window ((size_t) size), data ((size_t) size * 2), column ((size_t) bins);
        double windowSum = 0.0;
        for (int i = 0; i < size; ++i)
        {
            window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * (float) wuv::pi * (float) i / (float) size);
            windowSum += window[(size_t) i];
        }
        const float norm = (float) (2.0 / windowSum);
        const double rate = doc->d->sampleRate();
        std::vector<int> rowLo ((size_t) h), rowHi ((size_t) h);
        std::vector<float> rowBin ((size_t) h);
        const double top = rate * 0.5;
        auto freqAt = [&] (double y)
        {
            const double t = 1.0 - y / h;
            return logFrequency ? minLogHz * std::pow (top / minLogHz, t) : t * top;
        };
        for (int y = 0; y < h; ++y)
        {
            const double fHi = freqAt (y), fLo = freqAt (y + 1);
            rowLo[(size_t) y] = std::clamp ((int) std::floor (fLo / rate * size), 0, bins - 1);
            rowHi[(size_t) y] = std::clamp (std::max (rowLo[(size_t) y], (int) std::ceil (fHi / rate * size)), 0, bins - 1);
            rowBin[(size_t) y] = (fHi - fLo) / rate * size < 1.0 ? (float) (0.5 * (fHi + fLo) / rate * size) : -1.0f;
        }
        const float* p = audio.readChannel (channel);
        const int framesPerColumn = std::clamp ((int) std::lround (spp / (size / 4.0)), 1, 4);
        for (int xi = 0; xi < cols; ++xi)
        {
            const int x = x0 + xi;
            const double s0 = viewStart + x * spp;
            if (s0 >= (double) n || s0 + spp <= 0) continue;
            std::fill (column.begin(), column.end(), 0.0f);
            for (int f = 0; f < framesPerColumn; ++f)
            {
                const int64 centre = (int64) (s0 + spp * (f + 0.5) / framesPerColumn);
                const int64 first = centre - size / 2;
                std::fill (data.begin(), data.end(), 0.0f);
                for (int i = 0; i < size; ++i)
                {
                    const int64 at = first + i;
                    if (at >= 0 && at < n) data[(size_t) i] = p[at] * window[(size_t) i];
                }
                fft->forward (data.data());
                for (int b = 0; b < bins; ++b)
                    column[(size_t) b] = std::max (column[(size_t) b], std::hypot (data[(size_t) (2 * b)], data[(size_t) (2 * b + 1)]) * norm);
            }
            for (int y = 0; y < h; ++y)
            {
                float m = 0.0f;
                if (const float fb = rowBin[(size_t) y]; fb >= 0.0f)
                {
                    const int b0 = std::clamp ((int) fb, 0, bins - 2);
                    const float k = std::clamp (fb - (float) b0, 0.0f, 1.0f);
                    m = column[(size_t) b0] * (1.0f - k) + column[(size_t) b0 + 1] * k;
                }
                else
                    for (int b = rowLo[(size_t) y]; b <= rowHi[(size_t) y]; ++b) m = std::max (m, column[(size_t) b]);
                const float db = m > 1e-9f ? 20.0f * std::log10 (m) : -200.0f;
                colourFor ((db - (float) floorDb) / (float) -floorDb, &specData[((size_t) y * cols + xi) * 4]);
            }
        }
    }
    doc->guard.endRead();
    return val (emscripten::typed_memory_view (specData.size(), specData.data()));
}

// --- PCM in and out (files the browser decodes itself, recordings; AAC encoding) ---
bool allocPcm (int channels, double frames)
{
    pendingPcm = {};
    if (channels <= 0 || frames <= 0 || frames > 2147483647.0) return false;
    pendingPcm.resize (channels, (int) frames);
    return pendingPcm.numFrames() == (int) frames;
}
val pcmChannel (int channel)
{
    if (channel >= pendingPcm.numChannels()) return val::null();
    return val (emscripten::typed_memory_view ((size_t) pendingPcm.numFrames(), pendingPcm.writeChannel (channel)));
}
val exportChannel (int channel)
{
    if (channel >= exportPcm.numChannels()) return val::null();
    return val (emscripten::typed_memory_view ((size_t) exportPcm.numFrames(), exportPcm.readChannel (channel)));
}
void freeExport() { exportPcm = {}; }

// --- player ---
EMSCRIPTEN_WEBAUDIO_T audioContext = 0;
alignas (16) uint8_t workletStack[64 * 1024];
std::atomic<int> audioState { 0 };   // 0 none, 1 starting, 2 running, -1 failed

bool processAudio (int, const AudioSampleFrame*, int numOutputs, AudioSampleFrame* outputs, int, const AudioParamFrame*, void*)
{
    if (numOutputs < 1) return true;
    auto& out = outputs[0];
    float* chans[8] {};
    const int n = std::min (8, out.numberOfChannels);
    for (int c = 0; c < n; ++c) chans[c] = out.data + c * out.samplesPerChannel;
    player.render (chans, n, out.samplesPerChannel);
    return true;
}
void processorCreated (EMSCRIPTEN_WEBAUDIO_T ctx, bool ok, void*)
{
    if (! ok) { audioState = -1; return; }
    int outputChannels[1] = { 2 };
    EmscriptenAudioWorkletNodeCreateOptions options {};
    options.numberOfInputs = 0;
    options.numberOfOutputs = 1;
    options.outputChannelCounts = outputChannels;
    auto node = emscripten_create_wasm_audio_worklet_node (ctx, "wuv-player", &options, &processAudio, nullptr);
    emscripten_audio_node_connect (node, ctx, 0, 0);
    audioState = 2;
}
void workletStarted (EMSCRIPTEN_WEBAUDIO_T ctx, bool ok, void*)
{
    if (! ok) { audioState = -1; return; }
    WebAudioWorkletProcessorCreateOptions opts {};
    opts.name = "wuv-player";
    emscripten_create_wasm_audio_worklet_processor_async (ctx, &opts, &processorCreated, nullptr);
}
// Creates the audio context (System Output) and the worklet; the page resumes it on the first click
int audioInit()
{
    if (audioContext != 0) return audioContext;
    EmscriptenWebAudioCreateAttributes attrs {};
    attrs.latencyHint = "playback";   // a larger output buffer: steadier playback while the page is busy drawing
    attrs.sampleRate = 0;   // the output's own rate
    attrs.renderSizeHint = AUDIO_CONTEXT_RENDER_SIZE_DEFAULT;
    audioContext = emscripten_create_audio_context (&attrs);
    player.prepare (emscripten_audio_context_sample_rate (audioContext), 128);
    audioState = 1;
    emscripten_start_wasm_audio_worklet_thread_async (audioContext, workletStack, sizeof (workletStack), &workletStarted, nullptr);
    return audioContext;
}
int audioStatus() { return audioState.load(); }
// Browsers start sound only after a click: the page calls this from one
void audioResume() { if (audioContext != 0) emscripten_resume_audio_context_sync (audioContext); }
bool audioRunning() { return audioContext != 0 && emscripten_audio_context_state (audioContext) == AUDIO_CONTEXT_STATE_RUNNING; }

void play (int id, double from, double to, bool loop)
{
    auto* doc = findDoc (id);
    if (doc == nullptr) return;
    player.setDocument (doc->d.get(), &doc->guard);
    player.play ((int64) from, (int64) to, loop);
}
void stop() { player.stop(); }
void setLooping (bool l) { player.setLooping (l); }
void setSolo (int channel) { player.setSolo (channel); }   // Mac 1.2.0: one side of a stereo file, in both ears (-1: none)
void setPosition (double p) { player.setPosition ((int64) p); }
std::vector<float> meterData (16);
// [playing, position, playStart, peakL, peakR, rmsL, rmsR, shortLufs, channels, docId, outputRate]
val playerState()
{
    const auto m = player.takeMeter();
    int docId = 0;
    for (auto& [id, doc] : docs) if (doc->d.get() == player.document()) docId = id;
    float v[] = { player.isPlaying() ? 1.0f : 0.0f, (float) player.position(), (float) player.playStart(), m.peak[0], m.peak[1],
                  m.rms[0], m.rms[1], m.shortTermLufs, (float) m.channels, (float) docId, (float) player.outputRate(), (float) player.missedBlocks.load() };
    meterData.assign (std::begin (v), std::end (v));
    return val (emscripten::typed_memory_view (meterData.size(), meterData.data()));
}
double playerPosition() { return (double) player.position(); }
std::vector<float> recentData;
val recent (int n, int channel)   // (Mac 2026-12-17: channel -1 the mix, 0 / 1 one channel)
{
    recentData.resize ((size_t) std::clamp (n, 0, 8192));
    player.copyRecent (recentData.data(), (int) recentData.size(), channel);
    return val (emscripten::typed_memory_view (recentData.size(), recentData.data()));
}

// --- effects ---
std::string effectList()
{
    auto a = Var::makeList();
    for (const auto& e : builtInEffects()) { auto o = obj(); put (o, "group", e.group); put (o, "name", e.name); a.append (o); }
    { auto o = obj(); put (o, "group", "Restoration"); put (o, "name", "Breath Reduction"); a.append (o); }   // (Mac 1.0.9: Wuv's own)
    return toJson (a);
}
int effectCreate (std::string name, int docId)
{
    auto fx = std::shared_ptr<Effect> (createEffect (name));
    if (fx == nullptr) return 0;
    prepareNoiseProfile (findDoc (docId), *fx);
    return keepEffect (std::move (fx));
}
int effectClone (int id)
{
    auto fx = effectById (id);
    return fx == nullptr ? 0 : keepEffect (std::shared_ptr<Effect> (cloneEffect (*fx)));
}
void effectRelease (int id) { effects.erase (id); }
std::string effectInfo (int id)
{
    auto fx = effectById (id);
    if (fx == nullptr) return "null";
    if (auto* c = dynamic_cast<EffectChain*> (fx.get())) return toJson (chainToVar (*c));
    auto o = effectToVar (*fx);
    put (o, "presets", presetsToVar (fx->name()));
    return toJson (o);
}
void effectSet (int id, int index, double value) { if (auto fx = effectById (id)) fx->set (index, (float) value); }
void effectReset (int id) { if (auto fx = effectById (id)) fx->resetParams(); }
void effectCopyFrom (int id, int from)
{
    auto a = effectById (id), b = effectById (from);
    if (a != nullptr && b != nullptr && a->name() == b->name()) { a->copyParamsFrom (*b); a->copyStateFrom (*b); }
}
bool effectApplyPreset (int id, std::string name)
{
    auto fx = effectById (id);
    if (fx == nullptr) return false;
    const auto n = std::string (name.c_str());
    for (const auto& p : factoryPresets (fx->name())) if (p.name == n) { applyPreset (*fx, p); return true; }
    for (const auto& p : presets().forEffect (fx->name())) if (p.name == n) { applyPreset (*fx, p); return true; }
    return false;
}
void effectSavePreset (int id, std::string name)
{
    if (auto fx = effectById (id)) { presets().save (fx->name(), presetFromEffect (*fx, name)); ++presetsChanged; }
}
void effectDeletePreset (std::string effectName, std::string name)
{
    presets().remove (effectName, name);
    ++presetsChanged;
}
// Preview: the effect runs on what plays (the selection, looped)
void previewEffect (int id) { player.setPreviewEffect (id == 0 ? nullptr : effectById (id)); }
void previewBypass (bool b) { player.setPreviewBypass (b); }
bool hasNoiseProfile() { return noiseProfile != nullptr; }
std::string lastEffectName() { return lastEffect != nullptr ? lastEffect->displayName() : std::string(); }

// --- chains ---
std::string chainList()
{
    auto a = Var::makeList();
    for (const auto& c : factoryChains()) { auto o = obj(); put (o, "name", c.name); put (o, "group", c.group); a.append (o); }
    for (const auto& c : presets().chains()) { auto o = obj(); put (o, "name", c.name); put (o, "group", "Yours"); put (o, "user", true); a.append (o); }
    return toJson (a);
}
// A chain from a saved one (by name), or empty; returns its handle, and what it couldn't find in chainMissing()
std::string missing;
int chainCreate (std::string name, int docId)
{
    auto chain = std::make_shared<EffectChain>();
    missing.clear();
    const auto n = std::string (name.c_str());
    if (! n.empty())
    {
        std::optional<ChainPreset> found;
        for (const auto& c : factoryChains()) if (c.name == n) found = c;
        if (! found) for (const auto& c : presets().chains()) if (c.name == n) found = c;
        if (found) missing = text::join (buildChain (*chain, *found, &presets()), ", ");
        chain->chainName = n;
    }
    if (docId >= 0) for (const auto& s : chain->steps()) prepareNoiseProfile (findDoc (docId), *s.effect);
    else if (noiseProfile != nullptr)   // (for Apply: only a captured profile now; the job estimates the rest)
        for (const auto& s : chain->steps()) if (s.effect->name() == "Noise Reduction") setNoiseProfile (*s.effect, noiseProfile);
    return keepEffect (chain);
}
std::string chainMissing() { return missing; }
EffectChain* chainOf (int id) { return dynamic_cast<EffectChain*> (effectById (id).get()); }
bool chainAdd (int id, std::string effectName, std::string preset, int at, int docId)
{
    auto* c = chainOf (id);
    if (c == nullptr) return false;
    auto fx = std::shared_ptr<Effect> (createEffect (effectName));
    if (fx == nullptr && effectName == "Normalize") fx = std::shared_ptr<Effect> (createNormalizeEffect());
    if (fx == nullptr && effectName == "Room Tone Analysis") fx = std::shared_ptr<Effect> (createRoomToneEffect());
    if (fx == nullptr) return false;
    prepareNoiseProfile (findDoc (docId), *fx);
    const auto p = std::string (preset.c_str());
    if (! p.empty())
    {
        for (const auto& fp : factoryPresets (fx->name())) if (fp.name == p) applyPreset (*fx, fp);
        for (const auto& up : presets().forEffect (fx->name())) if (up.name == p) applyPreset (*fx, up);
    }
    c->add (fx, p, at);
    return true;
}
void chainRemove (int id, int index) { if (auto* c = chainOf (id)) c->remove (index); }
void chainMove (int id, int from, int to) { if (auto* c = chainOf (id)) c->move (from, to); }
void chainSetOn (int id, int index, bool on) { if (auto* c = chainOf (id)) c->setOn (index, on); }
void chainClear (int id) { if (auto* c = chainOf (id)) c->clear(); }
void chainSetBypass (int id, bool b) { if (auto* c = chainOf (id)) c->bypassAll = b; }
// A step's own effect (the same object: editing it edits the chain), for its Edit window
int chainStep (int id, int index)
{
    auto* c = chainOf (id);
    if (c == nullptr) return 0;
    const auto steps = c->steps();
    if (index < 0 || index >= (int) steps.size()) return 0;
    return keepEffect (steps[(size_t) index].effect);
}
void chainStepEdited (int id, int index, std::string presetLabel)
{
    if (auto* c = chainOf (id)) { c->forgetTuning (index); c->setPresetLabel (index, presetLabel); }
}
void chainSave (int id, std::string name)
{
    if (auto* c = chainOf (id)) { presets().saveChain (chainToPreset (*c, name)); c->chainName = name; ++presetsChanged; }
}
void chainDelete (std::string name) { presets().removeChain (name); ++presetsChanged; }
std::string chainStepEffects()   // what + Add effect offers: the built-in effects plus the chain-only steps
{
    auto a = Var::makeList();
    for (const auto& e : builtInEffects()) { auto o = obj(); put (o, "group", e.group); put (o, "name", e.name); a.append (o); }
    for (auto n : { "Normalize", "Room Tone Analysis", "Breath Reduction", "Voice Tone", "Voice Presence" }) { auto o = obj(); put (o, "group", "Chain steps"); put (o, "name", n); a.append (o); }
    return toJson (a);
}

// --- the user's presets (kept by the page in the browser's storage) ---
void loadPresetsXml (std::string xml)
{
    std::error_code ec;
    std::filesystem::create_directories ("/persist", ec);
    std::ofstream ("/persist/Presets.xml", std::ios::binary | std::ios::trunc) << xml;
    userPresets.reset();
}
std::string presetsXml()
{
    std::ifstream in ("/persist/Presets.xml", std::ios::binary);
    return in ? std::string (std::istreambuf_iterator<char> (in), {}) : std::string();
}
int presetsChangeCount() { return presetsChanged.load(); }

// --- recording: the level watch (warnings) ---
LevelWatch levelWatch;
void levelMeasureRoom() { levelWatch.measureRoom(); }
void levelStartTake() { levelWatch.startTake(); }
std::string levelAdd (double peak, double seconds)
{
    const auto w = levelWatch.add ((float) peak, seconds);
    auto o = obj();
    put (o, "warning", (int) w);
    put (o, "roomMeasured", levelWatch.roomMeasured());
    put (o, "roomDb", levelWatch.roomDb());
    put (o, "measuring", levelWatch.measuringProgress());
    put (o, "quietLine", levelWatch.quietLineDb());
    put (o, "recentPeak", levelWatch.recentPeakDb());
    return toJson (o);
}

// --- small helpers the page uses ---
std::string formatTimeAt (double sample, double rate, bool samples) { return formatTime ((int64) sample, rate, samples ? TimeUnit::samples : TimeUnit::time); }
std::string formatRuler (double seconds, double step) { return formatRulerTime (seconds, step); }
double parseTimeText (std::string text, double rate, bool samples) { return (double) parseTime (text, rate, samples ? TimeUnit::samples : TimeUnit::time); }
std::string noteOf (double hz) { return noteName (hz); }
std::string loudnessTargetList()
{
    auto a = Var::makeList();
    for (const auto& t : loudnessTargets())
    {
        auto o = obj();
        put (o, "name", t.name); put (o, "lufs", t.lufs); put (o, "tolerance", t.tolerance); put (o, "maxTruePeak", t.maxTruePeak); put (o, "rmsBased", t.rmsBased);
        a.append (o);
    }
    return toJson (a);
}
// Mac 1.0.7: the Save presets (the same table as the Mac's), for the page's bottom bar
std::string savePresetList()
{
    auto a = Var::makeList();
    for (const auto& p : savePresets())
    {
        auto o = obj();
        put (o, "name", p.name);
        put (o, "format", nameFor (p.kind));
        put (o, "sampleRate", p.sampleRate);
        put (o, "bits", p.bits);
        put (o, "kbps", p.kbps);
        put (o, "about", p.about);
        a.append (o);
    }
    auto r = obj();
    put (r, "presets", a);
    put (r, "default", std::string (defaultSavePreset));
    put (r, "acx", std::string (acxSavePreset));
    put (r, "acxChain", std::string (acxChainName));
    return toJson (r);
}
std::string ratesFor (std::string format)
{
    auto a = Var::makeList();
    for (auto r : sampleRatesFor (kindForName (format))) a.append (r);
    return toJson (a);
}
std::string waveforms()
{
    auto a = Var::makeList();
    for (const auto& n : waveformNames()) a.append (std::string (n.c_str()));
    return toJson (a);
}
std::string fadeCurves()
{
    auto a = Var::makeList();
    for (int i = 0; i < 4; ++i) a.append ((fadeCurveName ((FadeCurve) i)));
    return toJson (a);
}
double speedSemitones (double factor) { return speedToSemitones (factor); }
std::string markerName (int id, bool region)
{
    auto* doc = findDoc (id);
    return doc == nullptr ? std::string() : defaultMarkerName (doc->d->markers(), region);
}
int nextMarker (int id)
{
    auto* doc = findDoc (id);
    return doc == nullptr ? 1 : nextMarkerId (doc->d->markers());
}
bool clipboardHas() { return clipboard.numFrames() > 0; }
double clipboardSeconds() { return clipboard.numFrames() / clipboardRate; }
} // namespace api

EMSCRIPTEN_BINDINGS (wuv)
{
    using namespace emscripten;
    function ("setUndoBudget", &api::setUndoBudget);
    function ("heapSize", &api::heapSize);
    function ("memoryUsed", &api::memoryUsed);
    function ("audioBytes", &api::audioBytes);
    function ("startJob", &api::startJob);
    function ("jobState", &api::jobState);
    function ("docInfo", &api::docInfo);
    function ("closeDoc", &api::closeDoc);
    function ("setTitle", &api::setTitle);
    function ("markSaved", &api::markSaved);
    function ("setSelection", &api::setSelection);
    function ("setExtraRanges", &api::setExtraRanges);
    function ("setMarkers", &api::setMarkers);
    function ("addRegionsFromRanges", &api::addRegionsFromRanges);
    function ("zeroCrossing", &api::zeroCrossing);
    function ("peaks", &api::peaks);
    function ("samples", &api::samples);
    function ("redrawSamples", &api::redrawSamples);
    function ("spectrogram", &api::spectrogram);
    function ("allocPcm", &api::allocPcm);
    function ("pcmChannel", &api::pcmChannel);
    function ("exportChannel", &api::exportChannel);
    function ("freeExport", &api::freeExport);
    function ("audioInit", &api::audioInit);
    function ("audioStatus", &api::audioStatus);
    function ("audioResume", &api::audioResume);
    function ("audioRunning", &api::audioRunning);
    function ("play", &api::play);
    function ("stop", &api::stop);
    function ("setLooping", &api::setLooping);
    function ("setSolo", &api::setSolo);
    function ("setPosition", &api::setPosition);
    function ("playerState", &api::playerState);
    function ("playerPosition", &api::playerPosition);
    function ("recent", &api::recent);
    function ("effectList", &api::effectList);
    function ("effectCreate", &api::effectCreate);
    function ("effectClone", &api::effectClone);
    function ("effectRelease", &api::effectRelease);
    function ("effectInfo", &api::effectInfo);
    function ("effectSet", &api::effectSet);
    function ("effectReset", &api::effectReset);
    function ("effectCopyFrom", &api::effectCopyFrom);
    function ("effectApplyPreset", &api::effectApplyPreset);
    function ("effectSavePreset", &api::effectSavePreset);
    function ("effectDeletePreset", &api::effectDeletePreset);
    function ("previewEffect", &api::previewEffect);
    function ("previewBypass", &api::previewBypass);
    function ("hasNoiseProfile", &api::hasNoiseProfile);
    function ("lastEffectName", &api::lastEffectName);
    function ("chainList", &api::chainList);
    function ("chainCreate", &api::chainCreate);
    function ("chainMissing", &api::chainMissing);
    function ("chainAdd", &api::chainAdd);
    function ("chainRemove", &api::chainRemove);
    function ("chainMove", &api::chainMove);
    function ("chainSetOn", &api::chainSetOn);
    function ("chainClear", &api::chainClear);
    function ("chainSetBypass", &api::chainSetBypass);
    function ("chainStep", &api::chainStep);
    function ("chainStepEdited", &api::chainStepEdited);
    function ("chainSave", &api::chainSave);
    function ("chainDelete", &api::chainDelete);
    function ("chainStepEffects", &api::chainStepEffects);
    function ("loadPresetsXml", &api::loadPresetsXml);
    function ("presetsXml", &api::presetsXml);
    function ("presetsChangeCount", &api::presetsChangeCount);
    function ("levelMeasureRoom", &api::levelMeasureRoom);
    function ("levelStartTake", &api::levelStartTake);
    function ("levelAdd", &api::levelAdd);
    function ("formatTime", &api::formatTimeAt);
    function ("formatRuler", &api::formatRuler);
    function ("parseTime", &api::parseTimeText);
    function ("noteName", &api::noteOf);
    function ("loudnessTargets", &api::loudnessTargetList);
    function ("ratesFor", &api::ratesFor);
    function ("savePresetList", &api::savePresetList);
    function ("waveforms", &api::waveforms);
    function ("fadeCurves", &api::fadeCurves);
    function ("speedSemitones", &api::speedSemitones);
    function ("markerName", &api::markerName);
    function ("nextMarkerId", &api::nextMarker);
    function ("clipboardHas", &api::clipboardHas);
    function ("clipboardSeconds", &api::clipboardSeconds);
}

int main()
{
    std::error_code ec;
    for (auto folder : { "/files", "/out", "/persist" }) std::filesystem::create_directories (folder, ec);
    emscripten_exit_with_live_runtime();
    return 0;
}
