// WuvTests: the core without a window (edits and undo, processing, loudness, peaks, file round trips).
#pragma clang diagnostic ignored "-Wfloat-equal"   // exact comparisons are intended here
//   WuvTests [output-folder]     (Tools/build.sh runs it; files it writes go to the output folder)
#include "Core/Basics.h"
#include "Core/SavePresets.h"
#include "Core/Breaths.h"
#include "Core/EdgeClicks.h"
#include "Core/EditOps.h"
#include <EffectsCore/Dsp.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <map>
#include "Core/LevelWatch.h"
#include "Core/DeviceNames.h"
#include "UI/LetterKeys.h"
#include "Core/RecordChannels.h"
#include "Core/AudioDocument.h"
#include "Core/Process.h"
#include "Core/Loudness.h"
#include "Core/PeakCache.h"
#include "Core/FileIO.h"
#include "Core/AudioFiles.h"
#include "Core/Xml.h"
#include <fstream>
#include "Core/TimeFormat.h"
#include "Core/Text.h"
#include "Core/Effects.h"
#include "Core/PitchTime.h"
#include "Core/Restoration.h"
#include "Core/Presets.h"
#include "Core/Chain.h"
#include "Core/AudioUnits.h"
#include <MakeASound/Hosting/HostedPlugin.h>
#include "Core/Analysis.h"
#include "Core/Generate.h"
#include "Core/Batch.h"
#include "Core/Ranges.h"
#include <AudioInputsMS/AudioInputs.h>
#include <iostream>
#include "Core/RoomTone.h"
#include "Core/DevPaths.h"

using namespace wuv;

namespace fs = std::filesystem;

// a whole file as bytes ("" if it can't be read)
static std::string readFile (const fs::path& f)
{
    std::ifstream in (f, std::ios::binary);
    return std::string (std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>());
}
// the reference files captured from earlier versions (Tests/fixtures; the folder comes from CMake)
static fs::path fixture (const char* name) { return fs::path (WUV_TEST_FIXTURES) / name; }
// every `what` in s changed to `with`
static std::string replaced (std::string s, const std::string& what, const std::string& with)
{
    for (size_t at = s.find (what); at != std::string::npos; at = s.find (what, at + with.size())) s.replace (at, what.size(), with);
    return s;
}

static int failures = 0, checks = 0;
#define CHECK(cond) do { ++checks; if (! (cond)) { ++failures; std::cout << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond << std::endl; } } while (0)
#define CHECK_NEAR(a, b, tol) do { ++checks; const double _a = (a), _b = (b); if (! (std::abs (_a - _b) <= (tol))) { ++failures; std::cout << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a << ", expected " << _b << " +- " << (tol) << std::endl; } } while (0)

static Buffer sine (int channels, int length, double freq, double rate, float amp)
{
    Buffer b (channels, length);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < length; ++i)
            b.setSampleAt (c, i, amp * (float) std::sin (2.0 * wuv::pi * freq * i / rate));
    return b;
}
static Buffer ramp (int channels, int length)
{
    Buffer b (channels, length);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < length; ++i)
            b.setSampleAt (c, i, (float) (i + c * 100000) / 1.0e6f);
    return b;
}
static bool equal (const Buffer& a, const Buffer& b)
{
    if (a.numChannels() != b.numChannels() || a.numFrames() != b.numFrames()) return false;
    for (int c = 0; c < a.numChannels(); ++c)
        for (int i = 0; i < a.numFrames(); ++i)
            if (a.sampleAt (c, i) != b.sampleAt (c, i)) return false;
    return true;
}
static int zeroCrossings (const Buffer& b, int ch)
{
    int n = 0;
    for (int i = 1; i < b.numFrames(); ++i)
        if ((b.sampleAt (ch, i - 1) < 0) != (b.sampleAt (ch, i) < 0)) ++n;
    return n;
}

static void testEditsAndUndo()
{
    const Buffer original = ramp (2, 1000);
    AudioDocument doc (original, 48000.0);
    CHECK (! doc.isDirty());
    // cut 100..300
    doc.replace ("Cut", 100, 200, {}, { 100, 100 });
    CHECK (doc.numSamples() == 800);
    CHECK (doc.audio().sampleAt (0, 100) == original.sampleAt (0, 300));
    CHECK (doc.isDirty());
    // paste the ramp's first 50 at 0
    doc.replace ("Paste", 0, 0, copyRange (original, 0, 50), { 50, 50 });
    CHECK (doc.numSamples() == 850);
    // undo both
    CHECK (doc.undo());
    CHECK (doc.undo());
    CHECK (equal (doc.audio(), original));
    CHECK (! doc.isDirty());
    CHECK (doc.redo());
    CHECK (doc.numSamples() == 800);
    // a new edit clears redo
    doc.replace ("Silence", 0, 10, silence (2, 10), { 0, 10 });
    CHECK (! doc.canRedo());
    CHECK (doc.audio().sampleAt (1, 5) == 0.0f);
    // whole-file change (to mono, new rate) and back
    doc.replaceAll ("Mono", conformChannels (doc.audio(), 1), 44100.0, {});
    CHECK (doc.numChannels() == 1 && doc.sampleRate() == 44100.0);
    CHECK (doc.undo());
    CHECK (doc.numChannels() == 2 && doc.sampleRate() == 48000.0);
    // saved point
    doc.markSaved();
    CHECK (! doc.isDirty());
    doc.undo();
    CHECK (doc.isDirty());
    doc.redo();
    CHECK (! doc.isDirty());
    // selection restored by undo
    doc.setSelection ({ 10, 20 });
    doc.replace ("Delete", 10, 10, {}, { 10, 10 });
    doc.undo();
    CHECK (doc.selection.start == 10 && doc.selection.end == 20);
}

static void testOps()
{
    // splice in place and with length change
    Buffer b = ramp (1, 10);
    Buffer ins (1, 3); ins.clear();
    splice (b, 2, 3, ins);
    CHECK (b.numFrames() == 10 && b.sampleAt (0, 3) == 0.0f && b.sampleAt (0, 5) == 5.0e-6f);
    splice (b, 0, 5, Buffer (1, 0));
    CHECK (b.numFrames() == 5 && b.sampleAt (0, 0) == 5.0e-6f);
    // channels
    Buffer st (2, 4); st.clear(); st.setSampleAt (0, 0, 1.0f); st.setSampleAt (1, 0, 0.5f);
    CHECK_NEAR (conformChannels (st, 1).sampleAt (0, 0), 0.75, 1e-6);
    CHECK (conformChannels (conformChannels (st, 1), 2).sampleAt (1, 0) == 0.75f);
    CHECK (convertChannels (st, ChannelConversion::swap).sampleAt (0, 0) == 0.5f);
    CHECK (convertChannels (st, ChannelConversion::rightOnly).numChannels() == 1);
    // zero crossing
    Buffer s = sine (1, 1000, 100.0, 1000.0, 1.0f);   // crosses every 5 samples
    const auto z = nearestZeroCrossing (s, 7, -1, 50);
    CHECK (z == 5 || z == 10);
    // gain, fades, reverse, invert, DC
    Buffer g (1, 4); g.clear(); g.setSampleAt (0, 0, 0.5f);
    applyGain (g, -1, 6.0206f);
    CHECK_NEAR (g.sampleAt (0, 0), 1.0, 1e-4);
    Buffer f (2, 101); for (int c = 0; c < 2; ++c) for (int i = 0; i < 101; ++i) f.setSampleAt (c, i, 1.0f);
    applyFade (f, 1, true, FadeCurve::linear);   // left only
    CHECK (f.sampleAt (0, 0) == 0.0f && std::abs (f.sampleAt (0, 50) - 0.5f) < 1e-6f && f.sampleAt (0, 100) == 1.0f);
    CHECK (f.sampleAt (1, 0) == 1.0f);
    for (auto curve : { FadeCurve::linear, FadeCurve::fast, FadeCurve::slow, FadeCurve::sCurve })
    {
        CHECK_NEAR (fadeGain (curve, 0.0f), 0.0, 1e-6);
        CHECK_NEAR (fadeGain (curve, 1.0f), 1.0, 1e-6);
    }
    Buffer r = ramp (1, 5); reverse (r, -1);
    CHECK (r.sampleAt (0, 0) == 4.0e-6f);
    invert (r, -1);
    CHECK (r.sampleAt (0, 0) == -4.0e-6f);
    Buffer dc (1, 100); for (int i = 0; i < 100; ++i) dc.setSampleAt (0, i, 0.25f + (i % 2 ? 0.1f : -0.1f));
    removeDcOffset (dc, -1);
    double mean = 0; for (int i = 0; i < 100; ++i) mean += dc.sampleAt (0, i);
    CHECK_NEAR (mean / 100, 0.0, 1e-6);
    // normalize
    Buffer n = sine (2, 48000, 440.0, 48000.0, 0.25f);
    CHECK_NEAR (peakNormalizeGainDb (n, -1, -1.0f), -1.0 - 20.0 * std::log10 (0.25), 0.01);
    // resample: length and pitch kept
    Buffer x = sine (1, 48000, 1000.0, 48000.0, 0.5f);
    Buffer y = resample (x, 48000.0, 44100.0);
    CHECK (y.numFrames() == 44100);
    CHECK_NEAR (zeroCrossings (y, 0), zeroCrossings (x, 0), 2);
    CHECK_NEAR (measure (y, 1000, 40000).peak, 0.5, 0.01);
    Buffer up = resample (x, 48000.0, 96000.0);
    CHECK (up.numFrames() == 96000);
    CHECK_NEAR (measure (up, 2000, 90000).peak, 0.5, 0.01);
    // a tone above the new Nyquist is removed when going down
    Buffer high = sine (1, 48000, 20000.0, 48000.0, 0.5f);
    CHECK (measure (resample (high, 48000.0, 22050.0), 500, 20000).peak < 0.02f);
}

static void testLoudness()
{
    // BS.1770: a 0 dBFS 997 Hz sine in both channels = 0 LUFS (each channel -3.01)
    Buffer s = sine (2, 48000 * 5, 997.0, 48000.0, 1.0f);
    CHECK_NEAR (integratedLufs (s, 48000.0, 0, s.numFrames()), 0.0, 0.1);
    CHECK_NEAR (integratedLufs (s, 48000.0, 0, s.numFrames(), 1), -3.01, 0.1);
    Buffer q = sine (2, 44100 * 5, 997.0, 44100.0, 0.1f);   // -20 dBFS at 44.1 kHz
    CHECK_NEAR (integratedLufs (q, 44100.0, 0, q.numFrames()), -20.0, 0.1);
    CHECK_NEAR (loudnessNormalizeGainDb (q, 44100.0, -1, -14.0f), 6.0, 0.1);
    Buffer quiet (2, 48000); quiet.clear();
    CHECK (! std::isfinite (integratedLufs (quiet, 48000.0, 0, 48000)));
}

static void testPeaks()
{
    wuv::Random rng (3);
    Buffer b (2, 300000);
    for (int c = 0; c < 2; ++c) for (int i = 0; i < b.numFrames(); ++i) b.setSampleAt (c, i, rng.nextFloat() * 2 - 1);
    b.setSampleAt (1, 123456, 1.5f);
    PeakCache pc;
    pc.build (b);
    CHECK (pc.numLevels() >= 3);
    auto exact = [&] (int c, std::int64_t s, std::int64_t e)
    {
        PeakCache::MinMax m { b.sampleAt (c, (int) s), b.sampleAt (c, (int) s) };
        for (auto i = s; i < e; ++i) { m.min = std::min (m.min, b.sampleAt (c, (int) i)); m.max = std::max (m.max, b.sampleAt (c, (int) i)); }
        return m;
    };
    // block-aligned spans are exact (aligned to the level the span uses: 4096-sample blocks here)
    auto m = pc.get (b, 1, 4096 * 24, 4096 * 40);
    auto e = exact (1, 4096 * 24, 4096 * 40);
    CHECK (m.min == e.min && m.max == e.max);
    CHECK (pc.get (b, 1, 0, b.numFrames()).max == 1.5f);
    // short spans read raw samples
    m = pc.get (b, 0, 1000, 1100); e = exact (0, 1000, 1100);
    CHECK (m.min == e.min && m.max == e.max);
    // after an edit (shorter), a partial rebuild matches a full one
    splice (b, 200000, 50000, Buffer (2, 0));
    b.setSampleAt (0, 250000 - 50000 + 10, -1.25f);
    pc.build (b, 200000);
    PeakCache full; full.build (b);
    CHECK (pc.get (b, 0, 0, b.numFrames()).min == full.get (b, 0, 0, b.numFrames()).min);
    CHECK (pc.get (b, 0, 0, b.numFrames()).min == -1.25f);
}

static void testTime()
{
    CHECK (formatTime (48000 * 83 + 21888, 48000.0) == "01:23.456");
    CHECK (formatTime (48000LL * 3723, 48000.0) == "1:02:03.000");
    CHECK (parseTime ("1:23.456", 48000.0) == 48000 * 83 + 21888);
    CHECK (parseTime ("83.456", 48000.0) == 48000 * 83 + 21888);
    CHECK (parseTime ("1:02:03", 48000.0) == 48000LL * 3723);
    CHECK (parseTime ("abc", 48000.0) == -1);
    CHECK (parseTime ("1234", 48000.0, TimeUnit::samples) == 1234);
    CHECK (formatRulerTime (72.5, 0.5) == "1:12.5");
    CHECK (formatRulerTime (3.0, 1.0) == "0:03");
}

static void testEffects()
{
    const double rate = 48000.0;
    // every effect makes, runs and keeps the length (no tail) without NaNs
    for (const auto& info : builtInEffects())
    {
        auto fx = createEffect (info.name);
        CHECK (fx != nullptr);
        if (fx == nullptr) continue;
        const Buffer in = sine (2, 24000, 440.0, rate, 0.5f);
        const Buffer out = renderEffect (*fx, in, rate, false);
        CHECK (out.numFrames() == in.numFrames());
        bool finite = true;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < out.numFrames(); ++i) finite = finite && std::isfinite (out.sampleAt (c, i));
        CHECK (finite);
        if (! finite) std::cout << "  not finite: " << info.name << std::endl;
    }
    // high-pass at 200 Hz removes a 50 Hz tone, keeps 2 kHz
    {
        auto hp = createEffect ("High-pass");
        hp->set (0, 200.0f);
        CHECK (measure (renderEffect (*hp, sine (1, 48000, 50.0, rate, 0.5f), rate, false), 24000, 24000).peak < 0.02f);
        CHECK_NEAR (measure (renderEffect (*hp, sine (1, 48000, 2000.0, rate, 0.5f), rate, false), 24000, 24000).peak, 0.5, 0.02);
        CHECK (hp->magnitudeAt (50.0, rate) < 0.05);
    }
    // parametric EQ: +6 dB at mid 1 = 1 kHz
    {
        auto eq = createEffect ("Parametric EQ");
        eq->set (2, 1000.0f); eq->set (3, 6.0f);
        const auto out = renderEffect (*eq, sine (1, 48000, 1000.0, rate, 0.25f), rate, false);
        CHECK_NEAR (toDb (measure (out, 24000, 24000).peak) - toDb (0.25f), 6.0, 0.3);
        CHECK_NEAR (20.0 * std::log10 (eq->magnitudeAt (1000.0, rate)), 6.0, 0.1);
    }
    // hum remover: 50 Hz and 150 Hz gone
    {
        auto hum = createEffect ("Notch / Hum Remover");
        Buffer h = sine (1, 96000, 50.0, rate, 0.4f);
        h.addIn (0, 0, sine (1, 96000, 150.0, rate, 0.2f), 0, 0, 96000);
        CHECK (measure (renderEffect (*hum, h, rate, false), 48000, 48000).peak < 0.03f);
    }
    // delay: an echo of a click 100 ms later, at the mix level; the tail lengthens the result
    {
        auto d = createEffect ("Delay / Echo");
        d->set (0, 100.0f); d->set (1, 0.0f); d->set (2, 50.0f);
        Buffer click (1, 24000); click.clear(); click.setSampleAt (0, 0, 1.0f);
        const auto out = renderEffect (*d, click, rate, true);
        CHECK_NEAR (out.sampleAt (0, 4800), 0.5, 1e-4);
        CHECK_NEAR (out.sampleAt (0, 0), 0.5, 1e-4);
        auto r = createEffect ("Reverb");
        const auto wet = renderEffect (*r, click, rate, true);
        CHECK (wet.numFrames() > click.numFrames());
    }
    // limiter: nothing above the ceiling; compressor lowers a loud tone
    {
        auto lim = createEffect ("Limiter");
        lim->set (0, 12.0f); lim->set (1, -3.0f);
        CHECK (measure (renderEffect (*lim, sine (2, 48000, 220.0, rate, 0.9f), rate, false), 0, 48000).peak <= fromDb (-3.0f) + 1e-4f);
        auto comp = createEffect ("Compressor");
        comp->set (0, -30.0f); comp->set (1, 8.0f);
        CHECK (measure (renderEffect (*comp, sine (1, 48000, 220.0, rate, 0.9f), rate, false), 24000, 24000).peak < 0.5f);
    }
}

static void testFiles (const fs::path& dir)
{
    fs::create_directories (dir);
    const Buffer s = sine (2, 48000 * 2, 440.0, 48000.0, 0.5f);
    struct Case { FileKind kind; int bits; double tol; };
    for (const auto& c : { Case { FileKind::wav, 16, 1e-4 }, Case { FileKind::wav, 24, 1e-6 }, Case { FileKind::wav, 32, 0.0 },
                           Case { FileKind::aiff, 24, 1e-6 }, Case { FileKind::flac, 24, 1e-6 }, Case { FileKind::flac, 16, 1e-4 } })
    {
        const auto f = dir / ("roundtrip-" + std::to_string (c.bits) + extensionFor (c.kind));
        SaveOptions o; o.kind = c.kind; o.bitsPerSample = c.bits;
        const auto saveError = saveAudioFile (s, 48000.0, f, o);
        CHECK (saveError.empty());
        if (! saveError.empty()) std::cout << "  " << saveError << std::endl;
        const auto l = loadAudioFile (f);
        CHECK (l.ok());
        if (! l.ok()) { std::cout << "  " << l.error << std::endl; continue; }
        CHECK (l.audio.numFrames() == s.numFrames() && l.audio.numChannels() == 2 && l.sampleRate == 48000.0);
        CHECK (l.formatName == nameFor (c.kind));
        double maxErr = 0;
        for (int i = 0; i < s.numFrames(); ++i) maxErr = std::max (maxErr, (double) std::abs (l.audio.sampleAt (1, i) - s.sampleAt (1, i)));
        CHECK_NEAR (maxErr, 0.0, c.tol);
    }
    // lossy: length about right (encoder delay handled by the decoder), level about right
    for (auto kind : { FileKind::mp3, FileKind::aac })
        for (int channels : { 1, 2 })
        {
            const auto f = dir / ("roundtrip-" + std::to_string (channels) + "ch" + extensionFor (kind));
            SaveOptions o; o.kind = kind;
            const Buffer src = sine (channels, 48000 * 2, 440.0, 48000.0, 0.5f);
            const auto err = saveAudioFile (src, 48000.0, f, o);
            CHECK (err.empty());
            if (! err.empty()) std::cout << "  " << err << std::endl;
            const auto l = loadAudioFile (f);
            CHECK (l.ok());
            if (! l.ok()) { std::cout << "  " << l.error << std::endl; continue; }
            CHECK (l.formatName == nameFor (kind));
            CHECK (l.audio.numChannels() == channels);
            CHECK_NEAR (l.audio.numFrames(), src.numFrames(), 2400);
            int onset = -1;   // the sine starts at sample 0: where it starts in the decoded file (decoder delay handled?)
            for (int i = 0; i < std::min (l.audio.numFrames(), 20000) && onset < 0; ++i)
                if (std::abs (l.audio.sampleAt (0, i)) > 0.1f) onset = i;
#if defined (_WIN32)   // (Windows' AAC encoder leaves its priming in the file: about 10 ms)
            CHECK (onset >= 0 && onset < (kind == FileKind::aac ? 1024 : 64));
#else
            CHECK (onset >= 0 && onset < 64);
#endif
            CHECK_NEAR (measure (l.audio, 10000, 60000).peak, 0.5, 0.05);
            std::cout << "  " << nameFor (kind) << " " << channels << " ch: " << l.audio.numFrames() << " samples back (sent "
                      << src.numFrames() << "), starts at " << onset << ", " << fs::file_size (f) << " bytes" << std::endl;
        }
    // 96 kHz to AAC / MP3 (resampled to 48 kHz)
    {
        const Buffer hi = sine (2, 96000, 440.0, 96000.0, 0.5f);
        for (auto kind : { FileKind::mp3, FileKind::aac })
        {
            const auto f = dir / ("roundtrip-96k" + extensionFor (kind));
            SaveOptions o; o.kind = kind;
            CHECK (saveAudioFile (hi, 96000.0, f, o).empty());
            const auto l = loadAudioFile (f);
            CHECK (l.ok() && l.sampleRate == 48000.0);
        }
    }
    // 0.15.0: the bottom bar's sample rate - resampled on the way out, the length and markers scaled with it
    {
        const Buffer one = sine (2, 48000, 1000.0, 48000.0, 0.5f);
        SaveOptions o; o.kind = FileKind::wav; o.bitsPerSample = 24; o.sampleRate = 44100.0;
        o.markers = { Marker { 1, 24000, 0, "Half" }, Marker { 2, 12000, 12000, "Region" } };
        const auto f = dir / "rate-44k.wav";
        CHECK (saveAudioFile (one, 48000.0, f, o).empty());
        const auto l = loadAudioFile (f);
        CHECK (l.ok() && l.sampleRate == 44100.0 && std::abs (l.audio.numFrames() - 44100) <= 1);
        CHECK (l.markers.size() == 2);
        for (const auto& m : l.markers)   // (read back in time order)
            CHECK (m.name == "Half" ? std::abs (m.position - 22050) <= 1
                                    : std::abs (m.position - 11025) <= 1 && std::abs (m.length - 11025) <= 1);
        CHECK (std::abs (l.audio.rms (0, 4000, 36000) - 0.5f / std::sqrt (2.0f)) < 0.01f);   // the tone survives
        o.kind = FileKind::mp3; o.sampleRate = 44100.0; o.mp3Bitrate = 192; o.markers = {};
        const auto m = dir / "rate-44k.mp3";
        CHECK (saveAudioFile (one, 48000.0, m, o).empty());
        const auto lm = loadAudioFile (m);
        CHECK (lm.ok() && lm.sampleRate == 44100.0);
        CHECK (sampleRatesFor (FileKind::mp3).size() == 2 && std::ranges::count (sampleRatesFor (FileKind::wav), 96000.0) == 1);
    }
    // a failed save leaves the original alone
    {
        const auto f = dir / "keep.wav";
        SaveOptions o;
        CHECK (saveAudioFile (s, 48000.0, f, o).empty());
        const auto before = fs::file_size (f);
        CHECK (! saveAudioFile (Buffer(), 48000.0, f, o).empty());
        CHECK (fs::file_size (f) == before);
    }
    CHECK (! loadAudioFile (dir / "missing.wav").ok());
}

