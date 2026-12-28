// 0.80.0-0.82.0: the user's requests of those releases (ported from the old test file, 1.1.0).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Content/FactoryLibrary.h"
#include "../../Source/Kits.h"
#include "../../Source/Presets.h"
#include "../../Source/Samples/SampleLibrary.h"
#include <SampleCore/Audio.h>
#include <SampleCore/Json.h>

using namespace jungtest;
namespace fs = std::filesystem;

namespace
{
std::string str (const char* s) { return s != nullptr ? std::string (s) : std::string(); }

// 0.80.0: the user's five requests.
struct Release080Suite final : Suite
{
    Release080Suite() : Suite ("0.80.0: Big Apple hats, Halftime break, stripped jungle verses, Meter Maid drive, menu order", "R14") {}

    static float setting (const jung::VoicePreset& v, const char* key)
    {
        for (const auto& [k, value] : v.settings)
            if (std::string (k) == key)
                return value;
        return -999.0f;
    }

    void run() override
    {
        section ("Halftime (Classic Kit) plays the halftime break; the Classic kit itself is unchanged");
        {
            const auto& preset = jung::factoryPresets()[(size_t) jung::presetIndex ("Halftime (Classic Kit)")];
            same (str (preset.kit), std::string ("classic-halftime"));
            const auto* kit = jung::findFactoryKit ("classic-halftime");
            const auto* classic = jung::findFactoryKit ("classic");
            check (kit != nullptr && classic != nullptr);
            if (kit != nullptr && classic != nullptr)
            {
                same (str (kit->voices[7].sample), std::string ("factory:Breaks/Drum Break Halftime 3"));
                same (str (classic->voices[7].sample), std::string ("factory:Breaks/Drum Break Two-Step 3"));
                for (int v = 0; v < 7; ++v)
                    same (str (kit->voices[(size_t) v].sample), str (classic->voices[(size_t) v].sample));
            }
            same (setting (jung::factoryKitBass ("classic-halftime"), "bass_wave"), 2.0f, "the Classic kit's Reese");
        }

        section ("Big Apple's hats 5 dB down; Meter Maid's bass driven at the same loudness");
        {
            const auto* kit = jung::findFactoryKit ("bigapple");
            check (kit != nullptr && setting (kit->voices[2], "level") == -22.0f && setting (kit->voices[3], "level") == -23.0f);
            const auto bass = jung::factoryKitBass ("metermaid");
            same (setting (bass, "bass_drive"), 0.35f);
            same (setting (bass, "bass_level"), -14.5f);   // 0.111.0: -15.6 before the mud cut
        }

        section ("The Jungle Grooves' Verse 4 is stripped (every meter): a ride bell per bar, a 2-chop break pickup, the backbone kept");
        for (const char* id : { "jungle", "classic-jungle" })
            for (const auto& fg : jung::factoryGrooves())
                if (fg.id == id)
                {
                    std::string error;
                    const auto parsed = jung::parseGroove (fg.json, error);
                    check (parsed != nullptr, error);
                    if (parsed == nullptr)
                        continue;
                    const auto& g = *parsed;
                    auto checkVerse = [&] (const jung::Pattern& p, int num)
                    {
                        int ride = 0, brk = 0, kick = 0, snare = 0;
                        for (const auto& st : p.steps)
                            if (st.layer == 0)
                            {
                                ride += st.voice == 6;
                                brk += st.voice == 7;
                                kick += st.voice == 0;
                                snare += st.voice == 1;
                            }
                        const std::string what = std::string (id) + " " + std::to_string (num) + "/4";
                        check (ride <= 2 * (num == 7 ? 2 : 1), what + ": ride " + std::to_string (ride));
                        same (brk, 2, what + ": break");
                        check (kick > 0 && snare > 0, what + ": kick and snare");
                    };
                    checkVerse (g.patterns[3], 4);
                    for (const auto& m : g.otherMeters)
                        checkVerse (m.patterns[3], m.numerator);
                }

        section ("1.10.3: Amino Jungle plays only the break slices its kits' breaks share (they differ in the last two: a snare on beat 4 or an 8th later)");
        {
            std::string error;
            const auto parsed = jung::parseGroove (jung::findFactoryGroove ("jungle")->json, error);
            check (parsed != nullptr, error);
            if (parsed != nullptr)
                for (int set = -1; set < (int) parsed->otherMeters.size(); ++set)
                    for (const auto& p : parsed->patternSet (set))
                        for (const auto& st : p.steps)
                            if (st.voice == 7)
                                check (st.slice < 14, p.name + " " + std::to_string (p.numerator) + "/" + std::to_string (p.denominator) + " at " + jung::text::fixed (st.pos, 2));
        }

        section ("1.10.3: Classic Jungle's break never plays its late snare (its last slice) just after a kit snare");
        {
            std::string error;
            const auto parsed = jung::parseGroove (jung::findFactoryGroove ("classic-jungle")->json, error);
            check (parsed != nullptr, error);
            if (parsed != nullptr)
                for (int set = -1; set < (int) parsed->otherMeters.size(); ++set)
                    for (const auto& p : parsed->patternSet (set))
                        for (const auto& st : p.steps)
                            if (st.voice == 7 && st.slice == 15)
                            {
                                bool before = false, with = false;
                                for (const auto& k : p.steps)
                                    if (k.layer == 0 && k.voice == 1 && k.velocity > 0.7f)
                                    {
                                        const double gap = st.pos - k.pos;
                                        with = with || std::abs (gap) < 0.01;
                                        before = before || (gap > 0.2 && gap < 0.8 && std::floor (st.pos / p.barLength() + 1.0e-6) == std::floor (k.pos / p.barLength() + 1.0e-6));
                                    }
                                check (with || ! before, p.name + " " + std::to_string (p.numerator) + "/" + std::to_string (p.denominator) + " at " + jung::text::fixed (st.pos, 2));
                            }
        }

        section ("1.10.3: Classic Jungle's first two verses and Amino Jungle's second have a snare, a kick and a bass note in every bar, in every meter");
        for (const auto& fg : jung::factoryGrooves())
            if (fg.id == "classic-jungle" || fg.id == "jungle")
            {
                std::string error;
                const auto parsed = jung::parseGroove (fg.json, error);
                check (parsed != nullptr, error);
                if (parsed == nullptr)
                    continue;
                for (int set = -1; set < (int) parsed->otherMeters.size(); ++set)
                    for (int i = fg.id == "jungle" ? 1 : 0; i < 2; ++i)
                    {
                        const auto& p = parsed->patternSet (set)[(size_t) i];
                        const auto what = p.name + " " + std::to_string (p.numerator) + "/" + std::to_string (p.denominator);
                        same (p.bars, 4, what);
                        bool chops = false;
                        for (int bar = 0; bar < p.bars; ++bar)
                        {
                            const double from = bar * p.barLength(), to = from + p.barLength();
                            auto in = [&] (double pos) { return pos > from - 1.0e-6 && pos < to - 1.0e-6; };
                            bool kick = false, snare = false, bass = false;
                            for (const auto& st : p.steps)
                                if (st.layer == 0 && in (st.pos))
                                {
                                    kick = kick || st.voice == 0;
                                    snare = snare || (st.voice == 1 && st.velocity > 0.5f);
                                    chops = chops || st.voice == 7;
                                }
                            for (const auto& b : p.bass)
                                bass = bass || (b.layer == 0 && in (b.pos));
                            check (kick && snare && bass, what + " bar " + std::to_string (bar + 1));
                        }
                        check (chops, what + ": the break is heard");
                    }
            }

        section ("Preset categories: Funk, Fusion, Jungle, Drum & Bass, Electronic D&B, Dubstep, Jungle OG (0.107.0)");
        {
            std::vector<std::string> names;
            for (const auto& g : jung::presetGroups())
                names.push_back (g.name);
            same (jung::text::join (names, ", "), std::string ("Funk, Fusion, Jungle, Drum & Bass, Electronic D&B, Dubstep"));   // 1.7.1: Jungle OG with its pack
        }
    }
};

struct Release081Suite final : Suite
{
    Release081Suite() : Suite ("0.81.0: every preset's break at its Groove's tempo, swinging like the preset; 0.81.1: clean bass lines", "R14") {}

