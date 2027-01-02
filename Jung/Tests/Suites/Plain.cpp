// 1.0.1-1.0.2: Jung's plain code against what JUCE did (ported from the old test file, 1.1.0). Until 1.1.0 these suites
// compared with JUCE directly; JUCE's results for exactly their inputs were frozen into Tests/Fixtures (the old file's
// "Freeze" suite; the inputs: Tests/Fixtures/FreezeInputs.h) and are compared with here.

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../Fixtures/FreezeInputs.h"
#include "../../Source/Content/OfflineDsp.h"
#include "../../Source/Kits.h"
#include "../../Source/Platform/MidiInputs.h"
#include "../../Source/Presets.h"
#include "../../Source/Seq/VariationState.h"
#include "../../Source/StateXml.h"
#include "../../Source/Zip.h"

#include <SampleCore/Json.h>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <tuple>

using namespace jungtest;

namespace
{
namespace fs = std::filesystem;

// 1.5.4: a fixture made with a local preset is in Content/Private (the owner's builds only)
fs::path fixture (const std::string& name)
{
    const auto tests = fs::path (__FILE__).parent_path().parent_path();
    const auto file = tests / "Fixtures" / name;
    return fs::exists (file) ? file : tests.parent_path() / "Content" / "Private" / "Fixtures" / name;
}

std::string fixtureText (const std::string& name)
{
    std::string text;
    jung::platform::readText (fixture (name), text);
    return text;
}

std::vector<uint8_t> fixtureBytes (const std::string& name)
{
    std::vector<uint8_t> bytes;
    jung::platform::readBytes (fixture (name), bytes);
    return bytes;
}

// The file's lines (without "\n"); lines starting with "#" are comments
std::vector<std::string> fixtureLines (const std::string& name)
{
    std::vector<std::string> lines;
    const auto text = fixtureText (name);
    size_t at = 0;
    while (at < text.size())
    {
        auto end = text.find ('\n', at);
        if (end == std::string::npos) end = text.size();
        auto line = text.substr (at, end - at);
        if (line.empty() || line[0] != '#') lines.push_back (std::move (line));
        at = end + 1;
    }
    return lines;
}

std::vector<std::string> fields (const std::string& line)
{
    std::vector<std::string> out;
    size_t at = 0;
    for (;;)
    {
        const auto tab = line.find ('\t', at);
        out.push_back (line.substr (at, tab == std::string::npos ? std::string::npos : tab - at));
        if (tab == std::string::npos) return out;
        at = tab + 1;
    }
}

// "key value" lines of a fixture
std::map<std::string, std::string> fixtureMap (const std::string& name)
{
    std::map<std::string, std::string> m;
    for (const auto& l : fixtureLines (name))
        if (const auto space = l.find (' '); space != std::string::npos)
            m[l.substr (0, space)] = l.substr (space + 1);
    return m;
}

// The parameter fixtures were frozen from JUCE on the owner's Mac. Skewed ranges go through the system maths library
// (float exp / log / pow), which other macOS versions (the GitHub build machines) may round differently in the last bit.
// This canary hashes those functions over a grid; it was recorded on the Mac that froze the fixtures. When it differs,
// a bit-level difference in the conversions is the system's, not Jung's: noted, not failed (ids, names, units, ranges,
// steps, groups, choices, defaults and texts are still compared).
std::string mathsCanary()
{
    freeze::Hash h;
    std::set<float> skews { 0.1f, 0.25f, 0.30103f, 0.5f, 0.7f, 1.5f, 2.0f, 3.0f };
    for (const auto& info : jung::params::table())
        skews.insert (info.range.skew);   // every skew the parameters use
    for (float skew : skews)
        for (int i = 1; i <= 4096; ++i)
        {
            const float p = (float) i / 4096.0f;
            h.f32 (std::pow (p, skew));
            h.f32 (std::exp (std::log (p) / skew));
            h.f32 (std::log (p));
        }
    return h.hex();
}
const char* const frozenMathsCanary = "fde4f2b65ca30c5a";

bool sameBits (float a, float b) { return std::memcmp (&a, &b, sizeof (float)) == 0; }

std::optional<std::vector<uint8_t>> inflatedAttr (const jung::xml::Element& root, const char* child, const char* attr)
{
    const auto* c = root.child (child);
    if (c == nullptr) return std::nullopt;
    const auto packed = jung::xml::unpackedBytes (c->get (attr));
    if (! packed) return std::nullopt;
    return jung::xml::inflate (packed->data(), packed->size(), 64u << 20);
}

int presetOf (const std::string& s) { return s[0] == '#' ? std::stoi (s.substr (1)) : jung::presetIndex (s); }

//==============================================================================
// 1.0.1 (makeasound step 1): Jung's files, text and lists are plain C++ now. These check the plain code against what
// JUCE did before, so menus keep their order and the files Jung writes keep their bytes.
struct PlainCoreSuite final : Suite
{
    PlainCoreSuite() : Suite ("1.0.1: the plain core matches the JUCE behaviour", "R20") {}

