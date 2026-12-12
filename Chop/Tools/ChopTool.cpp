// The command-line tool: the analysis without the app (M2). 1.3.0: plain C++ (no JUCE); au-check hosts the AU through
// the Mac's own AudioToolbox, the test keyboard is a CoreMIDI source.
//
//   ChopTool analyse <recording.wav> [general|chords|drums] [--no-join] [--no-noise] [--no-centre]
//   ChopTool write <recording.wav> <output folder> [--held plain]   (Cut Notes, notes.json, log, zone file)
//   ChopTool play <rec.wav> <take n> <key> speed|keep single|loop <hold s> <out.wav> [--host <rate>]
//   ChopTool au-check <rec.wav> general|bass|drums|poly [--volume <dB>] [--limiter] [--fx r,d,c,dl[,tone]] [--preset <name>]
//            [--out <wav>] [--code <subtype>]   (hosts the installed AU as Logic: a song's state, plays, compares)
//   ChopTool loops <rec.wav>                     (each take's loop points for the keyboard's Loop)
//   ChopTool zones [<Multi.wav>] <Multi.json>    (each zone's pitch vs its root, its level; a slide's end)
//   ChopTool keys <wait s> <key:velocity:hold s>...   (a virtual MIDI keyboard "Chop Test Keys")
//   ChopTool track <recording.wav> <note number>...   (the pitch track of those notes, 1 = the first)
//   ChopTool same <a> <b>                        (0.36.0: the same audio? format and every sample, as Chop reads them)
//   ChopTool factory-presets <source folder> <out folder>
//   ChopTool type <rec.wav>...                   (0.38.0: what kind of recording, and why)
//   ChopTool concat <out.wav> <gap s> <in.wav>...
//   ChopTool chord-check <rec.wav> [<index.csv>]
//   ChopTool chords <wav> [long|all] | spectrum <wav> <from> <to> | flux <wav> <from> <to> [--all] | env <wav> <from> <to>
//   ChopTool onsets <wav> | seams <rec> [take n] [out.wav] [--chords] | dyn <rec> <key> [out.wav]
//   ChopTool loopcheck <rec> [--start s] [--range dB] [--fades a,b,c] [--share x] [--gain dB] [--shift n] [--take n] [--out wav] [--novib]
//   ChopTool fx <in> <out.wav> <reverb,drive,chorus,delay[,tone]> [from s] [to s]
// Only reads files (but the commands that write an output).

#include <thread>
#include <set>
#include <iostream>
#include <chrono>
#include <fstream>
#include <map>
#include "../Source/Core.h"
#include "../Source/Engine/Engine.h"
#include "../Source/Generate/Generate.h"
#include "../Source/Export/Writer.h"
#include <SamplePlay/SamplePlay.h>
#include <SamplePlay/FromSampleCore.h>
#include <SamplePlay/MakeASoundMidi.h>
#include <MakeASound/MIDI/MIDI.h>
#include "../Source/Review/Review.h"
#include "../Source/Play/BassKeyboard.h"
#include "../Source/Play/DrumKeyboard.h"
#include "../Source/Play/Limiter.h"
#include "../Source/Play/Effects.h"
#include "../Source/Presets/Presets.h"
#include "../Source/Presets/ZoneDocument.h"
#include "../Source/Detect/TypeGuess.h"
#include "../Source/Detect/BestTakes.h"
#include "../Source/BuildPaths.h"
#include "../Source/Text.h"
#include <AudioToolbox/AudioToolbox.h>
#include <CoreMIDI/CoreMIDI.h>
#include <CoreFoundation/CoreFoundation.h>

namespace fs = std::filesystem;

namespace
{
// --- small helpers ---
std::vector<std::string> args;
int indexOf (const std::string& a) { const auto it = std::find (args.begin(), args.end(), a); return it == args.end() ? -1 : (int) (it - args.begin()); }
bool hasArg (const std::string& a) { return indexOf (a) >= 0; }
double num (size_t i) { return i < args.size() ? std::atof (args[i].c_str()) : 0.0; }
int whole (size_t i) { return i < args.size() ? std::atoi (args[i].c_str()) : 0; }
std::string arg (size_t i) { return i < args.size() ? args[i] : std::string(); }
double option (const char* flag, double otherwise) { const int k = indexOf (flag); return k >= 0 && k + 1 < (int) args.size() ? num ((size_t) k + 1) : otherwise; }
std::string F (double v, int places) { return sc::text::fixed (v, places); }
std::string R (const std::string& s, size_t w) { return s.size() >= w ? s : s + std::string (w - s.size(), ' '); }   // padded on the right
std::string L (const std::string& s, size_t w) { return sc::text::padLeft (s, w); }
std::vector<std::string> split (const std::string& s, char by)
{
    std::vector<std::string> out;
    size_t start = 0;
    while (true)
    {
        const auto at = s.find (by, start);
        out.push_back (s.substr (start, at == std::string::npos ? std::string::npos : at - start));
        if (at == std::string::npos)
            return out;
        start = at + 1;
    }
}
double dB (double gain) { return gain > 0.0 ? 20.0 * std::log10 (gain) : -400.0; }
double nowMs() { return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now().time_since_epoch()).count(); }
fs::path input (size_t i) { return fs::absolute (arg (i)); }

// 2026-12-07 (the owner: nothing temporary in Google Drive): every file this tool writes goes through here. A relative
// name lands in the build folder (~/Library/Caches/NY Builds/Chop, CHOP_BUILD_DIR); a path inside Google Drive stops
// the tool with an error before anything is written.
fs::path outputArg (const std::string& a, const char* what)
{
    const auto f = sc::buildpaths::outputFile (a);
    if (sc::buildpaths::refuseDrive (f, what))
        std::exit (2);
    std::error_code ec;
    fs::create_directories (f.parent_path(), ec);
    return f;
}

bool load (size_t i, sc::Audio& a, bool report = true)
{
    std::string error;
    if (sc::loadAudio (input (i), a, error))
        return true;
    if (report)
        std::cerr << error << "\n";
    return false;
}

// a few MIDI messages for SamplePlay's makeasound adapter (as the plug-in gets them)
struct Midi
{
    std::vector<MakeASound::MIDI::Event> events;
    void add (std::uint8_t s, std::uint8_t d1, std::uint8_t d2, int offset)
    {
        const std::uint8_t b[3] { s, d1, d2 };
        if (auto e = MakeASound::MIDI::convertMidi (b, 3, offset))
            events.push_back (*e);
    }
    void noteOn (int key, int offset = 0) { add (0x90, (std::uint8_t) key, 127, offset); }   // (velocity 1)
    void noteOff (int key, int offset = 0) { add (0x80, (std::uint8_t) key, 0, offset); }
    void pressure (int key, int value, int offset = 0) { add (0xA0, (std::uint8_t) key, (std::uint8_t) value, offset); }
};

template <typename Instrument>
void render (Instrument& p, sc::Channels& out, int start, int n, const Midi& midi)
{
    float* ch[2] { out[0].data(), out[1].data() };
    sampleplay::render (p, ch, 2, start, n, midi.events);
}

std::string noteLabel (const sc::Note& n)
{
    if (n.root >= 0)
        return sc::noteText (n) + (n.slideTo >= 0 ? "-" + std::string (sc::noteName (n.slideTo).text()) : std::string());
    return n.guessRoot >= 0 ? "(" + std::string (sc::noteName (n.guessRoot).text()) + "?)" : "?";
}

std::string describe (const sc::Note& n, double rate)
{
    std::string s = L (F (n.onset / rate, 3), 8) + " s " + L (F (n.seconds, 2), 5) + " s  " + R (noteLabel (n), 9)
                  + L (n.root >= 0 ? std::to_string ((int) std::lround (n.cents)) + " c" : std::string ("  -"), 6) + "  " + (n.isLong ? "long " : "short")
                  + " " + R (sc::labelName (n.label), 8);
    if (n.vibratoSwings > 0)
        s += " vib " + std::to_string ((int) std::lround (n.vibratoDepth)) + " c " + F (n.vibratoRate, 1) + " Hz x" + std::to_string (n.vibratoSwings);
    if (n.departure >= 0.0)
        s += " leaves at " + F (n.departure, 3) + " s" + (n.departureAtRelease ? " (release)" : "");
    if (n.endClick >= 0)
        s += " CLICK at " + F ((n.endClick - n.onset) / rate, 3) + " s (" + F ((n.end - n.endClick) / rate * 1000.0, 0) + " ms before the end)";
    s += " low " + std::to_string ((int) std::lround (n.attackLowDb)) + " lvl " + F (n.levelDb, 1) + " dB";
    if (n.excluded)
        s += "  EXCLUDED: " + n.reason;
    return s;
}

int usage()
{
    std::cerr << "usage: ChopTool analyse | write | chords | track | zones | env | keys ... (see the top of ChopTool.cpp)\n";
    return 2;
}

// 0.52.0 / 0.54.0: the takes as the instruments read them (Engine::labelledWithUnusable)
bool noNoise = false;   // analyse ... --no-noise: without 0.54.0's noise rules (to compare)
sc::Analysis chordTakes (const sc::Audio& audio, const sc::Analysis& base)
{
    const auto noise = noNoise ? sc::NoiseFloor {} : sc::measureNoise (audio);
    sc::JoinOptions o;
    o.keepChordsApart = false;
    o.noiseCeilingDb = sc::steadyNoiseCeilingDb (noise);
    return sc::cleanAgainstNoise (audio, sc::chordAnalysis (audio, sc::joinPhrases (audio, base, o)), noise);
}
sc::Analysis generalTakes (const sc::Audio& audio, const sc::Analysis& base)
{
    const auto noise = noNoise ? sc::NoiseFloor {} : sc::measureNoise (audio);
    sc::JoinOptions o;
    o.noiseCeilingDb = sc::steadyNoiseCeilingDb (noise);
    return sc::cleanAgainstNoise (audio, sc::joinPhrases (audio, base, o), noise);
}
sc::Analysis bassTakes (const sc::Audio& audio, const sc::Analysis& base)
{
    return noNoise ? base : sc::cleanAgainstNoise (audio, base, sc::measureNoise (audio));
}
sc::LabelOptions generalLabels()   // the General instrument's labels (2.5.0: the engine's own, not a copy)
{
    return sc::Engine::labelOptionsFor (sc::Engine::generalInstrument);
}

std::shared_ptr<sc::ZoneSet> onlyTake (const sc::ZoneSet& zs, int z, bool keepTag = true)
{
    auto one = std::make_shared<sc::ZoneSet>();
    one->rate = zs.rate;
    for (const auto& ch : zs.channels)
        one->channels.emplace_back (ch.begin() + zs.slices[(size_t) z], ch.begin() + zs.zoneEnd (z));
    one->slices = { 0 };
    one->roots = { zs.roots[(size_t) z] };
    one->tags = { keepTag ? zs.tags[(size_t) z] : 0 };
    one->noteIndex = { keepTag ? zs.noteIndex[(size_t) z] : 0 };
    one->kinds = { zs.kinds[(size_t) z] };
    one->chordNotes = { keepTag ? zs.chordNotes[(size_t) z] : std::vector<int> {} };
    return one;
}

// --- the AU, hosted as a host does (AudioToolbox) ---
std::string cf (CFStringRef s)
{
    if (s == nullptr)
        return {};
    char buf[512] {};
    CFStringGetCString (s, buf, sizeof (buf), kCFStringEncodingUTF8);
    return buf;
}

struct HostedUnit
{
    AudioComponentInstance unit = nullptr;
    std::string name;
    Float64 sampleTime = 0;
    ~HostedUnit()
    {
        if (unit != nullptr)
        {
            AudioUnitUninitialize (unit);
            AudioComponentInstanceDispose (unit);
        }
    }
    bool open (OSType subtype)
    {
        AudioComponentDescription d { kAudioUnitType_MusicDevice, subtype, 'NYsy', 0, 0 };
        AudioComponent c = AudioComponentFindNext (nullptr, &d);
        if (c == nullptr)
            return false;
        CFStringRef n = nullptr;
        AudioComponentCopyName (c, &n);
        name = cf (n);
        if (n != nullptr)
            CFRelease (n);
        UInt32 version = 0;
        AudioComponentGetVersion (c, &version);
        name += " (" + std::to_string (version >> 16) + "." + std::to_string ((version >> 8) & 255) + "." + std::to_string (version & 255) + ")";
        return AudioComponentInstanceNew (c, &unit) == noErr;
    }
    CFPropertyListRef state() const
    {
        CFPropertyListRef p = nullptr;
        UInt32 size = sizeof (p);
        AudioUnitGetProperty (unit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &p, &size);
        return p;
    }
    bool setState (CFPropertyListRef p)
    {
        return AudioUnitSetProperty (unit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &p, sizeof (p)) == noErr;
    }
    bool prepare (double rate, UInt32 block)
    {
        AudioStreamBasicDescription f {};
        f.mSampleRate = rate;
        f.mFormatID = kAudioFormatLinearPCM;
        f.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved;
        f.mBytesPerPacket = 4;
        f.mFramesPerPacket = 1;
        f.mBytesPerFrame = 4;
        f.mChannelsPerFrame = 2;
        f.mBitsPerChannel = 32;
        AudioUnitSetProperty (unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &f, sizeof (f));
        AudioUnitSetProperty (unit, kAudioUnitProperty_SampleRate, kAudioUnitScope_Global, 0, &rate, sizeof (rate));
        AudioUnitSetProperty (unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &block, sizeof (block));
        return AudioUnitInitialize (unit) == noErr;
    }
    void render (float* l, float* r, UInt32 n, const std::vector<std::array<int, 4>>& midi)   // status, d1, d2, offset
    {
        for (const auto& m : midi)
            MusicDeviceMIDIEvent (unit, (UInt32) m[0], (UInt32) m[1], (UInt32) m[2], (UInt32) m[3]);
        struct { AudioBufferList list; AudioBuffer second; } buffers {};
        buffers.list.mNumberBuffers = 2;
        buffers.list.mBuffers[0] = { 1, n * 4, l };
        buffers.second = { 1, n * 4, r };
        AudioUnitRenderActionFlags flags = 0;
        AudioTimeStamp ts {};
        ts.mSampleTime = sampleTime;
        ts.mFlags = kAudioTimeStampSampleTimeValid;
        AudioUnitRender (unit, &flags, &ts, 0, n, &buffers.list);
        sampleTime += n;
    }
    void printParameters() const
    {
        UInt32 size = 0;
        AudioUnitGetPropertyInfo (unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &size, nullptr);
        std::vector<AudioUnitParameterID> ids (size / sizeof (AudioUnitParameterID));
        AudioUnitGetProperty (unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, ids.data(), &size);
        std::cout << "params:";
        for (auto id : ids)
        {
            AudioUnitParameterInfo info {};
            UInt32 s = sizeof (info);
            AudioUnitGetProperty (unit, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global, id, &info, &s);
            AudioUnitParameterValue v = 0;
            AudioUnitGetParameter (unit, id, kAudioUnitScope_Global, 0, &v);
            std::cout << " " << ((info.flags & kAudioUnitParameterFlag_HasCFNameString) != 0 ? cf (info.cfNameString) : std::string (info.name))
                      << "=" << F (v, 6);
            if ((info.flags & kAudioUnitParameterFlag_CFNameRelease) != 0 && info.cfNameString != nullptr)
                CFRelease (info.cfNameString);
        }
        std::cout << "\n";
    }
    void printPresets() const
    {
        CFArrayRef presets = nullptr;
        UInt32 size = sizeof (presets);
        AudioUnitGetProperty (unit, kAudioUnitProperty_FactoryPresets, kAudioUnitScope_Global, 0, &presets, &size);
        const CFIndex count = presets != nullptr ? CFArrayGetCount (presets) : 0;
        std::cout << "host presets (" << count << "):";
        for (CFIndex i = 0; i < count; ++i)
            std::cout << " \"" << cf (((const AUPreset*) CFArrayGetValueAtIndex (presets, i))->presetName) << "\"";
        AUPreset present {};
        size = sizeof (present);
        AudioUnitGetProperty (unit, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &present, &size);
        std::cout << "; current: \"" << cf (present.presetName) << "\"\n";
        if (present.presetName != nullptr)
            CFRelease (present.presetName);
        if (presets != nullptr)
            CFRelease (presets);
    }
};

