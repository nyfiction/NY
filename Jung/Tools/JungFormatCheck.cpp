// JungFormatCheck (1.3.0): the Windows VST3 is checked on the Mac by building it there too (JUNG_VST3=ON) and comparing it
// with the Audio Unit the way a host plays them: makeasound's hosting loads the installed Jung (aumu Jung NYsy) and the
// VST3 bundle given, both play the same script (pattern and bass keys, poly pressure, channel pressure on two channels as
// MPE sends it, the wheels, direct drums, the transport playing, stopped and jumping) with the same preset and OUTPUTS,
// in blocks of varying size, and every sample of every bus is compared. In the VST3 the wheels, bend and channel pressure
// arrive the VST3 way (the host maps them onto controller parameters per channel), so this checks that route too.
// Variations off for the comparison (each instance draws its own seed); the VST3's own saved state is also loaded into a
// fresh VST3 (variations on) and must play the same.
//
//   JungFormatCheck <Jung.vst3> [--out <folder>]
//
// Needs the Audio Unit installed (Tools/install_local.sh). Not shipped; not built on Windows.

#include <MakeASound/Hosting/MakeASoundHosting.h>
#include <MakeASound/Hosting/AU/HostedAudioUnit.h>
#include <MakeASound/Hosting/VST3/VST3Format.h>
#include <AudioToolbox/AudioToolbox.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace MS = MakeASound;
namespace HS = MakeASound::Hosting;

