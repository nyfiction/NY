// Audio Units (see AudioUnits.h). The list comes from AudioToolbox's component registry and the bundles' Info.plists
// (nothing is opened); loading, processing, presets, state and the plug-in's own window go through makeasound's
// Hosting library (0.44.0; before, JUCE's AudioPluginInstance).
// Audio Units exist on macOS only: elsewhere (Windows) the catalog is empty and loading one says so.
#include "AudioUnits.h"
#include "Text.h"
#include <MakeASound/Hosting/MakeASoundHosting.h>
#include <MakeASound/Hosting/HostedEditor.h>
#if defined (__APPLE__)
 #include <MakeASound/Hosting/AU/AUFormat.h>
 #include <AudioToolbox/AudioToolbox.h>
 #include <CoreFoundation/CoreFoundation.h>
#endif
#include <algorithm>
#include <cmath>
#include <ctime>
#include <fstream>
#include <iterator>
#include <map>

namespace wuv
{
namespace fs = std::filesystem;
namespace mh = MakeASound::Hosting;

namespace
{
#if defined (__APPLE__)
std::string fourCC (OSType t)
{
    const char c[4] = { (char) ((t >> 24) & 0xff), (char) ((t >> 16) & 0xff), (char) ((t >> 8) & 0xff), (char) (t & 0xff) };
    return std::string (c, 4);
}
OSType toOSType (const std::string& s)
{
    if (s.size() < 4) return 0;
    return ((OSType) (unsigned char) s[0] << 24) | ((OSType) (unsigned char) s[1] << 16) | ((OSType) (unsigned char) s[2] << 8)
         | (OSType) (unsigned char) s[3];
}
std::string cfToString (CFStringRef s)
{
    if (s == nullptr) return {};
    char buf[1024];
    return CFStringGetCString (s, buf, sizeof (buf), kCFStringEncodingUTF8) ? std::string (buf) : std::string();
}
std::string keyOf (OSType type, OSType sub, OSType manu) { return fourCC (type) + "," + fourCC (sub) + "," + fourCC (manu); }
#endif

// "AudioUnit:Effects/aufx,dely,appl" (Wuv's name for it, kept in presets and chains) -> its three codes
std::vector<std::string> codesOf (const std::string& identifier)
{
    const auto slash = identifier.rfind ('/');
    auto parts = text::split (slash == std::string::npos ? identifier : identifier.substr (slash + 1), ',');
    return parts.size() == 3 && parts[0].size() == 4 && parts[1].size() == 4 && parts[2].size() == 4 ? parts : std::vector<std::string>();
}

#if defined (__APPLE__)
// Bundle identifiers, read from the Info.plist of every .component (without loading the code inside)
std::map<std::string, std::string> bundleIds()
{
    std::map<std::string, std::string> map;
    const char* home = std::getenv ("HOME");
    const fs::path dirs[] = { "/Library/Audio/Plug-Ins/Components", fs::path (home != nullptr ? home : "") / "Library/Audio/Plug-Ins/Components" };
    for (const auto& dir : dirs)
    {
        std::error_code ec;
        for (fs::directory_iterator it (dir, ec), end; ! ec && it != end; it.increment (ec))
        {
            if (it->path().extension() != ".component" || ! it->is_directory (ec)) continue;
            const auto& path = it->path().native();
            CFURLRef url = CFURLCreateFromFileSystemRepresentation (nullptr, (const UInt8*) path.c_str(), (CFIndex) path.size(), true);
            if (url == nullptr) continue;
            CFDictionaryRef info = CFBundleCopyInfoDictionaryForURL (url);   // reads the plist only
            CFRelease (url);
            if (info == nullptr) continue;
            const auto id = cfToString ((CFStringRef) CFDictionaryGetValue (info, CFSTR ("CFBundleIdentifier")));
            if (auto comps = (CFArrayRef) CFDictionaryGetValue (info, CFSTR ("AudioComponents")); comps != nullptr && CFGetTypeID (comps) == CFArrayGetTypeID())
                for (CFIndex i = 0; i < CFArrayGetCount (comps); ++i)
                {
                    auto d = (CFDictionaryRef) CFArrayGetValueAtIndex (comps, i);
                    if (d == nullptr || CFGetTypeID (d) != CFDictionaryGetTypeID()) continue;
                    auto str = [&] (CFStringRef k) { auto v = CFDictionaryGetValue (d, k); return v != nullptr && CFGetTypeID (v) == CFStringGetTypeID() ? cfToString ((CFStringRef) v) : std::string(); };
                    const auto t = str (CFSTR ("type")), st = str (CFSTR ("subtype")), m = str (CFSTR ("manufacturer"));
                    if (! t.empty()) map[t + "," + st + "," + m] = id;
                }
            CFRelease (info);
        }
    }
    return map;
}

PluginInfo infoFor (AudioComponent comp, const AudioComponentDescription& d, const std::map<std::string, std::string>& ids)
{
    PluginInfo p;
    p.type = fourCC (d.componentType);
    p.subtype = fourCC (d.componentSubType);
    p.makerCode = fourCC (d.componentManufacturer);
    p.identifier = "AudioUnit:Effects/" + keyOf (d.componentType, d.componentSubType, d.componentManufacturer);
    CFStringRef cfName = nullptr;
    if (AudioComponentCopyName (comp, &cfName) == noErr && cfName != nullptr)
    {
        const auto full = cfToString (cfName);   // "Maker: Plug-in"
        CFRelease (cfName);
        const auto colon = full.find (':');
        p.maker = colon != std::string::npos ? text::trim (full.substr (0, colon)) : std::string();
        p.name = colon != std::string::npos ? text::trim (full.substr (colon + 1)) : text::trim (full);
    }
    UInt32 version = 0;
    if (AudioComponentGetVersion (comp, &version) == noErr)
        p.version = std::to_string ((version >> 16) & 0xffff) + "." + std::to_string ((version >> 8) & 0xff) + "." + std::to_string (version & 0xff);
    const auto it = ids.find (keyOf (d.componentType, d.componentSubType, d.componentManufacturer));
    if (it != ids.end()) p.bundleId = it->second;
    return p;
}
#endif

std::unique_ptr<AudioUnitCatalog>& catalogStore()
{
    static std::unique_ptr<AudioUnitCatalog> c;
    return c;
}
fs::path& crashGuard()
{
    static fs::path f;
    return f;
}

std::string fullName (const PluginInfo& i) { return i.maker.empty() ? i.name : i.maker + " " + i.name; }

// ---------------------------------------------------------------------------------------- the effect
class AudioUnitEffect : public Effect
{
public:
    AudioUnitEffect (MakeASound::OwningPointer<mh::HostedPlugin> p, PluginInfo i)
        : Effect ("AU:" + i.identifier, {}), plugin (std::move (p)), info (std::move (i)) {}
    ~AudioUnitEffect() override { plugin->release(); }

