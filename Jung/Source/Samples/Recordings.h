// A sound's recordings (1.12.0, the SOUNDS panel): the zones of its sample, each with the strength it was played at. A change
// makes a new SampleData (the sound's file is never touched); the panel saves it as a user sample ("Sounds/<name>").
#pragma once
#include "../Engine/SampleData.h"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace jung::recordings
{
// The strengths a row of the panel stands for, as a Groove's hits have them: X x o g
inline constexpr float strengths[] { 1.0f, 0.8f, 0.6f, 0.35f };
inline constexpr int numRows = 4;
int rowOf (float strength);                       // the nearest row

struct Recording { int zone = 0, row = 0, start = 0, end = 0; };
// In the file's order. A sample without strengths: every zone in row 0.
std::vector<Recording> of (const SampleData&);

// The first hit of an audio file, trimmed, added at `strength`: as loud as the recordings of the nearest strength there.
std::unique_ptr<SampleData> withAdded (const SampleData&, const std::filesystem::path& file, float strength, std::string& error);
std::unique_ptr<SampleData> withStrength (const SampleData&, int zone, float strength);
std::unique_ptr<SampleData> without (const SampleData&, int zone);   // nullptr for the last one
} // namespace jung::recordings