// Frequency of a tone from the zero crossings in the middle half (away from the ends)
static double frequencyOf (const Buffer& b, int ch, double rate)
{
    const int n = b.numFrames();
    const Buffer mid = copyRange (b, n / 4, n / 2);
    return zeroCrossings (mid, ch) / 2.0 / ((double) mid.numFrames() / rate);
}

static void testPitchTime()
{
    const double rate = 48000.0;
    const Buffer tone = sine (2, 96000, 440.0, rate, 0.5f);   // 2 s
    // time stretch: exact new length, same pitch, both channels alike, sound all the way through
    for (double pct : { 50.0, 80.0, 125.0, 200.0 })
    {
        const auto len = (int64) std::llround (96000 * pct / 100.0);
        const Buffer out = stretchAudio (tone, rate, len, 0.0, false);
        CHECK (out.numFrames() == len);
        CHECK_NEAR (frequencyOf (out, 0, rate), 440.0, 6.0);
        CHECK (measure (out, len / 4, len / 2, 1).rms > 0.25f);
        CHECK (measure (out, len - len / 10, len / 10 - 100, 1).rms > 0.15f);   // still sounding near the end
        float diff = 0.0f;
        for (int i = 0; i < len; ++i) diff = std::max (diff, std::abs (out.sampleAt (0, i) - out.sampleAt (1, i)));
        CHECK_NEAR (diff, 0.0, 1.0e-3);   // in phase (tiny rounding differences only)
    }
    // pitch shift: same length, a fifth up / an octave down; formant keeping runs
    {
        const Buffer up = stretchAudio (tone, rate, 96000, 7.0, false);
        CHECK (up.numFrames() == 96000);
        CHECK_NEAR (frequencyOf (up, 0, rate), 440.0 * semitonesToSpeed (7.0), 8.0);
        CHECK_NEAR (frequencyOf (stretchAudio (tone, rate, 96000, -12.0, false), 0, rate), 220.0, 5.0);
        CHECK_NEAR (frequencyOf (stretchAudio (tone, rate, 96000, 5.0, true), 0, rate), 440.0 * semitonesToSpeed (5.0), 10.0);
    }
    // the Pitch Shift effect renders the whole selection: same length, no delay (the tone starts at the start)
    {
        auto fx = createEffect ("Pitch Shift");
        CHECK (fx != nullptr);
        if (fx != nullptr)
        {
            fx->set (0, 12.0f);
            const Buffer out = renderEffect (*fx, tone, rate, true);
            CHECK (out.numFrames() == 96000);
            CHECK_NEAR (frequencyOf (out, 1, rate), 880.0, 10.0);
            CHECK (measure (out, 0, 2400, 1).rms > 0.2f);   // first 50 ms already sounding
            // streaming (preview) also works and changes the pitch
            fx->prepare (rate, 2, 512);
            fx->reset();
            Buffer s = copyRange (tone, 0, 96000);
            for (int pos = 0; pos < 96000; pos += 512)
            {
                Buffer view (s.channelPointers(), 2, pos, std::min (512, 96000 - pos));
                processBlock (*fx, view);
            }
            CHECK_NEAR (frequencyOf (s, 0, rate), 880.0, 15.0);
        }
    }
    // very short clips (shorter than the analysis block) still come out at the right length
    {
        const Buffer shortTone = sine (1, 300, 1000.0, rate, 0.5f);
        CHECK (stretchAudio (shortTone, rate, 450, 0.0, false).numFrames() == 450);
        CHECK (stretchAudio (shortTone, rate, 300, 3.0, false).numFrames() == 300);
        CHECK (stretchAudio (Buffer (1, 1), rate, 1, 0.0, false).numFrames() == 1);
    }
    // change speed: 200 % length = half speed, an octave down
    {
        const Buffer slow = changeSpeed (tone, rate, 0.5);
        CHECK (slow.numFrames() == 192000);
        CHECK_NEAR (frequencyOf (slow, 0, rate), 220.0, 2.0);
        CHECK_NEAR (speedToSemitones (0.5), -12.0, 1e-9);
        CHECK_NEAR (speedToSemitones (semitonesToSpeed (3.5)), 3.5, 1e-9);
    }
}

static Buffer noise (int channels, int length, float amp, int seed)
{
    wuv::Random r (seed);
    Buffer b (channels, length);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < length; ++i) b.setSampleAt (c, i, amp * (r.nextFloat() * 2.0f - 1.0f));
    return b;
}

static void testRestoration()
{
    const double rate = 48000.0;
    // noise reduction with 0 dB reduction gives back the input exactly (proves the timing and level of the
    // overlap-add and that Apply makes up for the delay)
    {
        auto fx = createEffect ("Noise Reduction");
        CHECK (fx != nullptr);
        const Buffer in = sine (2, 48000, 440.0, rate, 0.5f);
        CHECK (setNoiseProfile (*fx, captureNoiseProfile (noise (2, 48000, 0.01f, 1), rate, -1, false)));
        fx->set (0, 0.0f);
        const Buffer out = renderEffect (*fx, in, rate, false);
        CHECK (out.numFrames() == 48000);
        float worst = 0.0f;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 48000; ++i) worst = std::max (worst, std::abs (out.sampleAt (c, i) - in.sampleAt (c, i)));
        CHECK_NEAR (worst, 0.0, 1.0e-4);
    }
    // a tone in noise: the noise-only part drops by most of the reduction, the tone keeps its level
    {
        const Buffer hiss = noise (2, 96000, 0.02f, 2);
        Buffer mix = copyRange (hiss, 0, 96000);
        const Buffer tone = sine (2, 48000, 1000.0, rate, 0.3f);
        for (int c = 0; c < 2; ++c) mix.addIn (c, 48000, tone, c, 0, 48000);
        auto fx = createEffect ("Noise Reduction");
        auto profile = captureNoiseProfile (copyRange (hiss, 0, 24000), rate, -1, false);
        CHECK (profile != nullptr && ! profile->automatic);
        setNoiseProfile (*fx, profile);
        fx->set (0, 20.0f);
        const Buffer out = renderEffect (*fx, mix, rate, false);
        const float before = measure (mix, 12000, 24000, -1).rms, after = measure (out, 12000, 24000, -1).rms;
        CHECK_NEAR (toDb (after) - toDb (before), -20.0, 6.0);
        CHECK_NEAR (toDb (measure (out, 60000, 24000, -1).rms), toDb (measure (mix, 60000, 24000, -1).rms), 1.0);
        // "Removed noise" is the difference: the tone is mostly not in it
        fx->set (4, 1.0f);
        const Buffer removed = renderEffect (*fx, mix, rate, false);
        CHECK (measure (removed, 60000, 24000, -1).rms < 0.05f);
        // a copy (Apply, Repeat) keeps the profile; the dialog note says where it came from
        auto copy = cloneEffect (*fx);
        CHECK (noiseProfileOf (*copy) == profile);
        CHECK (text::contains (fx->note(), "captured"));
        // automatic: the quietest tenth of the mix is the noise part
        auto autoProfile = captureNoiseProfile (mix, rate, -1, true);
        CHECK (autoProfile != nullptr && autoProfile->automatic);
        CHECK_NEAR (autoProfile->magnitude[100], profile->magnitude[100], profile->magnitude[100] * 0.5);
        // automatic, with digital silence in the file (gated pauses): the silence is ignored, the real noise found
        {
            Buffer gated (2, 48000 * 4);
            gated.clear();
            const Buffer hiss2 = noise (2, 96000, 0.02f, 4);
            for (int c = 0; c < 2; ++c) gated.copyIn (c, 48000, hiss2, c, 0, 96000);
            for (int c = 0; c < 2; ++c) gated.addIn (c, 48000 * 3, sine (2, 48000, 500.0, rate, 0.3f), c, 0, 48000);
            auto g = captureNoiseProfile (gated, rate, -1, true);
            CHECK (g != nullptr);
            if (g != nullptr) CHECK_NEAR (g->magnitude[300], profile->magnitude[300], profile->magnitude[300] * 0.5);
        }
        // streaming (preview) at another rate runs clean
        fx->set (4, 0.0f);
        fx->prepare (44100.0, 2, 512);
        Buffer s = copyRange (mix, 0, 48000);
        bool finite = true;
        for (int pos = 0; pos < 48000; pos += 512)
        {
            Buffer view (s.channelPointers(), 2, pos, std::min (512, 48000 - pos));
            processBlock (*fx, view);
        }
        for (int i = 0; i < 48000; ++i) finite = finite && std::isfinite (s.sampleAt (0, i));
        CHECK (finite);
        CHECK (captureNoiseProfile (Buffer (2, 100), rate, -1, false) == nullptr);   // too short
    }
    // clicks: spikes added to a tone (with a little noise, like a record) are found and rebuilt
    {
        Buffer clean = sine (2, 48000, 440.0, rate, 0.4f);
        const Buffer hiss = noise (2, 48000, 0.002f, 3);
        for (int c = 0; c < 2; ++c) clean.addIn (c, 0, hiss, c, 0, 48000);
        Buffer clicky = copyRange (clean, 0, 48000);
        const int at[] = { 3000, 9001, 15555, 23000, 31234, 40000 };
        for (int p : at)
        {
            clicky.setSampleAt (0, p, clicky.sampleAt (0, p) + 0.7f);
            clicky.setSampleAt (0, p + 1, clicky.sampleAt (0, p + 1) - 0.5f);
            clicky.setSampleAt (1, p + 7, clicky.sampleAt (1, p + 7) - 0.6f);
        }
        Buffer fixed = copyRange (clicky, 0, 48000);
        const int count = repairClicks (fixed, rate, -1, 50.0f, 1.5f, false);
        CHECK (count >= 12 && count <= 16);
        float worst = 0.0f;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 48000; ++i) worst = std::max (worst, std::abs (fixed.sampleAt (c, i) - clean.sampleAt (c, i)));
        CHECK (worst < 0.05f);
        // clean audio is left alone
        Buffer untouched = copyRange (clean, 0, 48000);
        CHECK (repairClicks (untouched, rate, -1, 50.0f, 1.5f, false) == 0);
        CHECK (equal (untouched, clean));
        // a voice: vocal-cord pulses (120 Hz) through two resonances, like a vowel. The pulses upset the prediction
        // every 8 ms, but they are not clicks: nothing may be repaired. An isolated click in it is still found.
        {
            Buffer voice (1, 48000);
            voice.clear();
            double y1 = 0, y2 = 0, z1 = 0, z2 = 0;
            auto res = [&] (double f, double bw, double& a, double& b, double x)
            {
                const double r = std::exp (-wuv::pi * bw / rate), c = 2.0 * r * std::cos (2.0 * wuv::pi * f / rate);
                const double out = x + c * a - r * r * b;
                b = a; a = out;
                return out;
            };
            for (int i = 0; i < 48000; ++i)
            {
                const double pulse = (i % 400 == 0) ? 1.0 : 0.0;
                voice.setSampleAt (0, i, (float) (0.02 * res (1200.0, 120.0, z1, z2, res (700.0, 90.0, y1, y2, pulse))));
            }
            const float pk = measure (voice, 0, 48000, -1).peak;
            voice.multiply (0.5f / pk);
            Buffer v1 = copyRange (voice, 0, 48000);
            CHECK (repairClicks (v1, rate, -1, 50.0f, 1.5f, false) == 0);
            CHECK (repairClicks (v1, rate, -1, 70.0f, 1.5f, false) <= 2);
            Buffer v2 = copyRange (voice, 0, 48000);
            v2.setSampleAt (0, 20123, v2.sampleAt (0, 20123) + 0.6f);
            CHECK (repairClicks (v2, rate, -1, 50.0f, 1.5f, false) >= 1);
            CHECK (std::abs (v2.sampleAt (0, 20123) - voice.sampleAt (0, 20123)) < 0.1f);
        }
        // the effect, offline and as a stream (preview), does the same
        auto fx = createEffect ("Click Removal");
        const Buffer viaEffect = renderEffect (*fx, clicky, rate, false);
        CHECK (equal (viaEffect, fixed));
        fx->prepare (rate, 2, 512);
        Buffer s = copyRange (clicky, 0, 48000);
        for (int pos = 0; pos < 48000; pos += 512)
        {
            Buffer view (s.channelPointers(), 2, pos, std::min (512, 48000 - pos));
            processBlock (*fx, view);
        }
        const int lat = 2048 + 8192;   // chunk + context (0.19.0: mouth clicks need +-0.2 s)
        float worstStream = 0.0f;
        for (int i = 4000; i < 48000 - lat; ++i) worstStream = std::max (worstStream, std::abs (s.sampleAt (0, i + lat) - clean.sampleAt (0, i)));
        CHECK (worstStream < 0.05f);
    }
    // 0.19.0: mouth / tongue clicks in pauses - turned down to the room; the voice and a final consonant stay
    {
        const double r = 48000.0;
        const int n = (int) (3.0 * r);
        Buffer m (1, n);
        wuv::Random rng (11);
        for (int i = 0; i < n; ++i) m.setSampleAt (0, i, 0.003f * (rng.nextFloat() * 2.0f - 1.0f));   // room tone, -55 dB
        // a "voice": 1.0-1.6 s, harmonics of 150 Hz
        for (int i = (int) (1.0 * r); i < (int) (1.6 * r); ++i)
        {
            float v = 0.0f;
            for (int k = 1; k <= 20; ++k) v += std::sin (2.0f * (float) wuv::pi * 150.0f * (float) k * (float) i / (float) r) / (float) k;
            m.setSampleAt (0, i, m.sampleAt (0, i) + 0.1f * v);
        }
        // a "consonant" burst 30 ms after the voice ends (a final "t": must stay)
        auto burst = [&] (int at, float amp)
        {
            for (int i = 0; i < (int) (0.02 * r); ++i)
                m.setSampleAt (0, at + i, m.sampleAt (0, at + i) + amp * std::exp (-(float) i / (float) (0.004 * r)) * (rng.nextFloat() * 2.0f - 1.0f));
        };
        const int tongue = (int) (2.3 * r), consonant = (int) (1.63 * r);
        burst (tongue, 0.15f);      // a tongue click alone in a pause
        burst (consonant, 0.15f);
        Buffer out = m;
        CHECK (removeMouthClicks (out, r, -1, 50.0f, false) == 1);
        auto level = [&] (const Buffer& b, int from, int len) { return fx::gainToDb (b.rms (0, from, len)); };
        CHECK (level (out, tongue, (int) (0.02 * r)) < level (m, tongue, (int) (0.02 * r)) - 12.0f);   // the click: down
        CHECK (level (out, tongue, (int) (0.02 * r)) < level (m, (int) (2.6 * r), (int) (0.02 * r)) + 6.0f);   // near the room
        CHECK (std::abs (level (out, consonant, (int) (0.02 * r)) - level (m, consonant, (int) (0.02 * r))) < 0.5f);   // kept
        CHECK (std::abs (level (out, (int) (1.1 * r), (int) (0.4 * r)) - level (m, (int) (1.1 * r), (int) (0.4 * r))) < 0.05f);   // the voice
        // pauses gated to digital silence: no room tone to match, nothing done
        Buffer gated (1, n);
        gated.clear();
        for (int i = (int) (1.0 * r); i < (int) (1.6 * r); ++i) gated.setSampleAt (0, i, m.sampleAt (0, i));
        for (int i = 0; i < (int) (0.02 * r); ++i) gated.setSampleAt (0, tongue + i, m.sampleAt (0, tongue + i));
        CHECK (removeMouthClicks (gated, r, -1, 50.0f, false) == 0);
        // the voice chains use it
        for (const auto& c : factoryChains())
            if (c.group == "Voice")
            {
                bool has = false;
                for (const auto& st : c.steps) has = has || (st.effect == "Click Removal" && st.preset == "Voice: ticks and mouth clicks");
                CHECK (has);
            }
    }
}

static void testPresets (const fs::path& dir)
{
    const double rate = 48000.0;
    // every factory preset belongs to a real effect, names real parameters, stays within range, and runs clean
    int count = 0;
    for (const auto& effectName : effectsWithFactoryPresets())
    {
        auto fx = createEffect (effectName);
        CHECK (fx != nullptr);
        if (fx == nullptr) { std::cout << "  no effect for presets: " << effectName << std::endl; continue; }
        for (const auto& p : factoryPresets (effectName))
        {
            ++count;
            const auto unknown = applyPreset (*fx, p);
            CHECK (unknown.empty());
            if (! unknown.empty()) std::cout << "  " << effectName << " / " << p.name << ": unknown " << text::join (unknown, ", ") << std::endl;
            for (const auto& [name, value] : p.values)
                for (size_t i = 0; i < fx->params().size(); ++i)
                    if (fx->params()[i].name == name && std::abs (fx->get ((int) i) - value) > 1.0e-4f)
                    {
                        CHECK (false);
                        std::cout << "  " << effectName << " / " << p.name << ": " << name << " out of range" << std::endl;
                    }
            CHECK (p.group == "Voice" || p.group == "Vocals" || p.group == "Mastering" || p.group == "Restoration");
            if (effectName == "Noise Reduction")
                setNoiseProfile (*fx, captureNoiseProfile (noise (2, 24000, 0.01f, 9), rate, -1, false));
            const Buffer out = renderEffect (*fx, sine (2, 24000, 440.0, rate, 0.4f), rate, false);
            bool finite = true;
            for (int i = 0; i < out.numFrames(); ++i) finite = finite && std::isfinite (out.sampleAt (0, i));
            CHECK (finite);
        }
    }
    CHECK (count >= 40);
    // the user's presets: saved, read back by a fresh reader, replaced by name, deleted
    {
        const auto f = dir / "Presets.xml";
        fs::create_directories (dir);
        fs::remove (f);
        auto comp = createEffect ("Compressor");
        comp->set (0, -30.0f);
        comp->set (1, 6.0f);
        {
            UserPresets up (f);
            up.save ("Compressor", presetFromEffect (*comp, "My voice"));
            comp->set (0, -10.0f);
            up.save ("Compressor", presetFromEffect (*comp, "Another"));
        }
        UserPresets again (f);
        const auto list = again.forEffect ("Compressor");
        CHECK (list.size() == 2);
        auto fresh = createEffect ("Compressor");
        for (const auto& p : list)
            if (p.name == "My voice") { applyPreset (*fresh, p); CHECK_NEAR (fresh->get (0), -30.0, 1e-4); CHECK_NEAR (fresh->get (1), 6.0, 1e-4); }
        comp->set (0, -40.0f);
        again.save ("Compressor", presetFromEffect (*comp, "My voice"));   // same name: replaced
        CHECK (UserPresets (f).forEffect ("Compressor").size() == 2);
        again.remove ("Compressor", "Another");
        CHECK (UserPresets (f).forEffect ("Compressor").size() == 1);
        CHECK (UserPresets (f).forEffect ("Limiter").empty());
    }
    // De-esser: a loud 7 kHz tone (an "S") is turned down; a 300 Hz tone (the voice's body) passes untouched
    {
        auto de = createEffect ("De-esser");
        de->set (1, -30.0f);   // threshold
        de->set (2, 10.0f);    // max reduction
        const Buffer s = renderEffect (*de, sine (1, 48000, 7000.0, rate, 0.5f), rate, false);
        CHECK_NEAR (toDb (measure (s, 24000, 24000, -1).rms), toDb (0.5f / std::sqrt (2.0f)) - 10.0, 2.0);
        const Buffer low = sine (1, 48000, 300.0, rate, 0.5f);
        const Buffer l = renderEffect (*de, low, rate, false);
        float worst = 0.0f;
        for (int i = 0; i < 48000; ++i) worst = std::max (worst, std::abs (l.sampleAt (0, i) - low.sampleAt (0, i)));
        CHECK (worst < 0.02f);
        // quiet sibilance (under the threshold) is left alone: the split puts the band back exactly
        const Buffer quiet = sine (1, 48000, 7000.0, rate, 0.01f);
        const Buffer q = renderEffect (*de, quiet, rate, false);
        float worstQ = 0.0f;
        for (int i = 0; i < 48000; ++i) worstQ = std::max (worstQ, std::abs (q.sampleAt (0, i) - quiet.sampleAt (0, i)));
        CHECK (worstQ < 1.0e-5f);
    }
    // RMS normalize and the audiobook (ACX) check
    {
        Buffer narration = sine (1, 48000 * 4, 220.0, rate, 0.05f);
        const Buffer room = noise (1, 48000, 0.0005f, 10);
        narration.copyIn (0, 0, room, 0, 0, 48000);   // the first second: room tone only
        applyGain (narration, -1, rmsNormalizeGainDb (narration, -1, -20.0f));
        CHECK_NEAR (toDb (measure (narration, 0, narration.numFrames(), -1).rms), -20.0, 0.05);
        auto acx = acxCheck (narration, rate);
        CHECK (acx.rmsOk);
        CHECK (acx.peakOk);    // a sine at RMS -20 peaks at -17
        CHECK (acx.noiseOk);
        CHECK (acx.passes());
        CHECK (! acx.digitalSilence);
        narration.multiply (4.0f);   // +12 dB: too loud, peaks too high
        acx = acxCheck (narration, rate);
        CHECK (! acx.rmsOk);
        CHECK (! acx.passes());
        Buffer silent = sine (1, 48000 * 3, 220.0, rate, 0.1f);
        silent.clear (0, 0, 48000);
        CHECK (acxCheck (silent, rate).digitalSilence);
    }
}