    mh::HostedPlugin& hosted() { return *plugin; }
    std::string displayName() const override { return fullName (info); }

    void prepare (double rate, int channels, int maxBlock) override { setUp (rate, channels, maxBlock, false); }
    void reset() override { plugin->reset(); }

    void process (fx::Buffer& b) override
    {
        if (! plugin->isPrepared()) return;
        const int ch = b.numChannels(), ins = mainIns(), outs = mainOuts();
        for (int pos = 0; pos < b.numFrames(); pos += blockSize)
        {
            const int n = std::min (blockSize, b.numFrames() - pos);
            for (auto& bus : inStore) for (auto& c : bus) std::fill (c.begin(), c.begin() + n, 0.0f);   // (side inputs: silence)
            // into the plug-in's channels: mono into both of a stereo plug-in; stereo into a mono one mixed down
            if (ins > 0)
            {
                auto& main = inStore[0];
                for (int c = 0; c < ins; ++c)
                {
                    if (ch >= ins) std::copy_n (b.readChannel (c) + pos, n, main[(size_t) c].begin());
                    else if (ch == 1) std::copy_n (b.readChannel (0) + pos, n, main[(size_t) c].begin());
                }
                if (ins == 1 && ch > 1)
                {
                    for (int c = 1; c < ch; ++c)
                        for (int i = 0; i < n; ++i) main[0][(size_t) i] += b.readChannel (c)[pos + i];
                    for (int i = 0; i < n; ++i) main[0][(size_t) i] *= 1.0f / (float) ch;
                }
            }
            for (size_t k = 0; k < inStore.size(); ++k) context.inputs[(int) k].referTo (inPointers[k].data(), (int) inPointers[k].size(), n);
            for (size_t k = 0; k < outStore.size(); ++k) context.outputs[(int) k].referTo (outPointers[k].data(), (int) outPointers[k].size(), n);
            context.clearMidi();
            plugin->process (context);
            if (outs > 0)
                for (int c = 0; c < ch; ++c) std::copy_n (outStore[0][(size_t) std::min (c, outs - 1)].begin(), n, b.writeChannel (c) + pos);
        }
    }

