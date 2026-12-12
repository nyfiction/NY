// Problems in a recording that the EQ and filter can't fix, each with the treatment it needs (shown only, for now; a
// later version may perform the treatments). Checks:
//   clipping, DC offset, rumble below the lowest note (handling noise), mains hum (50 / 60 Hz), noise or hiss between
//   notes, uneven note levels, notes out of tune, clicks at note ends, tails cut short, left / right cancelling.
// The note checks need SampleCore's analysis (pass it); without one (e.g. a rendered bass line) they are skipped.

#pragma once

#include "Targets.h"
#include <SampleCore/Analyser.h>
#include <SampleCore/Audio.h>
#include <string>
#include <vector>

namespace tonecore
{
enum class Severity { info, warning, problem };

enum class IssueKind { clipping, dcOffset, rumble, hum, noiseFloor, unevenLevels, outOfTune, endClicks, cutTails, phase };

struct Issue
{
    IssueKind kind;
    Severity severity = Severity::warning;
    std::string title;       // "Clipping"
    std::string detail;      // what was measured: "14 places, the first at 3.2 s"
    std::string treatment;   // what to do: "Record again a little quieter; declipping can repair a few"
    std::vector<double> at;  // seconds where it happens (a few), when it has places
};

std::vector<Issue> findIssues (const samplecore::Audio&, const samplecore::Analysis* notes, Instrument);

const char* severityName (Severity);
} // namespace tonecore
