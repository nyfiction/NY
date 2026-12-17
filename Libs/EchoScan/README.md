# EchoScan

Finds the delay effects in a finished stereo mix, with no stems needed, and measures them: each side's delay time (to a
hundredth of a millisecond), how loud its first, second and third repeats are against the sound they repeat, the
feedback, whether the delay bounces side to side (ping-pong), and the note value each time is at a given tempo
(straight, dotted, triplet, and the tied 5/16, 5/8, 7/16; a time more than 0.5 % off the grid is flagged as set in ms).
Pure analysis: no threads, no files, no JUCE.

## How it works

An echo is a sample-exact copy of a sound that is already in the mix. Each side is cross-correlated with the mid
(L + R) / 2 over 20 ms to 2 s of lag, whitened so every frequency weighs alike. Exact copies then show as needle-sharp
peaks. Musical repetition (a riff played again, a held chord, the beat) is never sample-exact and only makes broad humps,
which are taken away. The strongest needle on each side is that side's delay. Needles at twice and three times that lag
are its repeats, and a needle at the sum of the two sides' times means ping-pong.

Levels come from short-time spectra. Each echo frame is fitted, by least squares, to the mid one, two and three delays
earlier, all repeats together. The fit uses only the moments where the dry sound clearly leads: strong, and the same on
both sides. Because the mid holds the echoes too, the measured echoes are then taken out of it (the delay inverted) and
the fit is run again, twice.

## Use

```cpp
#include <EchoScan/EchoScan.h>
ny::echoscan::Settings set;
set.from = 14.9; set.to = 53.0;   // seconds: one part of the song (earlier sound serves as history)
set.bpm = 100.0;
auto r = ny::echoscan::scan (left, right, numSamples, sampleRate, set);
// r.left.ms, r.left.note, r.left.repeats[0].levelDb, r.left.feedbackDb, r.pingPong, ...
std::puts (ny::echoscan::report (r, set).c_str());
```

In CMake:

```cmake
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/EchoScan" "${CMAKE_BINARY_DIR}/EchoScan")
target_link_libraries(MyApp PRIVATE EchoScan)
```

Command-line tool and tests, built outside Drive:

```bash
C=/Applications/CMake.app/Contents/bin/cmake; B="$HOME/Library/Caches/NY Builds/EchoScan"
$C -S Libs/EchoScan -B "$B" -DCMAKE_BUILD_TYPE=Release && $C --build "$B" -j8 && "$B/EchoScanTests"
"$B/echoscan" song.wav --from 14.9 --to 53 --bpm 100 [--band 250 8000]
```

## Reading the results

- **Levels** are in dB against the repeated sound's own level in the mid. For a mono source in the middle, that is its
  level on each side.
- **Needle** values show how clearly an echo stands out (its height over the noise floor). Below 12 counts as weak,
  and a weak repeat's level means little.
- **One source at a time:** echoes of several sources through the same delay times can't be told apart. Use
  `from` / `to` on a part where one source plays alone, then on the parts with more, and compare.
- **Synthetic-test accuracy (16 checks):** times within 0.1 ms; first repeats within about 0.6 dB; feedback within
  about 2 dB for a sustained, harmonic, voice-like source (read on six random voices: −7.8 to −11.7 dB for a true −9).
  A mix with no delay finds none.
- Below 250 Hz, bass and kick hide echoes, so the default band is 250 Hz to 8 kHz. Give it at least about 5 s of
  sound with echoes.

Plain C++20. Its FFT is Signalsmith Linear's (MIT). Made 2026-12-17 (first use: a song's vocal and reverse-guitar
delays, read from the master). MIT.