    void run() override
    {
        section ("natural order as before");
        {
            // natural_order.txt: every name (the factory names of 1.1.0, the extras, 3000 random ones) sorted by JUCE, with
            // its rank (equal names, equal rank); natural_order_exceptions.txt: pairs JUCE ordered otherwise than by rank (none)
            std::vector<std::string> names;
            std::vector<int> rank;
            for (const auto& l : fixtureLines ("natural_order.txt"))
            {
                const auto tab = l.find ('\t');
                rank.push_back (std::stoi (l.substr (0, tab)));
                names.push_back (l.substr (tab + 1));
            }
            std::map<std::pair<size_t, size_t>, int> exceptions;
            for (const auto& l : fixtureLines ("natural_order_exceptions.txt"))
                if (const auto f = fields (l); f.size() == 3)
                    exceptions[{ std::stoul (f[0]), std::stoul (f[1]) }] = std::stoi (f[2]);
            atLeast ((int) names.size(), 2000, "names in the fixture");
            int mismatches = 0;
            for (size_t i = 0; i < names.size(); ++i)
                for (size_t j = 0; j < names.size(); ++j)
                {
                    const int a = jung::text::compareNatural (names[i], names[j]);
                    const int mine = a < 0 ? -1 : (a > 0 ? 1 : 0);
                    const auto e = exceptions.find ({ i, j });
                    const int juce = e != exceptions.end() ? e->second : (rank[i] < rank[j] ? -1 : (rank[i] > rank[j] ? 1 : 0));
                    if (mine != juce)
                        if (++mismatches <= 12) note ("  differs: \"" + names[i] + "\" vs \"" + names[j] + "\"");
                }
            same (mismatches, 0, "natural order mismatches");
            // the inputs are the same as frozen
            const auto random = freeze::randomNames();
            int missing = 0;
            std::set<std::string> known (names.begin(), names.end());
            for (const auto& r : random) if (known.count (r) == 0) ++missing;
            same (missing, 0, "the random names are the fixture's");
        }

        section ("JSON text as JUCE wrote it (kits, numbers)");
        {
            // json_kits.txt: four factory kits as JUCE wrote them: read and written again, the same text
            const auto text = fixtureText ("json_kits.txt");
            int checked = 0;
            size_t at = 0;
            while ((at = text.find ("== ", at)) != std::string::npos)
            {
                const auto idEnd = text.find ('\n', at);
                const auto id = text.substr (at + 3, idEnd - at - 3);
                auto next = text.find ("\n== ", idEnd);
                const auto body = text.substr (idEnd + 1, (next == std::string::npos ? text.size() - 1 : next) - idEnd - 1);
                const auto v = samplecore::json::parse (body);
                check (v.has_value(), id + " reads");
                if (v) same (samplecore::json::toText (*v, 15), body, id);
                ++checked;
                at = next == std::string::npos ? text.size() : next + 1;
            }
            same (checked, (int) freeze::frozenKits().size(), "kits");
            // every factory kit as captured now: its text reads back to the same text
            TestJung p;
            int kits = 0;
            for (const auto& k : jung::factoryKits())
            {
                p.engine.applyKit (k.id, true);
                const auto t = samplecore::json::toText (p.engine.captureKit(), 15);
                const auto back = samplecore::json::parse (t);
                check (back && samplecore::json::toText (*back, 15) == t, k.id);
                ++kits;
            }
            check (kits > 10);

            // json_numbers.txt: JUCE's text of the first numbers (double, float); hashes.txt: of all 20000 each
            const auto numbers = freeze::jsonNumbers();
            const auto lines = fixtureLines ("json_numbers.txt");
            const auto hashes = fixtureMap ("hashes.txt");
            freeze::Hash hd, hf;
            int bad = 0;
            for (size_t i = 0; i < numbers.size(); ++i)
            {
                const double d = numbers[i];
                const float f = (float) d;
                const auto td = samplecore::json::toText (samplecore::json::Value (d), 15);
                const auto tf = samplecore::json::toText (samplecore::json::Value (f), 15);
                hd.text (td);
                hf.text (tf);
                if (i < lines.size() && td + "\t" + tf != lines[i] && ++bad <= 10)
                    note ("  " + td + " / " + tf + " vs " + lines[i]);
            }
            same ((int) lines.size(), freeze::jsonNumbersShown, "numbers shown");
            same (bad, 0, "numbers as JUCE wrote them");
            same (hd.hex(), hashes.count ("json.double") ? hashes.at ("json.double") : std::string(), "all 20000 doubles");
            same (hf.hex(), hashes.count ("json.float") ? hashes.at ("json.float") : std::string(), "all 20000 floats");
        }

        section ("note names, legal file names, whole words");
        {
            int notes = 0;
            for (const auto& l : fixtureLines ("note_names.txt"))
            {
                const auto f = fields (l);
                same (jung::text::noteName (std::stoi (f[0]), std::stoi (f[1])), f[2], l);
                ++notes;
            }
            same (notes, 256);
            int names = 0;
            for (const auto& l : fixtureLines ("legal_file_names.txt"))
            {
                const auto f = fields (l);
                same (jung::text::legalFileName (f[0]), f[1], f[0]);
                ++names;
            }
            same (names, (int) freeze::legalNameInputs().size());
            int words = 0;
            for (const auto& l : fixtureLines ("whole_words.txt"))
            {
                const auto f = fields (l);
                check (jung::text::containsWord (f[0], f[1]) == (f[2] == "1"), f[0] + " / " + f[1]);
                ++words;
            }
            same (words, 30);
        }

        section ("bundles: zip written by JUCE read here, and the other way");
        {
            const auto audio = freeze::zipAudio();
            const std::string text = freeze::zipManifest();
            jung::zip::Reader r;
            check (r.open (fixture ("zip_juce.jung")));
            const auto m = r.read ("manifest.json");
            const auto a = r.read ("samples/Bass/a.wav");
            check (m && std::string (m->begin(), m->end()) == text, "the deflated manifest");
            check (a && *a == audio, "the stored audio");

            // Jung's archive: the bytes of the one JUCE read (hashes.txt "zip.plain", the entries' times zeroed)
            const auto tmp = tempFolder ("JungZipCheck");
            std::vector<jung::zip::Entry> entries (2);
            entries[0].name = "samples/Bass/a.wav";
            entries[0].data = audio;
            entries[1].name = "manifest.json";
            entries[1].data.assign (text.begin(), text.end());
            entries[1].compress = true;
            check (jung::zip::write (tmp / "plain.jung", entries));
            std::vector<uint8_t> written;
            jung::platform::readBytes (tmp / "plain.jung", written);
            const auto zeroed = freeze::zipWithoutTimes (written);
            freeze::Hash h;
            h.bytes (zeroed.data(), zeroed.size());
            same (h.hex(), fixtureMap ("hashes.txt")["zip.plain"], "the archive JUCE read, byte for byte");
            jung::zip::Reader back;
            check (back.open (tmp / "plain.jung"));
            same ((int) back.names().size(), 2);
            const auto bm = back.read ("manifest.json");
            const auto ba = back.read ("samples/Bass/a.wav");
            check (bm && std::string (bm->begin(), bm->end()) == text, "the manifest reads back");
            check (ba && *ba == audio, "the audio reads back");
            fs::remove_all (tmp);
        }
    }
};

//==============================================================================
// 1.0.2 (the makeasound plan, step 2): the engine split out of the JUCE processor. These compare the plain code with
// JUCE's, value for value and byte for byte: the parameter table with JUCE's parameter objects, and the song's reader
// and writer with the code 1.0.1 used (its songs frozen in Tests/Fixtures).
struct EngineSplitSuite final : Suite
{
    EngineSplitSuite() : Suite ("Engine split: plain parameters and state vs JUCE", "R21") {}