// Speech-like test material: a 150 Hz buzz through vowel resonances, in phrases with quiet room noise between
static Buffer fakeSpeech (int seconds, double rate)
{
    const int n = (int) (seconds * rate);
    Buffer b (1, n);
    wuv::Random r (11);
    double a1 = 0, a2 = 0, b1 = 0, b2 = 0;
    auto res = [&] (double f, double bw, double& y1, double& y2, double x)
    {
        const double rr = std::exp (-wuv::pi * bw / rate), c = 2.0 * rr * std::cos (2.0 * wuv::pi * f / rate);
        const double out = x + c * y1 - rr * rr * y2;
        y2 = y1; y1 = out;
        return out;
    };
    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate;
        const bool talking = std::fmod (t, 2.0) < 1.4;
        const double env = talking ? 0.5 + 0.5 * std::sin (2.0 * wuv::pi * 3.0 * t) : 0.0;
        const double pulse = ((i % (int) (rate / 150.0)) == 0) ? 1.0 : 0.0;
        const double v = res (2300.0, 150.0, b1, b2, res (600.0, 100.0, a1, a2, pulse));
        b.setSampleAt (0, i, (float) (0.004 * env * v + 0.0008 * (r.nextFloat() * 2.0f - 1.0f)));
    }
    return b;
}

// 0.16.0: Room Tone Analysis - the owner's example: a voice with nothing below 150 Hz, a room with a 120 Hz hum (and a
// 6 kHz whine): the high-pass goes up to just under the voice, the hum and whine go, the voice stays
static void testRoomTone()
{
    const double rate = 48000.0;
    const int n = (int) (20 * rate);
    auto make = [&] (bool room, bool gatedPauses)
    {
        Buffer b (2, n);
        wuv::Random rng (7);
        double phase = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / rate;
            const double cyc = std::fmod (t, 0.65);                         // a syllable 0.35 s, then a pause 0.3 s
            const double env = cyc < 0.35 ? std::sin (wuv::pi * cyc / 0.35) : 0.0;
            phase += 2.0 * wuv::pi * (175.0 + 10.0 * std::sin (2.0 * wuv::pi * 0.7 * t)) / rate;
            double v = 0.0;
            for (int k = 1; k * 185 < 4000; ++k) v += std::sin (k * phase) / k;
            double x = 0.12 * env * v;
            if (room && ! (gatedPauses && env == 0.0))
                x += 0.003 * std::sin (2.0 * wuv::pi * 120.0 * t)
                   + 0.001 * std::sin (2.0 * wuv::pi * 6000.0 * t)
                   + 0.0005 * (rng.nextFloat() * 2.0f - 1.0f);
            b.setSampleAt (0, i, (float) x);
            b.setSampleAt (1, i, (float) x);
        }
        return b;
    };
    auto toneDb = [&] (const Buffer& b, double hz)   // the level of one frequency (Goertzel-like), dB
    {
        double re = 0, im = 0;
        for (int i = 0; i < b.numFrames(); ++i)
        {
            const double w = 2.0 * wuv::pi * hz * i / rate;
            re += b.sampleAt (0, i) * std::cos (w);
            im += b.sampleAt (0, i) * std::sin (w);
        }
        return 20.0 * std::log10 (2.0 * std::sqrt (re * re + im * im) / b.numFrames() + 1e-12);
    };
    auto rmsDb = [] (const Buffer& b) { return fx::gainToDb (b.rms (0, 0, b.numFrames())); };
    const Buffer in = make (true, false);
    {   // a file to try it on in Wuv (a voice-like tone with a 120 Hz hum and a 6 kHz whine)
        const auto lab = devOutputFolder() / "lab";
        std::error_code made;
        fs::create_directories (lab, made);
        if (fs::is_directory (lab) && temporaryOutputAllowed (lab, "the room tone demo")) { SaveOptions o; saveAudioFile (in, rate, lab / "Room tone demo (hum 120 Hz, whine 6 kHz).wav", o); }
    }
    const auto t = analyseRoomTone (in, rate);
    std::cout << "  room tone: " << t.summary << std::endl;
    CHECK (t.found);
    CHECK (t.voiceLowHz >= 145.0f && t.voiceLowHz <= 175.0f);
    CHECK (t.highPassHz >= 125.0f && t.highPassHz <= 170.0f);     // over the hum, under the voice
    CHECK (t.highPassSlope == 2);                                 // the hum just under it: 48 dB/oct
    bool whine = false;
    for (const auto& c : t.cuts) whine = whine || std::abs (c.hz - 6000.0f) < 20.0f;
    CHECK (whine);

    // 0.24.0: the noise reduction's amount from the room tone: the room after the level change (to RMS -20, plus the
    // compressor's lift) down under -62 dB, 6..24 dB; a noisier room gets more; the Noise Reduction step takes it
    {
        CHECK (t.noiseReductionDb >= 6.0f && t.noiseReductionDb <= 30.0f);
        // (1.2.0: plus what the Voice Tone step does to the room, next to the voice)
        CHECK_NEAR (t.roomAfterLevelDb, t.roomDb + (-20.0f - t.fileDb) + 6.0f + t.tone.roomChangeDb - t.tone.voiceChangeDb, 0.01);
        CHECK (t.noiseReductionDb == std::clamp (std::ceil (t.roomAfterLevelDb + 62.0f), 6.0f, 30.0f));
        Buffer noisy = in;
        wuv::Random rng2 (3);
        for (int i = 0; i < noisy.numFrames(); ++i)
            for (int c = 0; c < 2; ++c) noisy.setSampleAt (c, i, noisy.sampleAt (c, i) + 0.012f * (rng2.nextFloat() * 2.0f - 1.0f));
        const auto tn = analyseRoomTone (noisy, rate);
        CHECK (tn.found && tn.roomDb > t.roomDb + 6.0f);
        CHECK (tn.noiseReductionDb > t.noiseReductionDb);
        auto nr = createEffect ("Noise Reduction");
        CHECK (applyRoomTuning (*nr, tn));
        CHECK (std::abs (nr->get (0) - tn.noiseReductionDb) < 0.01f);
        // in a chain: the Noise Reduction after the analysis is set (and shown as tuned); 0.25.0: the Compressor and
        // the De-esser too, a Limiter not
        EffectChain c2;
        c2.add (std::shared_ptr<Effect> (createEffect ("Room Tone Analysis")));
        c2.add (std::shared_ptr<Effect> (createEffect ("High-pass")));
        c2.add (std::shared_ptr<Effect> (createEffect ("Click Removal")));
        c2.add (std::shared_ptr<Effect> (createEffect ("Noise Reduction")), "Voice: podcast (medium)");
        c2.add (std::shared_ptr<Effect> (createEffect ("Compressor")));
        c2.add (std::shared_ptr<Effect> (createEffect ("De-esser")));
        c2.add (std::shared_ptr<Effect> (createEffect ("Limiter")));
        c2.tuneFromRoomTone (0, noisy, rate);
        const auto steps = c2.steps();
        CHECK (std::abs (steps[3].effect->get (0) - tn.noiseReductionDb) < 0.01f);
        CHECK (steps[3].preset == "Tuned by Room Tone Analysis");
        CHECK (steps[4].preset == "Tuned by Room Tone Analysis" && std::abs (steps[4].effect->get (0) - tn.compressorThresholdDb) < 0.01f);
        CHECK (steps[5].preset == "Tuned by Room Tone Analysis" && std::abs (steps[5].effect->get (1) - tn.deEsserThresholdDb) < 0.01f);
        CHECK (steps[6].preset != "Tuned by Room Tone Analysis");
    }
    {   // 0.25.0: the compressor follows the voice's level: the same voice 12 dB quieter -> a threshold 12 dB lower;
        // the de-esser follows the s band: the voice with stronger highs -> a higher threshold
        const auto loud = analyseRoomTone (in, rate);
        Buffer quiet = in;
        quiet.multiply (fx::dbToGain (-12.0f));
        const auto q = analyseRoomTone (quiet, rate);
        CHECK (loud.compressorThresholdDb != 0.0f && q.compressorThresholdDb != 0.0f);
        CHECK_NEAR (q.compressorThresholdDb, loud.compressorThresholdDb - 12.0f, 1.01);
        CHECK (std::abs (loud.compressorThresholdDb - std::round (loud.voiceDb + loud.tone.cutsVoiceChangeDb)) < 0.01f);   // (1.2.3: after Voice Tone's cuts)
        CHECK_NEAR (q.deEsserThresholdDb, loud.deEsserThresholdDb - 12.0f, 1.01);   // the de-esser follows the voice's level too
        CHECK (std::abs (loud.deEsserThresholdDb - std::round (loud.voiceDb + loud.tone.voiceChangeDb - 6.0f)) < 0.01f);
        // a voice with a strong s band (noise bursts above 6 kHz in each syllable): the de-esser will act; the plain one: not
        Buffer hissy = in;
        wuv::Random r3 (5);
        fx::BiquadFilter hp;
        hp.set (fx::Biquad::highPass (rate, 7000.0));
        for (int i = 0; i < hissy.numFrames(); ++i)
        {
            const double cyc = std::fmod (i / rate, 0.65);
            const float burst = cyc > 0.05 && cyc < 0.15 ? 0.15f * hp.process (r3.nextFloat() * 2.0f - 1.0f) : 0.0f;
            for (int c = 0; c < 2; ++c) hissy.setSampleAt (c, i, hissy.sampleAt (c, i) + burst);
        }
        const auto h = analyseRoomTone (hissy, rate);
        CHECK (h.sibilanceOverThreshold);
        CHECK (! loud.sibilanceOverThreshold);
        CHECK (h.sibilanceDb > loud.sibilanceDb + 20.0f);
        std::cout << "  s band: plain " << loud.sibilanceDb << " dB, strong s's " << h.sibilanceDb << " dB, de-esser threshold " << h.deEsserThresholdDb
                  << "; compressor " << loud.compressorThresholdDb << " / quieter " << q.compressorThresholdDb << std::endl;
    }

    EffectChain chain;
    chain.add (std::shared_ptr<Effect> (createEffect ("Room Tone Analysis")));
    chain.add (std::shared_ptr<Effect> (createEffect ("High-pass")));     // 80 Hz, as the presets
    chain.add (std::shared_ptr<Effect> (createEffect ("Parametric EQ"))); // flat
    fx::Buffer rendered;
    CHECK (chain.renderWhole (fxView (in), rate, rendered, false));
    const Buffer& out = rendered;
    std::cout << "  hum " << toneDb (in, 120) << " -> " << toneDb (out, 120) << " dB, whine " << toneDb (in, 6000) << " -> "
              << toneDb (out, 6000) << " dB, level " << rmsDb (in) << " -> " << rmsDb (out) << " dB" << std::endl;
    CHECK (toneDb (out, 120) < toneDb (in, 120) - 20.0);          // the hum: gone
    CHECK (toneDb (out, 6000) < toneDb (in, 6000) - 6.0);         // the whine: down
    CHECK (std::abs (rmsDb (out) - rmsDb (in)) < 1.0);            // the voice: kept
    CHECK (chain.steps()[1].effect->get (0) == 80.0f);            // Apply tunes copies; the step itself is untouched

    // 0.16.1: Apply renders a copy of the chain - its report still reaches the step in the window; what it did
    {
        const Buffer applied = renderEffect (chain, in, rate, false);
        const auto rep = roomReportOf (*chain.steps()[0].effect);
        CHECK (rep.generation >= 2 && rep.measured);
        std::cout << "  " << replaced (rep.influence.text(), "\n", "\n  ") << std::endl;
        bool hum = false;
        for (const auto& tone : rep.influence.tones)
            if (std::abs (tone.hz - 120.0f) < 10.0f) hum = tone.after < tone.before - 15.0f;
        CHECK (hum);
        CHECK (rep.influence.roomAfter < rep.influence.roomBefore - 6.0f);
        CHECK (std::abs (rep.influence.voiceAfter - rep.influence.voiceBefore) < 1.0f);
        CHECK (text::contains (rep.text(), "Room tone in the pauses"));
    }
    // the Analyse button: the steps after it set and labelled, and set again from their own values next time
    {
        EffectChain c2;
        c2.add (std::shared_ptr<Effect> (createEffect ("Room Tone Analysis")));
        c2.add (std::shared_ptr<Effect> (createEffect ("High-pass")), "Voice: remove rumble (80 Hz)");
        c2.add (std::shared_ptr<Effect> (createEffect ("Parametric EQ")));
        c2.tuneFromRoomTone (0, in, rate);
        CHECK (c2.steps()[1].effect->get (0) > 120.0f && text::startsWith (c2.steps()[1].preset, "Tuned by"));
        CHECK (c2.steps()[2].effect->get (3) < 0.0f);
        CHECK (roomReportOf (*c2.steps()[0].effect).measured);
        CHECK (text::contains (c2.steps()[1].effect->summary(), "Hz, 48 dB/oct"));
        RoomTuning lower = t;
        lower.highPassHz = 90.0f; lower.highPassSlope = 1; lower.cuts.clear();
        CHECK (c2.retune (1, lower) && c2.steps()[1].effect->get (0) == 90.0f);   // back down for a lower voice
        CHECK (! c2.retune (2, lower) && c2.steps()[2].effect->get (3) == 0.0f);  // no cuts: flat, not "tuned"
        CHECK (c2.steps()[2].preset.empty());
        lower.highPassHz = 60.0f;
        CHECK (! c2.retune (1, lower) && c2.steps()[1].effect->get (0) == 80.0f && c2.steps()[1].preset == "Voice: remove rumble (80 Hz)");
    }
    // the preview writes the values into the steps (the window shows them)
    chain.estimateForPreview (in, rate);
    CHECK (chain.steps()[1].effect->get (0) > 120.0f && chain.steps()[2].effect->get (3) < 0.0f);
    CHECK (text::contains (chain.steps()[0].effect->note(), "high-pass"));

    // pauses gated to digital silence: no room tone, nothing changed; a high-pass is never lowered
    const auto g = analyseRoomTone (make (true, true), rate);
    CHECK (! g.found && text::contains (g.summary, "silent"));
    auto hp = createEffect ("High-pass");
    hp->set (0, 200.0f);
    CHECK (! applyRoomTuning (*hp, t) && hp->get (0) == 200.0f);
}

// The release screenshot's audio (0.19.2): 12 s of synthesized music, demo content only (never the owner's files).
// A plucked melody over a soft chord, a little apart in the two channels. Written to <test output>/release/.
static void writeReleaseDemo (const fs::path& dir)
{
    const double rate = 48000.0;
    const int n = (int) (12.0 * rate);
    Buffer b (2, n);
    b.clear();
    auto pluck = [&] (double start, double freq, double len, float amp, float pan)
    {
        const int s0 = (int) (start * rate), count = std::min (n - s0, (int) (len * rate));
        for (int i = 0; i < count; ++i)
        {
            const double t = i / rate;
            double v = 0.0;
            for (int k = 1; k <= 6; ++k) v += std::sin (2.0 * wuv::pi * freq * k * t) * std::exp (-t * (2.0 + k * 1.5)) / k;
            const float x = (float) (amp * v * std::min (1.0, t * 400.0));
            b.setSampleAt (0, s0 + i, b.sampleAt (0, s0 + i) + x * (1.0f - pan));
            b.setSampleAt (1, s0 + i, b.sampleAt (1, s0 + i) + x * (1.0f + pan));
        }
    };
    const double melody[] = { 261.6, 329.6, 392.0, 523.3, 493.9, 392.0, 440.0, 349.2, 392.0, 329.6, 293.7, 261.6 };
    for (int bar = 0; bar < 3; ++bar)
        for (int k = 0; k < 12; ++k)
            pluck (0.4 + bar * 3.8 + k * 0.3, melody[(k + bar * 3) % 12] * (bar == 1 ? 1.122 : 1.0), 1.6, 0.16f, (k % 2) ? 0.25f : -0.25f);
    for (double c : { 130.8, 196.0, 261.6 })   // the soft chord under it
        pluck (0.2, c, 11.5, 0.12f, 0.0f);
    fs::create_directories (dir);
    SaveOptions o;
    CHECK (saveAudioFile (b, rate, dir / "Wuv demo.wav", o).empty());
}