    void run() override
    {
        section ("A sampled break plays at its Groove's tempo and with the preset's swing (no flams against the kit)");
        {
            const auto lib = tempFolder ("JungBreakSwingLibrary");
            std::string log;
            check (jung::writeFactoryLibrary (lib, log, fs::path (JUNG_IMPORTED_DIR)) > 30, log);
            jung::SampleLibrary library (lib, fs::path());
            int checked = 0;
            for (const auto& preset : jung::factoryPresets())
            {
                const auto* kit = jung::findFactoryKit (preset.kit);
                check (kit != nullptr, preset.name);
                if (kit == nullptr || kit->voices[7].sample == nullptr)
                    continue;
                const std::string id (kit->voices[7].sample);
                const float breakSwing = jung::factoryBreakSwing (id);
                if (breakSwing < 0.0f)
                    continue;   // a one-shot (tom, tambourine, cowbell)
                float swing = 0.5f;
                for (const auto& [k, v] : preset.globals)
                    if (std::string (k) == "swing")
                        swing = v;
                double grooveBpm = 0.0;
                for (const auto& fg : jung::factoryGrooves())
                    if (fg.id == str (preset.groove))
                    {
                        std::string e;
                        if (auto g = jung::parseGroove (fg.json, e))
                            grooveBpm = g->bpm;
                    }
                const auto info = library.find (id);
                check (info.has_value(), id);
                if (! info.has_value())
                    continue;
                ++checked;
                const std::string what = std::string (preset.name) + ": " + id;
                check (std::abs (info->bpm - grooveBpm) <= 1.0, what + " at " + shown (info->bpm) + " bpm, Groove " + shown (grooveBpm));
                // within 0.021 = under 4 ms at these tempos (Classic Jungle's '94 break: 52 %, a drummer's looseness)
                check (std::abs (breakSwing - swing) <= 0.021f, what + " swing " + shown (breakSwing) + ", preset " + shown (swing));
            }
            same (checked, JUNG_LOCAL_PRESETS ? 10 : 9);   // 0.100.0: + Pushy II; 0.85.0: + Cool Cat
            std::error_code ec;
            fs::remove_all (lib, ec);
        }

        section ("Bass lines: no two notes on one step (any layer), written notes never overlap, none past the pattern's end");
        for (const auto& fg : jung::factoryGrooves())
        {
            std::string e;
            const auto g = jung::parseGroove (fg.json, e);
            check (g != nullptr, e);
            if (g == nullptr)
                continue;
            std::vector<const std::array<jung::Pattern, 12>*> sets { &g->patterns };
            for (const auto& m : g->otherMeters)
                sets.push_back (&m.patterns);
            for (const auto* set : sets)
                for (int pi = 0; pi < 12; ++pi)
                {
                    const auto& pat = (*set)[(size_t) pi];
                    auto b = pat.bass;
                    std::stable_sort (b.begin(), b.end(), [] (const auto& x, const auto& y) { return x.pos < y.pos; });
                    const std::string what = fg.id + " " + std::to_string (pat.numerator) + "/4 pattern " + std::to_string (pi + 1);
                    const double end = pat.bars * pat.numerator * 4.0 / pat.denominator;
                    for (size_t i = 0; i < b.size(); ++i)
                    {
                        if (i > 0)
                            check (b[i].pos - b[i - 1].pos > 1.0e-6, what + ": two notes at " + jung::text::fixed (b[i].pos, 2));
                        check (b[i].pos + b[i].length <= end + 1.0e-6, what + ": a note past the end at " + jung::text::fixed (b[i].pos, 2));
                        if (b[i].layer == 0)
                            for (size_t j = i + 1; j < b.size(); ++j)
                                if (b[j].layer == 0)
                                {
                                    check (b[i].pos + b[i].length <= b[j].pos + 1.0e-6, what + ": overlapping notes at " + jung::text::fixed (b[i].pos, 2));
                                    break;
                                }
                    }
                }
        }

        section ("Jazzstep and Shuffle Jungle have kits of their own; the shared kits keep their sounds but the break");
        {
            const auto& jazz = jung::factoryPresets()[(size_t) jung::presetIndex ("Jazzstep (Acoustic Kit)")];
            const auto& shuffle = jung::factoryPresets()[(size_t) jung::presetIndex ("Shuffle Jungle")];
            same (str (jazz.kit), std::string ("acoustic-jazzstep"));
            same (str (shuffle.kit), std::string ("jungle94-acoustic-shuffle"));
            const auto* a = jung::findFactoryKit ("acoustic");
            const auto* j = jung::findFactoryKit ("acoustic-jazzstep");
            const auto* c = jung::findFactoryKit ("jungle94-acoustic");
            const auto* s = jung::findFactoryKit ("jungle94-acoustic-shuffle");
            check (a && j && c && s);
            if (a && j && c && s)
            {
                for (int v = 0; v < 7; ++v)
                {
                    same (str (j->voices[(size_t) v].sample), str (a->voices[(size_t) v].sample));
                    same (str (s->voices[(size_t) v].sample), str (c->voices[(size_t) v].sample));
                }
                same (str (j->voices[7].sample), std::string ("factory:Breaks/Drum Break Jazzstep"));
            }
            same (jung::factoryBreakSwing (std::string ("factory:Breaks/Drum Break Jazzstep")), 0.62f);
            same (str (jung::factoryKitBass ("acoustic-jazzstep").sample), str (jung::factoryKitBass ("acoustic").sample));
            check (jung::factoryKitBass ("jungle94-acoustic-shuffle").sample == nullptr);   // the '94 sine sub
        }
    }
};

struct Release082Suite final : Suite
{
    Release082Suite() : Suite ("0.82.0: no slice of a break ends with the start of the next hit", "R14") {}