    // Exact on a system whose maths library rounds as the Mac's did when the results were frozen (the canary); elsewhere
    // (Windows, 1.3.0) a parameter's conversions may land a last bit apart: noted, and the checks "within 0.00001" below
    // still fail on anything more.
    bool sameMaths = true;
    void exactUnlessMaths (int count, const std::string& what = {})
    {
        if (sameMaths)
            same (count, 0, what);
        else if (count != 0)
            note ("  (this system's maths: " + std::to_string (count) + " last-bit difference(s)" + (what.empty() ? "" : ": " + what) + ")");
    }

    void run() override
    {
        // 1.8.0: the VELOCITY knobs came after JUCE: the frozen facts are compared with the parameters that existed then
        std::vector<jung::params::Info> table;
        std::vector<int> storeIndex;
        for (size_t i = 0; i < jung::params::table().size(); ++i)
            if (const auto& info = jung::params::table()[i]; info.id.find ("_push") == std::string::npos && ! info.id.starts_with ("press_") && info.id != "var_fills" && ! jung::id::isNotesChoice (info.id) && ! jung::id::jungbass::isOne (info.id))
            {
                table.push_back (info);
                storeIndex.push_back ((int) i);
            }
        same ((int) (jung::params::table().size() - table.size()), 27, "parameters since: VELOCITY of the 8 voices and the bass, MASTER VELOCITY and its wheel, what aftertouch adds, FILLS, NOTES mode, JungBass's");
        // parameters.tsv: JUCE's facts per parameter, and hashes of its arithmetic for the inputs of FreezeInputs.h
        std::vector<std::vector<std::string>> rows;
        for (const auto& l : fixtureLines ("parameters.tsv"))
            rows.push_back (fields (l));

        sameMaths = mathsCanary() == frozenMathsCanary;
        section ("The parameter table is JUCE's parameters, one for one");
        {
            same ((int) table.size(), (int) rows.size(), "count");
            int mismatches = 0, mathsDiffers = 0;
            note ("  maths canary " + mathsCanary() + (sameMaths ? " (as when frozen)" : " (this system's maths library rounds differently)"));
            freeze::Sequence conv (freeze::conversionSeed);
            for (size_t i = 0; i < rows.size() && i < table.size(); ++i)
            {
                const auto& f = rows[i];
                const auto& info = table[i];
                auto bad = [&] (const std::string& what)
                {
                    if (++mismatches < 20)
                        note ("  " + info.id + ": " + what);
                };
                if (f.size() < 17) { bad ("fixture line"); continue; }
                if (f[1] != info.id) bad ("id " + f[1]);
                if (f[2] + (info.id.ends_with ("velSens") || info.id == jung::id::bass::velSens ? " Range" : "") != info.name) bad ("name " + f[2]);
                if (f[3] != info.unit) bad ("unit " + f[3]);
                if (std::stoi (f[4]) != info.versionHint) bad ("version hint");
                if (f[5] != freeze::bitsHex (info.defaultNormalised())) bad ("default");
                if (std::stoll (f[6]) != (info.numSteps() > 0 ? info.numSteps() : 0x7fffffff)) bad ("steps " + f[6]);
                if ((f[7] == "1") != (info.kind == jung::params::Kind::choice || info.kind == jung::params::Kind::toggle)) bad ("discrete");
                if ((f[8] == "1") != (info.kind == jung::params::Kind::toggle)) bad ("boolean");
                if (info.kind == jung::params::Kind::choice && f[9] != jung::text::join (info.choices, "|")) bad ("choices");
                if (f[10] != info.groupId || f[11] != info.groupName) bad ("group " + f[10]);
                // the arithmetic, both ways, bit for bit; the text
                const auto in = freeze::conversionInputs (conv);
                freeze::Hash from, to, txt;
                const float span = info.range.end - info.range.start;
                for (int k = 0; k < freeze::conversionsPerParameter; ++k)
                {
                    const float n = in.n[(size_t) k];
                    from.f32 (info.fromNormalised (n));
                    to.f32 (info.toNormalised (info.range.start + span * in.x01[(size_t) k]));
                    if (k % 4 == 0) txt.text (info.textFor (info.fromNormalised (n)));
                }
                if (from.hex() != f[12]) (sameMaths ? bad ("from 0..1") : (void) ++mathsDiffers);
                if (to.hex() != f[13]) (sameMaths ? bad ("to 0..1") : (void) ++mathsDiffers);
                if (txt.hex() != f[14]) bad ("text");
            }
            exactUnlessMaths (mismatches, "mismatches");
            if (mathsDiffers > 0)
                note ("  " + std::to_string (mathsDiffers) + " conversion(s) differ in the last bits: this system's maths library, not compared");
            note ("  " + std::to_string (table.size()) + " parameters compared");
        }

        section ("The plain store keeps values as JUCE's parameters do");
        {
            jung::ParamStore store;
            freeze::Sequence values (freeze::storeSeed);
            int mismatches = 0;
            // store_differences.txt: the values where JUCE's parameter differed from the plain store while freezing (JUCE's
            // three values). Known: v5_cutoff after -0.046 held a real value of 20.0000019 in JUCE, 20 here (the plain
            // store's 0..1 value and real() are JUCE's). Those values must still differ by at most 1e-6 relative.
            std::map<std::pair<int, int>, std::vector<std::string>> differences;
            for (const auto& l : fixtureLines ("store_differences.txt"))
                if (const auto f = fields (l); f.size() == 5)
                    differences[{ std::stoi (f[0]), std::stoi (f[1]) }] = { f[2], f[3], f[4] };
            note ("  " + std::to_string (differences.size()) + " known difference(s)");
            auto close = [] (const std::string& bits, float mine)
            {
                const uint32_t u = (uint32_t) std::stoul (bits, nullptr, 16);
                float theirs;
                std::memcpy (&theirs, &u, 4);
                return std::abs (theirs - mine) <= 1.0e-6f * std::max (1.0f, std::abs (mine));
            };
            for (size_t i = 0; i < rows.size() && i < table.size(); ++i)
            {
                if (rows[i].size() < 17) continue;
                if (freeze::bitsHex (store.normalised (storeIndex[i])) != rows[i][15] && ++mismatches < 10)
                    note ("  default of " + table[i].id);
                freeze::Hash h;
                for (int k = 0; k < freeze::storeValuesPerParameter; ++k)
                {
                    const float n = freeze::storeValue (values);
                    store.setNormalised (storeIndex[i], n);
                    const float v[3] { store.normalised (storeIndex[i]), store.realValue (storeIndex[i])->load(), store.real (storeIndex[i]) };
                    if (const auto d = differences.find ({ (int) i, k }); d != differences.end())
                    {
                        // JUCE's values go into the hash; the plain ones must be next to them
                        for (int j = 0; j < 3; ++j)
                        {
                            check (close (d->second[(size_t) j], v[j]), table[i].id + ": near JUCE's value");
                            const uint32_t u = (uint32_t) std::stoul (d->second[(size_t) j], nullptr, 16);
                            float theirs;
                            std::memcpy (&theirs, &u, 4);
                            h.f32 (theirs);
                        }
                        continue;
                    }
                    for (float x : v) h.f32 (x);
                }
                if (h.hex() != rows[i][16] && ++mismatches < 10)
                    note ("  " + table[i].id);
            }
            exactUnlessMaths (mismatches);
        }

        section ("Numbers, packed bytes and XML as JUCE writes them");
        {
            const auto hashes = fixtureMap ("hashes.txt");
            // xml_numbers.txt: the fixed numbers, then the first random ones; hashes.txt: all 200000
            const auto lines = fixtureLines ("xml_numbers.txt");
            const auto& fixed = freeze::fixedXmlNumbers();
            int bad = 0;
            for (size_t i = 0; i < fixed.size(); ++i)
                if (i >= lines.size() || jung::xml::numberText (fixed[i]) != lines[i])
                    if (++bad < 10) note ("  " + jung::xml::numberText (fixed[i]) + " vs " + (i < lines.size() ? lines[i] : std::string()));
            freeze::Hash h;
            const auto numbers = freeze::xmlNumbers();
            for (size_t k = 0; k < numbers.size(); ++k)
            {
                const auto t = jung::xml::numberText (numbers[k]);
                h.text (t);
                const size_t line = fixed.size() + k;
                if ((int) k < freeze::xmlNumbersShown && (line >= lines.size() || t != lines[line]) && ++bad < 10)
                    note ("  " + t + " vs " + (line < lines.size() ? lines[line] : std::string()));
            }
            same (bad, 0, "numbers");
            same (h.hex(), hashes.count ("xml.numbers") ? hashes.at ("xml.numbers") : std::string(), "all 200000 numbers");

            int packBad = 0;
            const auto packedLines = fixtureLines ("packed_text.txt");
            freeze::Hash ph;
            const auto blocks = freeze::packedBlocks();
            for (size_t k = 0; k < blocks.size(); ++k)
            {
                const auto mine = jung::xml::packedText (blocks[k]);
                ph.text (mine);
                if ((int) k < freeze::packedShown && (k >= packedLines.size() || mine != packedLines[k])) ++packBad;
                const auto back = jung::xml::unpackedBytes (mine);
                if (! back || *back != blocks[k]) ++packBad;
            }
            same (packBad, 0, "packed bytes");
            same (ph.hex(), hashes.count ("packed.text") ? hashes.at ("packed.text") : std::string(), "all 3000 blocks");

            // xml_trees.bin: random trees with awkward text, JUCE's pretty-printed text and JUCE's blob for each. Jung
            // reads the pretty text (line breaks, indentation, wrapped attributes) and writes JUCE's blob; and reads
            // JUCE's blob and writes the same bytes again.
            const auto file = fixtureBytes ("xml_trees.bin");
            size_t at = 0;
            auto record = [&] (char kind) -> std::optional<std::string>
            {
                if (at + 2 > file.size() || file[at] != (uint8_t) kind) return std::nullopt;
                size_t nl = at;
                while (nl < file.size() && file[nl] != '\n') ++nl;
                const size_t len = std::stoul (std::string (file.begin() + (long) at + 2, file.begin() + (long) nl));
                if (nl + 1 + len > file.size()) return std::nullopt;
                std::string s (file.begin() + (long) nl + 1, file.begin() + (long) (nl + 1 + len));
                at = nl + 1 + len + 1;
                return s;
            };
            int xmlBad = 0, trees = 0;
            while (at < file.size())
            {
                const auto pretty = record ('P');
                const auto blob = record ('B');
                if (! pretty || ! blob) { ++xmlBad; break; }
                ++trees;
                const std::vector<uint8_t> theirs (blob->begin(), blob->end());
                const auto parsed = jung::xml::parse (*pretty);
                if (! parsed || jung::xml::toBinary (*parsed) != theirs)
                {
                    if (++xmlBad < 5 && parsed)
                    {
                        const auto mine = jung::xml::toBinary (*parsed);
                        note ("  xml differs: " + std::string (mine.begin() + 8, mine.begin() + (long) std::min<size_t> (mine.size(), 208)));
                    }
                    continue;
                }
                const auto read = jung::xml::fromBinary (theirs.data(), theirs.size());
                if (! read || jung::xml::toBinary (*read) != theirs)
                    ++xmlBad;
            }
            same (trees, freeze::xmlTrees, "trees");
            same (xmlBad, 0, "xml");
        }

        section ("A song is saved as 1.0.1 (JUCE) saved it");
        {
            int checked = 0, compressedSame = 0, compressed = 0;
            for (size_t s = 0; s < freeze::savedSongPresets().size(); ++s)
            {
                // song_save_<s>.bin: the song 1.0.1's JUCE writer saved for this setup
                const auto old = fixtureBytes ("song_save_" + std::to_string (s) + ".bin");
                const auto oldTree = jung::xml::fromBinary (old.data(), old.size());
                check (oldTree.has_value(), "the frozen song reads");
                if (! oldTree) continue;
                // Jung writes 1.0.1's tree to the same bytes
                check (jung::xml::toBinary (*oldTree) == old, "Jung writes JUCE's tree to the same bytes");
                // the compressed parts are zlib streams: Jung's packing of what they hold, against JUCE's zlib
                for (auto [child, attr, level] : { std::tuple { "GROOVE", "jsonGz", 6 }, std::tuple { "VARIATIONS", "data", 9 } })
                {
                    const auto raw = inflatedAttr (*oldTree, child, attr);
                    check (raw.has_value(), std::string (child) + " inflates");
                    if (! raw) continue;
                    ++compressed;
                    if (jung::xml::packedText (jung::xml::deflate (raw->data(), raw->size(), level)) == oldTree->child (child)->get (attr))
                        ++compressedSame;
                }

                // The same setup now: the same song (but its version, its variations' random seed and what they hold)
                TestJung p;
                p.setLayout (true);
                p.engine.selectProgram (presetOf (freeze::savedSongPresets()[s]));
                if (s == 0)   // (Flats Push: 1 dB quieter since 1.10.0)
                    p.set (jung::id::masterVolume, 4.0f);
                if (s == 1)   // (the second frozen song's preset was trimmed 1 dB in 1.3.1: its level when frozen)
                    p.set (jung::id::masterVolume, 0.0f);
                p.set (jung::id::swing, 0.61f);
                p.set (jung::id::bass::cutoff, 1234.5f);
                p.setVoice (3, jung::id::level, -7.3f);
                for (int k = 0; k < jung::JungEngine::numPresetKeys; ++k)
                    p.engine.setPresetForKey (k, k);   // 1.0.1's default key table (1.1.4 has the owner's order)
                p.engine.setPresetForKey (2, 5);
                p.engine.setPresetForKey2 (4, 1);
                // play a little so variations are stored
                p.prepare (sr, 512);
                p.set (jung::id::varAmount, 0.8f);
                Audio buffer (p.outputChannels(), 512);
                for (int b = 0; b < 200; ++b)
                {
                    Midi midi;
                    if (b == 0) midi.noteOn (1, 72, 0.8f, 0);
                    p.process (buffer, midi);
                }
                const auto mine = p.saveState();
                auto newTree = jung::xml::fromBinary (mine.data(), mine.size());
                check (newTree.has_value());
                if (! newTree) continue;
                // 1.5.0: the factory Grooves have 7/8 and 5/8 versions after the ones frozen then; the rest is the same text
                auto plain = [] (const std::optional<std::vector<std::uint8_t>>& b) { return b ? std::string (b->begin(), b->end()) : std::string(); };
                auto frozenGroove = plain (inflatedAttr (*oldTree, "GROOVE", "jsonGz"));
                const auto groove = plain (inflatedAttr (*newTree, "GROOVE", "jsonGz"));
                const std::string tail = "\n  ]\n}\n";
                check (frozenGroove.size() > 1000 && jung::text::endsWith (frozenGroove, tail), "the frozen Groove ends as expected");
                frozenGroove.resize (frozenGroove.size() - std::min (tail.size(), frozenGroove.size()));
                // 1.10.1: rows of snares and toms got varied strengths (g o x X): everything but the strengths is the same
                auto noStrengths = [] (std::string t) { for (auto& c : t) if (c == 'g' || c == 'o' || c == 'x' || c == 'X') c = '#'; return t; };
                // 1.10.3: the four breaks changed places (and the number in "Break 2 - ..."): the same lines in any order
                auto lines = [&] (const std::string& t)
                {
                    std::vector<std::string> out;
                    for (auto l : jung::text::split (noStrengths (t), '\n'))
                    {
                        while (! l.empty() && (l.back() == ',' || l.back() == ' ' || l.back() == '\r')) l.pop_back();
                        if (const auto at = l.find ("Break "); at != std::string::npos && at + 6 < l.size()) l[at + 6] = '#';
                        out.push_back (l);
                    }
                    std::sort (out.begin(), out.end());
                    return out;
                };
                // 1.12.0: two strokes of one drum at once were a mistake: the weaker one is gone ('#' -> '.')
                auto now = lines (groove.substr (0, groove.size() - std::min (tail.size(), groove.size())));
                int missing = 0, lost = 0;
                std::vector<std::string> changed;
                for (const auto& was : lines (frozenGroove))
                    if (auto it = std::find (now.begin(), now.end(), was); it != now.end()) now.erase (it);
                    else changed.push_back (was);
                auto strokes = [] (const std::string& l) { return std::count (l.begin(), l.end(), '#'); };
                std::stable_sort (changed.begin(), changed.end(), [&] (const auto& a, const auto& b) { return strokes (a) < strokes (b); });
                for (const auto& was : changed)   // the lane with the fewest strokes gone, the emptiest lanes first
                {
                    auto it = now.end();
                    for (auto l = now.begin(); l != now.end(); ++l)
                    {
                        bool same = l->size() == was.size();
                        for (size_t c = 0; same && c < l->size(); ++c) same = (*l)[c] == was[c] || (was[c] == '#' && (*l)[c] == '.') || (std::isdigit ((unsigned char) was[c]) && (*l)[c] == '.');
                        if (same && (it == now.end() || strokes (*l) > strokes (*it))) it = l;
                    }
                    if (it == now.end()) { ++missing; note ("    not found: " + was); continue; }
                    ++lost;
                    now.erase (it);
                }
                same (missing, 0, "GROOVE holds the same (" + std::to_string (lost) + " lanes with a doubled stroke less)");
                auto stored = [] (const std::optional<std::vector<uint8_t>>& raw)
                {
                    return raw && raw->size() >= 9 ? (int) ((*raw)[5] | ((*raw)[6] << 8) | ((*raw)[7] << 16) | ((*raw)[8] << 24)) : -1;
                };
                same (stored (inflatedAttr (*newTree, "VARIATIONS", "data")), stored (inflatedAttr (*oldTree, "VARIATIONS", "data")), "stored bars");
                auto blank = [] (jung::xml::Element& t)
                {
                    t.set ("savedBy", "");
                    if (auto* v = t.child ("VARIATIONS")) { v->set ("seed", ""); v->set ("data", ""); }
                    if (auto* g = t.child ("GROOVE")) g->set ("jsonGz", "");
                    if (auto* keys = t.child ("PRESETKEYS2"))   // 1.6.0: the preset keyboard's default list follows the menu (+ Tin Apple)
                        keys->children.clear();
                    if (! JUNG_LOCAL_PRESETS)   // 1.5.4: the frozen songs' key tables name the two local presets and count them
                    {
                        t.set ("preset", "");
                        for (const char* table : { "PRESETKEYS", "PRESETKEYS2" })
                            if (auto* keys = t.child (table)) keys->children.clear();
                    }
                };
                auto a = *oldTree;
                blank (a);
                blank (*newTree);
                for (auto& node : newTree->children)   // 1.8.0: the VELOCITY knobs came later
                    for (auto& c : node.children)
                        std::erase_if (c.children, [] (const auto& e) { return e.tag == "PARAM" && (e.get ("id").find ("_push") != std::string::npos || e.get ("id").starts_with ("press_") || jung::id::isNotesChoice (e.get ("id")) || jung::id::jungbass::isOne (e.get ("id")) || e.get ("id") == "var_fills"); });
                for (auto* tree : { &a, &*newTree })   // 1.10.2: the kits' hi-hats answer velocity with settings of their own
                    for (auto& node : tree->children)
                    {
                            auto hatSetting = [] (const auto& e)
                            {
                                const auto id = e.get ("id");
                                if (e.tag != "PARAM" || ! (id.starts_with ("v3_") || id.starts_with ("v4_") || id.starts_with ("v7_"))) return false;
                                const auto what = id.substr (3);
                                return what.starts_with ("m1") || what.starts_with ("m2") || what.starts_with ("m3") || what == "velSens"
                                       || what == "sLpCut" || what == "sHold" || what == "sDecay";
                            };
                            std::erase_if (node.children, hatSetting);
                            for (auto& c : node.children) std::erase_if (c.children, hatSetting);
                    }
                const auto ta = jung::text::replaced (jung::text::replaced (jung::xml::write (a), "Spector Funk", "Specta Funk"), "Amen Jungle (", "Amino Jungle ("), tb = jung::xml::write (*newTree);
                if (sameMaths)
                    check (ta == tb, "the rest as 1.0.1 wrote it");
                else if (ta != tb)
                    note ("  (this system's maths: some numbers in the song are written a last bit apart)");
                if (ta != tb)
                {
                    size_t i = 0;
                    while (i < ta.size() && i < tb.size() && ta[i] == tb[i]) ++i;
                    const size_t from = i > 40 ? i - 40 : 0;
                    note ("  first difference: " + ta.substr (from, 120) + "\n  vs " + tb.substr (from, 120));
                }
                ++checked;
            }
            note ("  " + std::to_string (checked) + " songs; compressed parts identical to JUCE's zlib: " + std::to_string (compressedSame)
                  + " of " + std::to_string (compressed));
        }

        section ("A song saved by 1.0.1 (JUCE) loads as it did");
        {
            for (size_t s = 0; s < freeze::loadedSongPresets().size(); ++s)
            {
                // song_load_<s>.bin: as 1.0.1 wrote it; .txt: the saving processor's parameters (0..1 bits) and samples
                const auto old = fixtureBytes ("song_load_" + std::to_string (s) + ".bin");
                const auto facts = fixtureLines ("song_load_" + std::to_string (s) + ".txt");
                TestJung b;
                b.loadState (old);
                int differ = 0, line = 0, far = 0;
                for (size_t i = 0; i < table.size() && i < facts.size(); ++i, ++line)
                    if (freeze::bitsHex (b.params.normalised (storeIndex[i])) != facts[i])
                    {
                        ++differ;
                        const uint32_t u = (uint32_t) std::stoul (facts[i], nullptr, 16);
                        float theirs;
                        std::memcpy (&theirs, &u, 4);
                        if (std::abs (theirs - b.params.normalised (storeIndex[i])) > 1.0e-5f) ++far;
                    }
                exactUnlessMaths (differ, "every parameter");
                same (far, 0, "every parameter within 0.00001 (of 0..1)");
                same (line, (int) table.size(), "parameters in the fixture");
                const auto oldTree = jung::xml::fromBinary (old.data(), old.size());
                const auto groove = oldTree ? inflatedAttr (*oldTree, "GROOVE", "jsonGz") : std::nullopt;
                // 1.7.2: the jungle Groove's names were renamed (Amen -> Amino); its copy loads under the new names
                auto frozenGroove = groove ? std::string (groove->begin(), groove->end()) : std::string();
                if (oldTree && oldTree->child ("GROOVE") && oldTree->child ("GROOVE")->get ("id") == "jungle")
                    frozenGroove = jung::text::replaced (jung::text::replaced (frozenGroove, "\"Jungle (Amen-style)\"", "\"Amino Jungle\""), "Amen", "Amino");
                check (groove && b.engine.getGrooves().getJson() == frozenGroove, "the Groove");
                for (int v = 0; v <= jung::numVoices; ++v)
                {
                    const size_t at = table.size() + (size_t) v;
                    const auto f = at < facts.size() ? fields (facts[at]) : std::vector<std::string>();
                    check (f.size() == 2 && b.engine.getSamples().getSampleId (v) == f[1], "sample " + std::to_string (v));
                }
                check (b.engine.getLoadReport().empty(), b.engine.getLoadReport());
                // and Jung's own song of it loads to the same (1.0.1's other half: its own blob, read back)
                TestJung c;
                c.loadState (b.saveState());
                same (b.engine.variationCounts()[0] + b.engine.variationCounts()[4], c.engine.variationCounts()[0] + c.engine.variationCounts()[4], "variations");
                int differC = 0, farC = 0;
                for (size_t i = 0; i < table.size(); ++i)
                    if (! sameBits (c.params.normalised (storeIndex[i]), b.params.normalised (storeIndex[i])))
                    {
                        ++differC;
                        if (std::abs (c.params.normalised (storeIndex[i]) - b.params.normalised (storeIndex[i])) > 1.0e-5f) ++farC;
                    }
                exactUnlessMaths (differC, "every parameter, through Jung's own song");
                same (farC, 0, "every parameter through Jung's own song within 0.00001");
            }
        }

        section ("The MIDI inputs are named as JUCE named them");
        {
            // (JUCE's list of the inputs connected now can't be frozen: only that every input has a name)
            const auto mine = jung::MidiInputWatcher::deviceNames();
            for (const auto& name : mine)
            {
                check (! name.empty(), "a named input");
                note ("  input: " + name);
            }
        }
    }
};

//==============================================================================
// 1.0.2: the factory library's offline tools (Content/OfflineDsp.h) against the JUCE classes the files were made with
// (their results frozen in offline.txt).
struct OfflineDspSuite final : Suite
{
    OfflineDspSuite() : Suite ("Offline tools vs JUCE (factory library)", "R21") {}