static void testChains (const fs::path& dir)
{
    const double rate = 48000.0;
    // every factory chain builds completely (each effect and preset it names exists)
    for (const auto& c : factoryChains())
    {
        EffectChain chain;
        const auto missing = buildChain (chain, c);
        CHECK (missing.empty());
        if (! missing.empty()) std::cout << "  chain " << c.name << " misses " << text::join (missing, ", ") << std::endl;
        CHECK (chain.steps().size() == c.steps.size());
        CHECK (chain.displayName() == "Chain: " + c.name);
    }
    auto findChain = [] (const std::string& name) { for (const auto& c : factoryChains()) if (c.name == name) return c; return ChainPreset {}; };
    const Buffer speech = fakeSpeech (12, rate);
    // 1.0.16 (the owner: every chain with zero clipping and zero distortion): each ends with a true-peak ceiling (-1 dBTP,
    // only down); its limiter is Brickwall (never the plain or look-ahead one); its compressors are slow (35 ms+:
    // faster ones reshape the waveform); and on the test voice nothing comes out clipped or over -1 dBTP
    for (const auto& c : factoryChains())
    {
        CHECK (! c.steps.empty() && c.steps.back().effect == "Normalize");
        EffectChain chain;
        buildChain (chain, c);
        const auto steps = chain.steps();
        CHECK (steps.back().effect->summary() == "True peak at most -1.0 dBTP");
        for (const auto& st : steps)
        {
            CHECK (st.effect->name() != "Limiter" && st.effect->name() != "Look-ahead Limiter");
            if (st.effect->name() == "Compressor") CHECK (st.effect->get (2) >= 35.0f && st.effect->get (3) >= 250.0f);
        }
        const Buffer out = renderEffect (chain, speech, rate, true);
        const auto lr = loudnessReport (out, rate, 0, out.numFrames());
        CHECK (lr.clippedSamples == 0);
        CHECK (lr.truePeakDb <= -0.95f);
        if (lr.truePeakDb > -0.95f || lr.clippedSamples > 0) std::cout << "  " << c.name << ": true peak " << lr.truePeakDb << ", clipped " << lr.clippedSamples << std::endl;
    }
    // Brickwall's presets exist and keep its ceiling
    {
        auto bw = createEffect ("Brickwall");
        CHECK (bw != nullptr);
        const auto& ps = factoryPresets ("Brickwall");
        CHECK (ps.size() >= 3);
    }
    // podcast (the distributors' spec, the owner 2026-12-07): RMS -23 to -18 dB (aimed at -20), peaks no higher than
    // -3 dB, noise floor no higher than -60 dB
    {
        EffectChain chain;
        buildChain (chain, findChain ("Podcast (peaks -3)"));
        CHECK (chain.steps().size() == 12);   // 0.32.0: the room-matched one (the analysis, its EQ); 1.0.16: + the ceiling; 1.2.1: + Voice Tone; 1.2.3: + Voice Presence
        CHECK (chain.steps()[0].effect->name() == "Room Tone Analysis");
        const Buffer out = renderEffect (chain, speech, rate, true);
        CHECK (out.numFrames() == speech.numFrames());
        const auto spec = acxCheck (out, rate);   // the same three limits
        CHECK (spec.passes());
        CHECK_NEAR (spec.rmsDb, -20.0, 1.0);
        CHECK (spec.peakDb <= -3.0f);
        CHECK (spec.noiseFloorDb <= -60.0f);
        if (! spec.passes()) std::cout << "  podcast: rms " << spec.rmsDb << " peak " << spec.peakDb << " floor " << spec.noiseFloorDb << std::endl;
    }
    // 0.32.0 (the owner): the list - podcast, then voice-over; no mono, no "room-matched" in a name; the voice-over
    // chain is room-matched, and its analysis sets the first EQ (the room's cuts), not the clarity EQ after it
    {
        const auto& all = factoryChains();
        CHECK (all.size() >= 2 && all[0].name == "Podcast (peaks -3)" && all[1].name == "Voice-over, broadcast (-23 LUFS)");
        for (const auto& c : all)
        {
            CHECK (! text::containsIgnoringCase (c.name, "room-matched"));
            CHECK (! text::containsIgnoringCase (c.name, "mono"));
        }
        CHECK (currentPresetName ("Podcast, room-matched (peaks -3)") == "Podcast (peaks -3)");
        CHECK (currentPresetName ("Podcast, mono (-19 LUFS)") == "Podcast (peaks -3)");
        EffectChain chain;
        buildChain (chain, findChain ("Voice-over, broadcast (-23 LUFS)"));
        const auto steps = chain.steps();
        CHECK (steps[0].effect->name() == "Room Tone Analysis");
        const auto tuned = stepsTunedByRoomTone (steps);
        int eqs = 0;
        for (size_t i = 0; i < steps.size(); ++i)
            if (steps[i].effect->name() == "Parametric EQ") { CHECK (tuned[i] == (eqs == 0)); ++eqs; }
        CHECK (eqs == 2);
        chain.tuneFromRoomTone (0, speech, rate);
        const auto& clarity = *chain.steps()[6].effect;   // (1.2.0: after Voice Tone)
        CHECK (clarity.name() == "Parametric EQ");
        CHECK_NEAR (clarity.get (3), -2.5f, 0.01f);   // (Mid 1 gain: the preset's 300 Hz cut stays)
        const Buffer out = renderEffect (chain, speech, rate, true);
        CHECK_NEAR (integratedLufs (out, rate, 0, out.numFrames()), -23.0, 1.0);
    }
    // 1.0.15 (the owner): "Max" - the 4th voice chain: as loud as it gets with no clipping, a newscaster / commercial
    // voice-over; room-matched, with Breath Reduction; -12 LUFS, true peaks at most -1 dBTP, nothing clipped
    {
        const auto& all = factoryChains();
        CHECK (all.size() >= 4 && all[3].name == "Max" && all[3].group == "Voice");
        EffectChain chain;
        buildChain (chain, findChain ("Max"));
        const auto steps = chain.steps();
        CHECK (steps[0].effect->name() == "Room Tone Analysis");
        CHECK_NEAR (steps[0].effect->get (3), -11.0f, 0.01f);   // (its level after the chain: more noise reduction)
        CHECK (std::any_of (steps.begin(), steps.end(), [] (const EffectChain::Step& st) { return st.effect->name() == "Breath Reduction"; }));
        CHECK (steps.back().effect->summary() == "True peak at most -1.0 dBTP");
        const Buffer out = renderEffect (chain, speech, rate, true);
        const auto lr = loudnessReport (out, rate, 0, out.numFrames());
        // (the synthetic voice - 25 harmonics in phase - has far sharper peaks than a real one, so the limiter takes
        // more off it: -13.3; the owner's 11 voice files land at -12.0 / -12.1 unless their true peak was trimmed)
        CHECK_NEAR (lr.integrated, -12.0, 1.5);
        CHECK (lr.truePeakDb <= -0.95f);
        CHECK (lr.clippedSamples == 0);
        if (std::abs (lr.integrated + 12.0) > 1.5 || lr.truePeakDb > -0.95f) std::cout << "  Max: " << lr.integrated << " LUFS, " << lr.truePeakDb << " dBTP" << std::endl;
        // the true-peak ceiling only ever turns down
        auto ceiling = createEffect ("Normalize");
        ceiling->set (0, 3); ceiling->set (1, -1.0f);
        Buffer quiet = speech;
        quiet.multiply (0.1f);
        const Buffer same = renderEffect (*ceiling, quiet, rate, false);
        CHECK_NEAR (truePeakDb (same, 0, same.numFrames()), truePeakDb (quiet, 0, quiet.numFrames()), 0.01f);
    }
    // 1.0.26 (the owner): "MiniMax" right after Max - the same recipe, about two thirds of the push: gentler
    // compressors, Brickwall Transparent, quieter than Max but louder than the podcast level; nothing clipped
    {
        const auto& all = factoryChains();
        CHECK (all.size() >= 5 && all[4].name == "MiniMax" && all[4].group == "Voice");
        EffectChain mini, max;
        buildChain (mini, findChain ("MiniMax"));
        buildChain (max, findChain ("Max"));
        const auto steps = mini.steps();
        CHECK (steps.size() == max.steps().size());
        CHECK (steps[0].effect->name() == "Room Tone Analysis");
        CHECK_NEAR (steps[0].effect->get (3), -13.0f, 0.01f);
        CHECK (std::any_of (steps.begin(), steps.end(), [] (const EffectChain::Step& st) { return st.effect->name() == "Breath Reduction"; }));
        CHECK (steps.back().effect->summary() == "True peak at most -1.0 dBTP");
        for (size_t i = 0; i < steps.size(); ++i)   // every compressor gentler than Max's
            if (steps[i].effect->name() == "Compressor")
                CHECK (steps[i].effect->get (1) < max.steps()[i].effect->get (1));
        const auto lm = loudnessReport (renderEffect (mini, speech, rate, true), rate, 0, speech.numFrames());
        const auto lx = loudnessReport (renderEffect (max, speech, rate, true), rate, 0, speech.numFrames());
        // (real voices: 1.4-1.9 LU under Max; this peaky synthetic one 0.7, as Max's limiter already trims it hard)
        CHECK (lm.integrated < lx.integrated - 0.4 && lm.integrated > -16.5);
        CHECK (lm.truePeakDb <= -0.95f);
        CHECK (lm.clippedSamples == 0);
        if (! (lm.integrated < lx.integrated - 0.4)) std::cout << "  MiniMax: " << lm.integrated << " vs Max " << lx.integrated << std::endl;
    }
    // audiobook: passes the ACX check
    {
        EffectChain chain;
        buildChain (chain, findChain ("Audiobook (ACX / Audible)"));
        CHECK (chain.steps()[0].effect->name() == "Room Tone Analysis");   // 0.32.1: room-matched
        const auto acx = acxCheck (renderEffect (chain, speech, rate, true), rate);
        CHECK (acx.passes());
        if (! acx.passes()) std::cout << "  ACX: rms " << acx.rmsDb << " peak " << acx.peakDb << " floor " << acx.noiseFloorDb << std::endl;
    }
    // a chain gives the same as its steps one by one; a step switched off is skipped
    {
        EffectChain chain;
        auto hp = std::shared_ptr<Effect> (createEffect ("High-pass"));
        auto comp = std::shared_ptr<Effect> (createEffect ("Compressor"));
        auto lim = std::shared_ptr<Effect> (createEffect ("Limiter"));
        chain.add (hp); chain.add (comp); chain.add (lim);
        const Buffer in = sine (2, 48000, 200.0, rate, 0.8f);
        const Buffer byHand = renderEffect (*lim, renderEffect (*comp, renderEffect (*hp, in, rate, false), rate, false), rate, false);
        CHECK (equal (renderEffect (chain, in, rate, false), byHand));
        chain.setOn (1, false);
        CHECK (equal (renderEffect (chain, in, rate, false), renderEffect (*lim, renderEffect (*hp, in, rate, false), rate, false)));
        chain.move (2, 0);
        CHECK (chain.steps()[0].effect->name() == "Limiter");
        chain.remove (0);
        CHECK (chain.steps().size() == 2);
        // a copy (Apply, Repeat) has its own steps with the same settings
        comp->set (0, -40.0f);
        auto copy = cloneEffect (chain);
        auto* cc = dynamic_cast<EffectChain*> (copy.get());
        CHECK (cc != nullptr);
        if (cc != nullptr)
        {
            CHECK (cc->steps().size() == 2);
            CHECK (cc->steps()[1].effect.get() != comp.get());
            CHECK_NEAR (cc->steps()[1].effect->get (0), -40.0, 1e-6);
            CHECK (! cc->steps()[1].on);
        }
        // live (preview): the stream matches the offline render for effects without delay
        chain.setOn (1, true);
        chain.prepare (rate, 2, 512);
        chain.reset();
        Buffer s = copyRange (in, 0, 48000);
        for (int pos = 0; pos < 48000; pos += 512)
        {
            Buffer view (s.channelPointers(), 2, pos, std::min (512, 48000 - pos));
            processBlock (chain, view);
        }
        float worst = 0.0f;
        const Buffer offline = renderEffect (chain, in, rate, false);
        for (int i = 0; i < 48000; ++i) worst = std::max (worst, std::abs (s.sampleAt (0, i) - offline.sampleAt (0, i)));
        CHECK (worst < 1.0e-4f);
        chain.bypassAll = true;
        Buffer bypassed = copyRange (in, 0, 512);
        processBlock (chain, bypassed);
        CHECK (equal (bypassed, copyRange (in, 0, 512)));
    }
    // Normalize in the preview: the gain is estimated beforehand, so the stream lands near the target too
    {
        EffectChain chain;
        auto norm = std::shared_ptr<Effect> (createEffect ("Normalize"));
        CHECK (norm != nullptr);
        norm->set (1, -20.0f);   // -20 LUFS
        chain.add (std::shared_ptr<Effect> (createEffect ("Compressor")));
        chain.add (norm);
        chain.estimateForPreview (speech, rate);
        chain.prepare (rate, 1, 512);
        chain.reset();
        Buffer s = copyRange (speech, 0, speech.numFrames());
        for (int pos = 0; pos < s.numFrames(); pos += 512)
        {
            Buffer view (s.channelPointers(), 1, pos, std::min (512, s.numFrames() - pos));
            processBlock (chain, view);
        }
        CHECK_NEAR (integratedLufs (s, rate, 0, s.numFrames()), -20.0, 1.0);
    }
    // the user's chains: saved with every value, read back, replaced by name, deleted
    {
        const auto f = dir / "Chains.xml";
        fs::create_directories (dir);
        fs::remove (f);
        EffectChain chain;
        buildChain (chain, findChain ("Master for streaming (-14 LUFS)"));
        chain.steps()[2].effect->set (0, -22.0f);   // compressor threshold changed by hand
        chain.setOn (1, false);
        UserPresets (f).saveChain (chainToPreset (chain, "My master"));
        UserPresets again (f);
        CHECK (again.chains().size() == 1);
        EffectChain loaded;
        CHECK (buildChain (loaded, again.chains()[0], &again).empty());
        CHECK (loaded.steps().size() == chain.steps().size());
        CHECK_NEAR (loaded.steps()[2].effect->get (0), -22.0, 1e-4);
        CHECK (! loaded.steps()[1].on);
        CHECK (equal (renderEffect (loaded, speech, rate, false), renderEffect (chain, speech, rate, false)));
        again.saveChain (chainToPreset (chain, "My master"));
        CHECK (UserPresets (f).chains().size() == 1);
        again.removeChain ("My master");
        CHECK (UserPresets (f).chains().empty());
    }
}

static void testAudioUnits (const fs::path& dir)
{
    const double rate = 48000.0;
    fs::create_directories (dir);
    setUserSkipListFile (dir / "AudioUnitSkipList.txt");   // never the owner's real file
    fs::remove (dir / "AudioUnitSkipList.txt");
    reloadPluginSkipList();
    // the built-in table: parses cleanly; Antelope is matched by maker code, maker name and bundle id
    {
        SkipList table;
        std::vector<std::string> problems;
        table.addRules (builtInSkipListText(), "built in", &problems);
        CHECK (problems.empty());
        CHECK (table.rules().size() >= 3);
        PluginInfo drm { "AudioUnit:Effects/aufx,DR60,AAFX", "DRM-60", "Antelope Audio", "aufx", "DR60", "AAFX", "com.AntelopeAudio.DRM60", "1.0.0" };
        CHECK (table.find (drm) != nullptr);
        PluginInfo byCode; byCode.makerCode = "AAFX";
        PluginInfo byName; byName.maker = "antelope audio";
        PluginInfo byBundle; byBundle.bundleId = "com.antelopeaudio.SomethingNew";
        CHECK (table.find (byCode) != nullptr);
        CHECK (table.find (byName) != nullptr);
        CHECK (table.find (byBundle) != nullptr);
        if (auto* r = table.find (drm)) CHECK (text::containsIgnoringCase (r->reason, "Antelope"));
        PluginInfo apple { "AudioUnit:Effects/aufx,dely,appl", "AUDelay", "Apple", "aufx", "dely", "appl", {}, "1.0.0" };
        CHECK (table.find (apple) == nullptr);
        PluginInfo nearMiss; nearMiss.makerCode = "aafx"; nearMiss.maker = "Antelopes Unlimited"; // code rules are exact, names are "starts with"
        CHECK (table.find (nearMiss) != nullptr);   // (the name rule still catches it: by design, better safe)
        // bad lines are reported, not guessed
        SkipList bad;
        std::vector<std::string> badProblems;
        bad.addRules ("vendor | X | ?\nmaker |  | empty\nplugin | AudioUnit:Effects/aufx,abcd,EFGH | ok", "test", &badProblems);
        CHECK (badProblems.size() == 2);
        CHECK (bad.rules().size() == 1);
    }
#if defined (__APPLE__)   // (the rest needs Audio Units installed: macOS only)
    // the user's additions (and plug-ins that crashed Wuv) go to the user's file and count at once
    {
        PluginInfo delay = audioUnitInfo ("AudioUnit:Effects/aufx,dely,appl");
        CHECK (delay.name == "AUDelay");
        CHECK (pluginSkipList().find (delay) == nullptr);
        addUserSkipRule ("plugin", "AudioUnit:Effects/aufx,dely,appl", "test");
        CHECK (pluginSkipList().find (delay) != nullptr);
        std::string error;
        CHECK (createAudioUnitEffect ("AudioUnit:Effects/aufx,dely,appl", error) == nullptr);
        CHECK (text::contains (error, "skip table"));
        fs::remove (dir / "AudioUnitSkipList.txt");
        reloadPluginSkipList();
        // crash guard: a plug-in that was loading when Wuv died is skipped from then on
        const auto guard = dir / "loading-audio-unit.txt";
        setAudioUnitCrashGuardFile (guard);
        std::ofstream (guard) << "AudioUnit:Effects/aufx,dely,appl";
        CHECK (text::contains (takeCrashedAudioUnit(), "AUDelay"));
        CHECK (! fs::exists (guard));
        CHECK (pluginSkipList().find (delay) != nullptr);
        CHECK (text::contains (readFile (dir / "AudioUnitSkipList.txt"), "crashed Wuv"));
        CHECK (takeCrashedAudioUnit().empty());
        fs::remove (dir / "AudioUnitSkipList.txt");
        reloadPluginSkipList();
    }
    // this Mac's catalog: nothing the table skips is usable; skipped ones carry their reason; Antelope never usable
    {
        const auto& cat = audioUnitCatalog (true);
        CHECK (! cat.usable.empty());
        for (const auto& p : cat.usable)
        {
            CHECK (pluginSkipList().find (p) == nullptr);
            CHECK (p.makerCode != "AAFX" && ! text::containsIgnoringCase (p.maker, "Antelope") && ! text::containsIgnoringCase (p.bundleId, "Antelope"));
        }
        for (const auto& [p, rule] : cat.skipped)
        {
            CHECK (! rule.reason.empty());
            std::string error;
            CHECK (createAudioUnitEffect (p.identifier, error) == nullptr);   // refused before it is opened
            CHECK (text::contains (error, "skip table"));
        }
        std::cout << "  Audio Units here: " << cat.usable.size() << " usable, " << cat.skipped.size() << " skipped";
        for (const auto& [p, rule] : cat.skipped) std::cout << " [" << p.maker << " " << p.name << "]";
        std::cout << ", " << cat.version3Count << " v3 left out" << std::endl;
    }
    // Apple's high-pass (on every Mac): loads, processes like a high-pass, keeps the length
    {
        std::string error;
        auto hp = createAudioUnitEffect ("AudioUnit:Effects/aufx,hpas,appl", error);
        CHECK (hp != nullptr);
        if (hp == nullptr) { std::cout << "  AUHighpass: " << error << std::endl; return; }
        CHECK (isAudioUnitEffect (*hp));
        CHECK (hp->displayName() == "Apple AUHipass");   // macOS's own name for it
        CHECK (hp->name() == "AU:AudioUnit:Effects/aufx,hpas,appl");
        const Buffer low = sine (2, 48000, 40.0, rate, 0.5f), high = sine (2, 48000, 18000.0, rate, 0.5f);
        const Buffer lowOut = renderEffect (*hp, low, rate, false), highOut = renderEffect (*hp, high, rate, false);
        CHECK (lowOut.numFrames() == 48000);
        CHECK (measure (lowOut, 24000, 24000, -1).rms < 0.1f);
        CHECK_NEAR (measure (highOut, 24000, 24000, -1).rms, 0.5 / std::sqrt (2.0), 0.03);
        // mono files go through a stereo plug-in and come back mono
        const Buffer mono = renderEffect (*hp, sine (1, 48000, 18000.0, rate, 0.5f), rate, false);
        CHECK (mono.numChannels() == 1);
        CHECK_NEAR (measure (mono, 24000, 24000, -1).rms, 0.5 / std::sqrt (2.0), 0.03);
        // its settings travel: change the cutoff, copy (Apply / Repeat), preset, chain
        auto* inst = hostedPluginOf (*hp);
        CHECK (inst != nullptr);
        if (inst != nullptr && inst->parameters().size() > 0)
        {
            auto& cutoff = inst->parameters()[0];
            cutoff.setNormalized (0.9f);
            const float v = cutoff.getNormalized();
            auto copy = cloneEffect (*hp);
            CHECK (copy != nullptr && hostedPluginOf (*copy) != nullptr);
            if (copy != nullptr) CHECK_NEAR (hostedPluginOf (*copy)->parameters()[0].getNormalized(), v, 1e-3);
            const auto preset = presetFromEffect (*hp, "Mine");
            CHECK (! preset.state.empty());
            UserPresets up (dir / "Presets.xml");
            up.save (hp->name(), preset);
            auto fresh = createEffect (hp->name());
            CHECK (fresh != nullptr);
            if (fresh != nullptr)
            {
                applyPreset (*fresh, UserPresets (dir / "Presets.xml").forEffect (hp->name()).at (0));
                CHECK_NEAR (hostedPluginOf (*fresh)->parameters()[0].getNormalized(), v, 1e-3);
            }
            EffectChain chain;
            chain.add (std::shared_ptr<Effect> (createEffect ("High-pass")));
            chain.add (std::shared_ptr<Effect> (cloneEffect (*hp)));
            up.saveChain (chainToPreset (chain, "With an AU"));
            EffectChain back;
            CHECK (buildChain (back, UserPresets (dir / "Presets.xml").chains().at (0)).empty());
            CHECK (back.steps().size() == 2);
            if (back.steps().size() == 2) CHECK_NEAR (hostedPluginOf (*back.steps()[1].effect)->parameters()[0].getNormalized(), v, 1e-3);
        }
        // live (preview) processing in small blocks works too
        hp->prepare (rate, 2, 256);
        hp->reset();
        Buffer s = copyRange (low, 0, 48000);
        for (int pos = 0; pos < 48000; pos += 256)
        {
            Buffer view (s.channelPointers(), 2, pos, std::min (256, 48000 - pos));
            processBlock (*hp, view);
        }
        CHECK (measure (s, 24000, 24000, -1).rms < 0.1f);
    }
    // a plug-in's own presets (programs): Apple's reverb has several; choosing one changes its state
    {
        std::string error;
        auto rev = createAudioUnitEffect ("AudioUnit:Effects/aufx,mrev,appl", error);
        CHECK (rev != nullptr);
        if (rev != nullptr)
        {
            auto* inst = hostedPluginOf (*rev);
            std::cout << "  AUMatrixReverb presets: " << inst->numPrograms() << " (" << inst->programName (0) << ", ...)" << std::endl;
            CHECK (inst->numPrograms() > 1);
            const auto before = rev->getState();
            inst->setCurrentProgram (inst->numPrograms() - 1);
            CHECK (rev->getState() != before);
        }
    }
    // a delay with latency or tail: Apple's AUDelay rings on with the tail
    {
        std::string error;
        auto delay = createAudioUnitEffect ("AudioUnit:Effects/aufx,dely,appl", error);
        CHECK (delay != nullptr);
        if (delay != nullptr)
        {
            Buffer click (2, 4800);
            click.clear();
            click.setSampleAt (0, 100, 1.0f);
            click.setSampleAt (1, 100, 1.0f);
            const Buffer withTail = renderEffect (*delay, click, rate, true);
            CHECK (withTail.numFrames() >= 4800);
        }
    }
    // 0.44.0: a plug-in's settings as text - standard base64 now; the form 0.43 and earlier wrote ("<bytes>.<6-bit
    // code>", captured from 0.43 in Tests/fixtures/legacy-state-fixture.txt: "<length> <text>" for the bytes
    // (i * 37 + 11 + length) % 256) still reads back to the same bytes, at every length
    {
        std::map<int, std::string> legacyText;
        {
            std::ifstream in (fixture ("legacy-state-fixture.txt"));
            int len = 0;
            std::string t;
            while (in >> len >> t) legacyText[len] = t;
        }
        wuv::Random rng (44);
        for (int len = 0; len < 70; ++len)
        {
            std::string bytes ((size_t) len, '\0');
            for (auto& c : bytes) c = (char) (rng.next() % 256);
            CHECK (decodeAudioUnitState (encodeAudioUnitState (bytes)) == bytes);
            std::string known ((size_t) len, '\0');
            for (int i = 0; i < len; ++i) known[(size_t) i] = (char) ((i * 37 + 11 + len) % 256);
            CHECK (legacyText.count (len) == 1 && decodeAudioUnitState (legacyText[len]) == known);
        }
        CHECK (encodeAudioUnitState ("Man") == "TWFu" && encodeAudioUnitState ("Ma") == "TWE=" && *decodeAudioUnitState ("TWE=") == "Ma");
        CHECK (! decodeAudioUnitState ("not base64!").has_value());
        // a real plug-in's settings saved by 0.43 (Apple's AUHipass, its first parameter at 0.77; the text in
        // Tests/fixtures) load into this host
        std::string error;
        auto a = createAudioUnitEffect ("AudioUnit:Effects/aufx,hpas,appl", error), b = createAudioUnitEffect ("AudioUnit:Effects/aufx,hpas,appl", error);
        if (a != nullptr && b != nullptr && hostedPluginOf (*a)->parameters().size() > 0)
        {
            hostedPluginOf (*a)->parameters()[0].setNormalized (0.77f);
            b->setState (text::trim (readFile (fixture ("AUHipass-state-0.77-juce.txt"))));
            CHECK_NEAR (hostedPluginOf (*b)->parameters()[0].getNormalized(), hostedPluginOf (*a)->parameters()[0].getNormalized(), 1e-4);
            CHECK (std::abs (hostedPluginOf (*b)->parameters()[0].getNormalized() - 0.77f) < 0.01f);
        }
        else CHECK (false);
    }
    setAudioUnitCrashGuardFile ({});
#else
    std::cout << "  Audio Units: macOS only (skip-table rules checked above)" << std::endl;
#endif
}