    void run() override
    {
        section ("Every break's slice ends without the next hit's attack (the hits played early start their slice)");
        const auto lib = tempFolder ("JungSliceEndLibrary");
        std::string log;
        check (jung::writeFactoryLibrary (lib, log, fs::path (JUNG_IMPORTED_DIR)) > 30, log);
        std::string text;
        jung::platform::readText (lib / "library.json", text);
        const auto doc = samplecore::json::parse (text);
        check (doc.has_value(), "library.json");
        if (! doc)
            return;
        int breaks = 0, slices = 0;
        for (const auto& e : doc->get ("samples").items())
        {
            const std::string file = e.get ("file").text();
            const auto& starts = e.get ("slices");
            if (! jung::text::startsWith (file, "Breaks/") || ! starts.isList() || starts.size() < 2)
                continue;
            samplecore::Audio audio;
            std::string error;
            const bool ok = samplecore::loadAudio (lib / file, audio, error);
            check (ok && ! audio.channels.empty(), file + " " + error);
            if (! ok || audio.channels.empty())
                continue;
            const int n = (int) audio.channels[0].size();
            const int numChannels = (int) audio.channels.size();
            // the first difference: an attack is broadband, a kick or room ringing on is not
            std::vector<float> d ((size_t) n, 0.0f);
            for (int i = 1; i < n; ++i)
                for (const auto& ch : audio.channels)
                    d[(size_t) i] += (ch[(size_t) i] - ch[(size_t) i - 1]) / (float) numChannels;
            const int ms = (int) (audio.rate / 1000.0);
            auto rms = [&] (int from, int to)
            {
                double sum = 0.0;
                for (int i = std::max (0, from); i < std::min (n, to); ++i)
                    sum += (double) d[(size_t) i] * d[(size_t) i];
                return std::sqrt (sum / std::max (1, to - from));
            };
            ++breaks;
            for (size_t k = 1; k < starts.size(); ++k)
            {
                const int end = starts.at (k).asInt();
                double before = 0.0;
                for (int j = 3; j <= 8; ++j)
                    before = std::max (before, rms (end - j * ms, end - (j - 1) * ms));
                ++slices;
                check (rms (end - ms, end) <= 2.0 * before, file + ": slice " + std::to_string (k) + " ends with an attack");
            }
        }
        check (breaks >= 20, std::to_string (breaks));
        note (std::to_string (breaks) + " breaks, " + std::to_string (slices) + " slice ends checked");
        std::error_code ec;
        fs::remove_all (lib, ec);
    }
};

Release080Suite release080Suite;
Release081Suite release081Suite;
Release082Suite release082Suite;
} // namespace
