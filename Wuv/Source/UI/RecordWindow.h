#pragma once
// Recording (M8): the Record window. Choose the input (device and channels) or let Auto Detect find it ("Make some
// noise!": every audio interface's inputs are heard at once and the loudest clear signal wins, as in Chop: the
// shared library DEV/Libs/AudioInputs; nothing clear on the interfaces in 4 s -> the Mac's other microphones); watch the levels (meters with peak hold, a rolling waveform); Record / Stop.
// The take is written straight to a WAV in Wuv's temporary recordings folder (SaveFolder.h; Save moves it on) (48 kHz / 24-bit unless the device can't), then
// opens in a new tab. The window stays open for the next take.
#include "Kit/Widgets.h"
#include "Core/Settings.h"
#include <AudioInputsMS/AudioInputs.h>
#include "Core/LevelWatch.h"
#include <array>
#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

namespace wuv
{
class RecordWindow : public ui::Component, private ui::Timer
{
public:
    RecordWindow (Settings&);
    ~RecordWindow() override;
    std::function<void (const std::filesystem::path&)> onRecorded;   // a finished take: open it
    std::function<void()> onClose;

    void paint (ui::Painter&) override;
    void resized() override;

    // For --snapshot: choose this device (and channels "1" / "1+2"), and record for `seconds` (0: just listen)
    void selectInput (const std::string& device, const std::string& channels);
    void selectFormat (double rate, int bits);   // --snapshot: as if chosen in the menus (0 = Automatic)
    void startRecording();
    void stopRecording();
    bool isListening() const { return recorder.isOpen(); }
    const audioinputs::Recorder& theRecorder() const { return recorder; }
    // for --snapshot (the owner's crash: Auto Detect, cancel, then the input menu)
    void startAutoDetect() { startDetect(); }
    void cancelAutoDetect() { stopDetect (false); }
    void refreshDevices() { fillDevices (device.getText()); }
    std::string currentDevice() const { return device.getText(); }
    // for --snapshot: show a warning as if the input were too loud / too quiet (a virtual device is silent)
    void showLevelWarning (LevelWatch::Warning w) { forcedWarning = w; repaint(); }
    // snapshots: the room as if measured at `db` (0.28.0)
    void simulateRoom (float db) { levelWatch.measureRoom(); roomInput = recorder.isOpen() ? device.getText() + "|" + std::to_string (channels.getSelectedId()) : std::string(); for (int i = 0; i < 150; ++i) levelWatch.add (std::pow (10.0f, db / 20.0f), 1.0 / 30.0); repaint(); }
    LevelWatch::Warning levelWarning() const;

private:
    Settings& settings;
    audioinputs::Recorder recorder;
    ui::ComboBox device, channels;
    // 1.4.0 (the owner): the sample rate and bit depth to record at, remembered per device. Automatic (the start) =
    // nothing chosen: Wuv records exactly as before. A chosen rate switches the device itself (macOS; Windows converts).
    ui::ComboBox rate, bits;
    ui::Label rateLabel { "Sample rate" }, bitsLabel { "Bit depth" };
    static constexpr int automaticId = 1;
    void fillFormat();
    void rateChosen();
    std::string formatKey (const char* what) const { return std::string (what) + ":" + device.getText(); }
    ui::Label deviceLabel { "Input" }, channelsLabel { "Channels" }, formatLine, folderLine, status, hint;
    ui::TextButton mono { "Mono" }, stereo { "Stereo" };   // 0.34.0
    int inputCount = 0;                                       // the device's inputs
    void setStereo (bool);
    void enableInputs (bool);
    ui::TextButton detect { "Auto Detect" }, changeFolder { "Change..." }, record { "Record" }, close { "Close" };
    std::vector<audioinputs::ChannelOption> options;
    std::filesystem::path folder, currentFile;   // folder: the temporary recordings folder
    void showSaveFolder();
    ui::Watch watch;   // (a folder chooser answering after the window closed)
    std::string error;   // (AudioInputsMS reports in plain C++ strings)
    std::array<float, 2> meter {}, hold {};
    std::array<int, 2> holdAge {};
    double startedAt = 0.0;
    bool clipped = false;
    // 0.21.0 (the owner): too loud / too quiet while recording: a banner over the waveform (option A of the mockup);
    // recording goes on
    LevelWatch levelWatch;
    std::string roomInput;   // the input (device|channels) the room was measured on
    LevelWatch::Warning forcedWarning = LevelWatch::Warning::none;
    double lastTick = 0.0;
    void paintLevelWarning (ui::Painter&, LevelWatch::Warning);
    struct ThresholdLine { float db; ui::Color colour; bool dashed; const char* name; bool nameLeft; };
    std::vector<ThresholdLine> thresholdLines() const;   // 0.27.0: drawn on the waveform and the meters
    static constexpr int waveScaleWidth = 34;

    // Auto Detect, inside this window
    std::unique_ptr<audioinputs::InputScanner> scanner;
    audioinputs::InputScanner::Found found;
    int detectTicks = 0, settle = -1;
    // 0.15.0 (the owner): first the audio interfaces, then - if nothing clear there - the Mac's other microphones
    // (built-in, the display's, a webcam's; not Bluetooth or virtual devices)
    static constexpr int phaseSeconds = 4;        // the owner (0.15.1): 4 s per round...
    static constexpr int phaseSecondsSounding = 10;   // ...unless something is sounding (then up to 10 s)
    std::array<std::vector<std::string>, 2> phaseDevices;
    int phase = 0;
    bool startPhase (int p);
    static std::vector<std::string> otherMicrophones (const std::vector<std::string>& interfaces);
    // macOS says the device list changed: refreshed only once things are quiet (not during a scan or a take, and
    // 1 s after the last change: the scan itself makes temporary devices come and go)
    std::atomic<bool> devicesChanged { false };
    std::atomic<double> quietSince { 0.0 };
    std::string detectLine;

    void fillDevices (const std::string& select);
    void fillChannels (const std::string& select);
    void openInput();
    void startDetect();
    void stopDetect (bool use);
    void timerCallback() override;
    ui::Box waveArea, meterArea, timeArea;
};
} // namespace wuv