static void testMarkers (const fs::path& dir)
{
    auto mk = [] (int id, int64 pos, int64 len, const char* name) { return Marker { id, pos, len, name }; };
    // following edits
    {
        const Markers m { mk (1, 100, 0, "A"), mk (2, 500, 0, "B"), mk (3, 1000, 200, "R"), mk (4, 2000, 0, "C") };
        auto del = markersAfterEdit (m, 400, 200, 0);   // delete 400..600: B (inside) goes to 400; later ones move back 200
        CHECK (del[0].position == 100 && del[1].position == 400 && del[2].position == 800 && del[2].length == 200 && del[3].position == 1800);
        auto ins = markersAfterEdit (m, 500, 0, 50);    // insert 50 at 500: B (right at it) stays; later move on
        CHECK (ins[1].position == 500 && ins[2].position == 1050 && ins[3].position == 2050);
        auto same = markersAfterEdit (m, 0, 3000, 3000);   // processing in place: nothing moves
        CHECK (same == m);
        auto cutRegion = markersAfterEdit (m, 1100, 50, 0);   // cut inside the region: it gets shorter
        CHECK (cutRegion[2].position == 1000 && cutRegion[2].length == 150 && cutRegion[3].position == 1950);
        auto stretch = markersAfterEdit (m, 0, 2000, 4000, true);   // time stretch x2 of 0..2000: markers inside scale
        CHECK (stretch[0].position == 200 && stretch[1].position == 1000 && stretch[2].position == 2000 && stretch[2].length == 400
               && stretch[3].position == 4000);
        auto crop = markersAfterCrop (m, 450, 700);     // keep 450..1150: B -> 50, the region cut to 1000..1150 -> 550, 150
        CHECK (crop.size() == 2 && crop[0].name == "B" && crop[0].position == 50 && crop[1].position == 550 && crop[1].length == 150);
        auto half = markersScaled (m, 0.5);
        CHECK (half[1].position == 250 && half[2].position == 500 && half[2].length == 100);
        CHECK (defaultMarkerName (m, false) == "Marker 4" && defaultMarkerName (m, true) == "Region 2");
    }
    // the document: marker changes and edits are undoable, together with the audio
    {
        AudioDocument d (ramp (2, 10000), 48000.0);
        CHECK (! d.isDirty());
        d.setMarkers ("Add Marker", { mk (1, 3000, 0, "Verse") });
        CHECK (d.isDirty() && d.markers().size() == 1 && d.undoName() == "Add Marker");
        d.setMarkers ("Add Region", { mk (1, 3000, 0, "Verse"), mk (2, 6000, 1000, "Chorus") });
        d.replace ("Delete", 1000, 1000, {}, { 1000, 1000, -1 });
        CHECK (d.markers()[0].position == 2000 && d.markers()[1].position == 5000);
        d.undo();
        CHECK (d.markers()[0].position == 3000 && d.numSamples() == 10000);
        d.undo();
        CHECK (d.markers().size() == 1);
        d.redo();
        d.redo();
        CHECK (d.markers().size() == 2 && d.markers()[1].position == 5000);
        d.replaceAll ("Resample", resample (d.audio(), 48000.0, 96000.0), 96000.0, {});
        CHECK (d.markers()[0].position == 4000 && d.markers()[1].length == 2000);
        d.undo();
        d.replaceAll ("Crop", copyRange (d.audio(), 4500, 2000), 48000.0, {}, markersAfterCrop (d.markers(), 4500, 2000));
        CHECK (d.markers().size() == 1 && d.markers()[0].position == 500);
        // loading markers with a file is not an edit
        AudioDocument fresh (ramp (1, 1000), 48000.0);
        fresh.loadMarkers ({ mk (1, 10, 0, "x") });
        CHECK (! fresh.isDirty() && ! fresh.canUndo());
    }
    // files: WAV keeps markers and regions (names, positions, lengths); AIFF keeps markers; others none
    {
        fs::create_directories (dir);
        const Markers m { mk (1, 0, 0, "Start"), mk (2, 12345, 0, "Intro \xc3\xa9t\xc3\xa9"),
                          mk (3, 20000, 15000, "Chorus"), mk (4, 47999, 0, "End") };
        const Buffer audio = sine (2, 48000, 440.0, 48000.0, 0.3f);
        for (int bits : { 16, 24, 32 })
        {
            SaveOptions o;
            o.kind = FileKind::wav;
            o.bitsPerSample = bits;
            o.markers = m;
            const auto f = dir / ("markers" + std::to_string (bits) + ".wav");
            CHECK (saveAudioFile (audio, 48000.0, f, o).empty());
            const auto l = loadAudioFile (f);
            CHECK (l.ok() && l.markers.size() == 4);
            if (l.markers.size() == 4)
            {
                for (size_t i = 0; i < 4; ++i)
                {
                    CHECK (l.markers[i].position == m[i].position);
                    CHECK (l.markers[i].length == m[i].length);
                    CHECK (l.markers[i].name == m[i].name);
                }
            }
            CHECK (l.audio.numFrames() == 48000);
        }
        SaveOptions a;
        a.kind = FileKind::aiff;
        a.markers = m;
        const auto af = dir / "markers.aif";
        CHECK (saveAudioFile (audio, 48000.0, af, a).empty());
        const auto al = loadAudioFile (af);
        CHECK (al.ok() && al.markers.size() == 4);
        if (al.markers.size() == 4)
        {
            CHECK (al.markers[2].position == 20000 && al.markers[2].length == 0 && al.markers[2].name == "Chorus");
            CHECK (al.markers[1].position == 12345);
        }
        CHECK (keepsMarkers (FileKind::wav) && keepsRegions (FileKind::wav) && keepsMarkers (FileKind::aiff) && ! keepsRegions (FileKind::aiff));
        CHECK (! keepsMarkers (FileKind::flac) && ! keepsMarkers (FileKind::mp3) && ! keepsMarkers (FileKind::aac));
        SaveOptions fl;
        fl.kind = FileKind::flac;
        fl.markers = m;
        const auto ff = dir / "markers.flac";
        CHECK (saveAudioFile (audio, 48000.0, ff, fl).empty());
        CHECK (loadAudioFile (ff).markers.empty());
        // a file without markers has none
        SaveOptions plain;
        const auto pf = dir / "plain.wav";
        CHECK (saveAudioFile (audio, 48000.0, pf, plain).empty());
        CHECK (loadAudioFile (pf).markers.empty());
    }
    // Export Regions: one file per region, named in order, exact lengths, markers inside go along, no overwriting
    {
        const auto out = dir / "export";
        fs::remove_all (out);
        const Buffer audio = ramp (2, 48000);
        const Markers m { mk (1, 1000, 2000, "Verse / one"), mk (2, 1500, 0, "Inside"), mk (3, 10000, 500, "Chorus"), mk (4, 30000, 0, "Lone") };
        SaveOptions o;
        o.kind = FileKind::wav;
        o.bitsPerSample = 32;
        std::vector<std::string> errors;
        auto files = exportRegions (audio, 48000.0, m, out, "Song", o, errors);
        CHECK (errors.empty() && files.size() == 2);
        if (files.size() == 2)
        {
            CHECK (text::startsWith (files[0].filename().string(), "Song - 01 Verse"));
            CHECK (files[1].filename() == "Song - 02 Chorus.wav");
            const auto first = loadAudioFile (files[0]);
            CHECK (first.audio.numFrames() == 2000);
            CHECK_NEAR (first.audio.sampleAt (0, 0), audio.sampleAt (0, 1000), 1e-6);
            CHECK (first.markers.size() == 1 && first.markers[0].name == "Inside" && first.markers[0].position == 500);
            CHECK (loadAudioFile (files[1]).audio.numFrames() == 500);
        }
        auto again = exportRegions (audio, 48000.0, m, out, "Song", o, errors);
        CHECK (again.size() == 2 && again[1].filename() == "Song - 02 Chorus (2).wav");
    }
    // a WAV written by another program (cue + labl + ltxt, as Sound Forge writes them): built here byte by byte
    {
        // little-endian integers onto a byte string
        auto le32 = [] (std::string& to, std::int32_t v) { for (int k = 0; k < 4; ++k) to += (char) (((std::uint32_t) v >> (8 * k)) & 0xff); };
        auto le16 = [] (std::string& to, std::int16_t v) { for (int k = 0; k < 2; ++k) to += (char) (((std::uint16_t) v >> (8 * k)) & 0xff); };
        std::string w;
        auto fourcc = [&] (const char* c) { w.append (c, 4); };
        const int frames = 1000;
        std::string cue, list;
        le32 (cue, 2);
        for (int i = 0; i < 2; ++i)
        {
            le32 (cue, i + 1); le32 (cue, i == 0 ? 100 : 400); cue += "data"; le32 (cue, 0); le32 (cue, 0); le32 (cue, i == 0 ? 100 : 400);
        }
        list += "adtl";
        auto labl = [&] (int id, const char* label)
        {
            const int len = 4 + (int) std::strlen (label) + 1;
            list += "labl"; le32 (list, len); le32 (list, id); list.append (label, std::strlen (label) + 1);
            if (len & 1) list += '\0';
        };
        labl (1, "Take");
        labl (2, "Breath");
        list += "ltxt"; le32 (list, 20); le32 (list, 2); le32 (list, 250); list += "rgn ";
        le16 (list, 0); le16 (list, 0); le16 (list, 0); le16 (list, 0);
        const int dataBytes = frames * 2;
        fourcc ("RIFF");
        le32 (w, 4 + (8 + 16) + (8 + dataBytes) + (8 + (int) cue.size()) + (8 + (int) list.size()));
        fourcc ("WAVE");
        fourcc ("fmt "); le32 (w, 16); le16 (w, 1); le16 (w, 1); le32 (w, 44100); le32 (w, 88200); le16 (w, 2); le16 (w, 16);
        fourcc ("data"); le32 (w, dataBytes);
        for (int i = 0; i < frames; ++i) le16 (w, (std::int16_t) (i * 10));
        fourcc ("cue "); le32 (w, (int) cue.size()); w += cue;
        fourcc ("LIST"); le32 (w, (int) list.size()); w += list;
        const auto f = dir / "other-program.wav";
        std::ofstream (f, std::ios::binary) << w;
        const auto l = loadAudioFile (f);
        CHECK (l.ok() && l.markers.size() == 2);
        if (l.markers.size() == 2)
        {
            CHECK (l.markers[0].position == 100 && l.markers[0].name == "Take" && ! l.markers[0].isRegion());
            CHECK (l.markers[1].position == 400 && l.markers[1].name == "Breath" && l.markers[1].length == 250);
        }
    }
}

static void testAnalysis()
{
    const double rate = 48000.0;
    // a steady tone: integrated, momentary and short-term all agree; no loudness range
    {
        const Buffer tone = sine (2, 48000 * 10, 997.0, rate, 0.1f);   // -20 dBFS in both channels = -20 LUFS
        const auto r = loudnessReport (tone, rate, 0, tone.numFrames());
        CHECK_NEAR (r.integrated, -20.0, 0.1);
        CHECK_NEAR (r.momentaryMax, -20.0, 0.15);
        CHECK_NEAR (r.shortTermMax, -20.0, 0.1);
        CHECK_NEAR (r.range, 0.0, 0.3);
        CHECK_NEAR (r.samplePeakDb, -20.0, 0.05);
        CHECK (r.clippedSamples == 0);
        CHECK (r.shortTermCurve.size() >= 19);
        CHECK_NEAR (r.shortTermCurve.back(), -20.0, 0.2);
    }
    // loud then quiet (10 s each, 10 dB apart): a loudness range of about 10 LU; the loudest moments are the loud part
    {
        Buffer b (2, 48000 * 20);
        b.clear();
        const Buffer loud = sine (2, 48000 * 10, 997.0, rate, 0.1f), quiet = sine (2, 48000 * 10, 997.0, rate, 0.0316228f);
        for (int c = 0; c < 2; ++c) { b.copyIn (c, 0, loud, c, 0, 480000); b.copyIn (c, 480000, quiet, c, 0, 480000); }
        const auto r = loudnessReport (b, rate, 0, b.numFrames());
        CHECK_NEAR (r.range, 10.0, 1.0);
        CHECK_NEAR (r.shortTermMax, -20.0, 0.2);
    }
    // true peak: a tone at a quarter of the rate, sampled halfway between its peaks, is 3 dB over its samples
    {
        Buffer b (1, 48000);
        for (int i = 0; i < 48000; ++i) b.setSampleAt (0, i, 0.5f * (float) std::sin ((wuv::pi / 2.0) * i + wuv::pi / 4.0));
        const float sp = toDb (measure (b, 0, 48000).peak), tp = truePeakDb (b, 0, 48000);
        CHECK_NEAR (sp, -9.03, 0.05);
        CHECK_NEAR (tp, -6.02, 0.3);
        // and a clipped file is counted
        Buffer clipped = sine (1, 4800, 100.0, rate, 1.5f);
        for (int i = 0; i < 4800; ++i) clipped.setSampleAt (0, i, std::clamp (clipped.sampleAt (0, i), -1.0f, 1.0f));
        CHECK (loudnessReport (clipped, rate, 0, 4800).clippedSamples > 1000);
    }
    // the spectrum: a 1 kHz tone at -6 dBFS shows at 1 kHz at about -6 dB, and nothing far from it
    {
        const Buffer t = sine (1, 48000 * 2, 1000.0, rate, 0.5f);
        const auto spec = averageSpectrum (t, rate, 0, t.numFrames(), -1, 13);
        const int n = 1 << 13;
        int best = 0;
        for (int k = 1; k < (int) spec.size(); ++k) if (spec[(size_t) k] > spec[(size_t) best]) best = k;
        CHECK_NEAR (best * rate / n, 1000.0, rate / n);
        CHECK_NEAR (spec[(size_t) best], -6.0, 1.6);   // (the tone falls between bins: Hann loses up to 1.4 dB)
        CHECK (spec[(size_t) (5000 * n / rate)] < -80.0f);
    }
    CHECK (noteName (440.0) == "A4");
    CHECK (noteName (261.626) == "C4");
    CHECK (text::startsWith (noteName (446.0), "A4 +"));
    CHECK (loudnessTargets().size() >= 5);
}

static void testM8 (const fs::path& dir)
{
    const double rate = 48000.0;
    // generators: the right length, level and pitch; no click at the ends
    {
        GenerateOptions o;
        o.frequency = 1000.0; o.levelDb = -6.0f; o.seconds = 2.0;
        const Buffer t = generate (o, rate, 2);
        CHECK (t.numFrames() == 96000 && t.numChannels() == 2);
        CHECK_NEAR (toDb (measure (t, 0, 96000).peak), -6.0, 0.05);
        CHECK_NEAR (zeroCrossings (copyRange (t, 48000, 48000), 0) / 2.0, 1000.0, 2.0);
        CHECK (std::abs (t.sampleAt (0, 0)) < 1e-6f && std::abs (t.sampleAt (0, 95999)) < 0.01f);
        for (auto type : { Waveform::square, Waveform::sawtooth, Waveform::triangle })
        {
            o.type = type;
            const Buffer w = generate (o, rate, 1);
            CHECK_NEAR (toDb (measure (w, 0, 96000).peak), -6.0, 0.1);
        }
        for (auto type : { Waveform::whiteNoise, Waveform::pinkNoise, Waveform::brownNoise })
        {
            o.type = type;
            o.levelDb = -20.0f;
            const Buffer nz = generate (o, rate, 1);
            CHECK_NEAR (toDb (measure (nz, 4800, 86400).rms), -20.0, 0.5);
        }
        // pink noise has as much energy per octave: 100-200 Hz about equals 1-2 kHz; white has far more up high
        o.type = Waveform::pinkNoise; o.seconds = 8.0;
        auto band = [&] (const std::vector<float>& sp, double lo, double hi)
        {
            const int n = ((int) sp.size() - 1) * 2;
            double e = 0;
            for (int k = (int) (lo * n / rate); k <= (int) (hi * n / rate); ++k) e += std::pow (10.0, sp[(size_t) k] / 10.0);
            return 10.0 * std::log10 (e);
        };
        const auto pink = averageSpectrum (generate (o, rate, 1), rate, 0, 384000, -1, 13);
        CHECK_NEAR (band (pink, 100, 200), band (pink, 1000, 2000), 2.0);
        o.type = Waveform::whiteNoise;
        const auto white = averageSpectrum (generate (o, rate, 1), rate, 0, 384000, -1, 13);
        CHECK (band (white, 1000, 2000) > band (white, 100, 200) + 8.0);
        // a sweep: low at the start, high at the end
        o.type = Waveform::sweep; o.frequency = 100.0; o.toFrequency = 10000.0; o.seconds = 4.0; o.levelDb = -6.0f;
        const Buffer sw = generate (o, rate, 1);
        CHECK_NEAR (zeroCrossings (copyRange (sw, 0, 9600), 0) / 2.0 / 0.2, 110.0, 20.0);
        CHECK (zeroCrossings (copyRange (sw, 182400, 9600), 0) / 2.0 / 0.2 > 7000.0);
        CHECK (waveformNames().size() == 8);
    }
    // Paste Mix: the clip added at the cursor, each at its own level; the file grows if the clip runs past the end
    {
        Buffer base (1, 1000), clip (1, 300);
        base.clear(); clip.clear();
        for (int i = 0; i < 1000; ++i) base.setSampleAt (0, i, 0.5f);
        for (int i = 0; i < 300; ++i) clip.setSampleAt (0, i, 0.2f);
        mixInto (base, 100, clip, 0.0f, 0.0f);
        CHECK_NEAR (base.sampleAt (0, 99), 0.5, 1e-6);
        CHECK_NEAR (base.sampleAt (0, 100), 0.7, 1e-6);
        CHECK_NEAR (base.sampleAt (0, 400), 0.5, 1e-6);
        mixInto (base, 900, clip, -6.0206f, -6.0206f);
        CHECK (base.numFrames() == 1200);
        CHECK_NEAR (base.sampleAt (0, 950), 0.35, 1e-4);
        CHECK_NEAR (base.sampleAt (0, 1100), 0.1, 1e-4);
    }
    // Batch: two files through the podcast chain to WAV in another folder; the originals untouched; no overwriting
    {
        const auto in = dir / "batch-in", out = dir / "batch-out";
        fs::remove_all (in); fs::remove_all (out);
        fs::create_directories (in);
        SaveOptions w;
        w.kind = FileKind::wav; w.bitsPerSample = 24;
        GenerateOptions o; o.type = Waveform::sine; o.frequency = 220.0; o.levelDb = -30.0f; o.seconds = 6.0;
        const auto a = in / "Take A.wav", b = in / "Take B.aif";
        w.markers = { Marker { 1, 48000, 0, "Here" } };
        CHECK (saveAudioFile (generate (o, rate, 1), rate, a, w).empty());
        SaveOptions aiff; aiff.kind = FileKind::aiff;
        o.levelDb = -18.0f;
        CHECK (saveAudioFile (generate (o, rate, 2), rate, b, aiff).empty());
        const auto beforeA = fs::last_write_time (a);
        BatchSettings s;
        for (const auto& c : factoryChains()) if (text::startsWith (c.name, "Podcast (")) s.chain = c;
        CHECK (s.chain.has_value());
        s.save.kind = FileKind::wav; s.save.bitsPerSample = 24;
        s.folder = out;
        s.suffix = " (podcast)";
        for (const auto& f : { a, b })
        {
            const auto r = processFile (f, s);
            CHECK (r.error.empty());
            if (! r.error.empty()) std::cout << "  batch: " << r.error << std::endl;
            CHECK (fs::is_regular_file (r.written) && r.written.parent_path() == out);
            CHECK_NEAR (toDb (measure (loadAudioFile (r.written).audio, 0, 288000).rms), -20.0, 1.0);   // the chain aims at RMS -20
            CHECK_NEAR (r.seconds, 6.0, 0.01);
        }
        CHECK (fs::is_regular_file (out / "Take A (podcast).wav") && fs::is_regular_file (out / "Take B (podcast).wav"));
        CHECK (loadAudioFile (out / "Take A (podcast).wav").markers.size() == 1);
        CHECK (fs::last_write_time (a) == beforeA);
        CHECK (processFile (a, s).written.filename() == "Take A (podcast) (2).wav");
        // normalize only, no chain
        BatchSettings n;
        n.normalizeMode = 0; n.normalizeTarget = -1.0f; n.save.kind = FileKind::flac; n.folder = out;
        const auto rn = processFile (b, n);
        CHECK (rn.error.empty());
        CHECK_NEAR (toDb (measure (loadAudioFile (rn.written).audio, 0, 288000).peak), -1.0, 0.05);
        CHECK (! processFile (in / "missing.wav", n).error.empty());
    }
    // the shared recording library (0.36.0: DEV/Libs/AudioInputsMS, on makeasound): what Wuv's Record window relies on
    {
        const auto opts = audioinputs::channelOptions ({ "1", "2", "3", "4" });
        CHECK (audioinputs::findOption (opts, { 0, 1 }) >= 0);
        CHECK (audioinputs::findOption (opts, { 1, 2 }) < 0);   // stereo only as 1+2, 3+4
        CHECK (audioinputs::chooseFormat ({ 44100.0, 48000.0, 96000.0 }, 24).rate == 48000.0);
        CHECK (audioinputs::chooseBits (0, 24) == 24 && audioinputs::chooseBits (0, 16) == 16 && audioinputs::chooseBits (32, 24) == 32);   // 1.4.0
        CHECK (audioinputs::Recorder().wantedRate == 0.0 && audioinputs::Recorder().wantedBits == 0);   // nothing chosen: as before
        CHECK (audioinputs::skippedInputs ("GoliathHD") == std::vector<int> ({ 31, 32, 64 }));
        {
            std::tm t {};
            t.tm_year = 2026 - 1900; t.tm_mon = 11; t.tm_mday = 7; t.tm_hour = 14; t.tm_min = 5; t.tm_sec = 33; t.tm_isdst = -1;
            CHECK (audioinputs::recordingName (std::chrono::system_clock::from_time_t (std::mktime (&t))) == "Recording 2026-12-07 14.05.33");
        }
        // (the owner's crash in 0.14.0, the input menu after Auto Detect): temporary aggregates and devices that are
        // gone are refused; every input device on this Mac can be described without a crash
        std::string why;
        CHECK (! audioinputs::Recorder::isSafeToOpen ("_JucePrivateAggregateDevice_12345", &why) && ! why.empty());
        audioinputs::Recorder rec;
        const bool anyInputs = ! rec.inputDevices().empty();   // (the GitHub build machines have none)
        if (anyInputs)
            CHECK (! audioinputs::Recorder::isSafeToOpen ("No Such Interface 9000", &why) && why.find ("no longer connected") != std::string::npos);
        int described = 0;
        for (const auto& name : rec.inputDevices())
        {
            const auto info = rec.describe (name);
            if (info.error.empty()) ++described;
            else std::cout << "  not described: " << info.error << std::endl;
        }
        std::cout << "  input devices described: " << described << " of " << rec.inputDevices().size() << std::endl;
        if (anyInputs) CHECK (described > 0);
    }
}

static void testRanges()
{
    AudioDocument d (ramp (2, 10000), 48000.0);
    d.setSelection ({ 6000, 7000, -1 });
    d.setExtraRanges ({ { 1000, 2000, -1 }, { 3000, 3500, -1 }, { 3400, 4000, -1 } });   // the last two overlap
    auto r = d.selectedRanges();
    CHECK (r.size() == 3);
    CHECK (r[0].start == 1000 && r[1].start == 3000 && r[1].end == 4000 && r[2].start == 6000);
    CHECK (d.hasSeveralRanges());
    // processing: each range on its own, the audio between untouched, one undo step, the ranges kept
    const float before = d.audio().sampleAt (0, 2500);
    CHECK (processRanges (d, "Silence", r, [] (Buffer& b, int) { b.clear(); }));
    CHECK (d.audio().sampleAt (0, 1500) == 0.0f && d.audio().sampleAt (0, 3700) == 0.0f && d.audio().sampleAt (0, 6500) == 0.0f);
    CHECK (d.audio().sampleAt (0, 2500) == before && d.audio().sampleAt (0, 5000) != 0.0f);
    CHECK (d.undoName() == "Silence" && d.undoDepth() == 1);
    CHECK (d.hasSeveralRanges());
    // Normalize-like: each range measured on its own (here: each range's peak to 0.5)
    d.undo();
    processRanges (d, "Normalize", r, [] (Buffer& b, int) { const float pk = b.peak (0, b.numFrames()); if (pk > 0) b.multiply (0.5f / pk); });
    CHECK_NEAR (d.audio().peak (1000, 1000), 0.5, 1e-5);   // (both channels together)
    CHECK_NEAR (d.audio().peak (6000, 1000), 0.5, 1e-5);
    d.undo();
    // deleting: every range removed, markers between them move back correctly, the extra ranges dropped
    d.setMarkers ("Markers", { Marker { 1, 2500, 0, "between" }, Marker { 2, 5000, 0, "after two" }, Marker { 3, 9000, 0, "end" } });
    d.setSelection ({ 6000, 7000, -1 });
    d.setExtraRanges ({ { 1000, 2000, -1 }, { 3000, 4000, -1 } });
    CHECK (deleteRanges (d, "Delete", d.selectedRanges()));
    CHECK (d.numSamples() == 10000 - 3000);
    CHECK (d.markers()[0].position == 1500 && d.markers()[1].position == 3000 && d.markers()[2].position == 6000);
    CHECK (d.audio().sampleAt (0, 1000) == ramp (2, 10000).sampleAt (0, 2000));   // what followed the first range
    CHECK (! d.hasSeveralRanges() && d.selection.start == 1000);
    d.undo();
    CHECK (d.numSamples() == 10000 && d.markers()[0].position == 2500);
    // regions from ranges; joining for Copy
    d.setSelection ({ 6000, 7000, -1 });
    d.setExtraRanges ({ { 1000, 2000, -1 } });
    regionsFromRanges (d, d.selectedRanges());
    int regions = 0;
    for (const auto& m : d.markers()) if (m.isRegion()) ++regions;
    CHECK (regions == 2 && d.undoName() == "Add Regions");
    const Buffer joined = joinRanges (d.audio(), d.selectedRanges());
    CHECK (joined.numFrames() == 2000 && joined.sampleAt (0, 1000) == d.audio().sampleAt (0, 6000));
    // an edit that changes the length drops the extra ranges (their places would be wrong); clearing works
    d.replace ("Insert", 0, 0, silence (2, 10), { 0, 0, -1 });
    CHECK (d.extraRanges().empty());
    d.setExtraRanges ({ { 5, 5, -1 } });   // empty ranges are not kept
    CHECK (d.extraRanges().empty());
}

