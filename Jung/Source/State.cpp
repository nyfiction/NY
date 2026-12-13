#include "State.h"
#include "SampleNames.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace jung::state
{
namespace
{
    // The first n characters (code points) of UTF-8 text.
    std::string firstChars (std::string_view s, size_t n)
    {
        size_t chars = 0, i = 0;
        for (; i < s.size(); ++i)
            if (((unsigned char) s[i] & 0xc0) != 0x80 && chars++ == n)
                break;
        return std::string (s.substr (0, i));
    }

    size_t charCount (std::string_view s)
    {
        size_t n = 0;
        for (char c : s)
            n += ((unsigned char) c & 0xc0) != 0x80 ? 1 : 0;
        return n;
    }

    std::string trimmed (std::string_view s)
    {
        while (! s.empty() && (unsigned char) s.front() <= ' ') s.remove_prefix (1);
        while (! s.empty() && (unsigned char) s.back() <= ' ') s.remove_suffix (1);
        return std::string (s);
    }
}

std::string packText (const std::string& text)
{
    return xml::packedText (xml::deflate (text.data(), text.size(), 6));   // zlib's usual level: fast, ~10x smaller
}

std::string unpackText (std::string_view packed)
{
    if (packed.empty())
        return {};
    const auto zipped = xml::unpackedBytes (packed);
    if (! zipped)
        return {};
    // A Groove is far smaller; never trust the song.
    const auto text = xml::inflate (zipped->data(), zipped->size(), (size_t) 4 * 1024 * 1024).value_or (std::vector<uint8_t>());
    std::string out (text.begin(), text.end());
    if (const auto zero = out.find ('\0'); zero != std::string::npos)
        out.resize (zero);
    return out;
}

xml::Element build (const ParamPort& params, const Content& content)
{
    xml::Element root (rootTag);
    root.set (versionAttr, schemaVersion);
    root.set (savedByAttr, JUNG_VERSION);
    root.set (presetAttr, content.preset);
    root.set (kitAttr, content.kit);
    root.set (bassKitAttr, content.bassKit);
    root.set (kitBassKitAttr, content.kitBassKit);
    if (! content.presetName.empty())
        root.set (presetNameAttr, content.presetName);
    if (content.outputMode >= 0)
        root.set (outputsAttr, content.outputMode == 1 ? "multi" : "stereo");

    // The parameters, sorted by ID (the order songs have always held them in), each as its real value.
    xml::Element tree (paramsTreeTag);
    std::vector<int> order (params::table().size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = (int) i;
    std::sort (order.begin(), order.end(), [] (int a, int b) { return params::table()[(size_t) a].id < params::table()[(size_t) b].id; });
    for (const int i : order)
    {
        xml::Element p (paramTag);
        p.set ("id", params::table()[(size_t) i].id);
        p.setNumber ("value", (double) params.realValue (i)->load());
        tree.add (std::move (p));
    }
    xml::Element paramsNode (paramsTag);
    paramsNode.add (std::move (tree));
    root.add (std::move (paramsNode));

    xml::Element voices (voicesTag);
    for (int v = 0; v < numVoices; ++v)
    {
        xml::Element voice (voiceTag);
        voice.set (indexAttr, v);
        voice.set (sampleAttr, content.samples[(size_t) v]);
        voices.add (std::move (voice));
    }
    root.add (std::move (voices));

    xml::Element groove (grooveTag);
    groove.set (idAttr, content.grooveId);
    // 0.25.0: a Groove with four meters is 30-56 KB of JSON; compressed it is a few KB.
    groove.set (jsonGzAttr, packText (content.grooveJson));
    root.add (std::move (groove));
    if (content.variations)
        root.add (*content.variations);
    xml::Element bassNode (bassTag);
    bassNode.set (sampleAttr, content.bassSample);
    root.add (std::move (bassNode));
    xml::Element keys (presetKeysTag);
    for (int k = 0; k < numPresetKeys; ++k)
    {
        xml::Element key (keyTag);
        key.set (indexAttr, k);
        key.set (presetAttr, content.presetKeys[(size_t) k]);
        keys.add (std::move (key));
    }
    root.add (std::move (keys));
    return root;
}

std::optional<xml::Element> migrate (const xml::Element& saved, Content& report)
{
    xml::Element tree;
    if (saved.tag == rootTag)
        tree = saved;
    else if (saved.tag == paramsTreeTag)
    {
        // A bare parameter tree (a host or tool that stored only the parameters): wrap it.
        tree = xml::Element (rootTag);
        xml::Element paramsNode (paramsTag);
        paramsNode.add (saved);
        tree.add (std::move (paramsNode));
    }
    else
        return std::nullopt;

    int version = tree.getInt (versionAttr, 0);
    report.loadedVersion = version;
    report.savedBy = tree.get (savedByAttr);

    // v0 -> v1: before versioning, the layout was already v1's.
    if (version < 1)
        version = 1;

    // Future steps go here, e.g.:
    //   if (version < 2) { ...rename or convert...; version = 2; }

    if (version > schemaVersion)
        report.warnings.push_back ("This song was saved by a newer Jung"
                                   + (! report.savedBy.empty() ? " (" + report.savedBy + ")" : std::string())
                                   + ". Settings this version doesn't know were left out.");
    else
        tree.set (versionAttr, version);
    return tree;
}

bool isValidSampleId (std::string_view id)
{
    if (id.rfind ("factory:", 0) != 0 && id.rfind ("user:", 0) != 0)
        return false;
    const auto rest = id.substr (id.find (':') + 1);
    return ! rest.empty() && rest.front() != '/' && rest.front() != '~'
           && rest.find ("..") == std::string_view::npos && rest.find ('\\') == std::string_view::npos
           && rest.find (':') == std::string_view::npos && charCount (rest) < 512;
}

bool restore (const xml::Element& input, ParamPort& params, Content& content)
{
    content = {};
    const auto migrated = migrate (input, content);
    if (! migrated)
        return false;
    const auto& saved = *migrated;

    if (const auto* voices = saved.child (voicesTag))
        for (const auto& voice : voices->children)
            if (voice.tag == voiceTag)
                if (const int v = voice.getInt (indexAttr, -1); v >= 0 && v < numVoices)
                {
                    const auto id = currentSampleId (voice.get (sampleAttr));   // 0.47.0 names
                    if (id.empty() || isValidSampleId (id))
                        content.samples[(size_t) v] = id;
                    else
                        content.warnings.push_back ("Voice " + std::to_string (v + 1) + ": ignored an invalid sample reference.");
                }

    if (const auto* groove = saved.child (grooveTag))
    {
        content.grooveId = groove->get (idAttr);
        content.grooveJson = groove->has (jsonGzAttr) ? unpackText (groove->get (jsonGzAttr))
                                                      : groove->get (jsonAttr);   // before 0.25.0
    }
    if (const auto* variations = saved.child ("VARIATIONS"))
        content.variations = *variations;
    content.preset = saved.getInt (presetAttr, -1);
    content.kit = firstChars (saved.get (kitAttr), 200);
    content.hasBassKit = saved.has (bassKitAttr);
    content.bassKit = firstChars (saved.get (bassKitAttr), 200);
    content.kitBassKit = firstChars (saved.get (kitBassKitAttr), 200);
    content.presetName = firstChars (saved.get (presetNameAttr), 200);
    const auto outputs = saved.get (outputsAttr);
    content.outputMode = outputs == "multi" ? 1 : outputs == "stereo" ? 0 : -1;
    {
        const auto* bassNode = saved.child (bassTag);
        const auto id = currentSampleId (bassNode != nullptr ? bassNode->get (sampleAttr) : std::string());
        if (id.empty() || isValidSampleId (id))
            content.bassSample = id;
        else
            content.warnings.push_back ("Bass: ignored an invalid sample reference.");
    }
    if (const auto* keys = saved.child (presetKeysTag))
    {
        content.hadPresetKeys = true;
        for (const auto& key : keys->children)
            if (key.tag == keyTag)
                if (const int k = key.getInt (indexAttr, -1); k >= 0 && k < numPresetKeys)
                    content.presetKeys[(size_t) k] = firstChars (key.get (presetAttr), 200);
    }

    const auto* paramsNode = saved.child (paramsTag);
    if (const auto* tree = paramsNode != nullptr ? paramsNode->child (paramsTreeTag) : nullptr)
    {
        // Start from defaults so parameters missing from an older song get their default value, then apply what was
        // saved. Unknown IDs are simply not found; values are clamped to the parameter's range, non-numbers skipped.
        for (int i = 0; i < (int) params::table().size(); ++i)
            params.setDefault (i);

        for (const auto& child : tree->children)
        {
            const auto pid = child.get ("id");
            const int index = params::indexOf (pid);
            if (index < 0 || ! child.has ("value"))
                continue;
            const auto text = trimmed (child.get ("value"));
            if (text.find_first_of ("0123456789") == std::string::npos)
                continue;
            const double value = std::strtod (text.c_str(), nullptr);
            if (! std::isfinite (value))
                continue;
            params.setReal (index, (float) value);
            content.hadOutputMode = content.hadOutputMode || pid == "outMode";
            content.hadEndOnOne = content.hadEndOnOne || pid == "endOnOne";
        }
    }
    return true;
}
} // namespace jung::state