    double tailSeconds() const override
    {
        const int t = plugin->tailSamples();
        if (t == MakeASound::Plugin::infiniteTail || t < 0) return 10.0;
        return std::clamp ((double) t / preparedRate, 0.0, 10.0);
    }

    bool renderWhole (const fx::Buffer& in, double rate, fx::Buffer& out, bool withTail) const override
    {
        // offline (the plug-in may take its time); it may be late by its latency: feed that much more and drop it
        auto* self = const_cast<AudioUnitEffect*> (this);
        self->setUp (rate, in.numChannels(), 4096, true);
        self->plugin->reset();
        const std::int64_t n = in.numFrames();
        const int latency = std::max (0, plugin->latencySamples());
        const std::int64_t tail = withTail ? (std::int64_t) std::llround (tailSeconds() * rate) : 0;
        fx::Buffer work (in.numChannels(), (int) (n + latency + tail));
        for (int c = 0; c < in.numChannels(); ++c) work.copyIn (c, 0, in, c, 0, (int) n);
        std::int64_t end = work.numFrames();
        for (std::int64_t pos = 0; pos < work.numFrames(); pos += 4096)
        {
            const int len = (int) std::min<std::int64_t> (4096, work.numFrames() - pos);
            std::vector<float*> rows;
            for (int c = 0; c < work.numChannels(); ++c) rows.push_back (work.writeChannel (c) + pos);
            fx::Buffer view (rows.data(), work.numChannels(), len);
            self->process (view);
            if (pos > n + latency + (std::int64_t) (0.2 * rate))   // in the tail: stop once it has died away
            {
                if (view.peak (0, len) < 1.0e-4f) { end = pos + len; break; }
            }
        }
        const int keep = (int) std::max<std::int64_t> (n, end - latency);
        out.resize (work.numChannels(), keep);
        for (int c = 0; c < work.numChannels(); ++c) out.copyIn (c, 0, work, c, latency, keep);
        return true;
    }

    std::string getState() const override
    {
        return encodeAudioUnitState (plugin->saveState (MakeASound::StateContext::Preset));
    }
    void setState (const std::string& s) override
    {
        if (const auto bytes = decodeAudioUnitState (s); bytes && ! bytes->empty())
            plugin->loadState (*bytes, MakeASound::StateContext::Preset);
    }
    void copyStateFrom (const Effect& other) override { setState (other.getState()); }

private:
    MakeASound::OwningPointer<mh::HostedPlugin> plugin;
    PluginInfo info;
    MakeASound::BusLayout layout;
    MakeASound::ProcessContext context;
    // one store per bus: channels x block samples, and the pointer table the plug-in is handed
    std::vector<std::vector<std::vector<float>>> inStore, outStore;
    std::vector<std::vector<float*>> inPointers, outPointers;
    int blockSize = 512;
    double preparedRate = 48000.0;

    int mainIns() const { return layout.inputs.size() > 0 ? layout.inputs[0].numChannels : 0; }
    int mainOuts() const { return layout.outputs.size() > 0 ? layout.outputs[0].numChannels : 0; }

    void setUp (double rate, int channels, int maxBlock, bool offline)
    {
        plugin->release();
        blockSize = std::max (1, maxBlock);
        preparedRate = rate;
        layout = chooseLayout (std::max (1, channels));
        MakeASound::ProcessSpec spec;
        spec.sampleRate = rate;
        spec.maxBlockSize = blockSize;
        spec.layout = layout;
        spec.isOffline = offline;
        plugin->prepare (spec);
        layout = plugin->getBusLayout();   // what it took
        auto size = [this] (const auto& buses, auto& store, auto& pointers)
        {
            store.assign ((size_t) buses.size(), {});
            pointers.assign ((size_t) buses.size(), {});
            for (int k = 0; k < (int) buses.size(); ++k)
            {
                store[(size_t) k].assign ((size_t) std::max (0, buses[k].numChannels), std::vector<float> ((size_t) blockSize, 0.0f));
                for (auto& c : store[(size_t) k]) pointers[(size_t) k].push_back (c.data());
            }
        };
        size (layout.inputs, inStore, inPointers);
        size (layout.outputs, outStore, outPointers);
        context.prepare (layout);
    }