// 0.31.0 (the owner): a question window's buttons answer to their first letter
// 0.34.0: Mono / Stereo in the Record window; stereo always left odd, right even
static void testRecordChannels()
{
    using namespace recordchannels;
    using V = std::vector<int>;
    CHECK ((pairOf (0, 8) == V { 0, 1 } && pairOf (1, 8) == V { 0, 1 }));
    CHECK ((pairOf (2, 8) == V { 2, 3 } && pairOf (5, 8) == V { 4, 5 }));
    CHECK ((pairOf (4, 5).empty() && pairOf (0, 1).empty()));
    CHECK ((forMode ({ 3 }, true, 8) == V { 2, 3 }));
    CHECK ((forMode ({ 1, 2 }, true, 8) == V { 0, 1 }));
    CHECK ((forMode ({ 2, 3 }, false, 8) == V { 2 }));
    CHECK ((forMode ({ 9 }, false, 4) == V { 0 }));
    CHECK ((forMode ({}, true, 2) == V { 0, 1 } && forMode ({}, true, 1).empty()));
    CHECK ((startsStereo ({}, 2) && ! startsStereo ({}, 1) && ! startsStereo ({ 0 }, 8) && startsStereo ({ 0, 1 }, 8)));
}

static void testLetterKeys()
{
    const auto k = letterKeys ({ "Save", "Don't Save", "Cancel" });
    CHECK (k.size() == 3 && k[0] == 's' && k[1] == 'd' && k[2] == 'c');
    const auto clash = letterKeys ({ "Save", "Skip", "Cancel" });   // S is both: neither gets it
    CHECK (clash[0] == 0 && clash[1] == 0 && clash[2] == 'c');
    const auto odd = letterKeys ({ "OK", "...more", "Choose File..." });
    CHECK (odd[0] == 'o' && odd[1] == 0 && odd[2] == 'c');
}

// 0.30.0 (the owner): output devices macOS can't name aren't offered
static void testDeviceNames()
{
    CHECK (isHiddenDeviceName ("Unknown"));
    CHECK (isHiddenDeviceName ("<unknown>"));
    CHECK (isHiddenDeviceName ("Unknown Device"));
    CHECK (isHiddenDeviceName ("  "));
    CHECK (! isHiddenDeviceName ("Mac Studio Speakers"));
    CHECK (! isHiddenDeviceName ("Studio Display Speakers"));
}

// 0.21.0 / 0.22.0 / 0.28.0: the Record window's warnings (LevelWatch), fed 30 peaks a second as the window does
// 1.0.7: Save presets - each one applied is recognised again; ACX is 44.1 kHz / constant 256 kbps; "Best" follows
// the recording; custom settings survive the settings file
// 1.0.9: Breath Reduction on made-up speech - syllables (a 150 Hz voice with harmonics), room noise, breaths (noise
// between 1 and 5 kHz) in the pauses, and an "s" (noise over 5 kHz) right after a word, which must be left alone
static void testBreaths()
{
    const double rate = 48000;
    const int64 len = (int64) (rate * 8);
    Buffer b (1, (int) len);
    wuv::Random rnd (7);
    auto db = [] (float d) { return std::pow (10.0f, d / 20.0f); };
    for (int64 i = 0; i < len; ++i) b.setSampleAt (0, (int) i, db (-70.0f) * 1.7f * (rnd.nextFloat() * 2.0f - 1.0f));   // the room
    auto addVoice = [&] (double from, double to)
    {
        for (int64 i = (int64) (from * rate); i < (int64) (to * rate); ++i)
        {
            const double t = (double) i / rate, env = std::sin (M_PI * (t - from) / (to - from));
            double v = 0;
            for (int k = 1; k <= 25; ++k) v += std::sin (2 * M_PI * 150.0 * k * t) / k;
            b.setSampleAt (0, (int) i, b.sampleAt (0, (int) i) + (float) (db (-14.0f) * env * v / 2.0));
        }
    };
    // noise made of many sines between `lo` and `hi` Hz (no pitch)
    auto addNoise = [&] (double from, double to, double lo, double hi, float level)
    {
        std::vector<double> f, ph;
        for (int k = 0; k < 300; ++k) { f.push_back (lo + (hi - lo) * rnd.nextFloat()); ph.push_back (2 * M_PI * rnd.nextFloat()); }
        for (int64 i = (int64) (from * rate); i < (int64) (to * rate); ++i)
        {
            const double t = (double) i / rate, env = std::sin (M_PI * (t - from) / (to - from));
            double v = 0;
            for (size_t k = 0; k < f.size(); ++k) v += std::sin (2 * M_PI * f[k] * t + ph[k]);
            b.setSampleAt (0, (int) i, b.sampleAt (0, (int) i) + (float) (db (level) * env * v / std::sqrt (150.0)));
        }
    };
    addVoice (0.3, 1.3); addVoice (2.2, 3.2); addVoice (4.1, 5.1); addVoice (6.2, 7.4);
    addNoise (1.55, 1.95, 1000, 5000, -50.0f);   // breaths in the pauses
    addNoise (3.5, 3.85, 1000, 5000, -48.0f);
    addNoise (5.45, 5.8, 1000, 5000, -52.0f);
    addNoise (3.18, 3.26, 5000, 10000, -35.0f);  // an "s" at the end of the second word
    const auto found = findBreaths (b, rate, {});
    CHECK (found.breaths() == 3);
    CHECK (std::abs (found.roomDb + 70.0f) < 3.0f);
    bool sTouched = false;
    for (const auto& e : found.events) sTouched = sTouched || (e.start < (int64) (3.30 * rate) && e.end > (int64) (3.15 * rate));
    CHECK (! sTouched);
    auto covers = [&] (double t) { for (const auto& e : found.events) if (e.start <= (int64) (t * rate) && e.end >= (int64) (t * rate)) return true; return false; };
    CHECK (covers (1.75) && covers (3.67) && covers (5.62));
    // Remove: the breaths' middles at the room's level; nothing outside them changes
    Buffer removed = b;
    reduceBreaths (removed, rate, found, -120.0f);
    auto rmsDb = [&] (const Buffer& x, double from, double to)
    {
        double e = 0; int64 n = 0;
        for (int64 i = (int64) (from * rate); i < (int64) (to * rate); ++i) { const double v = x.sampleAt (0, (int) i); e += v * v; ++n; }
        return 10.0 * std::log10 (e / (double) std::max<int64> (1, n) + 1e-20);
    };
    const double roomNow = rmsDb (b, 0.05, 0.25);
    for (double mid : { 1.75, 3.67, 5.62 }) CHECK (std::abs (rmsDb (removed, mid - 0.05, mid + 0.05) - roomNow) < 2.0);
    int64 changedOutside = 0;
    for (int64 i = 0; i < len; ++i)
    {
        bool in = false;
        for (const auto& e : found.events) in = in || (i >= e.start && i < e.end);
        if (! in && removed.sampleAt (0, (int) i) != b.sampleAt (0, (int) i)) ++changedOutside;
    }
    CHECK (changedOutside == 0);
    // Reduce: a trace of the breath stays (louder than the room, well under the breath)
    Buffer reduced = b;
    reduceBreaths (reduced, rate, found, -18.0f);
    const double before = rmsDb (b, 1.70, 1.80), after = rmsDb (reduced, 1.70, 1.80);
    CHECK (after < before - 12.0 && after > roomNow);
    // Mark Them: regions named Breath 1..3; an earlier Mark Them's regions go, the user's own stay
    Markers mine { { 1, 100, 0, "Intro" }, { 2, 200, 50, "Breath 9" }, { 3, 300, 40, "Breathing exercise" } };
    const auto marked = markersForBreaths (mine, found, 0);
    int breathRegions = 0; bool introKept = false, ownKept = false, oldGone = true;
    for (const auto& m : marked)
    {
        breathRegions += isBreathMarker (m) ? 1 : 0;
        introKept = introKept || m.name == "Intro";
        ownKept = ownKept || m.name == "Breathing exercise";
        oldGone = oldGone && ! (m.name == "Breath 9");
    }
    CHECK (breathRegions == 3 && introKept && ownKept && oldGone);
    // (1.0.10) thumps - a breath blowing on the microphone, all under 60 Hz - in a pause and running into a word: found,
    // taken out, the word kept; and a quick breath out just before an inhale: one breath, not half of one
    {
        Buffer t = b, blast (1, (int) len);
        auto addBlast = [&] (double from, double to, float level)
        {
            for (int64 i = (int64) (from * rate); i < (int64) (to * rate); ++i)
            {
                const double tt = (double) i / rate, env = std::sin (M_PI * (tt - from) / (to - from));
                const float v = (float) (db (level) * env * (std::sin (2 * M_PI * 28.0 * tt) + 0.5 * std::sin (2 * M_PI * 41.0 * tt + 1.0)));
                blast.setSampleAt (0, (int) i, blast.sampleAt (0, (int) i) + v);
                t.setSampleAt (0, (int) i, t.sampleAt (0, (int) i) + v);
            }
        };
        addBlast (2.0, 2.15, -24.0f);    // in the pause, after the breath at 1.55-1.95
        addBlast (5.95, 6.25, -22.0f);   // running into the fourth word (as in the owner's test; a thump under a loud word
                                         // isn't found: the voice's own low end, through the filter's slope, would look alike)
        const auto tf = findBreaths (t, rate, {});
        CHECK (tf.thumps() == 2);
        CHECK (tf.breaths() == 3);
        Buffer tr = t;
        reduceBreaths (tr, rate, tf, -120.0f);
        // what's left of each blast, and how far the word under the second moved: (treated - (with blast - blast))
        auto residualDb = [&] (double from, double to)
        {
            double e = 0; int64 n = 0;
            for (int64 i = (int64) (from * rate); i < (int64) (to * rate); ++i) { const double d = tr.sampleAt (0, (int) i) - (t.sampleAt (0, (int) i) - blast.sampleAt (0, (int) i)); e += d * d; ++n; }
            return 10.0 * std::log10 (e / (double) std::max<int64> (1, n) + 1e-20);
        };
        auto blastDb = [&] (double from, double to)
        {
            double e = 0; int64 n = 0;
            for (int64 i = (int64) (from * rate); i < (int64) (to * rate); ++i) { const double v = blast.sampleAt (0, (int) i); e += v * v; ++n; }
            return 10.0 * std::log10 (e / (double) std::max<int64> (1, n) + 1e-20);
        };
        CHECK (residualDb (2.03, 2.12) < blastDb (2.03, 2.12) - 20.0);
        CHECK (residualDb (6.0, 6.22) < blastDb (6.0, 6.22) - 20.0);
        const auto tm = markersForBreaths ({}, tf, 0);
        CHECK (std::count_if (tm.begin(), tm.end(), [] (const Marker& m) { return m.name.rfind ("Thump ", 0) == 0 && isBreathMarker (m); }) == 2);

        Buffer q = b;   // a quick breath out (60 ms, broadband noise - too short for a breath alone) 120 ms before the inhale at 3.5
        {
            std::vector<double> f, ph;
            for (int k = 0; k < 300; ++k) { f.push_back (300 + 5200 * rnd.nextFloat()); ph.push_back (2 * M_PI * rnd.nextFloat()); }
            for (int64 i = (int64) (3.32 * rate); i < (int64) (3.38 * rate); ++i)
            {
                const double tt = (double) i / rate, env = std::sin (M_PI * (tt - 3.32) / 0.06);
                double v = 0;
                for (size_t k = 0; k < f.size(); ++k) v += std::sin (2 * M_PI * f[k] * tt + ph[k]);
                q.setSampleAt (0, (int) i, q.sampleAt (0, (int) i) + (float) (db (-46.0f) * env * v / std::sqrt (150.0)));
            }
        }
        const auto qf = findBreaths (q, rate, {});
        bool oneSequence = false;
        for (const auto& e : qf.events) oneSequence = oneSequence || (e.breath && e.start <= (int64) (3.34 * rate) && e.end >= (int64) (3.7 * rate));
        CHECK (oneSequence);
        CHECK (qf.breaths() == 3);
    }
    // (1.0.11) a word ending in a quiet "th" (hiss, mostly over 6 kHz, 30 dB under the voice) and a breath after it:
    // the "th" is part of the word and stays; the breath is still treated
    {
        Buffer w = b;
        auto addBand = [&] (double from, double to, double lo, double hi, float level)
        {
            std::vector<double> f, ph;
            for (int k = 0; k < 300; ++k) { f.push_back (lo + (hi - lo) * rnd.nextFloat()); ph.push_back (2 * M_PI * rnd.nextFloat()); }
            for (int64 i = (int64) (from * rate); i < (int64) (to * rate); ++i)
            {
                const double tt = (double) i / rate, env = std::sin (M_PI * (tt - from) / (to - from));
                double v = 0;
                for (size_t k = 0; k < f.size(); ++k) v += std::sin (2 * M_PI * f[k] * tt + ph[k]);
                w.setSampleAt (0, (int) i, w.sampleAt (0, (int) i) + (float) (db (level) * env * v / std::sqrt (150.0)));
            }
        };
        addBand (7.36, 7.52, 3000, 12000, -48.0f);   // the "th", from the word's fading end at 7.4
        addBand (7.58, 7.92, 1000, 5000, -50.0f);    // the breath after it
        const auto wf = findBreaths (w, rate, {});
        bool thTouched = false, breathFound = false;
        for (const auto& e : wf.events)
        {
            thTouched = thTouched || (! e.thump && e.start < (int64) (7.50 * rate) && e.end > (int64) (7.40 * rate));
            breathFound = breathFound || (e.breath && e.start <= (int64) (7.75 * rate) && e.end >= (int64) (7.80 * rate));
        }
        CHECK (! thTouched);
        CHECK (breathFound);
        // (1.0.12) a tongue click inside the "th" (as at 20.65 s of the owner's test): repaired; the rest of the "th" as it was
        {
            Buffer c = w;
            const int64 at = (int64) (7.46 * rate);
            for (int k = 0; k < 40; ++k) c.setSampleAt (0, (int) (at + k), c.sampleAt (0, (int) (at + k)) + (float) (db (-20.0f) * std::exp (-k / 8.0) * (k % 2 == 0 ? 1 : -1)));
            const auto cf = findBreaths (c, rate, {});
            CHECK (! cf.hissyEdges.empty());
            Buffer cr = c;
            CHECK (reduceBreaths (cr, rate, cf, -18.0f) >= 1);
            float peakBefore = 0, peakAfter = 0;
            for (int64 i = at - 5; i < at + 45; ++i) { peakBefore = std::max (peakBefore, std::abs (c.sampleAt (0, (int) i))); peakAfter = std::max (peakAfter, std::abs (cr.sampleAt (0, (int) i))); }
            CHECK (peakAfter < peakBefore * 0.25f);
            int64 changedTh = 0;
            for (int64 i = (int64) (7.40 * rate); i < (int64) (7.45 * rate); ++i) changedTh += cr.sampleAt (0, (int) i) != c.sampleAt (0, (int) i) ? 1 : 0;
            CHECK (changedTh == 0);
        }
    }
    // as an effect (and in the ACX chain)
    auto fx = createEffect ("Breath Reduction");
    CHECK (fx != nullptr);
    if (fx != nullptr)
    {
        Buffer out;
        CHECK (fx->renderWhole (b, rate, out, false));
        CHECK (breathFindingsOf (*fx).breaths() == 3);
    }
    bool inAcx = false;
    for (const auto& c : factoryChains())
        if (c.name == acxChainName) for (const auto& st : c.steps) inAcx = inAcx || st.effect == "Breath Reduction";
    CHECK (inAcx);
}

// 1.0.17 (the owner): the click of starting / stopping a recording, cut at each end; nothing else ever
static void testEdgeClicks()
{
    const double rate = 48000;
    const int64 len = (int64) (rate * 6);
    wuv::Random rnd (11);
    auto db = [] (float d) { return std::pow (10.0f, d / 20.0f); };
    auto take = [&] (bool clicks, float roomDb, double voiceFrom, double voiceTo)
    {
        Buffer b (1, (int) len);
        for (int64 i = 0; i < len; ++i) b.setSampleAt (0, (int) i, db (roomDb) * 1.7f * (rnd.nextFloat() * 2.0f - 1.0f));
        for (int64 i = (int64) (voiceFrom * rate); i < (int64) (voiceTo * rate); ++i)
        {
            const double t = (double) i / rate;
            double v = 0;
            for (int k = 1; k <= 12; ++k) v += std::sin (2 * M_PI * 140.0 * k * t) / k;
            b.setSampleAt (0, (int) i, b.sampleAt (0, (int) i) + (float) (db (-18.0f) * v * (0.6 + 0.4 * std::sin (2 * M_PI * 3 * t))));
        }
        if (clicks)
            for (double at : { 0.08, 6.0 - 0.12 })
            {
                const int64 c = (int64) (at * rate);
                for (int k = 0; k < 240; ++k) b.setSampleAt (0, (int) (c + k), b.sampleAt (0, (int) (c + k)) + (float) (db (-30.0f) * std::exp (-k / 40.0) * (k % 2 ? 1 : -1)));
                for (int64 k = 240; k < (int64) (rate * 0.15) && c + k < len; ++k)   // the key's rattle after it
                    b.setSampleAt (0, (int) (c + k), b.sampleAt (0, (int) (c + k)) + db (-58.0f) * (rnd.nextFloat() * 2.0f - 1.0f));
            }
        return b;
    };
    {   // clicks at both ends: cut past each click and its rattle, never into the voice
        const auto b = take (true, -72.0f, 0.9, 5.2);
        const auto t = findEdgeClicks (b, rate);
        CHECK (t.start >= (int64) (0.23 * rate) && t.start <= (int64) (0.75 * rate));   // (the rattle ends at 0.235)
        CHECK (t.end > (int64) (0.12 * rate) && t.end <= (int64) (0.65 * rate));
        const auto out = withoutEdges (b, t, rate);
        CHECK (out.numFrames() == b.numFrames() - t.start - t.end);
        int64 changed = 0;   // the voice and everything between the cuts (past the 5 ms fades) is untouched
        for (int64 i = (int64) (0.01 * rate); i < out.numFrames() - (int64) (0.01 * rate); ++i)
            changed += out.sampleAt (0, (int) i) != b.sampleAt (0, (int) (i + t.start)) ? 1 : 0;
        CHECK (changed == 0);
        AudioDocument d (b, rate);
        d.loadMarkers ({ { 1, (int64) (2 * rate), 0, "Here" } });
        const auto done = trimEdgeClicks (d);
        CHECK (done.start == t.start && done.end == t.end);
        CHECK (d.audio().numFrames() == out.numFrames() && d.undoName() == "Trim Start / Stop Clicks");
        CHECK (! d.markers().empty() && d.markers()[0].position == (int64) (2 * rate) - t.start);   // markers move with it
        d.undo();
        CHECK (d.audio().numFrames() == len);
    }
    {   // no clicks: nothing cut
        CHECK (! findEdgeClicks (take (false, -72.0f, 0.9, 5.2), rate).any());
    }
    {   // (1.0.18) more noise between the click and the voice: one well apart from the voice (a hand at 0.5 s) is cut
        // past; one close to the voice (a breath out at 0.8 s, 0.1 s before it) belongs with the voice and stays
        auto addNoise = [&] (Buffer& b, double at, double len)
        {
            for (int64 i = (int64) (at * rate); i < (int64) ((at + len) * rate); ++i)
                b.setSampleAt (0, (int) i, b.sampleAt (0, (int) i) + db (-55.0f) * (rnd.nextFloat() * 2.0f - 1.0f));
        };
        auto hand = take (true, -72.0f, 0.9, 5.2);
        addNoise (hand, 0.45, 0.06);
        const auto t1 = findEdgeClicks (hand, rate);
        CHECK (t1.start >= (int64) (0.51 * rate) && t1.start <= (int64) (0.75 * rate));
        auto breath = take (true, -72.0f, 0.9, 5.2);
        addNoise (breath, 0.78, 0.06);
        const auto t2 = findEdgeClicks (breath, rate);
        CHECK (t2.start > 0 && t2.start <= (int64) (0.77 * rate));
    }
    {   // a loud room or music: left alone, clicks or not
        CHECK (! findEdgeClicks (take (true, -45.0f, 0.9, 5.2), rate).any());
    }
    {   // the voice right after the click (its noise runs into it): left alone at that end
        const auto t = findEdgeClicks (take (true, -72.0f, 0.2, 5.2), rate);
        CHECK (t.start == 0);
    }
}

