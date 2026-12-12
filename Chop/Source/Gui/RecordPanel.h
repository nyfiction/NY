// The Record panel (0.11.0; 0.12.0: listens before recording, a big meter, a rolling waveform; 1.3.0 on eacp, shown
// inside the window): record a sample from an audio input, then save it and process it, or discard it.
//
//   Input:     every audio device with inputs (updated when one is plugged in or out); with none chosen yet or the
//              chosen one gone: the first audio interface, else the Mac's default input (0.50.0)
//   Auto Detect (0.50.0; right of Input / Channels; only with an audio interface connected): "Make some noise!"
//              (DetectDialog) listens to every input of every interface and picks the one you play into
//   Channels:  shown when the device has more than one input: one channel (mono) or a stereo pair; a device with more
//              than 16 inputs lists them in banks of 16
//   Format:    48 kHz / 24-bit, or the device's best when it can't do that (in a host: the interface's own rate)
//   Saves as:  the folder (Downloads by default; Change... picks another) / "Chop <Mode> Notes N" / "... Original.wav"
//   waveform   the last ~7 s of the input, rolling: grey while listening, red while recording
//   spectrum   (2.18.0) the last note's spectrum (frequency across, level up), kept until a new note starts
//              (NoteSpectrum); LIVE / HOLDING LAST NOTE, its length and pitch in its title; the meter's amber mark =
//              where a new note starts
//   meter      one big bar per channel (-60..0 dB, yellow over -12, red over -3), a peak-hold line, the take's
//              peak in dB and a CLIP lamp (click the meter to reset them)
//   (o) / []   Record / Stop and the time; then Save and Process or Discard; Close before a take
//
// The input opens with the panel and closes with it. While recording, the take goes to a hidden temp file in the
// folder; Save and Process moves it into its new folder, Discard deletes it, closing keeps it (saved, not processed).
// The owner's picks are remembered (Chop Settings.json): the device, each device's channels, the folder.

#pragma once

#include "Widgets.h"
#include "../AppFolders.h"
#include "../Record/AudioInputs.h"
#include <eacp/Core/Threads/Timer.h>
#include <filesystem>
#include <memory>

namespace sc::gui
{
class DetectDialog;

class RecordPanel final : public Widget
{
public:
    // settingsFile: where the choices are remembered (empty = the app's settings; the snapshot mode passes a scratch one)
    // keepDeviceSettings: inside a host (the AU): record at the interface's own rate, never change it (Recorder)
    explicit RecordPanel (const std::filesystem::path& settingsFile = {}, bool keepDeviceSettings = false);
    ~RecordPanel() override;

    std::function<void (const std::filesystem::path&)> onProcess;   // Save and Process: the saved take
    std::function<void()> onClose;
    std::function<int()> getInstrument;        // 0 General, 1 Bass, 2 Drums, 3 Chords (0.30.0: the top row's selector)
    std::function<void (int)> setInstrument;
    void syncInstrument();

    void draw (Canvas&) override;
    void resized() override;
    bool key (const KeyEvent&);   // Escape closes Auto Detect (never the panel: a take mustn't end by accident)

    static constexpr int width = 720, height = 800;   // 2.12.0: the taller waveform (was 600); 2.18.0: + the spectrum

    // for the snapshot mode and checks (they act as the owner's picks: remembered)
    std::vector<std::string> deviceNames() const { return devices; }
    std::string currentDevice() const { return device; }
    std::vector<int> currentChannels() const { return chosenChannels(); }
    void selectDevice (const std::string&);
    bool selectChannels (const std::vector<int>&);
    int channelOptionCount() const { return (int) options.size(); }
    void setFolder (const std::filesystem::path&);
    std::filesystem::path nextFolder() const;
    void showNextName();
    void refreshNow() { tick(); }
    void autoDetect();
    std::vector<std::string> interfaces() const { return interfaceNames; }
    bool isListening() const { return recorder.isOpen(); }
    void closeInputForTest() { recorder.close(); }
    void feedSpectrumForTest (const std::vector<float>& mono, double rate);   // 2.18.0: the snapshot's --spectrum-feed
    void detected (const std::string& device, const std::vector<int>& channels);
    DetectDialog* detectDialog() const { return detector.get(); }

    enum class State { idle, recording, stopped };
    State state() const { return mode; }
    void startRecording();
    void stopRecording();
    std::filesystem::path saveTake();
    void discardTake();
    void keepPendingTake();

private:
    class Meter;
    class Wave;
    class Spectrum;
    class RecordButton;
    void tick();
    void fillDevices();
    void deviceChanged (bool byOwner);
    void channelsChanged (bool byOwner);
    void openInput();
    void updateFormat();
    void updateState();
    void chooseFolder();
    void setStatus (const std::string&, bool warning = false);
    std::vector<int> chosenChannels() const;
    void remember (const std::string& key, const std::string& value);

    Recorder recorder;
    std::unique_ptr<Settings> settings;
    std::vector<std::string> devices, interfaceNames;
    std::string device, inputError;
    Recorder::DeviceInfo info;
    std::vector<record::ChannelOption> options;
    std::filesystem::path folder, take;
    State mode = State::idle;
    bool sawSignal = false;
    int shownInstrument = -1;
    std::string formatText, folderText, timeText = "0:00.0", statusText, footerText;
    bool statusWarning = false;

    Box sourceArea, savesArea, waveArea, meterArea, transportArea, titleBox, formatBox, folderBox, inputLabelBox, channelLabelBox,
        timeBox, statusBox, footerBox, instrumentLabelBox;
    ChoiceBox deviceBox, channelBox;
    Button detectButton { "Auto Detect" }, changeButton { "Change..." }, saveButton { "Save and Process" }, discardButton { "Discard" },
           closeButton { "Close" };
    std::unique_ptr<RecordButton> recordButton;
    Segmented instruments { { "General", "Bass", "Drums", "Chords" } };
    std::unique_ptr<Meter> meter;
    std::unique_ptr<Wave> wave;
    std::unique_ptr<Spectrum> spectrum;
    Box spectrumTitle;
    std::unique_ptr<DetectDialog> detector;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    eacp::Threads::Timer timer { [this] { tick(); }, 30 };
};

// "Make some noise!" (0.50.0): listens to every input of every audio interface at once (InputScanner) while its scan
// line steps through them, and stops on the first input that clearly carries sound ("Found it: ..."), which the panel
// then selects. Cancel (or Escape) leaves the panel as it was. Shown over the Record panel.
class DetectDialog final : public Widget
{
public:
    explicit DetectDialog (const std::vector<std::string>& interfaces);
    ~DetectDialog() override;
    std::function<void (const std::string& device, const std::vector<int>& channels)> onDone;   // once ({} / {}: nothing)
    void draw (Canvas&) override;
    void resized() override;
    void cancel() { finish (false); }
    static constexpr int width = 480, height = 250;
    InputScanner::Found found() const { return result; }
    bool isListening() const { return ! scanner.sources().empty(); }
    void tick();
    const InputScanner& scannerForTest() const { return scanner; }

private:
    void finish (bool use);
    InputScanner scanner;
    InputScanner::Found result;
    std::string problem;
    int cursor = 0, ticks = 0, foundTicks = -1;
    bool done = false;
    Button cancelButton { "Cancel" };
    std::unique_ptr<eacp::Threads::Timer> timer;
};
} // namespace sc::gui