// a song's state as the JUCE build saved it (its binary XML: "VC2!", the text's length, the text): what every song made
// before 1.3.0 holds under "jucePluginState"
std::string juceStateBlob (const std::map<std::string, std::string>& attributes)
{
    auto esc = [] (const std::string& s)
    {
        std::string o;
        for (char c : s)
            o += c == '&' ? "&amp;" : c == '"' ? "&quot;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : std::string (1, c);
        return o;
    };
    std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n<Chop";
    for (const auto& [k, v] : attributes)
        xml += " " + k + "=\"" + esc (v) + "\"";
    xml += "/>\n";
    std::string blob = "VC2!";
    const std::uint32_t length = (std::uint32_t) xml.size() + 1;
    for (int i = 0; i < 4; ++i)
        blob += (char) ((length >> (8 * i)) & 255);
    blob += xml;
    blob += '\0';
    return blob;
}

int auCheck()
{
    // The installed AU, loaded as a host would; its state names the recording (as a song saved before 1.3.0); with no
    // window it must open and analyse it itself, then play a held key. Compared with SamplePlay rendering the same takes.
    const auto rec = input (1);
    const bool bass = arg (2) == "bass", drumsMode = arg (2) == "drums", polyMode = arg (2) == "poly";
    const auto code = indexOf ("--code") > 0 ? arg ((size_t) indexOf ("--code") + 1) : std::string ("Scut");
    if (code.size() != 4)
        return usage();
    HostedUnit au;
    if (! au.open ((OSType) ((code[0] << 24) | (code[1] << 16) | (code[2] << 8) | code[3])))
    {
        std::cerr << "the AU aumu " << code << " NYsy wasn't found\n";
        return 1;
    }
    std::cout << "loaded " << au.name << "\n";
    std::map<std::string, std::string> state {
        { "document", rec.string() }, { "instrument", std::to_string (bass ? 1 : drumsMode ? 2 : 0) }, { "kind", polyMode ? "8" : "0" },
        { "poly", polyMode ? "1" : "0" }, { "pitch", "0" }, { "loop", "0" }, { "octaveUp", "0" } };   // Speed, single, keys at their own pitch
    const float volumeDb = (float) option ("--volume", 0.0);
    const bool limiterOn = hasArg ("--limiter");
    state["volume"] = F (volumeDb, 4);
    state["limiter"] = limiterOn ? "1" : "0";
    const int fxAt = indexOf ("--fx");
    const bool effectsOn = fxAt > 0 && fxAt + 1 < (int) args.size();
    if (effectsOn)
    {
        const auto v = split (arg ((size_t) fxAt + 1), ',');
        const char* fxIds[] { "fxReverb", "fxDrive", "fxChorus", "fxDelay", "fxTone" };
        for (size_t i = 0; i < v.size() && i < 5; ++i)
            state[fxIds[i]] = v[i];
    }
    if (const int pAt = indexOf ("--preset"); pAt > 0 && pAt + 1 < (int) args.size())   // a song naming a preset, its recording gone
    {
        state["preset"] = arg ((size_t) pAt + 1);
        state["document"] = "/nonexistent/moved away.wav";
    }
    {   // as a host restores a song: the AU's own state with the plug-in's bytes under "jucePluginState" (and nothing newer)
        const auto blob = juceStateBlob (state);
        auto current = (CFPropertyListRef) au.state();
        auto dict = current != nullptr ? CFDictionaryCreateMutableCopy (nullptr, 0, (CFDictionaryRef) current)
                                       : CFDictionaryCreateMutable (nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        auto data = CFDataCreate (nullptr, (const UInt8*) blob.data(), (CFIndex) blob.size());
        CFDictionarySetValue (dict, CFSTR ("jucePluginState"), data);
        CFDictionaryRemoveValue (dict, CFSTR ("MakeASoundState"));
        au.setState (dict);
        CFRelease (data);
        CFRelease (dict);
        if (current != nullptr)
            CFRelease (current);
    }
    if (! au.prepare (48000.0, 512))
    {
        std::cerr << "the AU didn't initialize\n";
        return 1;
    }
    const int total = (int) (2.5 * 48000);
    sc::Channels out (2, std::vector<float> ((size_t) total));
    // the keys: one held key; poly: a chord of 4 whose top key is pressed harder and harder (aftertouch)
    auto keysFor = [&] (int key, int s, int n)
    {
        std::vector<std::array<int, 4>> m;
        const std::vector<int> chord = polyMode ? std::vector<int> { 0, 4, 7, 12 } : std::vector<int> { 0 };
        for (int extra : chord)
        {
            if (s == 0)
                m.push_back ({ 0x90, key + extra, 127, 0 });
            if (s <= 2 * 48000 && 2 * 48000 < s + n)
                m.push_back ({ 0x80, key + extra, 0, 2 * 48000 - s });
        }
        if (polyMode && s > 0 && s < 2 * 48000)
            m.push_back ({ 0xA0, key + 12, std::min (127, s / 600), 0 });
        return m;
    };
    auto renderKey = [&] (int key)
    {
        for (auto& c : out)
            std::fill (c.begin(), c.end(), 0.0f);
        for (int s = 0; s < total; s += 512)
        {
            const int n = std::min (512, total - s);
            au.render (out[0].data() + s, out[1].data() + s, (UInt32) n, keysFor (key, s, n));
        }
    };
    auto peakOf = [&] (const std::vector<float>& c) { float p = 0; for (auto v : c) p = std::max (p, std::abs (v)); return p; };
    const auto t0 = nowMs();
    int silentRenders = 0;
    // wait for the load first (the message thread running, as in a host), so no try renders silence: the AU's clock then
    // starts at the key every run and renders of two builds compare sample for sample
    CFRunLoopRunInMode (kCFRunLoopDefaultMode, 6.0, false);
    for (int tries = 0; tries < 60; ++tries)
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.25, false);
        renderKey (40);
        if (peakOf (out[0]) > 0.0f)
            break;
        ++silentRenders;
    }
    if (hasArg ("--preset"))
        au.printPresets();
    au.printParameters();
    std::cout << "the AU played after " << F ((nowMs() - t0) / 1000.0, 1) << " s (loading)\n";

    // the same key straight from SamplePlay, on the same takes (the review sidecar applied, as the AU does)
    sc::Audio audio;
    sc::Analysis analysed;
    std::string error;
    sc::LabelOptions labels;
    labels.harmonicsByAttack = bass || drumsMode;
    labels.minVibratoCents = bass || drumsMode ? labels.minVibratoCents : 40.0;
    labels.tuneVibratoByCentre = ! (bass || drumsMode);
    if (sc::isZoneFile (rec))
    {
        if (! sc::loadZoneDocument (rec, audio, analysed, error))
            return 1;
        sc::applyLabels (analysed, labels);
    }
    else
    {
        if (! sc::loadAudio (rec, audio, error))
            return 1;
        analysed = sc::analyse (audio, {}, labels);
        if (! (bass || drumsMode))
        {
            analysed = generalTakes (audio, analysed);
            sc::applyLabels (analysed, labels);
        }
        else if (bass)
        {
            analysed = bassTakes (audio, analysed);
            sc::applyLabels (analysed, labels);
        }
    }
    sc::Review review;
    review.load (rec, audio.frames(), audio.rate);
    const auto shown = review.apply (analysed);
    sc::Channels ref (2, std::vector<float> ((size_t) total));
    sampleplay::GeneralInstrument general;
    sc::BassKeyboard bassKeys;
    sc::DrumKeyboard drumKeys;
    drumKeys.prepare (48000.0);
    {   // the Drums instrument's takes (Engine::labelledWithUnusable): hits against the noise, pitchless ones kept
        auto hits = sc::drumAnalysis (audio, analysed);
        sc::applyLabels (hits, labels);
        for (auto& n : hits.notes)
            if (n.excluded && n.root < 0 && n.reason.rfind ("pitch can't be read", 0) == 0 && n.seconds >= 0.05)
            {
                n.excluded = false;
                n.reason.clear();
                n.root = n.guessRoot >= 0 ? n.guessRoot : 60;
                n.tunedNote = n.root;
                n.cents = 0.0f;
                n.label = sc::Label::plain;
            }
        sc::Analysis kept = hits;
        kept.notes.clear();
        for (const auto& n : hits.notes)
            if (! n.excluded && n.root >= 0)
                kept.notes.push_back (n);
        drumKeys.setSample (sc::drumSampleOf (sc::renderTakes (audio, review.apply (kept))));
    }
    general.prepare (48000.0);
    bassKeys.prepare (48000.0);
    general.octave = 0;
    bassKeys.octave = 0;
    sc::Limiter limiter;
    limiter.prepare (48000.0);
    general.pressureVibrato = true;   // 0.51.1: as the plug-in
    if (polyMode)
    {
        general.kind = sampleplay::GeneralInstrument::dynamicKind;
        general.voices = 10;
        general.vibratoReach = 2;
    }
    // 2.16.0: with the generated samples, as the engine makes them (General / Bass; none for Drums)
    sc::generate::Cache generatedCache;
    const auto made = drumsMode ? sc::generate::Result { std::make_shared<const sc::Audio> (audio), shown, audio.frames(), 0 }
                                : sc::generate::extend (std::make_shared<const sc::Audio> (audio), shown, generatedCache, {}, ! bass);
    general.setZones (sampleplay::prepareZones (std::make_shared<const sc::ZoneSet> (sc::renderTakes (*made.audio, made.analysis))));
    bassKeys.setSample (sampleplay::bassSampleOf (std::make_shared<const sc::ZoneSet> (sc::renderZones (*made.audio, made.analysis, review.held)), review.held));
    {   // the bass / drum clock where the AU's was at the key (it also ran its silent tries)
        sc::Channels scratch (2, std::vector<float> (512));
        const Midi none;
        for (int64_t done = 0; done < (int64_t) silentRenders * total; done += 512)
        {
            const int n = (int) std::min<int64_t> (512, (int64_t) silentRenders * total - done);
            render (bassKeys, scratch, 0, n, none);
            render (drumKeys, scratch, 0, n, none);
        }
    }
    const auto fpcr = [] { std::uint64_t v; asm volatile ("mrs %0, fpcr" : "=r"(v)); return v; }();
    asm volatile ("msr fpcr, %0" ::"r"(fpcr | (1ull << 24)));   // tiny values flushed to zero, as the plug-in's process
    for (int s = 0; s < total; s += 512)
    {
        const int n = std::min (512, total - s);
        Midi midi;
        for (const auto& m : keysFor (40, s, n))
            midi.add ((std::uint8_t) m[0], (std::uint8_t) m[1], (std::uint8_t) m[2], m[3]);
        if (bass)
            render (bassKeys, ref, s, n, midi);
        else if (drumsMode)
            render (drumKeys, ref, s, n, midi);
        else
        {
            render (general, ref, s, n, midi);
            if (polyMode)   // as the plug-in: -6 dB, then the limiter
            {
                for (auto& c : ref)
                    for (int i = s; i < s + n; ++i)
                        c[(size_t) i] *= 0.5f;
                float* block[2] { ref[0].data() + s, ref[1].data() + s };
                limiter.process (block, 2, n);
            }
        }
    }
    asm volatile ("msr fpcr, %0" ::"r"(fpcr));
    if (const int oAt = indexOf ("--out"); oAt > 0 && oAt + 1 < (int) args.size())   // the AU's render as 32-bit float
        if (! sc::writeWav (outputArg (arg ((size_t) oAt + 1), "the output WAV"), out, 48000.0, 32, true, error))
            std::cerr << error << "\n";
    if (volumeDb != 0.0f || limiterOn || effectsOn)
    {
        const int from = 4800;   // past the volume's 20 ms glide
        double so = 0.0, sr = 0.0;
        float peakOut = 0.0f, peakRef = 0.0f;
        for (int c = 0; c < 2; ++c)
            for (int i = from; i < total; ++i)
            {
                so += (double) out[(size_t) c][(size_t) i] * out[(size_t) c][(size_t) i];
                sr += (double) ref[(size_t) c][(size_t) i] * ref[(size_t) c][(size_t) i];
                peakOut = std::max (peakOut, std::abs (out[(size_t) c][(size_t) i]));
                peakRef = std::max (peakRef, std::abs (ref[(size_t) c][(size_t) i]));
            }
        std::cout << "Volume " << F (volumeDb, 0) << " dB" << (limiterOn ? " + Limiter" : "") << ": level vs SamplePlay direct "
                  << F (10.0 * std::log10 (so / sr), 2) << " dB; peak " << F (dB (peakOut), 2) << " dBFS (direct " << F (dB (peakRef), 2) << ")\n";
        return 0;
    }
    float worst = 0.0f;
    int differing = 0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < total; ++i)
            if (const float d = std::abs (out[(size_t) c][(size_t) i] - ref[(size_t) c][(size_t) i]); d > 0.0f)
            {
                ++differing;
                worst = std::max (worst, d);
            }
    std::cout << (bass ? "Bass" : drumsMode ? "Drums" : polyMode ? "General polyphonic, Dynamic (4 keys, aftertouch)" : "General") << ": peak "
              << F (dB (peakOf (out[0])), 1) << " dB; differs from SamplePlay direct in " << differing << " samples (worst " << worst << ")\n";
    return differing == 0 && peakOf (out[0]) > 0.0f ? 0 : 1;
}