namespace
{
constexpr double rate = 48000.0;
constexpr int maxBlock = 1024;
constexpr int numBuses = 9;

MS::OwningPointer<HS::HostedPlugin> loadVst3 (const std::string& bundle)
{
    HS::VST3Format format;
    const auto scan = format.scan (bundle);
    if (scan.classes.empty())
    {
        std::printf ("  %s: no plug-in found\n", bundle.c_str());
        return {};
    }
    auto result = format.load (scan.classes[0], {});
    if (result.plugin == nullptr)
        std::printf ("  VST3: %s\n", result.error.c_str());
    return std::move (result.plugin);
}

MS::OwningPointer<HS::HostedPlugin> load (OSType subtype, const char* name)
{
    AudioComponentDescription d { kAudioUnitType_MusicDevice, subtype, 'NYsy', 0, 0 };
    AudioComponent c = AudioComponentFindNext (nullptr, &d);
    if (c == nullptr)
    {
        std::printf ("  %s: not installed\n", name);
        return {};
    }
    HS::PluginDescription desc;
    desc.format = MS::PluginFormat::AU;
    char id[64];
    std::snprintf (id, sizeof (id), "aumu:%c%c%c%c:NYsy", (char) (subtype >> 24), (char) (subtype >> 16), (char) (subtype >> 8), (char) subtype);
    desc.path = desc.classId = id;
    desc.name = name;
    desc.vendor = "NY";
    desc.hasMidiInput = true;
    auto result = HS::loadAudioUnit (c, desc, {});
    if (result.plugin == nullptr)
        std::printf ("  %s: %s\n", name, result.error.c_str());
    return std::move (result.plugin);
}

int indexNamed (HS::HostedPlugin& p, const std::string& name)
{
    const auto& list = p.parameters();
    for (int i = 0; i < list.size(); ++i)
        if (list[i].name() == name)
            return i;
    return -1;
}

struct Ev { double t; MS::MIDI::Event e; };

// The script: what a player does over 12 s (times in seconds).
std::vector<Ev> script()
{
    using E = MS::MIDI::Event;
    auto vel = [] (int b) { return (float) b / 127.0f; };
    std::vector<Ev> s {
        { 0.10, E::noteOn (0, 40, vel (100)) },     // bass key E1
        { 0.15, E::noteOn (0, 72, vel (96)) },      // pattern 1 (C4)
        { 1.00, E::controlChange (0, 1, vel (80)) },  // the mod wheel
        { 1.60, E::pitchBend (0, 0.5f) },
        { 2.00, E::noteOn (0, 24, vel (127)) }, { 2.01, E::noteOn (0, 25, vel (64)) },
        { 2.02, E::noteOn (0, 26, vel (90)) }, { 2.03, E::noteOn (0, 29, vel (110)) },
        { 2.30, E::pitchBend (0, 0.0f) },
        { 2.50, E::noteOn (0, 76, vel (100)) },     // pattern 5 (E4)
        { 2.52, E::noteOff (0, 72, 0.0f) },
        { 3.00, E::channelAftertouch (0, vel (100)) },
        { 3.40, E::noteOn (1, 43, vel (90)) },      // another bass key, another channel (MPE-like)
        { 3.50, E::channelAftertouch (1, vel (120)) },
        { 4.00, E::controlChange (0, 1, vel (127)) },
        { 4.60, E::noteOff (0, 76, 0.0f) }, { 4.61, E::noteOff (0, 40, 0.0f) }, { 4.62, E::noteOff (1, 43, 0.0f) },
        // the transport stops at 6 s: Jung's own clock
        { 6.50, E::noteOn (0, 74, vel (100)) }, { 6.55, E::noteOn (0, 45, vel (100)) },
        { 7.80, E::noteOff (0, 74, 0.0f) }, { 7.81, E::noteOff (0, 45, 0.0f) },
        // playing again from 9 s
        { 9.20, E::noteOn (0, 79, vel (100)) }, { 9.25, E::noteOn (0, 41, vel (100)) },
        { 11.0, E::noteOff (0, 79, 0.0f) }, { 11.0, E::noteOff (0, 41, 0.0f) },
    };
    for (int k = 0; k < 40; ++k)   // poly pressure on the first pattern key, rising then falling
        s.push_back ({ 0.40 + k * 0.025, E::polyAftertouch (0, 72, vel (k < 20 ? k * 6 : (40 - k) * 6)) });
    std::stable_sort (s.begin(), s.end(), [] (const Ev& a, const Ev& b) { return a.t < b.t; });
    return s;
}

struct Run
{
    std::vector<std::vector<float>> out;   // 2 x numBuses channels
};

Run render (HS::HostedPlugin& p, double seconds)
{
    auto layout = p.getBusLayout();
    MS::ProcessSpec spec;
    spec.sampleRate = rate;
    spec.maxBlockSize = maxBlock;
    spec.layout = layout;
    p.prepare (spec);
    MS::ProcessContext ctx;
    ctx.prepare (layout);
    const int total = (int) (seconds * rate);
    Run run;
    run.out.assign (2 * numBuses, std::vector<float> ((size_t) total, 0.0f));
    std::vector<std::vector<float>> block (2 * numBuses, std::vector<float> (maxBlock, 0.0f));
    std::vector<float*> ptrs;
    for (auto& b : block)
        ptrs.push_back (b.data());
    const auto events = script();
    size_t next = 0;
    int64_t hostSample = 0;
    int pos = 0, n = 0, turn = 0;
    const int sizes[] { 512, 333, 1024, 64, 777, 1 , 256, 999 };
    while (pos < total)
    {
        n = std::min (sizes[turn++ % 8], total - pos);
        const double t0 = pos / rate;
        // the transport: playing 0-6 s from bar 1, stopped 6-9 s, playing again from 9 s (from bar 1 again: a jump)
        const bool playing = t0 < 6.0 || t0 >= 9.0;
        if (t0 >= 9.0 && hostSample > (int64_t) (5.0 * rate))
            hostSample = 0;
        auto& ph = ctx.playhead;
        ph = MS::Playhead {};
        ph.isValid = true;
        ph.isPlaying = playing;
        ph.bpm = 150.0;
        ph.sampleTime = hostSample;
        ph.ppqPosition = (double) hostSample * 150.0 / (60.0 * rate);
        ph.barStartPpq = std::floor (ph.ppqPosition / 4.0) * 4.0;
        ph.timeSignature = { 4, 4 };
        ctx.clearMidi();
        while (next < events.size() && events[next].t * rate < pos + n)
        {
            auto e = events[next++].e;
            e.sampleOffset = std::max (0, (int) std::lround (events[next - 1].t * rate) - pos);
            ctx.midiIn[0].add (e);
        }
        ctx.outputs.clear();
        for (int b = 0; b < layout.outputs.size(); ++b)
        {
            for (int c = 0; c < 2; ++c)
                std::fill (block[(size_t) (2 * b + c)].begin(), block[(size_t) (2 * b + c)].begin() + n, 0.0f);
            ctx.outputs.add (MS::Buffer (ptrs.data() + 2 * b, 2, n));
        }
        p.process (ctx);
        for (int ch = 0; ch < 2 * numBuses; ++ch)
            std::copy (block[(size_t) ch].begin(), block[(size_t) ch].begin() + n, run.out[(size_t) ch].begin() + pos);
        if (playing)
            hostSample += n;
        pos += n;
    }
    p.release();
    return run;
}

// The largest difference between two runs, and how loud each is.
struct Diff { double maxDiff = 0, peak = 0; int64_t differing = 0; };
Diff compare (const Run& a, const Run& b)
{
    Diff d;
    for (size_t ch = 0; ch < a.out.size(); ++ch)
        for (size_t i = 0; i < a.out[ch].size(); ++i)
        {
            const double x = a.out[ch][i], y = b.out[ch][i];
            d.peak = std::max (d.peak, std::abs (x));
            if (x != y)
            {
                ++d.differing;
                d.maxDiff = std::max (d.maxDiff, std::abs (x - y));
            }
        }
    return d;
}

void writeWav (const std::filesystem::path& file, const Run& r)
{
    // 32-bit float, all 18 channels (a quick look in an editor)
    FILE* f = std::fopen (file.c_str(), "wb");
    if (f == nullptr) return;
    const uint32_t frames = (uint32_t) r.out[0].size(), chans = (uint32_t) r.out.size(), bytes = frames * chans * 4;
    auto u32 = [&] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto u16 = [&] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + bytes); std::fwrite ("WAVEfmt ", 1, 8, f); u32 (16); u16 (3); u16 ((uint16_t) chans);
    u32 ((uint32_t) rate); u32 ((uint32_t) rate * chans * 4); u16 ((uint16_t) (chans * 4)); u16 (32);
    std::fwrite ("data", 1, 4, f); u32 (bytes);
    for (uint32_t i = 0; i < frames; ++i)
        for (uint32_t c = 0; c < chans; ++c)
            std::fwrite (&r.out[c][i], 4, 1, f);
    std::fclose (f);
}
} // namespace

