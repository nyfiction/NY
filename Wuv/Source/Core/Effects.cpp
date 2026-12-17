#include "Effects.h"
#include "RoomTone.h"
#include "Chain.h"
#include "AudioUnits.h"
#include "Breaths.h"
#include "TwoMics.h"

namespace wuv
{
namespace
{
// Wuv's own effects, found by the library's registry too (so its renders and clones can make them)
const bool registered = []
{
    fx::addEffectResolver ([] (const std::string& n) -> std::unique_ptr<Effect>
    {
        if (n == "Normalize") return createNormalizeEffect();
        if (n == "Room Tone Analysis") return createRoomToneEffect();
        if (n == voiceToneName) return createVoiceToneEffect();
        if (n == voicePresenceName) return createVoicePresenceEffect();
        if (n == "Breath Reduction") return createBreathEffect();
        if (n == narrowVoicesName) return createNarrowVoicesEffect();
        if (n.rfind ("AU:", 0) == 0) { std::string error; return createAudioUnitEffect (n.substr (3), error); }
        if (n == EffectChain::typeName) return std::make_unique<EffectChain>();
        return nullptr;
    });
    return true;
}();
} // namespace

std::unique_ptr<Effect> createEffect (const std::string& n)
{
    (void) registered;
    return fx::createEffect (n);
}

} // namespace wuv