// 1.2.0 (the owner): a conversation on two microphones, one per side. A synthetic one: person A on the left (8 dB
// quieter than B), person B on the right, each heard in the other microphone 15 dB down and 4 ms late, a room on each
static Buffer twoMicConversation (double rate, bool aTalksAt (double), bool bTalksAt (double), int seconds)
{
    const int n = (int) (seconds * rate);
    Buffer out (2, n);
    wuv::Random r (5);
    auto voice = [&] (double pitch, double formant, double t, int i, double& y1, double& y2)
    {
        const double rr = std::exp (-wuv::pi * 120.0 / rate), c = 2.0 * rr * std::cos (2.0 * wuv::pi * formant / rate);
        const double pulse = (i % (int) (rate / pitch)) == 0 ? 1.0 : 0.0;
        const double y = pulse + c * y1 - rr * rr * y2;
        y2 = y1; y1 = y;
        return y * (0.6 + 0.4 * std::sin (2.0 * wuv::pi * 4.0 * t));
    };
    std::vector<float> a ((size_t) n), b ((size_t) n);
    double a1 = 0, a2 = 0, b1 = 0, b2 = 0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate;
        const double va = voice (130.0, 700.0, t, i, a1, a2), vb = voice (210.0, 900.0, t, i, b1, b2);
        a[(size_t) i] = aTalksAt (t) ? (float) (0.016 * va) : 0.0f;
        b[(size_t) i] = bTalksAt (t) ? (float) (0.04 * vb) : 0.0f;
    }
    const int late = (int) (0.004 * rate);
    const float spill = std::pow (10.0f, -15.0f / 20.0f);
    for (int i = 0; i < n; ++i)
    {
        const float bLate = i >= late ? b[(size_t) (i - late)] : 0.0f, aLate = i >= late ? a[(size_t) (i - late)] : 0.0f;
        out.setSampleAt (0, i, a[(size_t) i] + spill * bLate + 0.0004f * (r.nextFloat() * 2.0f - 1.0f));
        out.setSampleAt (1, i, b[(size_t) i] + spill * aLate + 0.0006f * (r.nextFloat() * 2.0f - 1.0f));
    }
    return out;
}

static bool aTurn (double t) { return (t >= 0.5 && t < 4.0) || (t >= 10.0 && t < 13.0) || (t >= 20.0 && t < 22.0); }
static bool bTurn (double t) { return (t >= 4.3 && t < 9.7) || (t >= 13.4 && t < 19.6) || (t >= 22.4 && t < 28.0); }

static double rmsDbWhere (const Buffer& b, int ch, double rate, bool (*when) (double), bool (*notWhen) (double) = nullptr)
{
    double sum = 0; std::int64_t count = 0;
    for (int i = 0; i < b.numFrames(); ++i)
    {
        const double t = i / rate;
        if (! when (t) || (notWhen != nullptr && notWhen (t))) continue;
        sum += (double) b.sampleAt (ch, i) * b.sampleAt (ch, i); ++count;
    }
    return count > 0 && sum > 0 ? 10.0 * std::log10 (sum / count) : -200.0;
}

// 1.2.0 (the owner): the voice's tone - a boomy, boxy voice gets less low end and low mids; one with little presence
// and air gets more, as far as the noise reduction can keep the room where it was; the step sits after the noise
// reduction and before the compressor in every voice chain
// a voice whose spectrum follows the average voice's (harmonics of 40 Hz - dense enough to fill every third octave
// from 100 Hz, as a real voice's moving pitch does - each third at its level), talking
// 1.4 s in every 2 with a syllable rhythm
static Buffer averageVoice (int seconds, double rate)
{
    static const double thirds[][2] = { { 100, 54.4 }, { 125, 57.7 }, { 160, 56.8 }, { 200, 58.2 }, { 250, 59.8 }, { 315, 60.1 },
        { 400, 59.2 }, { 500, 58.2 }, { 630, 56.0 }, { 800, 53.7 }, { 1000, 51.7 }, { 1250, 51.6 }, { 1600, 49.6 }, { 2000, 47.6 },
        { 2500, 46.9 }, { 3150, 45.6 }, { 4000, 45.6 }, { 5000, 44.0 }, { 6300, 42.2 }, { 8000, 40.4 }, { 10000, 38.4 } };
    const double f0 = 40.0;
    std::vector<double> amp;
    for (int k = 1; k * f0 < 11000; ++k)
    {
        const double f = k * f0;
        double db = thirds[0][1];
        for (auto& th : thirds) if (std::abs (std::log2 (f / th[0])) < 1.0 / 6.0) db = th[1];
        const double perThird = std::max (1.0, f * (std::pow (2.0, 1.0 / 6.0) - std::pow (2.0, -1.0 / 6.0)) / f0);   // harmonics in it
        amp.push_back (std::pow (10.0, (db - 60.0) / 20.0) / std::sqrt (perThird));
    }
    const int n = (int) (seconds * rate);
    Buffer b (1, n);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate;
        const double env = std::fmod (t, 2.0) < 1.4 ? 0.5 + 0.5 * std::sin (2.0 * wuv::pi * 3.0 * t) : 0.0;
        if (env <= 0) continue;
        double s = 0;
        for (size_t k = 0; k < amp.size(); ++k) s += amp[k] * std::sin (2.0 * wuv::pi * f0 * (double) (k + 1) * t + 0.7 * (double) k * k);
        b.setSampleAt (0, i, (float) (0.05 * env * s));
    }
    return b;
}

static Buffer shapedVoice (double rate, float lowDb, float boxDb, float highDb, float roomAmp)
{
    Buffer v = averageVoice (20, rate);
    auto shape = createEffect ("Parametric EQ");
    shape->set (0, 140); shape->set (1, lowDb);          // low shelf
    shape->set (2, 300); shape->set (3, boxDb); shape->set (4, 1.4f);
    shape->set (5, 3000); shape->set (6, highDb); shape->set (7, 0.7f);
    shape->set (8, 6000); shape->set (9, highDb);
    Buffer out = renderEffect (*shape, v, rate, false);
    const Buffer room = noise (1, out.numFrames(), roomAmp, 9);
    out.addIn (0, 0, room, 0, 0, out.numFrames());
    return out;
}

static void testVoiceTone()
{
    const double rate = 48000.0;
    const auto plain = analyseRoomTone (shapedVoice (rate, 0, 0, 0, 0.0004f), rate);
    const auto boomy = analyseRoomTone (shapedVoice (rate, 9, 7, 0, 0.0004f), rate);
    CHECK (plain.tone.boomDb == 0.0f && plain.tone.boxDb == 0.0f && plain.tone.presenceDb == 0.0f);   // the average voice: left flat
    CHECK (boomy.tone.measured);
    CHECK (boomy.tone.boomExcessDb > plain.tone.boomExcessDb + 4.0f);   // (a +9 dB shelf at 140 Hz: ~+5 over 100-160 Hz)
    CHECK (boomy.tone.boomDb < plain.tone.boomDb - 2.0f);
    CHECK (boomy.tone.boxDb <= plain.tone.boxDb - 2.0f);
    CHECK (boomy.tone.boxHz >= 200 && boomy.tone.boxHz <= 400);
    CHECK (boomy.tone.voiceChangeDb < 0.0f);
    CHECK (boomy.compressorThresholdDb == std::clamp (std::round (boomy.voiceDb + boomy.tone.cutsVoiceChangeDb), -40.0f, -10.0f));
    const auto dull = analyseRoomTone (shapedVoice (rate, 0, 0, -10, 0.0004f), rate);
    CHECK (dull.tone.presenceDb > 0.0f && dull.tone.presenceDb <= 3.0f);
    CHECK (dull.tone.roomChangeDb > dull.tone.voiceChangeDb);   // the boost lifts the room more than the voice...
    CHECK (dull.noiseReductionDb >= std::min (30.0f, plain.noiseReductionDb));   // ...and the noise reduction takes it off
    // a noisy room: the noise reduction is at its most, so the boosts shrink (or go)
    const auto dullNoisy = analyseRoomTone (shapedVoice (rate, 0, 0, -10, 0.02f), rate);
    if (dullNoisy.tone.measured) CHECK (dullNoisy.tone.presenceDb <= dull.tone.presenceDb);
    // the step: its gains from the analysis, found by name, in each voice chain between noise reduction and compressor
    auto step = createEffect (voiceToneName);
    CHECK (step != nullptr);
    CHECK (applyRoomTuning (*step, boomy));
    CHECK_NEAR (step->get (1), boomy.tone.boomDb, 0.01);
    CHECK (step->magnitudeAt (120, rate) < 0.9);
    CHECK (std::abs (step->get (6)) < 0.01f && std::abs (step->get (9)) < 0.01f);   // (1.2.3: Voice Tone only cuts)
    auto presence = createEffect (voicePresenceName);
    CHECK (presence != nullptr && applyRoomTuning (*presence, dull));
    CHECK_NEAR (presence->get (6), dull.tone.presenceDb, 0.01);
    CHECK (std::abs (presence->get (1)) < 0.01f && std::abs (presence->get (3)) < 0.01f);   // (and Voice Presence only boosts)
    CHECK (dull.compressorThresholdDb == std::clamp (std::round (dull.voiceDb + dull.tone.cutsVoiceChangeDb), -40.0f, -10.0f));
    {   // (2026-12-17) the chain keeps its EQ shapes for the Spectrum panel: the cuts before the compressor, the rest after
        EffectChain chain;
        for (const auto& c : factoryChains()) if (c.name == "Podcast (peaks -3)") buildChain (chain, c);
        const Buffer v = shapedVoice (rate, 9, 7, 0, 0.0004f);
        for (const auto& st : chain.steps())
            if (st.effect->name() == "Noise Reduction") setNoiseProfile (*st.effect, captureNoiseProfile (v, rate, -1, true));
        renderEffect (chain, v, rate, false);
        CHECK (! chain.eqShapes->empty() && ! chain.eqShapes->twoSides);
        bool toneBefore = false, presenceAfter = false;
        for (const auto& e : chain.eqShapes->sides[0].pre) toneBefore = toneBefore || e->name() == voiceToneName;
        for (const auto& e : chain.eqShapes->sides[0].post) presenceAfter = presenceAfter || e->name() == voicePresenceName;
        CHECK (toneBefore && presenceAfter);
        const auto pre = chain.eqShapes->curve (0, false, 64, 30.0, 20000.0);
        CHECK (pre.size() == 64 && pre[0] < -12.0f);   // the high-pass at 30 Hz
        float at125 = 0;   // (the boom cut around 125 Hz: under 0 dB)
        for (int i = 0; i < 64; ++i) if (std::abs (30.0 * std::pow (20000.0 / 30.0, i / 63.0) - 125.0) < 12.0) at125 = pre[(size_t) i];
        CHECK (at125 < -1.0f);
        const auto& eqLines = *chain.eqApplied;
        CHECK (eqLines.size() >= 3);
    }
    for (const auto& c : factoryChains())
    {
        if (c.group != "Voice") continue;
        int nr = -1, tone = -1, comp = -1, pres = -1, deess = -1;
        for (int i = 0; i < (int) c.steps.size(); ++i)
        {
            const auto& n = c.steps[(size_t) i].effect;
            if (n == "Noise Reduction" && nr < 0) nr = i;
            if (n == voiceToneName) tone = i;
            if (n == voicePresenceName) pres = i;
            if (n == "Compressor" && comp < 0) comp = i;
            if (n == "De-esser" && deess < 0) deess = i;
        }
        // the cuts after the noise reduction and before the compressor; the boosts after it (Audiobook has none: right after
        // the cuts) and before the de-esser
        CHECK (nr >= 0 && tone > nr && pres > tone && deess > pres);
        if (comp >= 0) CHECK (comp > tone && pres > comp);
    }
}

static void testTwoMics()
{
    const double rate = 48000.0;
    const Buffer talk = twoMicConversation (rate, aTurn, bTurn, 30);
    const auto f = findTwoMics (talk, rate);
    CHECK (f.found);
    CHECK_NEAR (f.spillDb[0], -15.0, 3.0);   // B in A's microphone
    CHECK_NEAR (f.voiceDb[1] - f.voiceDb[0], 8.0, 3.0);
    {   // A's turns lie in A's talking time
        double inside = 0, all = 0;
        for (auto& [s, e] : f.turns[0])
            for (std::int64_t i = s; i < e; i += 480) { all += 1; inside += aTurn (i / rate) || aTurn ((i - 4800) / rate) || aTurn ((i + 4800) / rate); }
        CHECK (all > 0 && inside / all > 0.9);
        CHECK_NEAR (f.talkSeconds[0], 8.5, 2.0);
        CHECK_NEAR (f.talkSeconds[1], 16.6, 3.0);
    }
    // not two microphones: the same sound on both sides, independent noise, one side only
    {
        Buffer same (2, talk.numFrames());
        for (int c = 0; c < 2; ++c) same.copyIn (c, 0, talk, 1, 0, talk.numFrames());
        CHECK (! findTwoMics (same, rate).found);
        CHECK (! findTwoMics (noise (2, (int) (20 * rate), 0.2f, 3), rate).found);
        Buffer oneSide = talk;
        const Buffer bOnly = twoMicConversation (rate, [] (double) { return false; }, bTurn, 30);
        CHECK (! findTwoMics (bOnly, rate).found);
        CHECK (! findTwoMics (sine (1, (int) (10 * rate), 440, rate, 0.3f), rate).found);   // mono
        (void) oneSide;
    }
    // the Podcast chain: each side alone, both voices level, the spill far down, the chain's peak ceiling kept
    EffectChain chain;
    for (const auto& c : factoryChains()) if (c.name == "Podcast (peaks -3)") buildChain (chain, c);
    for (const auto& st : chain.steps())
        if (st.effect->name() == "Noise Reduction") setNoiseProfile (*st.effect, captureNoiseProfile (talk, rate, -1, true));
    const Buffer out = renderEffect (chain, talk, rate, false);
    CHECK (chain.twoMicResult->used);
    CHECK (chain.twoMicResult->text().find ("LEFT MICROPHONE") != std::string::npos);
    const double aLevel = rmsDbWhere (out, 0, rate, aTurn), bLevel = rmsDbWhere (out, 1, rate, bTurn);
    CHECK_NEAR (aLevel - bLevel, 0.0, 2.0);   // they came in 8 dB apart
    CHECK (rmsDbWhere (out, 0, rate, bTurn) < bLevel - 25.0);   // B's spill in A's microphone: 15 dB, now 25 or more
    CHECK (rmsDbWhere (out, 1, rate, aTurn) < aLevel - 25.0);
    CHECK (truePeakDb (out, 0, out.numFrames(), -1) <= -3.4f);
    // as before 1.2.0 when told it isn't two microphones (a mono-style chain on stereo: linked)
    {
        EffectChain plain;
        plain.copyStateFrom (chain);
        plain.twoMics = std::make_shared<TwoMicFinding>();
        plain.twoMicResult = std::make_shared<TwoMicResult>();
        renderEffect (plain, talk, rate, false);
        CHECK (! plain.twoMicResult->used);
    }
    // Narrow Voices: loudness kept, peaks under the ceiling, A now mostly left of the centre
    const float ceiling = chain.twoMicResult->ceilingDb;
    CHECK (ceiling <= -3.4f && ceiling >= -3.6f);
    const Buffer narrow = renderEffect (*createNarrowVoicesEffect (TwoMicSpread::narrow, ceiling), out, rate, false);
    // (within 0.5: the synthetic voices are pulse trains, far peakier than speech - the limiter takes a little; the
    // owner's recording moved by 0.1 LU or less)
    CHECK_NEAR (integratedLufs (narrow, rate, 0, narrow.numFrames()), integratedLufs (out, rate, 0, out.numFrames()), 0.5);
    CHECK (truePeakDb (narrow, 0, narrow.numFrames(), -1) <= ceiling + 0.05f);
    CHECK_NEAR (rmsDbWhere (narrow, 1, rate, aTurn) - rmsDbWhere (narrow, 0, rate, aTurn), -4.3, 1.0);
    const Buffer centre = renderEffect (*createNarrowVoicesEffect (TwoMicSpread::centre, ceiling), out, rate, false);
    CHECK (equal (copyRange (centre, 0, centre.numFrames()), [&] { Buffer m (2, centre.numFrames()); m.copyIn (0, 0, centre, 0, 0, centre.numFrames()); m.copyIn (1, 0, centre, 0, 0, centre.numFrames()); return m; }()));   // mono: L = R
    CHECK_NEAR (integratedLufs (centre, rate, 0, centre.numFrames()), integratedLufs (out, rate, 0, out.numFrames()), 0.5);
    CHECK (truePeakDb (centre, 0, centre.numFrames(), -1) <= ceiling + 0.05f);
    CHECK (createEffect (narrowVoicesName) != nullptr);   // found by name (Apply clones it)
    {   // saving with dither keeps a mono-in-stereo file's sides the same
        Buffer d = copyRange (centre, 0, 48000);
        wuv::Random rng (7);
        ditherInPlace (d, 16, rng);
        CHECK (std::equal (d.readChannel (0), d.readChannel (0) + d.numFrames(), d.readChannel (1)));
        Buffer s2 = copyRange (out, 0, 48000);
        ditherInPlace (s2, 16, rng);
        CHECK (! std::equal (s2.readChannel (0), s2.readChannel (0) + s2.numFrames(), s2.readChannel (1)));
    }
}

static void testSavePresets()
{
    const AudioTraits rec { 48000, 24, false }, cd { 44100, 16, false }, flt { 96000, 32, true };
    for (const auto* a : { &rec, &cd, &flt })
        for (const auto& p : savePresets())
        {
            SaveOptions o;
            applySavePreset (p, o, *a);
            CHECK (matchingSavePreset (o, *a) == p.name);
        }
    SaveOptions acx;
    applySavePreset (*savePresetNamed (acxSavePreset), acx, rec);
    CHECK (acx.kind == FileKind::mp3 && acx.sampleRate == 44100 && acx.mp3Bitrate == 256 && ! acx.mp3Vbr);
    SaveOptions best;
    applySavePreset (*savePresetNamed (defaultSavePreset), best, rec);
    CHECK (best.kind == FileKind::wav && best.sampleRate == 48000 && best.bitsPerSample == 24);
    applySavePreset (*savePresetNamed (defaultSavePreset), best, flt);
    CHECK (best.sampleRate == 96000 && best.bitsPerSample == 32);   // (float stays float)
    SaveOptions flac;
    applySavePreset (*savePresetNamed ("FLAC (Archive)"), flac, flt);
    CHECK (flac.kind == FileKind::flac && flac.bitsPerSample == 24 && flac.sampleRate == 96000);
    // custom: AIFF 16-bit at 44.1 kHz; MP3 VBR; WAV at the recording's own rate
    SaveOptions c;
    useOwnSettings (c, FileKind::aiff, rec);
    c.sampleRate = 44100; c.bitsPerSample = 16;
    CHECK (matchingSavePreset (c, rec).empty());
    const auto text = customSaveText (c, rec);
    SaveOptions back;
    CHECK (applyCustomSaveText (text, back, rec));
    CHECK (back.kind == FileKind::aiff && back.sampleRate == 44100 && back.bitsPerSample == 16);
    SaveOptions v;
    useOwnSettings (v, FileKind::mp3, rec);
    v.mp3Vbr = true;
    SaveOptions vb;
    CHECK (applyCustomSaveText (customSaveText (v, rec), vb, rec) && vb.kind == FileKind::mp3 && vb.mp3Vbr);
    SaveOptions w;
    useOwnSettings (w, FileKind::wav, rec);
    w.bitsPerSample = 16;
    SaveOptions wb;
    CHECK (applyCustomSaveText (customSaveText (w, rec), wb, cd) && wb.sampleRate == 44100 && wb.bitsPerSample == 16);   // "own rate" follows the file
    SaveOptions bad;
    CHECK (! applyCustomSaveText ("nonsense", bad, rec));
}

