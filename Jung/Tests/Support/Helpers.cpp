#include "Helpers.h"
#include <SampleCore/Files.h>
#include <cstdlib>

namespace jungtest
{
std::filesystem::path& testLibrary()
{
    static std::filesystem::path folder;
    return folder;
}

void writeTestWav (const std::filesystem::path& file, const std::vector<std::vector<float>>& channels, double rate)
{
    std::error_code ec;
    std::filesystem::create_directories (file.parent_path(), ec);
    std::string error;
    samplecore::writeWav (file, channels, rate, 32, true, error);
}

void createTestLibrary()
{
    auto& lib = testLibrary();
    lib = tempRoot() / "JungTestSamples";
    std::error_code ec;
    std::filesystem::remove_all (lib, ec);
    for (double rate : { 48000.0, 44100.0 })
    {
        std::vector<float> sine ((size_t) (0.5 * rate));
        for (size_t n = 0; n < sine.size(); ++n)
            sine[n] = 0.5f * std::sin (2.0f * 3.14159265358979f * 440.0f * (float) ((double) n / rate));
        writeTestWav (lib / (rate == 48000.0 ? "Test/Sine_48k.wav" : "Test/Sine_44k.wav"), { sine }, rate);
    }
    std::vector<std::vector<float>> clicks (2, std::vector<float> (48000, 0.0f));
    for (int i = 0; i < 16; ++i)
        for (int k = 0; k < 100; ++k)   // 2 ms, longer than the voice's 0.3 ms anti-click ramp
        {
            clicks[0][(size_t) (i * 3000 + k)] = (float) (i + 1) / 20.0f;
            clicks[1][(size_t) (i * 3000 + k)] = -(float) (i + 1) / 20.0f;
        }
    writeTestWav (lib / "Test/Clicks.wav", clicks, 48000.0);
    writeTestWav (lib / "Breaks/Marked.wav", clicks, 48000.0);
    jung::platform::writeText (lib / "library.json",
        R"({ "version": 1, "samples": [ { "file": "Breaks/Marked.wav", "bpm": 170, "bars": 2, "slices": [20000, 0, 1000, 5000] } ] })");
    jung::platform::writeText (lib / "NotAudio.txt", "ignored");
}

void setupSampleVoice (TestJung& p, const std::string& id, int voice)
{
    p.setLayout (false);
    p.setVoice (voice, jung::id::mode, 1.0f);
    p.setVoice (voice, jung::id::drive, 0.0f);
    p.setVoice (voice, jung::id::filterType, 0.0f);   // low-pass wide open: transparent
    p.setVoice (voice, jung::id::cutoff, 20000.0f);
    p.setVoice (voice, jung::id::level, 0.0f);
    p.setVoice (voice, jung::id::pan, 0.0f);
    p.engine.getSamples().setSampleSync (voice, id);
}

double lastSound (const Audio& b, float threshold)
{
    for (int n = b.frames() - 1; n >= 0; --n)
        if (std::abs (b.at (0, n)) > threshold)
            return n / sr;
    return 0.0;
}

std::vector<std::pair<int, float>> impulses (const Audio& b, int ch, int count)
{
    std::vector<std::pair<int, float>> found;
    for (int n = 0; n < b.frames() && (int) found.size() < count; ++n)
        if (std::abs (b.at (ch, n)) > 0.02f && (n == 0 || std::abs (b.at (ch, n - 1)) <= 0.02f))
        {
            float pk = 0.0f;
            for (int k = n; k < std::min (n + 100, b.frames()); ++k)
                pk = std::abs (b.at (ch, k)) > std::abs (pk) ? b.at (ch, k) : pk;
            found.push_back ({ n, pk });
        }
    return found;
}

void setMod (TestJung& p, int voice, int slot, jung::ModSource src, jung::ModDest dst, float amount)
{
    p.set (jung::modParamKey (voice, slot, jung::id::modSource), (float) src);
    p.set (jung::modParamKey (voice, slot, jung::id::modDest), (float) dst);
    p.set (jung::modParamKey (voice, slot, jung::id::modAmount), amount);
}

jung::Pattern sixteenths()
{
    jung::Pattern p;
    for (int i = 0; i < 16; ++i)
        p.steps.push_back ({ i * 0.25, 0, (float) (i + 1) / 16.0f, -1 });
    return p;
}

jung::HostInfo playingAt (double ppq, double bpm, int num, int den, bool reportBar)
{
    jung::HostInfo h;
    h.playing = true;
    h.bpm = bpm;
    h.numerator = num;
    h.denominator = den;
    h.hasPpq = true;
    h.ppq = ppq;
    if (reportBar)
    {
        const double bar = num * 4.0 / den;
        h.hasBarStart = true;
        h.barStartPpq = std::floor (ppq / bar + 1.0e-9) * bar;
    }
    return h;
}

std::unique_ptr<jung::Groove> testGroove (int sliceBase)
{
    auto g = std::make_unique<jung::Groove>();
    g->id = "test";
    g->name = "Test";
    for (int i = 0; i < jung::numPatterns; ++i)
        for (int s = 0; s < 16; ++s)
            g->patterns[(size_t) i].steps.push_back ({ s * 0.25, i % 8, (float) (s + 1) / 16.0f, sliceBase + i });
    return g;
}

std::vector<std::string> patternSteps (const std::vector<Played>& played)
{
    std::vector<std::string> out;
    for (const auto& p : played)
        out.push_back (std::to_string (p.slice % 100 + 1) + "." + std::to_string ((int) std::lround (p.velocity * 16.0f)));
    return out;
}

std::unique_ptr<jung::Groove> factoryGroove (const std::string& id)
{
    std::string error;
    return jung::parseGroove (jung::findFactoryGroove (id)->json, error);
}

jung::VarBar writtenBar (const jung::Pattern& p, int patternBar)
{
    jung::VarBar b;
    const double start = patternBar * p.barLength();
    for (const auto& s : p.steps)
        if (s.pos >= start - 1.0e-9 && s.pos < start + p.barLength() - 1.0e-9)
            b.add ({ (float) (s.pos - start), s.velocity, (int8_t) s.voice, (int8_t) s.layer, (int8_t) s.slice, s.accent });
    return b;
}

bool sameBar (const jung::VarBar& a, const jung::VarBar& b)
{
    if (a.count != b.count)
        return false;
    for (int i = 0; i < a.count; ++i)
    {
        const auto& x = a.hits[(size_t) i];
        const auto& y = b.hits[(size_t) i];
        if (x.pos != y.pos || x.velocity != y.velocity || x.voice != y.voice || x.layer != y.layer || x.slice != y.slice
            || x.accent != y.accent)
            return false;
    }
    return true;
}

int countVoice (const jung::VarBar& b, int voice, float fromPos)
{
    int n = 0;
    for (int i = 0; i < b.count; ++i)
        n += b.hits[(size_t) i].voice == voice && b.hits[(size_t) i].pos >= fromPos - 1.0e-6f ? 1 : 0;
    return n;
}

std::vector<double> hatPositions (const std::vector<jung::JungEngine::TriggerRecord>& log)
{
    std::vector<double> out;
    for (const auto& r : log)
        if (r.voice == 2)
            out.push_back (std::round ((double) r.sample / 24000.0 * 1000.0) / 1000.0);
    return out;
}

bool containsPosition (const std::vector<double>& v, double x)
{
    return std::any_of (v.begin(), v.end(), [x] (double y) { return std::abs (x - y) < 1.0e-3; });
}

int countIn (const std::vector<double>& v, double from, double to)
{
    return (int) std::count_if (v.begin(), v.end(), [&] (double y) { return y >= from - 1.0e-6 && y < to - 1.0e-6; });
}

bool buffersIdentical (const Audio& a, const Audio& b)
{
    if (a.frames() != b.frames())
        return false;
    for (int ch = 0; ch < 2; ++ch)
        for (int n = 0; n < a.frames(); ++n)
            if (a.at (ch, n) != b.at (ch, n))
                return false;
    return true;
}

bool sameSteps (const jung::Groove& a, const jung::Groove& b)
{
    for (int p = 0; p < jung::numPatterns; ++p)
    {
        const auto& x = a.patterns[(size_t) p];
        const auto& y = b.patterns[(size_t) p];
        if (x.bars != y.bars || x.name != y.name || x.steps.size() != y.steps.size())
            return false;
        for (size_t i = 0; i < x.steps.size(); ++i)
        {
            const auto& s = x.steps[i];
            const auto& t = y.steps[i];
            if (x.pressure != y.pressure || x.rollVoices != y.rollVoices || std::abs (s.pos - t.pos) > 1.0e-9 || s.voice != t.voice
                || s.velocity != t.velocity || s.layer != t.layer || s.slice != t.slice || s.accent != t.accent)
                return false;
        }
    }
    return a.id == b.id && a.name == b.name;
}
} // namespace jungtest
