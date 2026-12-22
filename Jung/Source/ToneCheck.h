// The bass tone check (0.116.0): Jung listens to its own bass the way a song plays it, and ToneCore (DEV/Libs/ToneCore)
// measures it and suggests the EQ (LOW, LoMID, HiMID) and the filter's cutoff. Used by SUGGEST EQ (the bass panel),
// JungTool tone (the owner's assistant checks presets and bass kits) and the tests.
//
// How it listens: a copy of the current state, in Multi-Output, the transport playing at the Groove's tempo and meter,
// variations off, the bass key E1 held; pattern 1 (a verse) for 4 bars, then pattern 5 (a chorus) for 4 bars. The bass
// is Out 9, the drums buses 1-8 summed: the bass's tone and its loudness against the drums.

#pragma once

#include "JungEngine.h"
#include <ToneCore/ToneCore.h>
#include <memory>

namespace jung::tone
{
struct Render
{
    double rate = 48000.0;
    std::vector<std::vector<float>> bass, drums;   // stereo each
};

struct Report
{
    tonecore::Profile profile;                    // the bass as it plays
    double bassVsDrumsLu = 0.0;                    // its loudness against the drums' (BS.1770)
    tonecore::ToneSettings current;
    tonecore::Suggestion suggestion;
    bool filterIsLowPass = true;                   // the cutoff is only suggested for the low-pass
    bool synth = false;                            // a synth bass: measured, nothing suggested (its sound is designed)
    tonecore::Instrument instrument = tonecore::Instrument::electricBass;   // the kind, from the sample's name
    std::string sampleId;                          // the bass's sample ("" for a synth bass)
    std::vector<tonecore::Issue> sampleIssues;     // the sample file's own problems (things the EQ can't fix)
};

// A standalone Jung with its own parameters (1.0.2: plain, no host): the listener.
struct Listener
{
    ParamStore params;
    JungEngine engine { params };
};

// A copy of `state` to listen with (call on the message thread: it loads the samples). Its own keyboards and devices
// are off, so it touches nothing outside itself.
std::unique_ptr<Listener> makeListener (const std::vector<uint8_t>& state);

// Renders `p` the way the check listens (any thread, but not while something else uses `p`).
Render render (JungEngine& p);

// The tone settings `p` has now (its bass_* parameters).
tonecore::ToneSettings currentSettings (JungEngine& p);

// Sets the bass's parameters to `s` (message thread). The cutoff only when `withCutoff`.
void applySettings (JungEngine& p, const tonecore::ToneSettings& s, bool withCutoff = true);

// Renders, measures and suggests (against the targets of the bass's kind: fretless / upright / electric from its sample's
// name, or `kind` when given); with `sampleIssues`, also checks the bass's sample file (SampleCore finds its notes: about a
// second for a long multi-sample). A synth bass is measured, nothing suggested.
Report check (JungEngine& p, bool sampleIssues = true, const tonecore::Instrument* kind = nullptr);

// The report as text lines (JungTool, the tests' logs).
std::vector<std::string> describe (const Report&);
} // namespace jung::tone