// --- the test keyboard: a CoreMIDI source the app sees as an input ---
int keys()
{
    MIDIClientRef client = 0;
    MIDIEndpointRef source = 0;
    if (MIDIClientCreate (CFSTR ("ChopTool"), nullptr, nullptr, &client) != noErr
        || MIDISourceCreate (client, CFSTR ("Chop Test Keys"), &source) != noErr)
    {
        std::cerr << "can't create a virtual MIDI output\n";
        return 1;
    }
    auto send = [&] (std::uint8_t a, std::uint8_t b, std::uint8_t c)
    {
        Byte buffer[256];
        auto* list = (MIDIPacketList*) buffer;
        auto* packet = MIDIPacketListInit (list);
        const Byte msg[3] { a, b, c };
        MIDIPacketListAdd (list, sizeof (buffer), packet, 0, 3, msg);
        MIDIReceived (source, list);
    };
    std::this_thread::sleep_for (std::chrono::milliseconds ((int) (num (1) * 1000.0)));
    for (size_t i = 2; i < args.size(); ++i)
    {
        const auto parts = split (args[i], ':');
        const int key = std::atoi (parts[0].c_str());
        if (key == 64 && parts.size() > 2 && parts[1] == "pedal")   // "64:pedal:on|off"
        {
            send (0xB0, 64, parts[2] == "on" ? 127 : 0);
            continue;
        }
        const float vel = parts.size() > 1 ? (float) std::atof (parts[1].c_str()) : 0.5f;
        const double hold = parts.size() > 2 ? std::atof (parts[2].c_str()) : 0.5;
        send (0x90, (std::uint8_t) key, (std::uint8_t) std::clamp ((int) std::lround (vel * 127.0f), 1, 127));
        std::cout << "key " << key << " down" << std::endl;
        std::this_thread::sleep_for (std::chrono::milliseconds ((int) (hold * 1000.0)));
        send (0x80, (std::uint8_t) key, 0);
    }
    std::this_thread::sleep_for (std::chrono::milliseconds (300));
    MIDIEndpointDispose (source);
    MIDIClientDispose (client);
    return 0;
}
} // namespace

