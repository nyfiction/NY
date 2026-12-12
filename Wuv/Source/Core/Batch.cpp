#include "Batch.h"
#include "Text.h"
#include "Process.h"
#include "Loudness.h"

namespace wuv
{
BatchResult processFile (const std::filesystem::path& file, const BatchSettings& s, const UserPresets* user)
{
    BatchResult r;
    r.source = file;
    auto loaded = loadAudioFile (file);
    if (! loaded.ok()) { r.error = loaded.error; return r; }
    Buffer audio = std::move (loaded.audio);
    const double rate = loaded.sampleRate;
    if (s.chain.has_value())
    {
        EffectChain chain;
        const auto missing = buildChain (chain, *s.chain, user);
        if (! missing.empty()) { r.error = "the chain needs " + text::join (missing, ", "); return r; }
        audio = renderEffect (chain, audio, rate, false);   // the same length (markers stay in place)
    }
    if (s.normalizeMode >= 0)
    {
        const float gain = s.normalizeMode == 1 ? loudnessNormalizeGainDb (audio, rate, -1, s.normalizeTarget)
                         : s.normalizeMode == 2 ? rmsNormalizeGainDb (audio, -1, s.normalizeTarget)
                                                : peakNormalizeGainDb (audio, -1, s.normalizeTarget);
        applyGain (audio, -1, gain);
    }
    std::error_code ec;
    if (! std::filesystem::is_directory (s.folder, ec) && ! std::filesystem::create_directories (s.folder, ec))
    { r.error = "can't create " + s.folder.string(); return r; }
    const auto base = file.stem().string() + s.suffix;
    auto target = s.folder / (base + extensionFor (s.save.kind));
    for (int k = 2; std::filesystem::exists (target, ec); ++k) target = s.folder / (base + " (" + std::to_string (k) + ")" + extensionFor (s.save.kind));
    auto o = s.save;
    o.markers = loaded.markers;
    if (const auto err = saveAudioFile (audio, rate, target, o); ! err.empty()) { r.error = err; return r; }
    r.written = target;
    r.seconds = (double) audio.numFrames() / rate;
    r.lufsAfter = integratedLufs (audio, rate, 0, audio.numFrames());
    return r;
}
} // namespace wuv
