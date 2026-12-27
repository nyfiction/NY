// AudioInputsMS's tests: the rules without devices, then a real recording from a silent virtual input (Zoom's, when
// present: no microphone is used). Files go to the system's temporary folder, never next to the project.
#include "AudioInputsMS/AudioInputs.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <thread>

using namespace audioinputs;
static int checks = 0, failed = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++failed; std::printf ("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

int main()
{
    // RecordSetup
    const auto opts = channelOptions ({ "1", "2", "3", "4" });
    CHECK (opts.size() == 6 && opts[0].text == "Input 1" && opts[4].text == "Inputs 1+2 (stereo)");
    CHECK (findOption (opts, { 0, 1 }) >= 0 && findOption (opts, { 1, 2 }) < 0);   // stereo only as 1+2, 3+4
    const auto named = channelOptions ({ "Bass DI", "Bass Mic" });
    CHECK (named[0].text == "1: Bass DI" && named[2].text == "Inputs 1+2 (stereo): Bass DI / Bass Mic");
    std::vector<std::string> many (40);
    const auto banked = channelOptions (many);
    CHECK (banked.back().bank == 2 && banked.back().channels == std::vector<int> ({ 38, 39 }));
    CHECK (channelsText ({ 0, 1 }) == "1+2" && channelsText ({ 4 }) == "5");
    CHECK (channelsFrom ("3+4") == std::vector<int> ({ 2, 3 }) && channelsFrom ("").empty());
    CHECK (chooseFormat ({ 44100.0, 48000.0, 96000.0 }, 24).rate == 48000.0);
    CHECK (chooseFormat ({ 44100.0, 88200.0 }, 16).rate == 88200.0 && chooseFormat ({}, 16).bits == 16);
    CHECK (formatText ({ 48000.0, 24 }, 2) == "48 kHz, 24-bit, stereo" && formatText ({ 44100.0, 16 }, 1) == "44.1 kHz, 16-bit, mono");
    // 1.3.0: no choice = the same as ever; a choice is taken as it is
    CHECK (chooseBits (0, 0) == 24 && chooseBits (0, 24) == 24 && chooseBits (0, 16) == 16 && chooseBits (0, 32) == 24 && chooseBits (7, 0) == 24);
    CHECK (chooseBits (16, 24) == 16 && chooseBits (24, 16) == 24 && chooseBits (32, 24) == 32);
    CHECK (formatText ({ 96000.0, 32 }, 1) == "96 kHz, 32-bit float, mono");
    CHECK (recordingName (std::chrono::system_clock::now()).rfind ("Recording 20", 0) == 0);
    CHECK (safeName (" a/b:c.wav ") == "a-b-c" && safeName ("..x") == "x" && safeName ("").rfind ("Recording ", 0) == 0);
    const auto dir = std::filesystem::temp_directory_path() / "AudioInputsMSTests";
    std::filesystem::remove_all (dir);
    std::filesystem::create_directories (dir);
    CHECK (uniqueFile (dir, "Take").filename() == "Take.wav");
    std::ofstream (dir / "Take.wav") << "x";
    CHECK (uniqueFile (dir, "Take").filename() == "Take 2.wav");

    // InputDetect
    CHECK (skippedInputs ("GoliathHD") == std::vector<int> ({ 31, 32, 64 }) && skippedInputs ("Other").empty());
    CHECK (isAudioInterface ("GoliathHD", "Thunderbolt", 64) && ! isAudioInterface ("MacBook Pro Microphone", "Built-in", 1));
    CHECK (! isAudioInterface ("Insta360 Link 2C Pro", "USB", 2) && ! isAudioInterface ("ZoomAudioDevice", "Virtual", 2));
    {
        // a sung note on input 3 (after a quiet start) is heard; the others aren't
        ChannelDetector d;
        d.prepare (4, 48000.0);
        std::vector<std::vector<float>> buf (4, std::vector<float> (480));
        for (int block = 0; block < 200; ++block)
        {
            for (int c = 0; c < 4; ++c)
                for (int i = 0; i < 480; ++i)
                    buf[(size_t) c][(size_t) i] = c == 2 && block > 60
                        ? 0.3f * (float) std::sin (2.0 * M_PI * 220.0 * (block * 480 + i) / 48000.0) * (block % 20 < 10 ? 1.0f : 0.3f)
                        : 0.0005f * (float) ((i * 7919 + block * 104729 + c) % 1000 - 500) / 500.0f;
            const float* ptrs[4] = { buf[0].data(), buf[1].data(), buf[2].data(), buf[3].data() };
            d.process (ptrs, 4, 480);
        }
        CHECK (d.result().channel == 2 && ! d.result().stereo);
    }

    // Recorder (devices)
    std::string why;
    CHECK (! Recorder::isSafeToOpen ("_JucePrivateAggregateDevice_12345", &why) && ! why.empty());
    CHECK (! Recorder::isSafeToOpen ("No Such Interface 9000", &why) && why.find ("no longer connected") != std::string::npos);
    Recorder rec;
    const auto devices = rec.inputDevices();
    std::printf ("input devices: %zu, default input: %s, interfaces: %zu\n", devices.size(), Recorder::defaultInput().c_str(), rec.audioInterfaces().size());
    CHECK (! devices.empty());
    if (std::find (devices.begin(), devices.end(), "ZoomAudioDevice") != devices.end())
    {
        const auto info = rec.describe ("ZoomAudioDevice");
        CHECK (info.error.empty() && info.channels.size() >= 1 && ! info.rates.empty());
        std::string error;
        CHECK (! rec.open ("ZoomAudioDevice", { 1, 0 }, error));   // not a pair in order
        const std::vector<int> chans = info.channels.size() >= 2 ? std::vector<int> { 0, 1 } : std::vector<int> { 0 };
        CHECK (rec.open ("ZoomAudioDevice", chans, error) && rec.isOpen());
        std::printf ("opened: %s (%s)\n", formatText (rec.recordingFormat(), rec.numChannels()).c_str(), error.c_str());
        const auto file = dir / "take.wav";
        CHECK (rec.startWriting (file, error) && rec.isRecording());
        std::this_thread::sleep_for (std::chrono::milliseconds (1000));
        const double secs = rec.seconds();
        rec.stopWriting();
        CHECK (! rec.isRecording() && secs > 0.8 && secs < 1.3 && rec.dropouts() == 0);
        CHECK (rec.binsWritten() > 50);
        // the WAV: 44-byte-or-more header + frames * channels * 3 bytes
        const auto size = (double) std::filesystem::file_size (file);
        const double expected = secs * rec.recordingFormat().rate * rec.numChannels() * 3.0;
        std::printf ("recorded %.2f s, file %.0f bytes (samples need %.0f)\n", secs, size, expected);
        CHECK (size > expected && size < expected + 400.0);
        // 1.3.0: the file's bits as chosen; a rate the device doesn't have (Zoom's: 48 kHz only) leaves it as it runs
        CHECK (rec.wantedRate == 0.0 && rec.wantedBits == 0 && rec.recordingFormat().bits == 24);
        const double runs = Recorder::deviceRate ("ZoomAudioDevice");
        for (const int bits : { 16, 32, 0 })
        {
            rec.wantedBits = bits;
            rec.wantedRate = bits == 32 ? 96000.0 : 0.0;
            CHECK (rec.open ("ZoomAudioDevice", chans, error) && rec.recordingFormat().bits == (bits == 0 ? 24 : bits));
            CHECK (rec.recordingFormat().rate == 48000.0 && Recorder::deviceRate ("ZoomAudioDevice") == runs);
            CHECK (rec.startWriting (file, error));
            std::this_thread::sleep_for (std::chrono::milliseconds (300));
            const double need = [&] { const double s = rec.seconds(); rec.stopWriting(); return std::max (s, rec.seconds()); }()
                              * 48000.0 * rec.numChannels() * (rec.recordingFormat().bits / 8);
            const auto got = (double) std::filesystem::file_size (file);
            CHECK (need > 0 && got > need && got < need + 400.0);
        }
        rec.close();
        CHECK (! rec.isOpen());
        // Auto Detect's scanner opens it with all its inputs, at the rate it runs at
        InputScanner scan;
        std::vector<std::string> skipped;
        CHECK (scan.start ({ "ZoomAudioDevice", "No Such Interface 9000" }, skipped) && skipped.size() == 1);
        std::this_thread::sleep_for (std::chrono::milliseconds (400));
        CHECK (scan.sources().size() == 1 && scan.detector (0)->blocksHeard() > 10 && scan.rate (0) > 0.0);
        CHECK (scan.best().channels.empty());   // silence: nothing heard
        scan.stop();
    }
    else
        std::printf ("no ZoomAudioDevice: the recording checks were skipped\n");
    std::filesystem::remove_all (dir);
    std::printf ("%d checks, %d failed\n", checks, failed);
    return failed == 0 ? 0 : 1;
}