int main (int argc, char** argv)
{
    for (int i = 1; i < argc; ++i)
        args.push_back (argv[i]);
    const auto cmd = arg (0);
    if (args.size() >= 3 && cmd == "keys")
        return keys();
    if (args.size() >= 3 && cmd == "au-check")
        return auCheck();
    if (args.size() >= 4 && cmd == "fx")   // 0.48.0: fx <in> <out.wav> <reverb,drive,chorus,delay[,tone]> [from s] [to s]
    {
        sc::Audio a;
        if (! load (1, a))
            return 1;
        const auto amounts = split (arg (3), ',');
        const int from = args.size() > 4 ? (int) (num (4) * a.rate) : 0;
        const int to = args.size() > 5 ? std::min (a.frames(), (int) (num (5) * a.rate)) : a.frames();
        sc::Channels ch (2);
        for (int c = 0; c < 2; ++c)
        {
            const auto& src = a.channels[(size_t) std::min (c, a.numChannels() - 1)];
            ch[(size_t) c].assign (src.begin() + from, src.begin() + std::max (from, to));
            ch[(size_t) c].resize (ch[(size_t) c].size() + (size_t) (4.0 * a.rate), 0.0f);   // room for the tails
        }
        sc::Effects fx;
        fx.prepare (a.rate);
        for (int e = 0; e < sc::Effects::count && e < (int) amounts.size(); ++e)
            fx.setAmount (e, (float) std::atof (amounts[(size_t) e].c_str()));
        if ((int) amounts.size() > sc::Effects::count)   // 0.48.1: a fifth value = Drive's Tone
            fx.setTone ((float) std::atof (amounts[(size_t) sc::Effects::count].c_str()));
        for (size_t s0 = 0; s0 < ch[0].size(); s0 += 512)
        {
            float* p[] { ch[0].data() + s0, ch[1].data() + s0 };
            fx.process (p, 2, (int) std::min ((size_t) 512, ch[0].size() - s0));
        }
        float peak = 0.0f;
        for (auto& c : ch)
            for (auto v : c)
                peak = std::max (peak, std::abs (v));
        auto measure = [&] (const std::vector<float>& x, double& rmsDb)   // 0.48.1: the share over 5 kHz, and the RMS
        {
            double b[2][5] {};
            for (int k = 0; k < 2; ++k)
            {
                const double q = k == 0 ? 0.5412 : 1.3066, w = 2.0 * M_PI * 5000.0 / a.rate;
                const double c = std::cos (w), al = std::sin (w) / (2.0 * q), a0 = 1.0 + al;
                b[k][0] = (1.0 + c) / 2.0 / a0; b[k][1] = -(1.0 + c) / a0; b[k][2] = b[k][0]; b[k][3] = -2.0 * c / a0; b[k][4] = (1.0 - al) / a0;
            }
            double z[2][2] {}, hi = 0.0, all = 0.0;
            for (auto v : x)
            {
                double y = v;
                for (int k = 0; k < 2; ++k)
                {
                    const double o = b[k][0] * y + z[k][0];
                    z[k][0] = b[k][1] * y - b[k][3] * o + z[k][1];
                    z[k][1] = b[k][2] * y - b[k][4] * o;
                    y = o;
                }
                hi += y * y;
                all += (double) v * v;
            }
            rmsDb = 10.0 * std::log10 (all / (double) std::max<size_t> (1, x.size()) + 1.0e-20);
            return 10.0 * std::log10 (hi / std::max (1.0e-20, all) + 1.0e-20);
        };
        double rmsDb = 0.0;
        const double high = measure (ch[0], rmsDb);
        std::string error;
        const bool ok = sc::writeWav (outputArg (arg (2), "the output WAV"), ch, a.rate, 24, false, error);
        std::cout << (ok ? "written, peak " + F (dB (peak), 1) + " dBFS, rms " + F (rmsDb, 1) + " dB, over 5 kHz " + F (high, 1) + " dB"
                         : "failed: " + error) << "\n";
        return ok ? 0 : 1;
    }
    if (args.size() >= 3 && cmd == "same")   // 0.36.0: same <a> <b>: identical audio as Chop reads it
    {
        sc::Audio a, b;
        if (! load (1, a) || ! load (2, b))
            return 1;
        bool same = a.rate == b.rate && a.channels.size() == b.channels.size() && a.frames() == b.frames() && a.bits == b.bits;
        for (size_t c = 0; same && c < a.channels.size(); ++c)
            same = a.channels[c] == b.channels[c];
        if (! same && a.channels.size() == b.channels.size() && a.frames() == b.frames())   // 1.1.0: how far apart
        {
            int differing = 0;
            float worst = 0.0f, peak = 0.0f;
            for (size_t c = 0; c < a.channels.size(); ++c)
                for (size_t i = 0; i < a.channels[c].size(); ++i)
                {
                    const float d = std::abs (a.channels[c][i] - b.channels[c][i]);
                    differing += d > 0.0f ? 1 : 0;
                    worst = std::max (worst, d);
                    peak = std::max (peak, std::abs (a.channels[c][i]));
                }
            std::cout << differing << " samples differ, the largest by " << worst << " (" << F (dB (worst) - dB (peak), 1) << " dB under the peak)\n";
        }
        std::cout << (same ? "identical: " : "DIFFERENT: ") << a.frames() << " / " << b.frames() << " frames, " << a.channels.size()
                  << " / " << b.channels.size() << " ch, " << a.bits << " / " << b.bits << " bits\n";
        return same ? 0 : 1;
    }
    if (args.size() >= 3 && cmd == "factory-presets")
    {
        // 0.36.0: each "<Category> <Name>.flac|wav|aif" in the source folder (a trailing " Samples" dropped) becomes the
        // preset <Name> in the out folder, made as Write would: the category's labels, the review sidecar beside the
        // source applied if there is one, the zone file, the instrument parameter
        const auto srcDir = input (1);
        const auto outDir = outputArg (arg (2) + "/.", "the presets folder").parent_path();
        fs::create_directories (outDir);
        int made = 0;
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator (srcDir))
            if (e.is_regular_file())
            {
                const auto ext = sc::text::lower (e.path().extension().string());
                if (ext == ".flac" || ext == ".wav" || ext == ".aif" || ext == ".aiff")
                    files.push_back (e.path());
            }
        std::sort (files.begin(), files.end());
        for (const auto& f : files)
        {
            auto base = f.stem().string();
            if (sc::text::endsWith (base, " Samples"))
                base = base.substr (0, base.size() - 8);
            const auto category = sc::text::beforeFirst (base, ' ');
            const auto name = sc::text::trim (sc::text::afterFirst (base, ' '));
            const auto& cats = sc::presets::categories();
            const int instrument = (int) (std::find (cats.begin(), cats.end(), category) - cats.begin());
            if (instrument > 2 || name.empty())
            {
                std::cerr << "skipped " << f.filename().string() << ": not \"<General|Bass|Drums> <Name>\"\n";
                continue;
            }
            sc::Audio audio;
            std::string error;
            if (! sc::loadAudio (f, audio, error))
            {
                std::cerr << f.filename().string() << ": " << error << "\n";
                return 1;
            }
            sc::LabelOptions labels;
            labels.harmonicsByAttack = instrument != 0;
            if (instrument == 0)
            {
                labels.minVibratoCents = 40.0;
                labels.tuneVibratoByCentre = true;
            }
            sc::Review review;
            review.load (f, audio.frames(), audio.rate);
            const auto shown = review.apply (sc::analyse (audio, {}, labels));
            const auto temp = outDir / (".zones-" + name);
            std::error_code ec;
            fs::remove_all (temp, ec);
            fs::create_directories (temp);
            // 2.16.0: with the generated samples, as Write makes them (General and Bass; none for Drums)
            sc::generate::Cache cache;
            const auto withMade = instrument == 2 ? sc::generate::Result { std::make_shared<const sc::Audio> (audio), shown, audio.frames(), 0 }
                                                  : sc::generate::extend (std::make_shared<const sc::Audio> (audio), shown, cache, {}, instrument != 1);
            const auto zs = sc::renderZones (*withMade.audio, withMade.analysis, review.held);
            const auto wav = temp / "Multi.wav";
            if (zs.slices.empty() || ! sc::writeZoneFile (zs, wav, review.held, audio.bits, audio.isFloat, error))
            {
                std::cerr << f.filename().string() << ": no zone file (" << error << ")\n";
                fs::remove_all (temp, ec);
                return 1;
            }
            sc::presets::Contents c;
            c.name = name;
            c.category = category;
            c.zoneWav = wav;
            c.zoneJson = temp / "Multi.json";
            c.version = CHOP_VERSION;
            c.parameters = { { "instrument", (float) instrument } };
            const bool ok = sc::presets::save (c, error, false, outDir);
            fs::remove_all (temp, ec);
            if (! ok)
            {
                std::cerr << name << ": " << error << "\n";
                return 1;
            }
            int included = 0;
            for (const auto& n : shown.notes)
                included += n.excluded || n.root < 0 ? 0 : 1;
            std::cout << category << ": " << name << " (" << included << " notes, " << zs.slices.size() << " zones)\n";
            ++made;
        }
        std::cout << made << " factory presets in " << outDir.string() << "\n";
        return made > 0 ? 0 : 1;
    }
    if (args.size() >= 3 && cmd == "write")
    {
        const auto src = input (1);
        const auto out = outputArg (arg (2) + "/.", "the output folder").parent_path();
        sc::Audio audio;
        if (! load (1, audio))
            return 1;
        sc::WriteOptions opt;
        opt.appVersion = CHOP_VERSION;
        if (indexOf ("--held") > 0 && arg ((size_t) indexOf ("--held") + 1) == "plain")
            opt.held = sc::HeldChoice::longPlainOnly;
        const auto r = sc::writeAll (audio, sc::analyse (audio), src, out, opt);
        if (! r.error.empty())
        {
            std::cerr << r.error << "\n";
            return 1;
        }
        std::cout << r.noteFiles.size() << " notes and a " << r.zones << "-zone file written to " << out.string() << "\n";
        return 0;
    }
    if (args.size() >= 4 && cmd == "spectrum")   // 0.40.0: the strongest peaks (Hz, note, dB)
    {
        sc::Audio audio;
        if (! load (1, audio, false))
            return 1;
        const auto mono = audio.mono();
        const int from = (int) (num (2) * audio.rate), to = std::min ((int) mono.size(), (int) (num (3) * audio.rate));
        int fft = 1;
        while (fft < std::max (to - from, 65536))
            fft <<= 1;
        const auto p = sc::pitch::powerSpectrum (mono.data() + from, to - from, fft);
        const double binHz = audio.rate / fft;
        double top = 0.0;
        for (size_t b = 3; b < p.size() / 4; ++b)
            top = std::max (top, p[b]);
        std::string line;
        for (size_t b = (size_t) (27.0 / binHz); b < (size_t) (2000.0 / binHz) && b + 2 < p.size(); ++b)
            if (p[b] > p[b - 1] && p[b] >= p[b + 1] && p[b] > p[b - 2] && p[b] >= p[b + 2] && p[b] > top * 1.0e-4)
                line += F (b * binHz, 0) + "Hz " + sc::noteName ((int) std::lround (sc::pitch::hzToMidi (b * binHz))).text() + " "
                        + F (10.0 * std::log10 (p[b] / top), 0) + "dB  ";
        std::cout << line << "\n";
        return 0;
    }
    if (args.size() >= 2 && cmd == "repeats")   // 2.17.0: repeated long takes of one kind and pitch: which one is kept
    {
        sc::Audio audio;
        std::string error;
        if (! sc::loadAudio (input (1), audio, error))
        {
            std::cout << error << "\n";
            return 1;
        }
        using E = sc::Engine;
        const std::string which = args.size() >= 3 ? arg (2) : "general";
        const auto choice = which == "bass" ? E::bassInstrument : which == "chords" ? E::chordInstrument : E::generalInstrument;
        const auto labelled = E::labelledFor (choice, audio, sc::analyse (audio));
        int left = 0;
        for (size_t i = 0; i < labelled.notes.size(); ++i)
        {
            const auto& n = labelled.notes[i];
            if (n.root < 0 || ! n.isLong)
                continue;
            const bool repeat = n.excluded && n.reason.rfind (sc::repeatReasonPrefix, 0) == 0;
            left += repeat;
            std::printf ("%3d %7.2f s %-8s %-14s %5.2f s  spread %5.1f c  %s\n", (int) i + 1, n.onset / labelled.rate,
                         sc::noteText (n).c_str(), sc::typeOf (n).c_str(), n.seconds, sc::pitchSpreadCents (n, labelled.rate),
                         repeat ? ("LEFT OUT: " + n.reason).c_str() : n.excluded ? ("(left out: " + n.reason + ")").c_str() : "");
        }
        std::printf ("%d of %d notes left out as weaker repeats\n", left, (int) labelled.notes.size());
        return 0;
    }
    if (args.size() >= 2 && cmd == "type")   // 0.38.0
    {
        for (size_t i = 1; i < args.size(); ++i)
        {
            sc::Audio audio;
            std::string error;
            if (! sc::loadAudio (input (i), audio, error))
            {
                std::cout << input (i).filename().string() << ": " << error << "\n";
                continue;
            }
            const auto g = sc::guessType (audio, sc::analyse (audio));
            std::cout << R (sc::instrumentName (g.instrument), 8) << " " << input (i).filename().string() << ": " << g.sounds << " sounds, no pitch "
                      << std::lround (g.drumShare * 100) << " %, chords " << std::lround (g.chordShare * 100) << " %, median "
                      << (g.medianRoot >= 0 ? std::string (sc::noteName ((int) g.medianRoot).text()) : std::string ("-")) << ", under C2 " << g.belowLowC << ", chord takes " << g.chords << ", one series "
                      << F (g.oneSeries, 2) << ", all notes " << F (g.allNotes, 2) << ", foreign " << F (g.foreign, 1) << " (" << g.reason << ")\n";
        }
        return 0;
    }
    if (args.size() >= 4 && cmd == "concat")   // 0.38.0
    {
        const double gap = num (2);
        std::vector<float> out;
        double rate = 0.0;
        for (size_t i = 3; i < args.size(); ++i)
        {
            sc::Audio a;
            if (! load (i, a, false))
                continue;
            if (rate == 0.0)
                rate = a.rate;
            auto m = a.mono();
            if (std::abs (a.rate - rate) > 1.0)
                m = sc::dsp::resample (m, a.rate / rate);
            out.insert (out.end(), m.begin(), m.end());
            out.insert (out.end(), (size_t) (gap * rate), 0.0f);
        }
        std::string error;
        const bool ok = rate > 0.0 && sc::writeWav (outputArg (arg (1), "the output WAV"), { out }, rate, 24, false, error);
        std::cout << (ok ? "written " + F (out.size() / rate, 1) + " s" : "failed: " + error) << "\n";
        return ok ? 0 : 1;
    }
    if (args.size() >= 2 && cmd == "chord-check")   // 0.37.0
    {
        sc::Audio audio;
        if (! load (1, audio))
            return 1;
        const auto t0 = nowMs();
        const auto a = chordTakes (audio, sc::analyse (audio));
        std::cout << a.notes.size() << " takes, read in " << F ((nowMs() - t0) / 1000.0, 2) << " s\n";
        // the expected chords. Two CSV forms: "file,start_s,..." with files "<x>_<Root>_<quality>_<position>.wav", or
        // (0.40.0) a header naming start_s, root, type and lowest_note
        struct Want { double t = 0.0; std::string root, type, text; int bassPc = -1; };
        std::vector<Want> expected;
        auto pcOf = [] (const std::string& name)
        {
            const bool digits = name.find_first_of ("0123456789") != std::string::npos;
            const int m = sc::midiOf (name + (digits ? "" : "4"));
            return m >= 0 ? m % 12 : -1;
        };
        auto numeric = [] (const std::string& s) { return ! s.empty() && s.find_first_not_of ("0123456789.") == std::string::npos; };
        if (args.size() >= 3)
        {
            std::ifstream in (input (2));
            std::vector<std::string> lines;
            for (std::string l; std::getline (in, l);)
                lines.push_back (sc::text::trim (l));
            const auto header = lines.empty() ? std::vector<std::string> {} : split (lines[0], ',');
            auto col = [&] (const char* n) { const auto it = std::find (header.begin(), header.end(), n); return it == header.end() ? -1 : (int) (it - header.begin()); };
            const int cStart = col ("start_s"), cRoot = col ("root"), cType = col ("type"), cLow = col ("lowest_note"), cInv = col ("inversion");
            for (const auto& l : lines)
            {
                const auto cols = split (l, ',');
                auto c = [&] (int i) { return i >= 0 && i < (int) cols.size() ? cols[(size_t) i] : std::string(); };
                Want w;
                if (cStart >= 0 && cRoot >= 0 && cType >= 0)
                {
                    if (! numeric (c (cStart)))
                        continue;
                    w = { std::atof (c (cStart).c_str()), c (cRoot), c (cType), c (cRoot) + " " + c (cType) + (cInv >= 0 ? " " + c (cInv) : std::string()),
                          cLow >= 0 ? pcOf (c (cLow)) : -1 };
                }
                else
                {
                    if (cols.size() < 2 || ! numeric (cols[1]))
                        continue;
                    const auto stem = cols[0].substr (0, cols[0].rfind ('.'));
                    const auto parts = split (stem, '_');
                    if (parts.size() < 3)
                        continue;
                    const auto& root = parts[parts.size() - 3];
                    const auto& type = parts[parts.size() - 2];
                    w = { std::atof (cols[1].c_str()), root, type, root + " " + type + (parts.size() >= 4 ? " " + parts.back() : std::string()), -1 };
                }
                expected.push_back (w);
            }
        }
        auto pcs = [] (int root, int quality)
        {
            std::set<int> out;
            if (root >= 0 && quality >= 0)
                for (int i : sc::chordQualities()[(size_t) quality].intervals)
                    out.insert (((root + i) % 12 + 12) % 12);
            return out;
        };
        int right = 0, same = 0, compared = 0, bassRight = 0, bassCompared = 0;
        for (size_t k = 0; k < a.notes.size(); ++k)
        {
            const auto& n = a.notes[k];
            const double t = n.onset / audio.rate;
            std::string line = L (std::to_string (k + 1), 3) + " " + L (F (t, 2), 7) + " s " + L (F (n.seconds, 1), 5) + " s  ";
            if (n.chord.valid())
            {
                std::string notes;
                for (int m : n.chord.notes)
                    notes += (notes.empty() ? "" : " ") + std::string (sc::noteName (m).text());
                line += R (sc::chordName (n.chord), 8) + " inv " + std::to_string (n.chord.inversion) + " bass " + sc::noteName (n.chord.bass).text()
                        + " pos " + F (n.chord.position, 1) + " fit " + F (n.chord.confidence, 2) + "  [" + notes + "]";
            }
            else
                line += "EXCLUDED: " + n.reason;
            if (n.excluded && n.chord.valid())
                line += "  EXCLUDED: " + n.reason;
            if (! expected.empty() && ! n.excluded)
            {
                const auto best = std::min_element (expected.begin(), expected.end(), [t] (const Want& x, const Want& y) { return std::abs (x.t - t) < std::abs (y.t - t); });
                if (std::abs (best->t - t) < 0.5)
                {
                    const int wantRoot = pcOf (best->root), wantQuality = sc::chordQualityIndex (best->type);
                    const bool ok = n.chord.valid() && wantRoot == n.chord.root && wantQuality == n.chord.quality;
                    const bool equivalent = ! ok && n.chord.valid() && wantQuality >= 0 && pcs (wantRoot, wantQuality) == pcs (n.chord.root, n.chord.quality);
                    ++compared;
                    right += ok;
                    same += equivalent;
                    line += (ok ? "   ok (" : equivalent ? "   SAME NOTES, another name (" : "   WRONG (") + best->text + ")";
                    if (best->bassPc >= 0 && n.chord.valid())
                    {
                        ++bassCompared;
                        const bool b = n.chord.bass % 12 == best->bassPc;
                        bassRight += b;
                        if (! b)
                            line += "  BASS " + std::string (sc::pitchClassName (n.chord.bass % 12)) + " (want " + sc::pitchClassName (best->bassPc) + ")";
                    }
                }
                else
                    line += "   (no expected chord here)";
            }
            std::cout << line << "\n";
        }
        if (! expected.empty())
            std::cout << "\n" << right << " / " << compared << " named as expected, " << same << " the same notes under another name, "
                      << compared - right - same << " wrong; " << expected.size() << " expected"
                      << (bassCompared > 0 ? "; bass right " + std::to_string (bassRight) + " / " + std::to_string (bassCompared) : std::string()) << "\n";
        return 0;
    }
    if (args.size() >= 2 && cmd == "chords")   // detectChord's numbers per note
    {
        sc::Audio audio;
        if (! load (1, audio, false))
            return 1;
        const auto a = sc::analyse (audio);
        const auto mono = audio.mono();
        for (size_t k = 0; k < a.notes.size(); ++k)
        {
            const auto& n = a.notes[k];
            if (arg (2) != "all" && ! n.isLong)
                continue;
            sc::ChordProbe p;
            int lo = -1, hi = -1;
            float c = 0.0f;
            const bool chord = sc::detectChord (mono, n, audio.rate, lo, hi, c, &p);
            auto nn = [] (double f) { return f > 0.0 ? std::string (sc::noteName ((int) std::lround (sc::pitch::hzToMidi (f))).text()) : std::string ("-"); };
            std::cout << L (std::to_string (k + 1), 3) << " " << L (F (n.onset / audio.rate, 2), 7) << " s " << R (sc::noteText (n), 8) << R (sc::typeOf (n), 14)
                      << " f1 " << R (nn (p.f1), 4) << L (F (p.share1 * 100.0, 0), 3) << "%  f2 " << R (nn (p.f2), 4) << L (F (p.share2 * 100.0, 0), 3) << "%"
                      << (chord ? "  CHORD " + std::string (sc::noteName (lo).text()) + "+" + sc::noteName (hi).text() : std::string())
                      << "\n      " << p.peakList << "\n";
        }
        return 0;
    }
    if (args.size() >= 2 && cmd == "keyclick")   // keyclick <rec.wav> [general|bass|chords|drums] [--out <wav>] [--hold s]
    {   // every take's key played through the engine with the defaults (as the app after opening): clicks at on / off
        sc::Audio a0;
        if (! load (1, a0))
            return 1;
        auto audio = std::make_shared<const sc::Audio> (std::move (a0));
        using E = sc::Engine;
        auto choice = E::generalInstrument;
        if (args.size() >= 3 && arg (2) == "bass") choice = E::bassInstrument;
        if (args.size() >= 3 && arg (2) == "chords") choice = E::chordInstrument;
        if (args.size() >= 3 && arg (2) == "drums") choice = E::drumInstrument;
        double hold = 1.5;
        int shift = 0, pressure = -1;
        bool space = std::find (args.begin(), args.end(), "--space") != args.end();
        const bool mono = std::find (args.begin(), args.end(), "--mono") != args.end();   // Voices: Monophonic (no output limiter)
        std::string outPath;
        for (size_t i = 2; i + 1 < args.size(); ++i)
        {
            if (arg (i) == "--hold") hold = std::stod (arg (i + 1));
            if (arg (i) == "--out") outPath = arg (i + 1);
            if (arg (i) == "--shift") shift = std::stoi (arg (i + 1));
            if (arg (i) == "--space") space = true;   // the note preview (the window's Space) instead of the keys
            if (arg (i) == "--pressure") pressure = std::stoi (arg (i + 1));   // channel pressure 0-127: rises with the key, falls before its release
        }
        struct Host final : E::Host
        {
            std::map<int, float> values;
            Host() { for (int p = 0; p < sc::params::count; ++p) values[p] = sc::params::info ((sc::params::Id) p).def; }
            float param (sc::params::Id p) const override { return values.at ((int) p); }
            void setParam (sc::params::Id p, float v) override { values[(int) p] = v; }
            void post (std::function<void()>) override {}
            bool onMessageThread() const override { return true; }
        } host;
        host.setParam (sc::params::instrument, (float) choice);
        if (mono)
            host.setParam (sc::params::poly, 0.0f);
        E engine (host);
        engine.followInstrument();
        const double rate = 48000.0;
        constexpr int block = 128;   // the web's block; the Mac's is larger
        engine.prepare (rate, block);
        const auto labelled = E::labelledFor (choice, *audio, sc::analyse (*audio));
        engine.rebuild (audio, labelled, sc::HeldChoice::vibratoElseLongPlain);
        for (int i = 0; i < 6000 && ! engine.takesReady(); ++i)
            std::this_thread::sleep_for (std::chrono::milliseconds (5));
        std::vector<float> outL, outR;
        double lastEventUs = 0.0, worstAfterUs = 0.0, worstSteadyUs = 0.0;
        auto render = [&] (std::vector<E::Midi> at0, int frames)
        {
            std::vector<float> l (block), r (block);
            float* o[2] { l.data(), r.data() };
            for (int done = 0; done < frames; done += block)
            {
                std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
                const auto t0 = std::chrono::steady_clock::now();
                engine.process (o, 2, block, done == 0 ? at0.data() : nullptr, done == 0 ? (int) at0.size() : 0);
                const double us = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count();
                if (done == 0 && ! at0.empty()) lastEventUs = us;
                if (done > 0 && done < 64 * block) worstAfterUs = std::max (worstAfterUs, us);
                if (done >= 64 * block) worstSteadyUs = std::max (worstSteadyUs, us);
                outL.insert (outL.end(), l.begin(), l.end());
                outR.insert (outR.end(), r.begin(), r.end());
            }
        };
        auto midi = [] (int s, int key, int v) { E::Midi m; m.bytes[0] = (unsigned char) s; m.bytes[1] = (unsigned char) key; m.bytes[2] = (unsigned char) v; m.size = 3; return m; };
        std::printf ("%s: %d notes, instrument %d, defaults; per key: the first samples, the largest step within 3 ms of\n"
                     "the key / its release vs the largest step in the 50 ms of steady sound before (dB; a click = a step far over it)\n",
                     arg (1).c_str(), (int) labelled.notes.size(), (int) choice);
        std::set<int> keys;
        for (const auto& n : labelled.notes)
            if (! n.excluded && n.root > 0)
                keys.insert (n.root + shift + (host.param (sc::params::octaveUp) > 0.5f ? 12 : 0));
        render ({}, (int) (0.5 * rate));
        auto db = [] (double x) { return 20.0 * std::log10 (std::max (x, 1e-9)); };
        if (const auto at = std::find (args.begin(), args.end(), "--poly"); at != args.end() && at + 1 != args.end())
        {   // n keys held at once (a fifth apart from the lowest take, then up): the block times while they sound
            const int n = std::atoi ((at + 1)->c_str());
            const int base = keys.empty() ? 60 : *keys.begin();
            std::vector<E::Midi> on;
            for (int i = 0; i < n; ++i)
                on.push_back (midi (0x90, base + shift + i * 3, 100));
            worstSteadyUs = 0.0;
            double total = 0.0;
            int blocks = 0;
            render (on, block);
            for (int b = 0; b < 400; ++b)
            {
                const auto t0 = std::chrono::steady_clock::now();
                render ({}, block);
                total += std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count();
                ++blocks;
            }
            std::printf ("%d keys held from %d (+%d): a %d-frame block (%.0f us of sound) takes %.0f us on average\n", n, base + shift, shift,
                         block, block / rate * 1e6, total / blocks);
            return 0;
        }
        if (space)
        {   // the window's Space: Engine::playNote on each note, to its end; then the highs at its start and end
            if (const auto t = engine.shownTakes())
                for (size_t i = 0; i < t->places.size(); ++i)
                {
                    const auto& pl = t->places[i];
                    const int overlapNext = i + 1 < t->places.size() ? pl.end() - t->places[i + 1].from : 0;
                    std::printf ("  take at %.3f s: %.3f-%.3f s (speed %.4f)%s\n", pl.onset / audio->rate, pl.from / audio->rate,
                                 pl.end() / audio->rate, pl.speed,
                                 overlapNext > 0 ? (" - the next take starts " + std::to_string (overlapNext) + " frames before its end").c_str() : "");
                }
            const size_t ms = (size_t) (rate / 1000);
            auto hf = [&] (size_t w) { double s2 = 0.0; for (size_t i = std::max<size_t> (w, 2); i < w + ms && i < outL.size(); ++i) { const double d = outL[i] - 2.0 * outL[i - 1] + outL[i - 2]; s2 += d * d; } return std::sqrt (s2 / (double) ms); };
            for (const auto& n : labelled.notes)
            {
                if (n.excluded)
                    continue;
                const size_t on = outL.size();
                if (! engine.playNote (n))
                {
                    std::printf ("  note at %.2f s: nothing to play\n", n.onset / audio->rate);
                    continue;
                }
                while (engine.isPlaying() && outL.size() - on < (size_t) (10 * rate))
                    render ({}, block);
                const size_t end = outL.size();
                render ({}, (int) (0.3 * rate));
                // where the sound is: the first / last frame over -80 dB
                size_t a = on, b = end;
                while (a < end && std::abs (outL[a]) < 1e-4f) ++a;
                while (b > a && std::abs (outL[b - 1]) < 1e-4f) --b;
                double peak = 0.0, firstAbs = 0.0, lastAbs = 0.0;
                for (size_t i = on; i < end; ++i) peak = std::max (peak, (double) std::abs (outL[i]));
                firstAbs = a < end ? std::abs (outL[a]) : 0.0;
                lastAbs = b > on ? std::abs (outL[b - 1]) : 0.0;
                std::vector<double> held;
                for (size_t w = a + 50 * ms; w + 50 * ms < b; w += ms) held.push_back (hf (w));
                std::sort (held.begin(), held.end());
                double atStart = 0.0, atEnd = 0.0;
                for (size_t w = (a > 2 * ms ? a - 2 * ms : 0); w < a + 4 * ms; w += ms) atStart = std::max (atStart, hf (w));
                for (size_t w = b - 6 * ms; w < b + 2 * ms; w += ms) atEnd = std::max (atEnd, hf (w));
                std::printf ("  note %-5s %.2f s: plays %.3f s, peak %6.1f, first sample %6.1f, last %6.1f; highs at start %6.1f, end %6.1f, held median %6.1f top %6.1f\n",
                             std::string (sc::noteName (n.root).text()).c_str(), n.onset / audio->rate, (end - on) / rate, db (peak),
                             db (firstAbs), db (lastAbs), db (atStart), db (atEnd), held.empty() ? -180.0 : db (held[held.size() / 2]), held.empty() ? -180.0 : db (held.back()));
            }
            // Space pressed while a note plays (it stops), and a note started while one plays (Up / Down, Play buttons):
            // the largest sample step there vs the largest within the note before it
            std::printf ("  mid-note (0.3 s in): the sharpest corner (second difference) at the stop / restart vs within the note before it (dB)\n");
            for (const auto& n : labelled.notes)
            {
                if (n.excluded || ! engine.playNote (n))
                    continue;
                const size_t on = outL.size();
                render ({}, (int) (0.3 * rate));
                const size_t cut = outL.size();
                engine.stop();
                render ({}, (int) (0.1 * rate));
                engine.playNote (n);
                render ({}, (int) (0.3 * rate));
                const size_t again = outL.size();
                engine.stop();   // as the window's playNote: stop, then play
                engine.playNote (n);
                render ({}, (int) (0.05 * rate));
                engine.stop();
                render ({}, (int) (0.2 * rate));
                // a cut is a corner: the second difference there, against the note's own largest
                auto stepIn = [&] (size_t a, size_t b) { double m = 0.0; for (size_t i = std::max<size_t> (a, 2); i < b; ++i) m = std::max (m, (double) std::abs (outL[i] - 2.0f * outL[i - 1] + outL[i - 2])); return m; };
                std::printf ("  note %-5s: stop %6.1f, restart %6.1f; within %6.1f\n", std::string (sc::noteName (n.root).text()).c_str(),
                             db (stepIn (cut - 1, cut + 120)), db (stepIn (again - 1, again + 120)), db (stepIn (on + (size_t) (0.25 * rate), cut)));
            }
            if (! outPath.empty())
            {
                std::string error;
                if (! sc::writeWav (outputArg (outPath, "the output WAV"), { outL, outR }, rate, 32, true, error))
                { std::cerr << error << "\n"; return 1; }
            }
            return 0;
        }
        for (int key : keys)
        {
            const size_t on = outL.size();
            worstAfterUs = worstSteadyUs = 0.0;
            if (pressure < 0)
                render ({ midi (0x90, key, 100) }, (int) (hold * rate));
            else
            {   // a keyboard's pressure: 0 -> the value in ~20 ms with the key, back to 0 in ~20 ms before the release
                render ({ midi (0x90, key, 100), E::Midi { 0, { 0xD0, 0, 0 }, 2 } }, block);
                for (int b = 1; b <= 8; ++b) render ({ E::Midi { 0, { 0xD0, (unsigned char) (pressure * b / 8), 0 }, 2 } }, block);
                render ({}, (int) (hold * rate) - 18 * block);
                for (int b = 7; b >= 0; --b) render ({ E::Midi { 0, { 0xD0, (unsigned char) (pressure * b / 8), 0 }, 2 } }, block);
            }
            const double onUs = lastEventUs, onAfter = worstAfterUs, steadyUs = worstSteadyUs;
            worstAfterUs = 0.0;
            const size_t off = outL.size();
            render ({ midi (0x80, key, 0) }, (int) (0.6 * rate));
            std::printf ("  key %3d block time (us, %d frames = %.0f us): note on %.0f, next 64 blocks %.0f, held %.0f; note off %.0f, after %.0f\n",
                         key, block, block / rate * 1e6, onUs, onAfter, steadyUs, lastEventUs, worstAfterUs);
            auto step = [&] (size_t from, size_t to)
            {
                double m = 0.0;
                for (size_t i = std::max<size_t> (from, 1); i < to && i < outL.size(); ++i)
                    m = std::max ({ m, (double) std::abs (outL[i] - outL[i - 1]), (double) std::abs (outR[i] - outR[i - 1]) });
                return m;
            };
            const size_t ms = (size_t) (rate / 1000);
            double first = 0.0;
            for (size_t i = on; i < on + 4; ++i) first = std::max (first, (double) std::abs (outL[i]));
            double peak = 0.0;
            for (size_t i = on; i < off; ++i) peak = std::max (peak, (double) std::abs (outL[i]));
            std::printf ("  key %3d %-4s peak %6.1f  first 4 samples %6.1f  start step %6.1f (steady %6.1f)  release step %6.1f (steady %6.1f)\n",
                         key, std::string (sc::noteName (key).text()).c_str(), db (peak), db (first), db (step (on, on + 3 * ms)),
                         db (step (on + 300 * ms, on + 350 * ms)), db (step (off, off + 3 * ms)), db (step (off - 50 * ms, off)));
            // the highs (a second difference) per 1 ms: a click is a burst of them over what the held sound has
            auto hf = [&] (size_t w) { double s = 0.0; for (size_t i = std::max<size_t> (w, 2); i < w + ms; ++i) { const double d = outL[i] - 2.0 * outL[i - 1] + outL[i - 2]; s += d * d; } return std::sqrt (s / (double) ms); };
            std::vector<double> held;
            for (size_t w = on + 100 * ms; w + ms < off - 50 * ms; w += ms) held.push_back (hf (w));
            std::sort (held.begin(), held.end());
            double atOn = 0.0, atOff = 0.0;
            for (size_t w = on; w < on + 6 * ms; w += ms) atOn = std::max (atOn, hf (w));
            for (size_t w = off; w < off + 80 * ms; w += ms) atOff = std::max (atOff, hf (w));
            std::printf ("      highs per ms (dB): at the key %6.1f, at the release %6.1f; held: median %6.1f, top %6.1f\n",
                         db (atOn), db (atOff), held.empty() ? -180.0 : db (held[held.size() / 2]), held.empty() ? -180.0 : db (held.back()));
        }
        if (! outPath.empty())
        {
            std::string error;
            if (! sc::writeWav (outputArg (outPath, "the output WAV"), { outL, outR }, rate, 32, true, error))
            { std::cerr << error << "\n"; return 1; }
        }
        return 0;
    }

    if (args.size() >= 3 && cmd == "bands")   // bands <a.wav> <b.wav> [from s] [to s]: 1/3-octave levels of both (the spectral envelope)
    {
        auto levels = [&] (const std::string& file, double from, double to)
        {
            sc::Audio a;
            std::string error;
            std::vector<double> out;
            if (! sc::loadAudio (file, a, error)) { std::cerr << error << "\n"; return out; }
            const auto x = a.mono();
            const int i0 = std::clamp ((int) (from * a.rate), 0, (int) x.size()), i1 = std::clamp ((int) (to * a.rate), i0, (int) x.size());
            for (double fc = 125.0; fc <= 10000.0; fc *= std::pow (2.0, 1.0 / 3.0))
            {   // an RBJ band-pass, Q for a third of an octave
                const double w0 = 2 * M_PI * fc / a.rate, q = 4.32, al = std::sin (w0) / (2 * q), n0 = 1 + al;
                const double b0 = al / n0, b2 = -al / n0, a1 = -2 * std::cos (w0) / n0, a2 = (1 - al) / n0;
                double x1 = 0, x2 = 0, y1 = 0, y2 = 0, e = 0;
                for (int i = i0; i < i1; ++i) { const double y = b0 * x[(size_t) i] + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x[(size_t) i]; y2 = y1; y1 = y; e += y * y; }
                out.push_back (10 * std::log10 (std::max (e / std::max (1, i1 - i0), 1e-20)));
            }
            return out;
        };
        const double from = args.size() >= 4 ? num (3) : 0.05, to = args.size() >= 5 ? num (4) : 0.6;
        const auto a = levels (arg (1), from, to), b = levels (arg (2), from, to);
        if (a.empty() || b.empty()) return 1;
        // both levelled to their loudest band; then the difference per band
        const double ma = *std::max_element (a.begin(), a.end()), mb = *std::max_element (b.begin(), b.end());
        double fc = 125.0, sum = 0;
        std::printf ("band     a     b   b-a\n");
        for (size_t i = 0; i < a.size(); ++i, fc *= std::pow (2.0, 1.0 / 3.0))
        {
            std::printf ("%5.0f %5.1f %5.1f %5.1f\n", fc, a[i] - ma, b[i] - mb, (b[i] - mb) - (a[i] - ma));
            sum += std::abs ((b[i] - mb) - (a[i] - ma));
        }
        // the shape: how much b-a varies from 200 Hz up (a level difference alone is no change of shape)
        std::vector<double> d;
        fc = 125.0;
        for (size_t i = 0; i < a.size(); ++i, fc *= std::pow (2.0, 1.0 / 3.0))
            if (fc >= 198.0)
                d.push_back ((b[i] - mb) - (a[i] - ma));
        double mean = 0, var = 0;
        for (double v : d) mean += v / d.size();
        for (double v : d) var += (v - mean) * (v - mean) / d.size();
        std::printf ("mean |b-a| %.1f dB; the envelope's shape differs by %.1f dB (spread of b-a, 200 Hz up)\n", sum / a.size(), std::sqrt (var));
        return 0;
    }

    if (args.size() >= 2 && cmd == "generate")   // generate <rec.wav> [general|bass|chords] [<out folder>]
    {   // 2.16.0: the generated samples - the plan, each one made, measured again (pitch, start) and written for listening
        sc::Audio a0;
        sc::Analysis analysed;
        if (sc::isZoneFile (arg (1)))   // a preset's zone file: its zones are the notes (as the app opens it)
        {
            std::string error;
            if (! sc::loadZoneDocument (arg (1), a0, analysed, error)) { std::cerr << error << "\n"; return 1; }
        }
        else
        {
            if (! load (1, a0))
                return 1;
            analysed = sc::analyse (a0);
        }
        auto audio = std::make_shared<const sc::Audio> (std::move (a0));
        using E = sc::Engine;
        auto choice = E::generalInstrument;
        if (args.size() >= 3 && arg (2) == "bass") choice = E::bassInstrument;
        if (args.size() >= 3 && arg (2) == "chords") choice = E::chordInstrument;
        int marked = 0;
        for (const auto& n : analysed.notes) marked += n.generatedShift != 0;
        const auto labelled = E::labelledFor (choice, *audio, analysed);
        int markedAfter = 0;
        for (const auto& n : labelled.notes) markedAfter += n.generatedShift != 0;
        std::printf ("generated notes in the document: %d read, %d after the labels\n", marked, markedAfter);
        sc::generate::Cache cache;
        const auto t0 = std::chrono::steady_clock::now();
        const auto r = sc::generate::extend (audio, labelled, cache, {}, choice != E::bassInstrument);
        const double took = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("%s: %d recorded notes; %d generated in %.2f s (reach %d semitones)\n", arg (1).c_str(),
                     (int) labelled.notes.size(), r.generatedCount, took, sc::generate::reach);
        const std::string out = args.size() >= 4 ? arg (3) : std::string ();
        for (size_t i = labelled.notes.size(); i < r.analysis.notes.size(); ++i)
        {
            const auto& g = r.analysis.notes[i];
            // its audio measured again as a recording of its own: the pitch read, and where its sound starts
            sc::Audio piece;
            piece.rate = r.audio->rate;
            for (const auto& ch : r.audio->channels)
                piece.channels.emplace_back (ch.begin() + std::max (0, g.onset - (int) (0.01 * piece.rate)), ch.begin() + g.end);
            const auto again = sc::analyse (piece);
            std::string read = "?";
            for (const auto& n : again.notes)
                if (n.root >= 0)
                {
                    read = std::string (sc::noteName (n.root).text()) + " " + F (n.cents, 1) + " c (onset " + F ((n.onset - (int) (0.01 * piece.rate)) / piece.rate * 1000.0, 1) + " ms)";
                    break;
                }
            std::printf ("  %-5s %s, from %s %+d: measured %s; recorded take %s %s c\n", std::string (sc::noteName (g.root).text()).c_str(),
                         sc::kindOf (g).c_str(), std::string (sc::noteName (g.root - g.generatedShift).text()).c_str(), g.generatedShift,
                         read.c_str(), std::string (sc::noteName (g.root - g.generatedShift).text()).c_str(), F (g.cents, 1).c_str());
            if (! out.empty())
            {
                std::string error;
                const auto dir = outputArg (out, "the output folder");
                std::filesystem::create_directories (dir);
                sc::writeWav (dir / (std::string (sc::noteName (g.root).text()) + " " + sc::kindOf (g) + " generated " + std::to_string (g.generatedShift) + ".wav"),
                              piece.channels, piece.rate, 24, false, error);
                // and the recorded take it was made from, cut the same way (to compare)
                for (const auto& n : labelled.notes)
                    if (n.root == g.root - g.generatedShift && sc::kindOf (n) == sc::kindOf (g) && ! n.excluded)
                    {
                        sc::Channels src;
                        for (const auto& ch : audio->channels)
                            src.emplace_back (ch.begin() + std::max (0, n.onset - (int) (0.01 * piece.rate)), ch.begin() + n.end);
                        sc::writeWav (dir / ("source " + std::string (sc::noteName (n.root).text()) + " " + sc::kindOf (n) + ".wav"), src, piece.rate, 24, false, error);
                        break;
                    }
            }
        }
        return 0;
    }

    if (args.size() >= 2 && cmd == "alias")   // alias <rec.wav> [take n | all] [shifts, e.g. -12,0,7,12,19,24]
    {   // each take played Speed / single, shifted, through the General instrument, against an ideal resampling of it
        // (a windowed sinc, its cutoff lowered for an upward shift): what playback adds, and how much of it is in the highs
        sc::Audio audio;
        if (! load (1, audio))
            return 1;
        auto zs = std::make_shared<sc::ZoneSet> (sc::renderTakes (audio, sc::analyse (audio, {}, generalLabels())));
        std::vector<int> takes;
        if (args.size() >= 3 && arg (2) != "all")
            takes.push_back (whole (2) - 1);
        else
            for (int z = 0; z < zs->zones(); ++z) takes.push_back (z);
        std::vector<int> shifts { -12, 0, 5, 12, 19, 24 };
        if (args.size() >= 4)
        {
            shifts.clear();
            for (const auto& s : split (arg (3), ',')) shifts.push_back (std::atoi (s.c_str()));
        }
        const double rate = zs->rate;
        auto ideal = [] (const std::vector<float>& x, double r, int frames)
        {
            const double fc = std::min (1.0, 1.0 / r) * 0.92;     // the cutoff, as a share of the source's Nyquist
            const int half = (int) std::ceil (48.0 / fc);         // 48 zero crossings each side
            auto bessel0 = [] (double v) { double s = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= (v / (2 * k)) * (v / (2 * k)); s += t; } return s; };
            const double beta = 9.0, norm = bessel0 (beta);
            std::vector<float> y ((size_t) frames);
            for (int n = 0; n < frames; ++n)
            {
                const double c = n * r;
                const int k0 = (int) std::floor (c);
                double s = 0.0;
                for (int k = k0 - half; k <= k0 + half; ++k)
                {
                    if (k < 0 || k >= (int) x.size()) continue;
                    const double t = c - k, u = t / (half + 1);
                    if (std::abs (u) >= 1.0) continue;
                    const double a = M_PI * fc * t, si = std::abs (a) < 1e-12 ? 1.0 : std::sin (a) / a;
                    s += x[(size_t) k] * fc * si * bessel0 (beta * std::sqrt (1 - u * u)) / norm;
                }
                y[(size_t) n] = (float) s;
            }
            return y;
        };
        auto hiShare = [rate] (const std::vector<double>& e, double hz)   // the share of e's energy above hz (a crude FFT-free split: a 2-pole high-pass)
        {
            const double w = std::tan (M_PI * hz / rate), q = 0.7071, n0 = 1 / (1 + w / q + w * w);
            const double b0 = n0, b1 = -2 * n0, b2 = n0, a1 = 2 * (w * w - 1) * n0, a2 = (1 - w / q + w * w) * n0;
            double x1 = 0, x2 = 0, y1 = 0, y2 = 0, hi = 0, all = 0;
            for (double x : e) { const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y; hi += y * y; all += x * x; }
            return all > 0 ? hi / all : 0.0;
        };
        std::printf ("%s: each take Speed / single, at its own rate (%.0f Hz); error = playback - an ideal resampling, in dB under the played note\n",
                     arg (1).c_str(), rate);
        for (int z : takes)
        {
            if (z < 0 || z >= zs->zones()) continue;
            const auto one = onlyTake (*zs, z);
            const auto& x = one->channels[0];
            std::printf ("  take %d %s %s (%.2f s):", z + 1, std::string (sc::noteName (zs->roots[(size_t) z]).text()).c_str(),
                         sc::allKinds[zs->tags[(size_t) z]], x.size() / rate);
            for (int s : shifts)
            {
                sampleplay::GeneralInstrument p;
                p.prepare (rate);
                p.setZones (sampleplay::prepareZones (one));
                p.kind = zs->tags[(size_t) z];
                p.octave = 0;
                p.pitchMode = sampleplay::GeneralInstrument::speed;
                p.loop = false;
                const double r = std::exp2 (s / 12.0);
                const int frames = std::min ((int) (0.8 * rate), (int) ((x.size() - 8) / r));
                sc::Channels out (2, std::vector<float> ((size_t) frames));
                for (int b = 0; b < frames; b += 512)
                {
                    Midi midi;
                    if (b == 0) midi.noteOn (zs->roots[(size_t) z] + s);
                    render (p, out, b, std::min (512, frames - b), midi);
                }
                const auto want = ideal (x, r, frames);
                // the gain (velocity) by least squares, over the note past its first 20 ms
                const int from = (int) (0.02 * rate);
                double xy = 0, yy = 0;
                for (int i = from; i < frames; ++i) { xy += (double) out[0][(size_t) i] * want[(size_t) i]; yy += (double) want[(size_t) i] * want[(size_t) i]; }
                const double g = yy > 0 ? xy / yy : 1.0;
                std::vector<double> err;
                double sig = 0, e2 = 0;
                for (int i = from; i < frames; ++i) { const double d = out[0][(size_t) i] - g * want[(size_t) i]; err.push_back (d); e2 += d * d; sig += (double) out[0][(size_t) i] * out[0][(size_t) i]; }
                const double under16 = e2 * std::max (0.0, 1.0 - hiShare (err, 16000.0));   // what lands where it is heard
                std::printf ("  %+d: %6.1f dB (under 16 kHz %6.1f)", s, 10 * std::log10 (std::max (e2, 1e-30) / std::max (sig, 1e-30)),
                             10 * std::log10 (std::max (under16, 1e-30) / std::max (sig, 1e-30)));
            }
            std::printf ("\n");
        }
        return 0;
    }

    if (args.size() >= 8 && cmd == "play")   // play <rec.wav> <take n> <key> speed|keep single|loop <hold s> <out.wav>
    {
        sc::Audio audio;
        if (! load (1, audio))
            return 1;
        auto zs = std::make_shared<sc::ZoneSet> (sc::renderTakes (audio, sc::analyse (audio, {}, generalLabels())));
        const int z = whole (2) - 1, key = whole (3);
        if (z < 0 || z >= zs->zones())
        {
            std::cerr << "no take " << arg (2) << " (1-" << zs->zones() << ")\n";
            return 1;
        }
        const auto tag = zs->tags[(size_t) z];
        const auto takeRoot = zs->roots[(size_t) z];
        const auto one = onlyTake (*zs, z);   // only that take (so the key shifts it)
        sampleplay::GeneralInstrument p;
        const int hostAt = indexOf ("--host");
        const double rate = hostAt > 0 && hostAt + 1 < (int) args.size() ? num ((size_t) hostAt + 1) : one->rate;
        p.prepare (rate);
        p.setZones (sampleplay::prepareZones (one));
        p.kind = tag;
        p.octave = 0;
        p.pitchMode = arg (4) == "keep" ? sampleplay::GeneralInstrument::keepLength : sampleplay::GeneralInstrument::speed;
        p.loop = arg (5) == "loop";
        const double hold = num (6);
        const int total = (int) ((hold + 0.2) * rate);
        sc::Channels out (2, std::vector<float> ((size_t) total));
        for (int s = 0; s < total; s += 512)
        {
            const int n = std::min (512, total - s);
            Midi midi;
            if (s == 0)
                midi.noteOn (key);
            const int off = (int) (hold * rate);
            if (off >= s && off < s + n)
                midi.noteOff (key, off - s);
            render (p, out, s, n, midi);
        }
        std::cout << "take " << (z + 1) << " " << sc::noteName (takeRoot).text() << " " << sc::allKinds[tag] << " played at " << sc::noteName (key).text() << "\n";
        std::string error;
        if (! sc::writeWav (outputArg (arg (7), "the output WAV"), out, rate, 24, false, error))
        {
            std::cerr << error << "\n";
            return 1;
        }
        return 0;
    }
    if (args.size() >= 4 && cmd == "flux")   // 0.45.0: how much the spectrum changes per 20 ms (1/3-octave bands, dB)
    {
        sc::Audio audio;
        if (! load (1, audio, false))
            return 1;
        const auto x = audio.mono();
        const double rate = audio.rate;
        const int hop = (int) (0.02 * rate), win = 4096;
        std::vector<double> edges;
        for (double f = 60.0; f < 8000.0; f *= std::pow (2.0, 1.0 / 3.0))
            edges.push_back (f);
        std::vector<std::vector<double>> frames;
        std::vector<double> times;
        for (int at = (int) (num (2) * rate); at + win < std::min ((int) x.size(), (int) (num (3) * rate)); at += hop)
        {
            const auto p = sc::pitch::powerSpectrum (x.data() + at, win, win);
            std::vector<double> bands;
            for (size_t b = 0; b + 1 < edges.size(); ++b)
            {
                double e = 0;
                for (int k = (int) (edges[b] / rate * win); k < (int) (edges[b + 1] / rate * win); ++k)
                    e += p[(size_t) k];
                bands.push_back (10.0 * std::log10 (e + 1e-12));
            }
            frames.push_back (bands);
            times.push_back ((at + win / 2) / rate);
        }
        std::vector<std::pair<double, double>> flux;
        for (size_t i = 1; i < frames.size(); ++i)
        {
            double top = -1e9;
            for (double v : frames[i]) top = std::max (top, v);
            double sum = 0; int n = 0;
            for (size_t b = 0; b < frames[i].size(); ++b)
                if (frames[i][b] > top - 40.0) { sum += std::abs (frames[i][b] - frames[i - 1][b]); ++n; }
            flux.push_back ({ sum / std::max (1, n), times[i] });
        }
        auto sorted = flux;
        std::sort (sorted.begin(), sorted.end());
        if (hasArg ("--all"))
            for (const auto& f : flux)
                std::cout << F (f.second, 2) << ":" << F (f.first, 2) << " ";
        if (sorted.empty())
            return 1;
        std::cout << "median flux " << F (sorted[sorted.size() / 2].first, 2) << " dB; the largest:";
        for (size_t i = 0; i < std::min<size_t> (12, sorted.size()); ++i)
        {
            const auto& f = sorted[sorted.size() - 1 - i];
            std::cout << "  " << F (f.second, 2) << " s:" << F (f.first, 1);
        }
        std::cout << "\n";
        return 0;
    }
    if (args.size() >= 2 && cmd == "loopcheck")   // 0.44.0: every chord take held 12 s in Loop, Speed and Keep length: seams, swing
    {
        sc::Audio audio;
        if (! load (1, audio, false))
            return 1;
        sampleplay::LoopOptions opt;
        opt.startAfter = option ("--start", opt.startAfter);
        opt.rangeDb = option ("--range", opt.rangeDb);
        opt.fadeShare = option ("--share", opt.fadeShare);
        opt.maxGainDb = option ("--gain", opt.maxGainDb);
        opt.vibratoLoops = ! hasArg ("--novib");
        if (const int k = indexOf ("--fades"); k >= 0 && k + 1 < (int) args.size())
        {
            const auto f = split (arg ((size_t) k + 1), ',');
            for (size_t i = 0; i < 3 && i < f.size(); ++i)
                opt.fades[i] = std::atof (f[i].c_str());
        }
        const int shift = (int) option ("--shift", 0.0), onlyOne = (int) option ("--take", 0.0);
        const auto an = chordTakes (audio, sc::analyse (audio));
        sc::Analysis only = an;
        for (auto& n : only.notes)
            if (! n.chord.valid())
                n.excluded = true;
        auto zs = std::make_shared<sc::ZoneSet> (sc::renderTakes (audio, only));
        const double rate = zs->rate;
        double sumSwing[2] {}, sumBump[2] {}, sumColour[2] {}, sumPeak[2] {};
        int counted[2] {};
        std::string error;
        for (int z = 0; z < zs->zones(); ++z)
        {
            if (onlyOne > 0 && z + 1 != onlyOne)
                continue;
            const auto one = onlyTake (*zs, z, false);
            const auto prepared = sampleplay::prepareZones (one, opt);
            const auto& lp = prepared->loops[0];
            std::string line = L (std::to_string (z + 1), 3) + " " + R (sc::chordName (an.notes[(size_t) zs->noteIndex[(size_t) z]].chord), 7);
            if (! lp.valid())
            {
                std::cout << line << " no loop\n";
                continue;
            }
            line += " loop " + F (lp.start / rate, 2) + "-" + F (lp.end / rate, 2) + " s, fade " + F (lp.fade / rate, 2) + " match " + F (lp.match, 2);
            for (int mode = 0; mode < 2; ++mode)
            {
                sampleplay::GeneralInstrument p;
                p.prepare (rate);
                p.setZones (prepared);
                p.kind = 0;
                p.octave = 0;
                p.loop = true;
                p.pitchMode = mode;
                const int total = (int) (12.0 * rate);
                sc::Channels out (2, std::vector<float> ((size_t) total));
                for (int s0 = 0; s0 < total; s0 += 512)
                {
                    Midi midi;
                    if (s0 == 0)
                        midi.noteOn (one->roots[0] + shift);
                    render (p, out, s0, std::min (512, total - s0), midi);
                }
                if (const int k = indexOf ("--out"); k >= 0 && k + 1 < (int) args.size() && onlyOne > 0)
                {
                    const auto o = arg ((size_t) k + 1);
                    const auto name = mode == 1 ? o : o.substr (0, o.rfind ('.')) + "-speed.wav";
                    sc::writeWav (outputArg (name, "the output WAV"), out, rate, 24, false, error);
                }
                const double ratio = mode == 0 ? std::exp2 (shift / 12.0) : 1.0;
                const int fr = (int) (0.05 * rate), from = (int) (lp.end / ratio) + (int) (0.1 * rate);
                auto at = [&] (int k) { return 0.5 * (out[0][(size_t) k] + out[1][(size_t) k]); };
                std::vector<double> Lv, Bv;
                for (int i = from; i + fr <= total; i += fr)
                {
                    double ss = 0, dd = 0;
                    for (int k = i; k < i + fr; ++k)
                    {
                        const double v = at (k), pv = at (k - 1);
                        ss += v * v;
                        dd += (v - pv) * (v - pv);
                    }
                    Lv.push_back (10.0 * std::log10 (ss / fr + 1e-20));
                    Bv.push_back (10.0 * std::log10 (dd / (ss + 1e-20) + 1e-20));
                }
                auto smooth = [] (const std::vector<double>& v)   // 200 ms
                {
                    std::vector<double> o (v.size());
                    for (size_t i = 0; i < v.size(); ++i)
                    {
                        double sum = 0; int k = 0;
                        for (size_t j = i >= 2 ? i - 2 : 0; j <= std::min (v.size() - 1, i + 1); ++j, ++k) sum += v[j];
                        o[i] = sum / k;
                    }
                    return o;
                };
                auto swing = [] (std::vector<double> v) { if (v.size() < 4) return 0.0; std::sort (v.begin(), v.end()); return v[v.size() * 95 / 100] - v[v.size() * 5 / 100]; };
                const auto sl = smooth (Lv), sb = smooth (Bv);
                std::vector<double> steps;
                for (size_t i = 1; i < Lv.size(); ++i)
                    steps.push_back (std::abs (Lv[i] - Lv[i - 1]) + std::abs (Bv[i] - Bv[i - 1]));
                const double loopLen = (lp.end - lp.start) / ratio;
                double bump = 0;
                for (double seam = lp.end / ratio + loopLen; seam < total; seam += loopLen)
                {
                    const int c = (int) ((seam - from) / fr);
                    for (int k = c - 3; k <= c + 1; ++k)
                        if (k >= 1 && k < (int) steps.size())
                            bump = std::max (bump, steps[(size_t) k - 1]);
                }
                auto med = steps;
                std::sort (med.begin(), med.end());
                const double typical = med.empty() ? 0 : med[med.size() / 2];
                double colour = 0.0, peakFlux = 0.0;   // 0.45.0: spectral flux at the seams
                {
                    std::vector<float> mono ((size_t) total);
                    for (int i = 0; i < total; ++i)
                        mono[(size_t) i] = (float) at (i);
                    const int hopF = (int) (0.02 * rate), win = 4096;
                    std::vector<double> edges;
                    for (double f = 60.0; f < 8000.0; f *= std::pow (2.0, 1.0 / 3.0))
                        edges.push_back (f);
                    std::vector<double> prevB, fluxAt, times;
                    for (int a = from; a + win < (int) mono.size(); a += hopF)
                    {
                        const auto pw = sc::pitch::powerSpectrum (mono.data() + a, win, win);
                        std::vector<double> bands;
                        double top = -1e9;
                        for (size_t b = 0; b + 1 < edges.size(); ++b)
                        {
                            double e = 0;
                            for (int k = (int) (edges[b] / rate * win); k < (int) (edges[b + 1] / rate * win); ++k)
                                e += pw[(size_t) k];
                            bands.push_back (10.0 * std::log10 (e + 1e-12));
                            top = std::max (top, bands.back());
                        }
                        if (! prevB.empty())
                        {
                            double sum = 0; int nn = 0;
                            for (size_t b = 0; b < bands.size(); ++b)
                                if (bands[b] > top - 40.0) { sum += std::abs (bands[b] - prevB[b]); ++nn; }
                            fluxAt.push_back (sum / std::max (1, nn));
                            times.push_back ((a + win / 2) / rate);
                        }
                        prevB = bands;
                    }
                    int seams = 0;
                    for (double seam = lp.end / ratio + loopLen; seam < total - 0.2 * rate; seam += loopLen)
                    {
                        double worst = 0;
                        for (size_t i = 0; i < fluxAt.size(); ++i)
                            if (std::abs (times[i] - seam / rate) < 0.2)
                                worst = std::max (worst, fluxAt[i]);
                        colour += worst;
                        ++seams;
                    }
                    colour /= std::max (1, seams);
                    auto sorted = fluxAt;
                    std::sort (sorted.begin(), sorted.end());
                    peakFlux = sorted.empty() ? 0.0 : sorted[sorted.size() * 98 / 100];
                }
                line += std::string (mode == 0 ? "  |  speed" : "  |  keep") + " swing L " + F (swing (sl), 1) + " B " + F (swing (sb), 1)
                        + " bump " + F (bump - typical, 1) + " colour " + F (colour, 2) + " p98 " + F (peakFlux, 2);
                sumColour[mode] += colour;
                sumPeak[mode] += peakFlux;
                sumSwing[mode] += swing (sl) + swing (sb);
                sumBump[mode] += bump - typical;
                ++counted[mode];
            }
            std::cout << line << "\n";
        }
        for (int mode = 0; mode < 2; ++mode)
            std::cout << (mode == 0 ? "speed" : "keep ") << ": mean swing " << F (sumSwing[mode] / std::max (1, counted[mode]), 2)
                      << " dB, mean bump " << F (sumBump[mode] / std::max (1, counted[mode]), 2) << " dB, colour at the seams "
                      << F (sumColour[mode] / std::max (1, counted[mode]), 2) << " dB, p98 flux " << F (sumPeak[mode] / std::max (1, counted[mode]), 2) << " dB\n";
        return 0;
    }
    if (args.size() >= 2 && (cmd == "seams" || cmd == "dyn"))
    {
        // seams <rec.wav> [take n]: each take held in Loop (Speed, Keep length) for 6 s a fourth up: the largest steps
        //   between 20 ms frames in level, brightness and pitch, in the take itself and while it loops (the seams).
        // dyn <rec.wav> <key> [out.wav]: the key on Dynamic, its pressure 0 -> 30 % (1 s) -> 80 % (2 s) -> 30 % (3 s) -> 0 (4 s).
        sc::Audio audio;
        if (! load (1, audio))
            return 1;
        sc::Review review;
        review.load (input (1), audio.frames(), audio.rate);
        auto analysed = sc::analyse (audio, {}, generalLabels());
        if (hasArg ("--chords"))
            analysed = chordTakes (audio, analysed);
        auto zs = std::make_shared<sc::ZoneSet> (sc::renderTakes (audio, review.apply (analysed)));
        const double rate = zs->rate;
        const int frame = (int) (0.02 * rate);
        std::string error;
        struct Steps { float level = 0, bright = 0, pitch = 0; double levelAt = 0, brightAt = 0, pitchAt = 0; };
        auto measure = [&] (const std::vector<float>& x, int from, int to, double root)
        {
            Steps st;
            float prevL = 0, prevB = 0, prevP = 0;
            bool have = false, haveP = false;
            const double hz = 440.0 * std::exp2 ((root - 69.0) / 12.0);
            for (int i = std::max (0, from); i + 2 * frame <= std::min ((int) x.size(), to); i += frame)
            {
                double ss = 0, dd = 0;
                for (int k = i; k < i + frame; ++k)
                {
                    ss += (double) x[(size_t) k] * x[(size_t) k];
                    const double d = k > 0 ? x[(size_t) k] - x[(size_t) k - 1] : 0.0;
                    dd += d * d;
                }
                if (ss < 1.0e-12)
                    continue;
                const float Lv = (float) (10.0 * std::log10 (ss / frame)), B = (float) (10.0 * std::log10 (dd / ss));
                const auto e = sc::pitch::yin (x.data() + i, 2 * frame, rate, hz / 1.5, hz * 1.5);
                const float P = e.hz > 0 && e.clarity > 0.7 ? (float) (1200.0 * std::log2 (e.hz / hz)) : 0.0f;
                if (have)
                {
                    const double t = i / rate;
                    if (std::abs (Lv - prevL) > st.level) { st.level = std::abs (Lv - prevL); st.levelAt = t; }
                    if (std::abs (B - prevB) > st.bright) { st.bright = std::abs (B - prevB); st.brightAt = t; }
                    if (haveP && e.hz > 0 && e.clarity > 0.7 && std::abs (P - prevP) > st.pitch) { st.pitch = std::abs (P - prevP); st.pitchAt = t; }
                }
                have = true;
                haveP = e.hz > 0 && e.clarity > 0.7;
                prevL = Lv; prevB = B; prevP = P;
            }
            return st;
        };
        auto line = [] (const Steps& s)
        {
            return "level " + F (s.level, 1) + " dB (" + F (s.levelAt, 2) + " s), bright " + F (s.bright, 1) + " dB (" + F (s.brightAt, 2)
                 + " s), pitch " + F (s.pitch, 0) + " c (" + F (s.pitchAt, 2) + " s)";
        };
        auto play = [&] (sampleplay::GeneralInstrument& p, int key, double hold, std::vector<std::pair<double, float>> pressure)
        {
            const int total = (int) ((hold + 0.1) * rate);
            sc::Channels out (2, std::vector<float> ((size_t) total));
            for (int s = 0; s < total; s += 512)
            {
                const int n = std::min (512, total - s);
                Midi midi;
                if (s == 0)
                    midi.noteOn (key);
                for (auto [at, v] : pressure)
                    if ((int) (at * rate) >= s && (int) (at * rate) < s + n)
                        midi.pressure (key, (int) std::lround (v * 127), (int) (at * rate) - s);
                render (p, out, s, n, midi);
            }
            std::vector<float> m ((size_t) total);
            for (int i = 0; i < total; ++i)
                m[(size_t) i] = 0.5f * (out[0][(size_t) i] + out[1][(size_t) i]);
            return m;
        };
        if (cmd == "dyn")
        {
            const int key = args.size() > 2 ? whole (2) : 48;
            const auto prepared = sampleplay::prepareZones (zs);
            for (int mode = 0; mode < 2; ++mode)
            {
                sampleplay::GeneralInstrument p;
                p.prepare (rate);
                p.setZones (prepared);
                p.kind = sampleplay::GeneralInstrument::dynamicKind;
                p.octave = 0;
                p.loop = true;
                p.pitchMode = mode;
                const auto m = play (p, key, 5.0, { { 1.0, 0.3f }, { 2.0, 0.8f }, { 3.0, 0.3f }, { 4.0, 0.0f } });
                std::cout << (mode == 0 ? "speed" : "keep ") << "  whole: " << line (measure (m, (int) (0.3 * rate), (int) (5.0 * rate), key)) << "\n";
                for (double t : { 1.0, 2.0, 3.0, 4.0 })
                    std::cout << "   around " << F (t, 0) << " s: " << line (measure (m, (int) ((t - 0.1) * rate), (int) ((t + 0.4) * rate), key)) << "\n";
                auto heard = [&] (double from, double to)
                {
                    const double f0 = 440.0 * std::exp2 ((key - 69.0) / 12.0);
                    std::vector<double> c;
                    const int w = (int) (0.04 * rate);
                    for (int at = (int) (from * rate); at + w < (int) (to * rate) && at + w < (int) m.size(); at += (int) (0.005 * rate))
                        if (const auto e = sc::pitch::yin (m.data() + at, w, rate, f0 / 1.5, f0 * 1.5); e.hz > 0.0 && e.clarity > 0.7)
                            c.push_back (1200.0 * std::log2 (e.hz / f0));
                    std::sort (c.begin(), c.end());
                    return c.empty() ? -9999.0 : c[c.size() / 2];
                };
                std::cout << "   heard (median, cents from the key): before " << F (heard (0.3, 0.9), 0) << ", 30 % " << F (heard (1.5, 1.9), 0)
                          << ", 80 % " << F (heard (2.5, 2.9), 0) << "\n";
                if (args.size() > 3 && mode == 0)
                    sc::writeWav (outputArg (arg (3), "the output WAV"), { m, m }, rate, 24, false, error);
            }
            return 0;
        }
        const int only = args.size() > 2 && arg (2) != "--chords" ? whole (2) - 1 : -1;
        for (int z = 0; z < zs->zones(); ++z)
        {
            if (only >= 0 && z != only)
                continue;
            const auto one = onlyTake (*zs, z);
            const auto prepared = sampleplay::prepareZones (one);
            const auto& lp = prepared->loops[0];
            std::vector<float> take (one->channels[0].size(), 0.0f);
            for (const auto& c : one->channels)
                for (size_t i = 0; i < take.size(); ++i)
                    take[i] += c[i] / (float) one->channels.size();
            const int root = one->roots[0];
            std::cout << L (std::to_string (z + 1), 3) << " " << sc::noteName (root).text() << " " << sc::allKinds[one->kinds[0]]
                      << (lp.valid() ? " loop " + F (lp.start / rate, 2) + "-" + F (lp.end / rate, 2) + " s fade " + F (lp.fade / rate, 3) + " match " + F (lp.match, 2)
                                     : std::string (" no loop")) << "\n";
            if (! lp.valid())
                continue;
            std::cout << "      the take:  " << line (measure (take, lp.start, lp.end, root)) << "\n";
            for (int mode = 0; mode < 2; ++mode)
            {
                sampleplay::GeneralInstrument p;
                p.prepare (rate);
                p.setZones (prepared);
                p.kind = one->tags[0];
                p.octave = 0;
                p.loop = true;
                p.pitchMode = mode;
                const auto m = play (p, root + 5, 6.0, {});   // a fourth up (Keep length works only off the root)
                const double ratio = mode == 0 ? std::exp2 (5.0 / 12.0) : 1.0;
                std::cout << (mode == 0 ? "      speed +5:  " : "      keep +5:   ") << line (measure (m, (int) (lp.start / ratio), (int) (6.0 * rate), root + 5)) << "\n";
                Steps atSeams, between;
                const double first = lp.end / ratio, every = (lp.end - lp.start) / ratio, fadeOut = lp.fade / ratio;
                double prevEnd = lp.start / ratio;
                for (double seam = first; seam < 6.0 * rate; seam += every)
                {
                    const auto a = measure (m, (int) (seam - fadeOut - 0.04 * rate), (int) (seam + 0.08 * rate), root + 5);
                    const auto b = measure (m, (int) prevEnd, (int) (seam - fadeOut - 0.02 * rate), root + 5);
                    atSeams.level = std::max (atSeams.level, a.level); atSeams.bright = std::max (atSeams.bright, a.bright); atSeams.pitch = std::max (atSeams.pitch, a.pitch);
                    between.level = std::max (between.level, b.level); between.bright = std::max (between.bright, b.bright); between.pitch = std::max (between.pitch, b.pitch);
                    prevEnd = seam + 0.06 * rate;
                }
                std::cout << "        at the seams: level " << F (atSeams.level, 1) << " dB, bright " << F (atSeams.bright, 1) << " dB, pitch " << F (atSeams.pitch, 0)
                          << " c;  between: level " << F (between.level, 1) << " dB, bright " << F (between.bright, 1) << " dB, pitch " << F (between.pitch, 0) << " c\n";
                if (args.size() > 3 && mode == 0)
                    sc::writeWav (outputArg (arg (3), "the output WAV"), { m, m }, rate, 24, false, error);
            }
        }
        return 0;
    }
    if (args.size() >= 2 && cmd == "loops")   // each take's loop points (the keyboard's Loop)
    {
        sc::Audio audio;
        if (! load (1, audio))
            return 1;
        const auto shared = std::make_shared<sc::ZoneSet> (sc::renderTakes (audio, sc::analyse (audio)));
        const auto& zs = *shared;
        const auto t0 = nowMs();
        const auto prepared = sampleplay::prepareZones (shared);
        const auto ms = nowMs() - t0;
        const auto& loops = prepared->loops;
        int valid = 0;
        for (int z = 0; z < zs.zones(); ++z)
        {
            const auto& lp = loops[(size_t) z];
            valid += lp.valid();
            const double r = zs.rate;
            std::cout << L (std::to_string (z + 1), 3) << " " << R (sc::noteName (zs.roots[(size_t) z]).text(), 4) << " " << R (sc::allKinds[zs.kinds[(size_t) z]], 8)
                      << " " << F ((zs.zoneEnd (z) - zs.slices[(size_t) z]) / r, 2) << " s: "
                      << (lp.valid() ? "loop " + F (lp.start / r, 3) + "-" + F (lp.end / r, 3) + " s, fade " + F (lp.fade / r, 3) + " s, "
                                           + F ((lp.end - lp.start) / prepared->periods[(size_t) z], 2) + " periods, match " + F (lp.match, 2)
                                     : std::string ("no loop (too short: plays once)")) << "\n";
        }
        std::cout << zs.zones() << " takes, " << valid << " loop; found in " << F (ms, 0) << " ms\n";
        return 0;
    }
    if (args.size() >= 2 && cmd == "zones")   // zones <Multi.json> (the WAV it names, next to it)
    {
        sc::ZoneFile zf;
        std::string error;
        if (! sc::readZoneFile (input (args.size() >= 3 ? 2 : 1), zf, error))
        {
            std::cerr << error << "\n";
            return 1;
        }
        const auto& zs = zf.zones;
        const double rate = zs.rate;
        std::vector<float> mono ((size_t) zs.frames(), 0.0f);
        for (const auto& ch : zs.channels)
            for (size_t i = 0; i < mono.size(); ++i)
                mono[i] += ch[i] / (float) zs.channels.size();
        double worst = 0.0;
        int unread = 0;
        for (int z = 0; z < zs.zones(); ++z)
        {
            const int a = zs.slices[(size_t) z], e = zs.zoneEnd (z), root = zs.roots[(size_t) z];
            const std::string kind = zs.kinds[(size_t) z] >= 0 ? sc::allKinds[zs.kinds[(size_t) z]] : "?";
            const bool slide = kind == "slide" || kind == "rise" || kind == "fall";
            const double hz = sc::pitch::midiToHz (root);
            auto read = [&] (int from, int to) { return sc::pitch::medianNoteOrShort (mono.data(), from, to, rate, std::max (25.0, hz / 2.5), hz * 2.5); };
            const double note = read (a, std::min (e, a + (int) ((slide ? 0.2 : 0.6) * rate)));
            const double c = note > 0.0 ? (note - 12.0 * std::round ((note - root) / 12.0) - root) * 100.0 : 0.0;
            double ss = 0.0;
            const int m = std::min (e - a, (int) (0.3 * rate));
            for (int i = a; i < a + m; ++i)
                ss += (double) mono[(size_t) i] * mono[(size_t) i];
            unread += note <= 0.0;
            worst = std::max (worst, std::abs (c));
            std::cout << L (std::to_string (z + 1), 3) << " " << R (sc::noteName (root).text(), 4) << " " << R (kind, 8) << " tag " << zs.tags[(size_t) z]
                      << "  " << F ((e - a) / rate, 2) << " s  " << (note > 0.0 ? F (c, 1) + " c" : std::string ("unread")) << "  rms " << F (10 * std::log10 (ss / m), 1) << " dB";
            if (slide)
            {
                const double end = read (std::max (a, e - (int) (0.4 * rate)), e);
                std::cout << "  ends " << (end > 0.0 ? F (end - root, 2) + " st" : std::string ("unread"));
            }
            std::cout << "\n";
        }
        std::cout << zs.zones() << " zones, worst " << F (worst, 1) << " c, unread " << unread << "\n";
        return 0;
    }
    if (args.size() >= 2 && cmd == "onsets")   // each note's onset: level jump and high-frequency jump
    {
        sc::Audio audio;
        if (! load (1, audio, false))
            return 1;
        const auto mono = audio.mono();
        const auto notes = sc::findNotes (mono, audio.rate);
        const int fr = (int) (0.005 * audio.rate);
        auto frame = [&] (int f, bool hf)
        {
            double ss = 0.0;
            for (int i = std::max (1, f * fr); i < (f + 1) * fr && i < (int) mono.size(); ++i)
            {
                const double v = hf ? (double) mono[(size_t) i] - mono[(size_t) i - 1] : mono[(size_t) i];
                ss += v * v;
            }
            return std::sqrt (ss / fr);
        };
        for (size_t k = 0; k < notes.size(); ++k)
        {
            const int f = notes[k].onset / fr;
            double peakL = 0.0, peakH = 0.0, beforeL = 0.0, beforeH = 0.0;
            for (int g = f; g < f + 4; ++g)
            {
                peakL = std::max (peakL, frame (g, false));
                peakH = std::max (peakH, frame (g, true));
            }
            for (int g = std::max (0, f - 5); g <= f - 3; ++g)
            {
                beforeL = std::max (beforeL, frame (g, false));
                beforeH = std::max (beforeH, frame (g, true));
            }
            const double rl = 20.0 * std::log10 ((peakL + 1e-9) / (beforeL + 1e-9)), rh = 20.0 * std::log10 ((peakH + 1e-9) / (beforeH + 1e-9));
            const int ms = (int) (0.001 * audio.rate);
            auto rms1 = [&] (int i0) { double ss = 0.0; for (int i = i0; i < i0 + ms && i < (int) mono.size(); ++i) ss += (double) mono[(size_t) i] * mono[(size_t) i]; return std::sqrt (ss / ms); };
            double pk1 = 0.0;
            for (int t = 0; t < 100; ++t)
                pk1 = std::max (pk1, rms1 (notes[k].onset + t * ms));
            int rise = -1;
            for (int t = 0; t < 100 && rise < 0; ++t)
                if (rms1 (notes[k].onset + t * ms) >= 0.5 * pk1)
                    rise = t;
            double dip = 0.0;
            if (k > 0)
            {
                double prevPk = 0.0, lo = 1.0e9;
                for (int g = notes[k - 1].onset / fr; g < f; ++g)
                    prevPk = std::max (prevPk, frame (g, false));
                for (int g = std::max (0, f - 8); g <= f; ++g)
                    lo = std::min (lo, frame (g, false));
                dip = 20.0 * std::log10 ((lo + 1e-9) / (prevPk + 1e-9));
            }
            std::cout << L (std::to_string (k + 1), 4) << " " << L (F (notes[k].onset / audio.rate, 3), 8) << " s  level +" << F (rl, 1) << " dB  hf +"
                      << F (rh, 1) << " dB  diff " << F (rh - rl, 1) << "  rise " << rise << " ms  dip " << F (dip, 1) << " dB\n";
        }
        return 0;
    }
    if (args.size() >= 4 && cmd == "env")   // the 5 ms envelope in dB
    {
        sc::Audio audio;
        if (! load (1, audio, false))
            return 1;
        const auto env = sc::envelope (audio.mono(), audio.rate);
        const float pk = *std::max_element (env.begin(), env.end());
        std::string line;
        for (int f = (int) (num (2) / 0.005); f < std::min ((int) env.size(), (int) (num (3) / 0.005)); ++f)
            line += F (f * 0.005, 3) + ":" + F (20 * std::log10 (env[(size_t) f] / pk + 1e-9), 0) + " ";
        std::cout << line << "\n";
        return 0;
    }
    if (args.size() < 2 || (cmd != "analyse" && cmd != "track"))
        return usage();
    const auto file = input (1);
    if (cmd == "track")
    {
        sc::Audio audio;
        if (! load (1, audio))
            return 1;
        const auto analysis = sc::analyse (audio);
        for (size_t i = 2; i < args.size(); ++i)
        {
            const int k = whole (i) - 1;
            if (k < 0 || k >= (int) analysis.notes.size())
                continue;
            const auto& n = analysis.notes[(size_t) k];
            std::cout << "note " << k + 1 << ": " << describe (n, audio.rate) << "\n";
            const double ref = n.root >= 0 ? n.root : std::round (n.trackNote);
            std::string line;
            for (size_t j = 0; j < n.track.size(); ++j)
            {
                const auto& p = n.track[j];
                line += F (p.time - n.onset / audio.rate, 2) + ":" + F ((p.note - ref) * 100.0, 0) + " ";
                if (j % 12 == 11)
                {
                    std::cout << "   " << line << "\n";
                    line.clear();
                }
            }
            std::cout << "   " << line << "\n";
            if (n.root >= 0)
            {
                // probe: partial amplitudes (Hann-weighted projections) at f0 x ratio, attack (0-50 ms) and body (50-300 ms)
                const auto mono = audio.mono();
                const double f0 = 440.0 * std::exp2 ((n.tunedNote - 69.0) / 12.0);
                auto amp = [&] (int from, int to, double f)
                {
                    double sw = 0, ss = 0, scs = 0;
                    for (int j = from; j < to; ++j)
                    {
                        const double w = 0.5 - 0.5 * std::cos (2 * M_PI * (j - from) / (to - from - 1)), v = mono[(size_t) j];
                        sw += w; ss += w * v * std::sin (2 * M_PI * f * (j - from) / audio.rate); scs += w * v * std::cos (2 * M_PI * f * (j - from) / audio.rate);
                    }
                    return 2.0 * std::sqrt (ss * ss + scs * scs) / sw;
                };
                const int a0 = n.attack, a1 = n.attack + (int) (0.05 * audio.rate), b1 = std::min (n.end, n.attack + (int) (0.3 * audio.rate));
                std::string pr = "   probe attack:";
                for (double r : { 0.25, 0.333, 0.5, 1.0, 2.0, 3.0 })
                    pr += " " + F (r, 2) + "=" + F (20 * std::log10 (amp (a0, a1, f0 * r) + 1e-9), 0);
                pr += "  body:";
                for (double r : { 0.25, 0.333, 0.5, 1.0, 2.0, 3.0, 4.0 })
                    pr += " " + F (r, 2) + "=" + F (20 * std::log10 (amp (a1, b1, f0 * r) + 1e-9), 0);
                std::cout << pr << "\n";
            }
        }
        return 0;
    }
    auto take = [] (const char* word) { const auto it = std::find (args.begin(), args.end(), word); if (it == args.end()) return false; args.erase (it); return true; };
    const bool noJoin = take ("--no-join");     // 0.51.0: General without joinPhrases (to compare)
    noNoise = take ("--no-noise");               // 0.54.0: without the noise rules (to compare)
    const bool noCentre = take ("--no-centre");  // 2.5.0: General without departByCentre (to compare)
    const bool chordsMode = take ("chords");     // 0.54.0: the Chords instrument's takes
    const bool drumsMode = take ("drums");       // 0.53.0: the hits as the Drums instrument finds them
    if (args.size() != 2 && ! (args.size() == 3 && args[2] == "general"))
        return usage();
    const bool generalMode = args.size() == 3;
    sc::Audio audio;
    if (! load (1, audio))
        return 1;
    const auto t0 = nowMs();
    sc::LabelOptions labels = generalMode ? generalLabels() : sc::LabelOptions {};
    if (noCentre)
        labels.departByCentre = false;
    auto analysis = sc::analyse (audio, {}, labels);
    if (drumsMode)
    {
        sc::NoiseFloor nf;
        analysis = sc::drumAnalysis (audio, analysis, &nf);
        sc::applyLabels (analysis, labels);
        std::cout << "noise (" << (nf.fromStart ? "the start" : "the quietest 0.4 s") << ", " << F (nf.fromSeconds, 2) << "-" << F (nf.toSeconds, 2)
                  << " s): level " << F (nf.levelDb, 1) << " dBFS, ceiling " << F (nf.ceilingDb, 1) << " dBFS\n";
    }
    else if (chordsMode)
        analysis = chordTakes (audio, analysis);
    else if (generalMode && ! noJoin)
    {
        analysis = generalTakes (audio, analysis);
        sc::applyLabels (analysis, labels);
    }
    else
    {
        analysis = bassTakes (audio, analysis);
        sc::applyLabels (analysis, labels);
    }
    const auto ms = nowMs() - t0;
    std::cout << file.filename().string() << ": " << audio.rate << " Hz, " << audio.bits << "-bit, " << audio.numChannels() << " ch, "
              << F (audio.frames() / audio.rate, 1) << " s; " << analysis.notes.size() << " notes, analysed in " << F (ms / 1000.0, 2) << " s\n\n";
    for (size_t k = 0; k < analysis.notes.size(); ++k)
        std::cout << L (std::to_string (k + 1), 3) << " " << describe (analysis.notes[k], audio.rate) << "\n";
    const auto w = sc::warnings (analysis);
    std::cout << "\nWarnings: " << (w.empty() ? "none" : "") << "\n";
    for (const auto& s : w)
        std::cout << "  " << s << "\n";
    return 0;
}
