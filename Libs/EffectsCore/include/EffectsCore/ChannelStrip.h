// Channel-strip effects (1.7.0, 2026-12-11; made for Ox, the owner's channel-strip plug-in): Channel EQ, Channel
// Compressor, Channel Gate, Console Drive, Channel Limiter and (1.10.0) Channel Ducker, in the group "Channel Strip". Found by name through
// createEffect like every other effect, but kept out of builtInEffects() so the apps' effect menus stay as they were;
// an app that wants them in a menu lists channelStripEffects().
//
// Beyond fx::Effect, a strip needs a few things more; an effect that has them also derives from:
//   SidechainInput  a key signal (another track) for the detector, given before each process() call
//   DynamicsView    the static curve and live levels, for a compressor / gate display
//   BandView        each EQ band's own response, for drawing the bands one by one
//   DriveView       (1.9.0) a drive's curve as set now, and how loud its input is, for a saturation display
// Ask with dynamic_cast. Nothing here allocates while the sound plays (prepare() makes everything).
#pragma once

#include "EffectsCore/Effect.h"

namespace fx
{
const std::vector<EffectInfo>& channelStripEffects();
std::unique_ptr<Effect> createChannelStripEffect (const std::string& name);   // nullptr: not one of them

class SidechainInput
{
public:
    virtual ~SidechainInput() = default;
    // The key for the next process() call: as many frames as that block (or nullptr: none). The effect only reads it,
    // and only while its "External" setting is chosen; with none it listens to its own input.
    virtual void setSidechain (const Buffer* key) = 0;
};

class DynamicsView
{
public:
    virtual ~DynamicsView() = default;
    virtual float curveDb (float inputDb) const = 0;   // the static curve: output level for a steady input level
    virtual float detectorDb() const = 0;               // what the detector hears now (dBFS)
    virtual float gainDb() const = 0;                    // the gain it applies now (<= 0 dB, before makeup)
};

class BandView
{
public:
    virtual ~BandView() = default;
    virtual int bandCount() const = 0;
    virtual std::string bandName (int band) const = 0;
    virtual bool bandActive (int band) const = 0;
    virtual double bandMagnitudeAt (int band, double freq, double rate) const = 0;   // linear
};
class DriveView
{
public:
    virtual ~DriveView() = default;
    // output for an input (full scale = 1) through the curve at the settings now (without the tone shaping around it)
    virtual float shapeAt (float input) const = 0;
    virtual float takeInputPeak() = 0;   // the loudest input since last asked (linear)
};
} // namespace fx