    // The main buses at the file's channel count: mono for a mono file if the plug-in takes it, else stereo, else
    // mono, else whatever the plug-in has
    MakeASound::BusLayout chooseLayout (int channels) const
    {
        const auto current = plugin->getBusLayout();
        auto with = [&] (int n) -> std::optional<MakeASound::BusLayout>
        {
            auto l = current;
            if (l.inputs.size() == 0 || l.outputs.size() == 0) return std::nullopt;
            l.inputs[0].numChannels = n;
            l.outputs[0].numChannels = n;
            return plugin->acceptsLayout (l) ? std::optional (l) : std::nullopt;
        };
        if (channels == 1) if (auto l = with (1)) return *l;
        if (auto l = with (2)) return *l;
        if (auto l = with (1)) return *l;
        return current;
    }
};

// ---------------------------------------------------------------------------------------- settings as text
constexpr char standardCode[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
constexpr char legacyCode[] = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+";   // (0.43 and earlier)

int indexIn (const char* code, char c)
{
    for (int i = 0; i < 64; ++i)
        if (code[i] == c) return i;
    return -1;
}
} // namespace

std::string encodeAudioUnitState (const std::string& bytes)   // RFC 4648 base64, with = padding
{
    std::string out;
    out.reserve ((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3)
    {
        const std::uint32_t a = (unsigned char) bytes[i];
        const std::uint32_t b = i + 1 < bytes.size() ? (unsigned char) bytes[i + 1] : 0;
        const std::uint32_t c = i + 2 < bytes.size() ? (unsigned char) bytes[i + 2] : 0;
        const std::uint32_t v = (a << 16) | (b << 8) | c;
        out += standardCode[(v >> 18) & 63];
        out += standardCode[(v >> 12) & 63];
        out += i + 1 < bytes.size() ? standardCode[(v >> 6) & 63] : '=';
        out += i + 2 < bytes.size() ? standardCode[v & 63] : '=';
    }
    return out;
}

std::optional<std::string> decodeAudioUnitState (const std::string& textIn)
{
    const auto s = text::trim (textIn);
    if (const auto dot = s.find ('.'); dot != std::string::npos && dot > 0 && text::onlyOf (s.substr (0, dot), "0123456789"))
    {
        // the older form: the byte count, '.', then 6 bits per character, filled from the lowest bit of the first byte up
        const auto count = (std::size_t) std::stoull (s.substr (0, dot));
        if (count > (std::size_t) 64 << 20) return std::nullopt;
        std::string out (count, '\0');
        std::size_t bit = 0;
        for (std::size_t i = dot + 1; i < s.size(); ++i)
        {
            const int v = indexIn (legacyCode, s[i]);
            if (v < 0) continue;   // (the old reader skipped what it didn't know, too)
            for (int k = 0; k < 6; ++k, ++bit)
                if ((v >> k) & 1 && bit / 8 < count) out[bit / 8] = (char) (out[bit / 8] | (1 << (bit % 8)));
        }
        return out;
    }
    std::string out;
    std::uint32_t acc = 0;
    int bits = 0;
    for (const char c : s)
    {
        if (c == '=' || c == '\n' || c == '\r' || c == ' ') continue;
        const int v = indexIn (standardCode, c);
        if (v < 0) return std::nullopt;
        acc = (acc << 6) | (std::uint32_t) v;
        bits += 6;
        if (bits >= 8) { bits -= 8; out += (char) ((acc >> bits) & 0xff); }
    }
    return out;
}

// ---------------------------------------------------------------------------------------- catalog
const AudioUnitCatalog& audioUnitCatalog (bool rescan)
{
    if (catalogStore() == nullptr || rescan)
    {
        auto c = std::make_unique<AudioUnitCatalog>();
#if defined (__APPLE__)
        const auto ids = bundleIds();
        const auto& skip = pluginSkipList();
        for (OSType type : { (OSType) kAudioUnitType_Effect, (OSType) kAudioUnitType_MusicEffect })
        {
            AudioComponentDescription want {};
            want.componentType = type;
            for (AudioComponent comp = AudioComponentFindNext (nullptr, &want); comp != nullptr; comp = AudioComponentFindNext (comp, &want))
            {
                AudioComponentDescription d {};
                if (AudioComponentGetDescription (comp, &d) != noErr) continue;
                auto p = infoFor (comp, d, ids);
                if (const auto* rule = skip.find (p)) { c->skipped.emplace_back (p, *rule); continue; }
                if ((d.componentFlags & kAudioComponentFlag_IsV3AudioUnit) != 0) { ++c->version3Count; continue; }
                c->usable.push_back (std::move (p));
            }
        }
#endif
        std::sort (c->usable.begin(), c->usable.end(), [] (const PluginInfo& a, const PluginInfo& b)
        {
            const auto ma = text::lower (a.maker), mb = text::lower (b.maker);
            return ma != mb ? ma < mb : text::compareNatural (a.name, b.name) < 0;
        });
        catalogStore() = std::move (c);
    }
    return *catalogStore();
}

PluginInfo audioUnitInfo (const std::string& identifier)
{
    const auto codes = codesOf (identifier);
    if (codes.empty()) return {};
#if ! defined (__APPLE__)
    PluginInfo p;   // no Audio Units here: still enough for the skip table's code rules
    p.identifier = identifier; p.type = codes[0]; p.subtype = codes[1]; p.makerCode = codes[2];
    return p;
#else
    AudioComponentDescription want {};
    want.componentType = toOSType (codes[0]);
    want.componentSubType = toOSType (codes[1]);
    want.componentManufacturer = toOSType (codes[2]);
    AudioComponent comp = AudioComponentFindNext (nullptr, &want);
    if (comp == nullptr)
    {
        PluginInfo p;   // not installed: still enough for the skip table's code rules
        p.identifier = identifier; p.type = codes[0]; p.subtype = codes[1]; p.makerCode = codes[2];
        return p;
    }
    AudioComponentDescription d {};
    AudioComponentGetDescription (comp, &d);
    return infoFor (comp, d, bundleIds());
#endif
}

std::unique_ptr<Effect> createAudioUnitEffect (const std::string& identifier, std::string& error)
{
    const auto info = audioUnitInfo (identifier);
    if (const auto* rule = pluginSkipList().find (info))
    {
        error = (! info.name.empty() ? fullName (info) : identifier) + " is in the skip table: " + rule->reason;
        return nullptr;
    }
#if ! defined (__APPLE__)
    error = "Audio Units are a macOS feature: this effect can't be used here (" + identifier + ")";
    return nullptr;
#else
    if (info.name.empty()) { error = "This Audio Unit isn't installed (" + identifier + ")"; return nullptr; }
    std::error_code ec;
    if (! crashGuard().empty()) std::ofstream (crashGuard(), std::ios::trunc) << identifier;

    mh::PluginDescription d;
    d.format = MakeASound::PluginFormat::AU;
    d.classId = info.type + ":" + info.subtype + ":" + info.makerCode;   // makeasound's spelling of the three codes
    d.path = d.classId;
    d.name = info.name;
    d.vendor = info.maker;
    d.version = info.version;
    mh::HostInfo host;
    host.name = "Wuv";
    host.editors = mh::hostedEditors();
    mh::LoadResult loaded;
    try { loaded = mh::AUFormat().load (d, host); }
    catch (...) { loaded.error = "it failed while loading"; }
    if (! crashGuard().empty()) fs::remove (crashGuard(), ec);
    if (loaded.plugin == nullptr)
    {
        error = fullName (info) + " didn't load" + (! loaded.error.empty() ? ": " + loaded.error : std::string());
        return nullptr;
    }
    const auto busLayout = loaded.plugin->getBusLayout();
    if (busLayout.inputs.size() == 0 || busLayout.inputs[0].numChannels == 0)
    {
        error = fullName (info) + " takes no audio in (an instrument or MIDI effect), so it can't process a file";
        return nullptr;
    }
    return std::make_unique<AudioUnitEffect> (std::move (loaded.plugin), info);
#endif
}

void setAudioUnitCrashGuardFile (const fs::path& f) { crashGuard() = f; }

std::string takeCrashedAudioUnit()
{
    const auto f = crashGuard();
    std::error_code ec;
    if (f.empty() || ! fs::is_regular_file (f, ec)) return {};
    std::ifstream in (f);
    const auto id = text::trim (std::string ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char>()));
    in.close();
    fs::remove (f, ec);
    if (id.empty()) return {};
    const auto info = audioUnitInfo (id);
    char date[16];
    const auto now = std::time (nullptr);
    std::strftime (date, sizeof (date), "%Y-%m-%d", std::localtime (&now));
    addUserSkipRule ("plugin", id, (! info.name.empty() ? fullName (info) + ": " : std::string()) + "crashed Wuv while loading (" + date + ")");
    audioUnitCatalog (true);
    return ! info.name.empty() ? fullName (info) : id;
}

mh::HostedPlugin* hostedPluginOf (Effect& e)
{
    auto* au = dynamic_cast<AudioUnitEffect*> (&e);
    return au != nullptr ? &au->hosted() : nullptr;
}

bool isAudioUnitEffect (const Effect& e) { return dynamic_cast<const AudioUnitEffect*> (&e) != nullptr; }
} // namespace wuv