    static std::string hashOf (const std::vector<float>& v)
    {
        freeze::Hash h;
        h.bytes (v.data(), v.size() * sizeof (float));
        return h.hex();
    }

    // The factory library is made on the Mac (JungTool, the macOS pipeline job), so only there must the offline tools
    // match JUCE's results bit for bit. Elsewhere (Windows, 1.3.0) the maths library and the lack of Apple's vDSP round
    // the last bit differently: noted, not failed.
    void exactOrNote (int bad, const std::string& what = {})
    {
#if defined (__APPLE__)
        same (bad, 0, what);
#else
        if (bad != 0)
            note ("(not the Mac: " + std::to_string (bad) + " results round differently from JUCE's on the Mac" + (what.empty() ? "" : ": " + what) + ")");
#endif
    }

    void run() override
    {
        // offline.txt, in order: "biquad" x 200, the two default-Q filters, "reverb" x 12, "text <hash> <sequence>" x 5,
        // "decibels", "sound" x 50
        std::vector<std::pair<std::string, std::string>> lines;
        for (const auto& l : fixtureLines ("offline.txt"))
            if (const auto space = l.find (' '); space != std::string::npos)
                lines.push_back ({ l.substr (0, space), l.substr (space + 1) });
        size_t next = 0;
        auto expected = [&] (const std::string& key)
        {
            if (next < lines.size() && lines[next].first == key) return lines[next++].second;
            ++next;
            return std::string ("(missing)");
        };

        section ("Biquads");
        {
            int bad = 0;
            for (const auto& c : freeze::biquadCases())
            {
                const float g = jung::offline::gainFromDb (c.gainDb);
                const auto shape = c.which == 0 ? jung::offline::BiquadShape::lowPass (c.rate, c.hz, c.q)
                                 : c.which == 1 ? jung::offline::BiquadShape::highPass (c.rate, c.hz, c.q)
                                 : c.which == 2 ? jung::offline::BiquadShape::peak (c.rate, c.hz, c.q, g)
                                                : jung::offline::BiquadShape::highShelf (c.rate, c.hz, c.q, g);
                jung::offline::Biquad b (shape);
                auto y = c.input;
                b.process (y.data(), 1000);
                b.process (y.data() + 1000, 2000);
                if (hashOf (y) != expected ("biquad")) ++bad;
            }
            exactOrNote (bad);
            // the two-argument forms (Q = 1/sqrt 2)
            jung::offline::Biquad bl (jung::offline::BiquadShape::lowPass (44100.0, 100.0)), bh (jung::offline::BiquadShape::highPass (44100.0, 5000.0));
            auto y = freeze::defaultQInput(), v = y;
            bl.process (y.data(), 2000);
            bh.process (v.data(), 2000);
            const auto lp = expected ("defaultq.lowpass"), hp = expected ("defaultq.highpass");
            exactOrNote ((hashOf (y) == lp && hashOf (v) == hp) ? 0 : 1, "default Q");
        }

        section ("Room reverb");
        {
            int bad = 0;
            for (auto& c : freeze::reverbCases())
            {
                jung::offline::RoomReverb mine ({ c.roomSize, c.damping, c.wet, c.dry, c.width }, 44100.0);
                mine.process (c.left.data(), c.right.data(), 30000);
                freeze::Hash h;
                h.bytes (c.left.data(), c.left.size() * 4);
                h.bytes (c.right.data(), c.right.size() * 4);
                if (h.hex() != expected ("reverb")) ++bad;
            }
            exactOrNote (bad);
        }

        section ("Random sequence, text hash, decibels");
        {
            int bad = 0;
            for (const auto* text : freeze::hashTexts())
            {
                const auto e = expected ("text");
                const auto space = e.find (' ');
                const int theirHash = space != std::string::npos ? std::stoi (e.substr (0, space)) : 0;
                if (jung::offline::textHash (text) != theirHash) ++bad;
                jung::offline::Lcg b (jung::offline::textHash (text));
                freeze::Hash h;
                for (int i = 0; i < freeze::lcgDraws; ++i)
                {
                    const int kind = i % 3;
                    if (kind == 0) h.i64 (b.next());
                    if (kind == 1) h.f64 (b.nextUnit());
                    if (kind == 2) h.f32 (b.nextUnitFloat());
                }
                if (space == std::string::npos || h.hex() != e.substr (space + 1)) ++bad;
            }
            freeze::Hash h;
            for (float db : freeze::decibelInputs()) h.f32 (jung::offline::gainFromDb (db));
            if (h.hex() != expected ("decibels")) ++bad;
            exactOrNote (bad);
        }

        section ("Sound: gain, fades, mixing, peaks as JUCE's buffer");
        {
            int bad = 0;
            for (auto& c : freeze::soundCases())
            {
                jung::offline::Sound b (2, c.n), src (2, c.n);
                for (int ch = 0; ch < 2; ++ch)
                {
                    std::copy (c.a[ch].begin(), c.a[ch].end(), b.write (ch));
                    std::copy (c.src[ch].begin(), c.src[ch].end(), src.write (ch));
                }
                for (int ch = 0; ch < 2; ++ch)
                {
                    b.mix (ch, c.at, src, 1 - ch, 3, c.count, c.g);
                    b.mix (ch, 0, src, ch, 0, c.count);
                    b.fade (ch, c.at, c.count, 0.9f, 0.1f);
                }
                b.gain (c.g);
                freeze::Hash h;
                for (int ch = 0; ch < 2; ++ch)
                {
                    h.bytes (b.read (ch), (size_t) c.n * 4);
                    h.f32 (b.peak (ch, 7, c.n - 9));
                    h.f32 (b.rms (ch, 7, c.n - 9));
                }
                if (h.hex() != expected ("sound")) ++bad;
            }
            exactOrNote (bad);
            same (next, lines.size(), "every frozen result used");
        }
    }
};

PlainCoreSuite plainCoreSuite;
EngineSplitSuite engineSplitSuite;
OfflineDspSuite offlineDspSuite;
} // namespace