static void testLevelWatch()
{
    using W = LevelWatch::Warning;
    const double tick = 1.0 / 30.0;
    auto db = [] (float d) { return std::pow (10.0f, d / 20.0f); };
    // speech: 0.4 s syllable bursts at `voice` dB, 0.2 s pauses at `room` dB
    auto feed = [&] (LevelWatch& w, double seconds, float voice, float room, double& t)
    {
        W last = W::none;
        for (double end = t + seconds; t < end; t += tick)
            last = w.add (db (std::fmod (t, 0.6) < 0.4 ? voice : room), tick);
        return last;
    };
    // the window opens an input: the room is measured (0.29.0: 0.1 - 0.4 s after, nobody speaking), then a take starts
    auto listen = [&] (LevelWatch& w, float voice, float room, double& t)
    {
        (void) voice;
        w.measureRoom();
        feed (w, LevelWatch::roomSkipSeconds + LevelWatch::roomMeasureSeconds + LevelWatch::roomConfirmSeconds + 0.1, room, room, t);
        w.startTake();
        t = 0;
    };
    {   // a good level: no warning; the room tone measured from the pauses
        LevelWatch w; double t = 0;
        listen (w, -12.0f, -60.0f, t);
        CHECK (w.roomMeasured());
        CHECK (std::abs (w.roomDb() + 60.0f) < 0.5f);
        CHECK (std::abs (w.quietLineDb() + 40.0f) < 0.5f);   // 0.28.0: the room + 20
        CHECK (feed (w, 12.0, -12.0f, -60.0f, t) == W::none);
    }
    {   // 0.28.0 (the owner): measured once, then the thresholds stay put, whatever the room does
        LevelWatch w; double t = 0;
        listen (w, -12.0f, -60.0f, t);
        CHECK (feed (w, 12.0, -30.0f, -45.0f, t) == W::none);   // 30 dB over the measured room: fine
        CHECK (std::abs (w.roomDb() + 60.0f) < 0.5f);
        CHECK (feed (w, 12.0, -12.0f, -30.0f, t) == W::none);   // a louder room later: no noisy-room warning
        // ...until the input changes: measured again
        listen (w, -12.0f, -45.0f, t);
        CHECK (std::abs (w.roomDb() + 45.0f) < 0.5f);
    }
    {   // nothing to compare with before the room is measured: no too quiet, no noisy room, only clipping
        LevelWatch w; double t = 0;
        w.startTake();
        CHECK (! w.roomMeasured());
        CHECK (w.add (db (-50.0f), 0.05) == W::none);
        CHECK (w.add (1.0f, 0.01) == W::tooLoud);
    }
    {   // measured during a take (the input opened just before Record): the noisy room shows from then, for 5 s
        LevelWatch w; double t = 0;
        w.measureRoom(); w.startTake();
        CHECK (feed (w, 0.05, -29.0f, -29.0f, t) == W::none);
        CHECK (! w.roomMeasured());
        CHECK (feed (w, 0.4, -29.0f, -29.0f, t) == W::none);   // 1.0.2: a noisy first reading is checked for 1.5 s more
        CHECK (! w.roomMeasured());
        CHECK (feed (w, 1.6, -29.0f, -29.0f, t) == W::noisyRoom);
        CHECK (std::abs (w.roomDb() + 29.0f) < 0.5f);
        CHECK (feed (w, 4.0, -12.0f, -29.0f, t) == W::noisyRoom);
        CHECK (feed (w, 1.0, -12.0f, -29.0f, t) == W::none);
    }
    {   // 1.0.2: a device still settling (hum at -30 dB for 0.6 s, then a quiet room): not a noisy room
        LevelWatch w; double t = 0;
        w.measureRoom(); w.startTake();
        CHECK (feed (w, 0.6, -30.0f, -30.0f, t) == W::none);
        CHECK (! w.roomMeasured());
        feed (w, 1.5, -12.0f, -62.0f, t);
        CHECK (w.roomMeasured());
        CHECK (std::abs (w.roomDb() + 62.0f) < 0.5f);
        CHECK (feed (w, 3.0, -12.0f, -62.0f, t) == W::none);
    }
    {   // 1.0.2: a page busy starting (two long ticks carrying a loud moment each), then regular ticks: not noisy
        LevelWatch w;
        w.measureRoom();
        w.add (db (-25.0f), 0.25);
        w.add (db (-28.0f), 0.25);
        CHECK (! w.roomMeasured());
        double t = 0;
        feed (w, 1.6, -60.0f, -60.0f, t);
        CHECK (w.roomMeasured());
        CHECK (std::abs (w.roomDb() + 60.0f) < 0.5f);
    }
    {   // 0.29.0: the first 0.1 s is skipped (a device's opening thump), and a click in the 0.3 s doesn't count
        LevelWatch w; double t = 0;
        w.measureRoom();
        feed (w, 0.1, -6.0f, -6.0f, t);
        feed (w, 0.15, -60.0f, -60.0f, t);
        w.add (db (-10.0f), tick);
        feed (w, 0.2, -60.0f, -60.0f, t);
        CHECK (w.roomMeasured());
        CHECK (std::abs (w.roomDb() + 60.0f) < 0.5f);
    }
    {   // too quiet = too close to the room tone (15 dB over it; the margin is 20 dB): only after 4 s; gone once the voice comes up
        LevelWatch w; double t = 0;
        listen (w, -50.0f, -65.0f, t);
        CHECK (feed (w, 3.0, -50.0f, -65.0f, t) == W::none);
        CHECK (feed (w, 3.0, -50.0f, -65.0f, t) == W::tooQuiet);
        CHECK (feed (w, 0.2, -14.0f, -65.0f, t) == W::none);
        // 0.23.1: the level was fixed, so it doesn't come back in this take even if the voice drops again...
        CHECK (feed (w, 8.0, -50.0f, -65.0f, t) == W::none);
        // ...but a new take starts afresh (with the same room)
        w.startTake(); t = 0;
        CHECK (feed (w, 6.0, -50.0f, -65.0f, t) == W::tooQuiet);
    }
    {   // 0.28.0: 18 dB over the room is too quiet, 26 dB is fine
        LevelWatch w; double t = 0;
        listen (w, -42.0f, -60.0f, t);
        CHECK (feed (w, 8.0, -42.0f, -60.0f, t) == W::tooQuiet);
        LevelWatch f; double tf = 0;
        listen (f, -34.0f, -60.0f, tf);
        CHECK (feed (f, 12.0, -34.0f, -60.0f, tf) == W::none);
    }
    {   // too quiet that only stopped because the speaker paused is not "fixed": it may come back
        LevelWatch w; double t = 0;
        listen (w, -50.0f, -65.0f, t);
        feed (w, 6.0, -50.0f, -65.0f, t);
        CHECK (w.warning() == W::tooQuiet);
        CHECK (feed (w, 4.5, -65.0f, -65.0f, t) == W::none);
        CHECK (feed (w, 4.0, -50.0f, -65.0f, t) == W::tooQuiet);
    }
    {   // pauses gated to digital silence: no room tone to compare with, so a fixed level (-36 dB)
        LevelWatch w; double t = 0;
        listen (w, -40.0f, -120.0f, t);
        CHECK (std::abs (w.quietLineDb() + 36.0f) < 0.01f);
        CHECK (feed (w, 8.0, -40.0f, -120.0f, t) == W::tooQuiet);
        LevelWatch g; double tg = 0;
        listen (g, -14.0f, -120.0f, tg);
        CHECK (feed (g, 8.0, -14.0f, -120.0f, tg) == W::none);
    }
    {   // pauses alone (room tone only, or digital silence) never count as too quiet; nor a dead input's faint hiss
        LevelWatch w; double t = 0;
        listen (w, -62.0f, -62.0f, t);
        CHECK (feed (w, 12.0, -62.0f, -62.0f, t) == W::none);
        LevelWatch z; double tz = 0;
        listen (z, -120.0f, -120.0f, tz);
        CHECK (feed (z, 12.0, -120.0f, -120.0f, tz) == W::none);
        LevelWatch d; double td = 0;
        listen (d, -80.0f, -120.0f, td);
        CHECK (feed (d, 12.0, -80.0f, -120.0f, td) == W::none);
    }
    {   // too quiet goes away when the speaker stops (no sound in the last 4 s)
        LevelWatch w; double t = 0;
        listen (w, -50.0f, -65.0f, t);
        feed (w, 8.0, -50.0f, -65.0f, t);
        CHECK (w.warning() == W::tooQuiet);
        CHECK (feed (w, 4.5, -65.0f, -65.0f, t) == W::none);
    }
    {   // noisy room: the room measured over -31 dB (1.1.3; -37 before): shown for the first 5 s of each take; it wins over too quiet
        LevelWatch w; double t = 0;
        listen (w, -12.0f, -29.0f, t);
        CHECK (feed (w, 2.0, -12.0f, -29.0f, t) == W::noisyRoom);
        CHECK (feed (w, 3.5, -12.0f, -29.0f, t) == W::none);
        w.startTake(); t = 0;
        CHECK (feed (w, 1.0, -12.0f, -29.0f, t) == W::noisyRoom);
        LevelWatch q; double tq = 0;
        listen (q, -22.0f, -28.0f, tq);
        CHECK (feed (q, 4.5, -22.0f, -28.0f, tq) == W::noisyRoom);   // too close to the room too: the room is the cause
        CHECK (feed (q, 6.0, -22.0f, -28.0f, tq) == W::none);
        LevelWatch ok; double tok = 0;
        listen (ok, -12.0f, -46.0f, tok);
        CHECK (feed (ok, 12.0, -12.0f, -46.0f, tok) == W::none);    // -46: not noisy, 34 dB under the voice
        LevelWatch mid; double tm = 0;
        listen (mid, -12.0f, -34.0f, tm);
        CHECK (feed (mid, 12.0, -12.0f, -34.0f, tm) == W::none);    // 1.1.3: a -34 dB room (noisy until 1.1.2) is fine
    }
    {   // clipping: at once, held 3 s after the last clip, then gone; it wins over the others
        LevelWatch w; double t = 0;
        listen (w, -12.0f, -60.0f, t);
        feed (w, 5.0, -12.0f, -60.0f, t);
        CHECK (w.add (1.0f, tick) == W::tooLoud);
        t += tick;
        CHECK (feed (w, 2.5, -12.0f, -60.0f, t) == W::tooLoud);
        CHECK (feed (w, 1.0, -12.0f, -60.0f, t) == W::none);
        CHECK (w.add (db (-0.5f), tick) == W::none);   // loud but not at full scale: no warning
        LevelWatch q; double tq = 0;
        listen (q, -12.0f, -35.0f, tq);
        feed (q, 1.0, -12.0f, -35.0f, tq);
        CHECK (q.add (1.0f, tick) == W::tooLoud);
    }
}

// 0.42.0: Wuv's own WAV / AIFF code and libFLAC - layouts 0.41 (JUCE) didn't write, files built byte by byte, the
// sample conversion, damaged files
static void testFormats (const fs::path& dir)
{
    namespace af = wuv::audiofile;
    fs::create_directories (dir);
    // the conversion: reading and writing are exact inverses on every step; full scale is limited symmetrically
    for (int bits : { 16, 24, 32 })
    {
        const std::int32_t top = (std::int32_t) ((1LL << (bits - 1)) - 1);
        for (std::int32_t v : { 0, 1, -1, 12345, -12345, top, -top })
            CHECK (af::toFixed (af::fromFixed (v, bits), bits) == v || bits == 32);   // (32-bit: float keeps 24 bits)
        CHECK (af::toFixed (1.5f, bits) == top && af::toFixed (-1.0f, bits) == -top && af::toFixed (std::nanf (""), bits) == 0);
    }
    CHECK (af::toFixed (0.5f, 16) == 16384 && af::toFixed (-0.5f, 24) == -4194304);
    // round trips: AIFF 32-bit (0.41 failed to write it), 6 channels in WAV (EXTENSIBLE) and FLAC, an odd byte count
    {
        const Buffer six = sine (6, 4801, 330.0, 44100.0, 0.7f);
        Markers m { Marker { 1, 100, 0, "Ünïcode name" }, Marker { 2, 200, 300, "Region" } };
        CHECK (af::writeAiff (six, 44100.0, dir / "six32.aif", 32, m, {}).empty());
        CHECK (af::writeWav (six, 44100.0, dir / "six24.wav", 24, false, m, {}).empty());
        CHECK (af::writeWav (sine (1, 4801, 330.0, 96000.0, 0.7f), 96000.0, dir / "odd24.wav", 24, false, {}, {}).empty());
        CHECK (af::writeFlac (six, 44100.0, dir / "six24.flac", 24, {}).empty());
        CHECK (! af::writeFlac (sine (9, 100, 330.0, 44100.0, 0.5f), 44100.0, dir / "nine.flac", 24, {}).empty());   // FLAC: 8 at most
        for (const auto* name : { "six32.aif", "six24.wav", "six24.flac" })
        {
            const auto l = loadAudioFile (dir / name);
            CHECK (l.ok() && l.audio.numChannels() == 6 && l.audio.numFrames() == 4801 && l.sampleRate == 44100.0);
            if (! l.ok()) continue;
            float worst = 0;
            for (int c = 0; c < 6; ++c)
                for (int i = 0; i < 4801; ++i) worst = std::max (worst, std::abs (l.audio.sampleAt (c, i) - six.sampleAt (c, i)));
            CHECK (worst < 1.0e-6f);
        }
        const auto a = loadAudioFile (dir / "six32.aif");
        CHECK (a.bitsPerSample == 32 && a.markers.size() == 2 && a.markers[0].name == "Ünïcode name" && a.markers[1].length == 0);
        const auto w = loadAudioFile (dir / "six24.wav");
        CHECK (w.markers.size() == 2 && w.markers[0].name == "Ünïcode name" && w.markers[1].length == 300);
        const auto o = loadAudioFile (dir / "odd24.wav");   // 4801 x 3 bytes: padded to even, still read back exactly
        CHECK (o.ok() && o.audio.numFrames() == 4801 && o.sampleRate == 96000.0);
    }
    // files built byte by byte: 8-bit WAV, 64-bit float WAV, RF64, AIFF-C little-endian, a cut-off WAV
    {
        auto le = [] (std::string& b, std::uint64_t v, int n) { for (int i = 0; i < n; ++i) b += (char) (v >> (8 * i)); };
        auto be = [] (std::string& b, std::uint64_t v, int n) { for (int i = n - 1; i >= 0; --i) b += (char) (v >> (8 * i)); };
        auto wav = [&] (const char* riff, int format, int bits, const std::string& data, std::int64_t declared, bool ds64)
        {
            std::string b = riff;
            le (b, ds64 ? 0xffffffffu : 4 + 24 + 8 + data.size(), 4); b += "WAVE";
            if (ds64) { b += "ds64"; le (b, 28, 4); le (b, 0, 8); le (b, data.size(), 8); le (b, 0, 8); le (b, 0, 4); }
            b += "fmt "; le (b, 16, 4); le (b, (std::uint64_t) format, 2); le (b, 1, 2); le (b, 8000, 4); le (b, 8000 * bits / 8, 4);
            le (b, (std::uint64_t) bits / 8, 2); le (b, (std::uint64_t) bits, 2);
            b += "data"; le (b, ds64 ? 0xffffffffu : (std::uint64_t) declared, 4); b += data;
            return b;
        };
        auto put = [&] (const char* name, const std::string& bytes) { std::ofstream (dir / name, std::ios::binary) << bytes; return dir / name; };
        std::string u8; u8 += (char) 0x80; u8 += (char) 0xc0; u8 += (char) 0x00; u8 += (char) 0xff;
        const auto e8 = loadAudioFile (put ("u8.wav", wav ("RIFF", 1, 8, u8, 4, false)));
        CHECK (e8.ok() && e8.audio.numFrames() == 4 && e8.audio.sampleAt (0, 0) == 0.0f && e8.audio.sampleAt (0, 1) == 0.5f
               && e8.audio.sampleAt (0, 2) == -1.0f && e8.audio.sampleAt (0, 3) == 127.0f / 128.0f);
        std::string f64;
        for (double v : { 0.25, -0.75 }) { std::uint64_t u; std::memcpy (&u, &v, 8); le (f64, u, 8); }
        const auto d64 = loadAudioFile (put ("f64.wav", wav ("RIFF", 3, 64, f64, 16, false)));
        CHECK (d64.ok() && d64.floatingPoint && d64.audio.numFrames() == 2 && d64.audio.sampleAt (0, 1) == -0.75f);
        std::string s16; le (s16, 0x4000, 2); le (s16, 0xc000, 2);
        const auto rf = loadAudioFile (put ("rf64.wav", wav ("RF64", 1, 16, s16, 0, true)));
        CHECK (rf.ok() && rf.audio.numFrames() == 2 && rf.audio.sampleAt (0, 0) == 0.5f && rf.audio.sampleAt (0, 1) == -0.5f);
        const auto cut = loadAudioFile (put ("cut.wav", wav ("RIFF", 1, 16, s16, 4000, false)));   // says 2000 frames, holds 2
        CHECK (cut.ok() && cut.audio.numFrames() == 2);
        // AIFF-C "sowt" (little-endian samples, as macOS writes), 2 frames, 8 kHz
        std::string comm; be (comm, 1, 2); be (comm, 2, 4); be (comm, 16, 2);
        comm += std::string ("\x40\x0b\xfa\x00\x00\x00\x00\x00\x00\x00", 10);   // 8000 as an 80-bit extended float
        comm += "sowt"; comm += std::string ("\x00\x00", 2);
        std::string c = "FORM"; be (c, 4 + 8 + comm.size() + 8 + 8 + 4, 4); c += "AIFC";
        c += "COMM"; be (c, comm.size(), 4); c += comm;
        c += "SSND"; be (c, 12, 4); be (c, 0, 8); le (c, 0x2000, 2); le (c, 0xe000, 2);
        const auto sowt = loadAudioFile (put ("sowt.aifc", c));
        CHECK (sowt.ok() && sowt.sampleRate == 8000.0 && sowt.audio.numFrames() == 2 && sowt.audio.sampleAt (0, 0) == 0.25f
               && sowt.audio.sampleAt (0, 1) == -0.25f && sowt.formatName == "AIFF");
        // not audio at all, and a WAV with no data chunk: clear errors, no crash
        CHECK (! loadAudioFile (put ("junk.wav", "RIFF\x04\x00\x00\x00WAVE")).ok());
        CHECK (! loadAudioFile (put ("text.wav", "hello, not a sound")).ok());
    }
    // the sniffing goes by content: a FLAC named .wav is read as FLAC
    {
        CHECK (af::writeFlac (sine (2, 1000, 440.0, 48000.0, 0.5f), 48000.0, dir / "flac-inside.wav", 16, {}).empty());
        const auto l = loadAudioFile (dir / "flac-inside.wav");
        CHECK (l.ok() && l.formatName == "FLAC" && l.audio.numFrames() == 1000);
    }
    CHECK (text::legalFileName ("  Song: one / two?  ") == "Song one  two" && text::legalFileName (std::string (300, 'x')).size() == 128);
}

// 0.43.0: the core without JUCE - Wuv's own XML (Presets.xml) and the document's change notices
static void testCoreOwnXml (const fs::path& dir)
{
    fs::create_directories (dir);
    // the XML reader: entities, character references, comments, CDATA, self-closing, attributes in single quotes
    {
        std::string why;
        const auto e = xml::parse ("\xef\xbb\xbf<?xml version=\"1.0\"?>\n<!-- c -->\n<A x='1 &amp; 2' y=\"&lt;&#65;&#x42;&gt;&quot;\">"
                                   "<B/><!-- in --><B n=\"\xc3\xa9\"></B>t<![CDATA[<raw>]]></A>\n", &why);
        CHECK (e.has_value() && why.empty());
        if (e)
        {
            CHECK (e->tag == "A" && e->get ("x") == "1 & 2" && e->get ("y") == "<AB>\"" && e->all ("B").size() == 2);
            CHECK (e->all ("B")[1]->get ("n") == "\xc3\xa9" && e->text == "t<raw>" && e->get ("missing", "d") == "d");
        }
        CHECK (! xml::parse ("<A><B></A>", &why).has_value() && ! why.empty());
        CHECK (! xml::parse ("<A x=\"&nope;\"/>").has_value() && ! xml::parse ("").has_value() && ! xml::parse ("<A/><B/>").has_value());
        // what it writes reads back the same, special characters and numbers included
        xml::Element w; w.tag = "R";
        w.set ("s", "a&b<c>\"d'\n\tz"); w.setFloat ("f", 0.1f); w.set ("d", -20.000001); w.setFlag ("on", false);
        w.add ("C").set ("k", "\xe2\x9c\x93");
        const auto back = xml::parse (xml::write (w));
        CHECK (back && back->get ("s") == "a&b<c>\"d'\n\tz" && (float) back->getNumber ("f") == 0.1f && back->get ("f") == "0.1");
        CHECK (back && back->getNumber ("d") == -20.000001 && ! back->getFlag ("on", true) && back->all ("C").at (0)->get ("k") == "\xe2\x9c\x93");
        CHECK (back && back->getNumber ("s", 7.0) == 7.0);   // not a number: the fallback
    }
    // a Presets.xml written as 0.42 wrote it (captured from 0.42's XML writer: Tests/fixtures/Presets-juce-fixture.xml),
    // read now - and the file written now read back by Wuv's own reader
    {
        const auto f = dir / "Presets-042.xml";   // a copy: a save below rewrites it
        fs::copy_file (fixture ("Presets-juce-fixture.xml"), f, fs::copy_options::overwrite_existing);
        const std::vector<std::pair<std::string, float>> values { { "Threshold", -20.5f }, { "Ratio", 0.1f }, { "Tiny", 1.0e-5f } };
        const std::string odd = "Mine & \"yours\" <\xc3\xa9t\xc3\xa9>\nline 2";
        UserPresets up (f);
        const auto list = up.forEffect ("Compressor");
        CHECK (list.size() == 1);
        if (list.size() == 1)
        {
            CHECK (list[0].name == odd && list[0].state == "QUJD+/==" && list[0].values == values);
        }
        const auto chains = up.chains();   // (a copy)
        CHECK (chains.size() == 1);
        if (chains.size() == 1)
        {
            const auto& st = chains[0].steps.at (0);
            CHECK (st.effect == "Limiter" && st.preset == odd && ! st.on && st.values.at (0).second == -1.5f);
        }
        // written now (a save rewrites the whole file): everything is there when read back as plain XML
        up.save ("Gate", Preset { "Quiet", "Yours", { { "Threshold", -60.25f } }, {} });
        const auto j = xml::parse (readFile (f));
        CHECK (j.has_value());
        if (j)
        {
            const xml::Element* comp = nullptr;
            for (const auto* e : j->all ("Effect")) if (e->get ("name") == "Compressor") comp = e;
            const auto presetOf = [] (const xml::Element* e) { return e->all ("Preset").at (0); };
            CHECK (comp != nullptr && presetOf (comp)->get ("name") == odd);
            CHECK (comp != nullptr && (float) presetOf (comp)->children.at (1).getNumber ("value") == 0.1f);
            CHECK (! j->all ("Chain").empty() && ! j->all ("Chain")[0]->all ("Step").at (0)->getFlag ("on", true));
        }
        CHECK (UserPresets (f).forEffect ("Gate").at (0).values.at (0).second == -60.25f);
        CHECK (UserPresets (dir / "none.xml").chains().empty());   // no file: none
        std::ofstream (dir / "bad.xml") << "<WuvPresets><Effect name=\"x\">";
        CHECK (UserPresets (dir / "bad.xml").forEffect ("x").empty());   // damaged: none, no crash
    }
    // the document's change notices (DocView turns them into one redraw on the message thread)
    {
        AudioDocument doc (sine (1, 1000, 100.0, 48000.0, 0.5f), 48000.0);
        int a = 0, b = 0;
        const int ida = doc.watch ([&] { ++a; });
        int idb = 0;
        idb = doc.watch ([&] { ++b; doc.unwatch (idb); });   // one that leaves while being told
        doc.setMarkers ("Add Marker", { Marker { 1, 10, 0, "M" } });
        doc.undo();
        doc.markSaved();
        CHECK (a == 3 && b == 1);
        doc.unwatch (ida);
        doc.redo();
        CHECK (a == 3);
    }
}

int main (int argc, char** argv)
{
    // test output: the folder given, else <build folder>/test-output; never Google Drive (Core/DevPaths.h)
    const fs::path out = devOutputFile (argc > 1 ? std::string (argv[1]) : std::string ("test-output"), {});
    if (! temporaryOutputAllowed (out, "test output")) return 2;
    testEditsAndUndo();
    testOps();
    testLoudness();
    testPeaks();
    testTime();
    testEffects();
    testPitchTime();
    testRestoration();
    testPresets (out / "presets");
    testChains (out / "chains");
    writeReleaseDemo (out / "release");
    testRoomTone();
    testAudioUnits (out / "audiounits");
    testMarkers (out / "markers");
    testAnalysis();
    testM8 (out / "m8");
    testRanges();
    testLevelWatch();
    testSavePresets();
    testEdgeClicks();
    testTwoMics();
    testVoiceTone();
    testBreaths();
    testDeviceNames();
    testLetterKeys();
    testRecordChannels();
    testFiles (out / "files");
    testFormats (out / "formats");
    testCoreOwnXml (out / "core");
    std::cout << checks << " checks, " << failures << " failed" << std::endl;
    return failures == 0 ? 0 : 1;
}