int main (int argc, char* argv[])
{
    std::filesystem::path outDir;
    std::string vst3;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--out" && i + 1 < argc)
            outDir = argv[++i];
        else
            vst3 = a;
    }
    if (vst3.empty())
    {
        std::printf ("usage: JungFormatCheck <Jung.vst3> [--out <folder>]\n");
        return 2;
    }

    int failures = 0, cases = 0;
    for (int preset : { 0, 3, 7, 15, 20 })
        for (int multi : { 0, 1 })
        {
            auto au = load ('Jung', "Jung");
            auto v3 = loadVst3 (vst3);
            if (au == nullptr || v3 == nullptr)
                return 2;
            for (auto* p : { au.get(), v3.get() })
            {
                p->setCurrentProgram (preset);
                if (const int o = indexNamed (*p, "Outputs"); o >= 0)
                    p->parameters()[o].setValue ((float) multi);
                if (const int v = indexNamed (*p, "Variation Amount"); v >= 0)
                    p->parameters()[v].setValue (0.0f);
            }
            // the plug-in's timer (30 Hz, the message thread) routes the voices for the switch, as in a host
            CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.3, false);

            // (Parameters aren't compared one by one: the hosts report them in different units, an AU's choices as
            // indexes, a VST3's as 0..1. Identical audio on every bus is the check.)
            const auto a = render (*au, 12.0);
            const auto b = render (*v3, 12.0);
            const auto ab = compare (a, b);

            // the VST3's own state (variations on) into a fresh VST3
            if (const int v = indexNamed (*v3, "Variation Amount"); v >= 0)
                v3->parameters()[v].setValue (0.5f);
            render (*v3, 0.1);   // (a VST3 host hands a parameter change to the processor with the next block)
            const auto state = v3->saveState (MS::StateContext::Session);
            auto again = loadVst3 (vst3), again2 = loadVst3 (vst3);
            again->loadState (state, MS::StateContext::Session);
            again2->loadState (state, MS::StateContext::Session);
            const int va = indexNamed (*again, "Variation Amount");
            const bool kept = va >= 0 && std::abs (again->parameters()[va].getValue() - 0.5f) < 0.01f;
            const auto c = render (*again, 12.0);
            const auto d = render (*again2, 12.0);
            const auto cd = compare (c, d);

            ++cases;
            const bool ok = ab.differing == 0 && cd.differing == 0 && kept && ab.peak > 0.01;
            failures += ok ? 0 : 1;
            std::printf ("preset %2d %-6s  AU vs VST3: %lld samples differ (max %.3g), peak %.3f   VST3 own state: %lld%s   %s\n",
                         preset, multi ? "Multi" : "Stereo", (long long) ab.differing, ab.maxDiff, ab.peak,
                         (long long) cd.differing, kept ? "" : " (variation amount lost)", ok ? "identical" : "DIFFER");
            if (! outDir.empty())
            {
                std::filesystem::create_directories (outDir);
                writeWav (outDir / ("p" + std::to_string (preset) + (multi ? "-multi" : "-stereo") + "-au.wav"), a);
                writeWav (outDir / ("p" + std::to_string (preset) + (multi ? "-multi" : "-stereo") + "-vst3.wav"), b);
            }
        }
    std::printf ("%d cases, %d differ\n", cases, failures);
    return failures == 0 ? 0 : 1;
}
