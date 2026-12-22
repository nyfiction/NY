#include "VariationState.h"
#include <chrono>
#include <cstring>
#include <random>

namespace jung
{
namespace
{
    constexpr const char* seedAttr = "seed";
    constexpr const char* generationsAttr = "generations";
    constexpr const char* dataAttr = "data";
    constexpr int formatVersion = 1;

    struct Writer
    {
        std::vector<uint8_t> bytes;
        void u8 (uint8_t v) { bytes.push_back (v); }
        void u32 (uint32_t v) { for (int k = 0; k < 4; ++k) bytes.push_back ((uint8_t) (v >> (8 * k))); }
        void u64 (uint64_t v) { for (int k = 0; k < 8; ++k) bytes.push_back ((uint8_t) (v >> (8 * k))); }
        void f32 (float v) { uint32_t b; std::memcpy (&b, &v, 4); u32 (b); }
    };

    struct Reader
    {
        const std::vector<uint8_t>& bytes;
        size_t at = 0;
        bool exhausted() const { return at >= bytes.size(); }
        // Past the end a read gives zeros (and the reading stops at the next entry).
        uint8_t u8() { return at < bytes.size() ? bytes[at++] : (at++, (uint8_t) 0); }
        uint32_t u32() { uint32_t v = 0; for (int k = 0; k < 4; ++k) v |= (uint32_t) u8() << (8 * k); return v; }
        uint64_t u64() { uint64_t v = 0; for (int k = 0; k < 8; ++k) v |= (uint64_t) u8() << (8 * k); return v; }
        float f32() { const uint32_t b = u32(); float v; std::memcpy (&v, &b, 4); return v; }
    };
}

uint64_t newInstanceSeed()
{
    std::random_device device;
    const uint64_t a = device(), b = device();
    return (a << 32) ^ b ^ (uint64_t) std::chrono::steady_clock::now().time_since_epoch().count();
}

xml::Element variationsToElement (const VariationStore& store)
{
    Writer w;
    for (char c : { 'J', 'V', 'A', 'R' })
        w.u8 ((uint8_t) c);
    w.u8 ((uint8_t) formatVersion);
    const size_t countAt = w.bytes.size();
    w.u32 (0);   // patched below
    uint32_t count = 0;
    store.forEachValid ([&] (int pattern, int64_t key, const VarBar& bar)
    {
        w.u8 ((uint8_t) pattern);
        w.u64 ((uint64_t) key);
        w.u8 ((uint8_t) bar.count);
        for (int i = 0; i < bar.count; ++i)
        {
            const auto& h = bar.hits[(size_t) i];
            w.f32 (h.pos);
            w.f32 (h.velocity);
            w.u8 ((uint8_t) h.voice);
            w.u8 ((uint8_t) h.layer);
            w.u8 ((uint8_t) h.slice);
            w.u8 (h.accent ? 1 : 0);
        }
        ++count;
    });
    for (int k = 0; k < 4; ++k)
        w.bytes[countAt + (size_t) k] = (uint8_t) (count >> (8 * k));

    std::string gens;
    for (int p = 0; p < numPatterns; ++p)
        gens += (p > 0 ? "," : "") + std::to_string (store.generation (p));

    xml::Element t (variationsTag);
    t.set (seedAttr, std::to_string ((int64_t) store.getSeed()));
    t.set (generationsAttr, gens);
    t.set (dataAttr, xml::packedText (xml::deflate (w.bytes.data(), w.bytes.size(), 9)));
    return t;
}

std::unique_ptr<VariationStore> variationsFromElement (const xml::Element* t, std::string& error)
{
    if (t == nullptr || t->tag != variationsTag || ! t->has (seedAttr))
        return std::make_unique<VariationStore> (newInstanceSeed());

    auto store = std::make_unique<VariationStore> ((uint64_t) t->getInt64 (seedAttr, 0));
    {
        const auto gens = t->get (generationsAttr);
        size_t start = 0;
        for (int p = 0; p < numPatterns && start <= gens.size(); ++p)
        {
            auto end = gens.find (',', start);
            if (end == std::string::npos)
                end = gens.size();
            if (end > start || end < gens.size())
                store->setGeneration (p, (uint32_t) xml::leadingInt (std::string_view (gens).substr (start, end - start)));
            if (end >= gens.size())
                break;
            start = end + 1;
        }
    }

    const auto zipped = xml::unpackedBytes (t->get (dataAttr));
    if (! zipped)
    {
        error = "variation data is not base64";
        return store;
    }
    const auto raw = xml::inflate (zipped->data(), zipped->size(), (size_t) 64 * 1024 * 1024).value_or (std::vector<uint8_t>());
    Reader in { raw };

    if (raw.size() < 5 || std::memcmp (raw.data(), "JVAR", 4) != 0 || raw[4] != formatVersion)
    {
        error = "unknown variation data format";
        return store;
    }
    in.at = 5;
    const int count = (int) in.u32();
    for (int e = 0; e < count && ! in.exhausted(); ++e)
    {
        const int pattern = (int) in.u8();
        const int64_t key = (int64_t) in.u64();
        VarBar bar;
        const int hits = (int) in.u8();
        for (int i = 0; i < hits; ++i)
        {
            VarHit h;
            h.pos = in.f32();
            h.velocity = in.f32();
            h.voice = (int8_t) in.u8();
            h.layer = (int8_t) in.u8();
            h.slice = (int8_t) in.u8();
            h.accent = in.u8() != 0;
            if (h.voice >= 0 && h.voice < 8)
                bar.add (h);
        }
        if (pattern < numPatterns && store->find (pattern, key) == nullptr)
            store->insert (pattern, key, bar);
    }
    return store;
}
} // namespace jung
