// Wuv web: no Audio Units in a browser. Effects.cpp asks for one when a saved chain or preset names an "AU:" effect;
// here that always fails with a reason, so the chain reports the step as missing.
#include "AudioUnits.h"

namespace wuv
{
std::unique_ptr<Effect> createAudioUnitEffect (const std::string&, std::string& error)
{
    error = "Audio Units aren't available in the browser version of Wuv";
    return nullptr;
}
bool isAudioUnitEffect (const Effect&) { return false; }
MakeASound::Hosting::HostedPlugin* hostedPluginOf (Effect&) { return nullptr; }   // (Mac 0.44.0: hosted through makeasound)
} // namespace wuv
