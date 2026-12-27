#include "RecordWindow.h"
#include "Core/Platform.h"
#include "../Core/RecordChannels.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include "Theme.h"
#include "Core/Text.h"
#include "Core/TimeFormat.h"
#include "Kit/FileDialogs.h"
#include "SaveFolder.h"

namespace wuv
{
namespace
{
constexpr int width = 800, height = 654;   // 0.27.0: a taller waveform; 0.34.0: wider for Mono / Stereo; 1.4.0: a row for the format
float levelDb (float x) { return x > 0.0f ? 20.0f * std::log10 (x) : -120.0f; }
float fromDbLin (float db) { return std::pow (10.0f, db / 20.0f); }
bool contains (const std::vector<std::string>& list, const std::string& s) { return std::find (list.begin(), list.end(), s) != list.end(); }
// (temporary aggregate devices that some audio apps create while they scan: never offered)
bool isTemporaryAggregate (const std::string& name) { return text::startsWith (name, "_Juce"); }
const ui::Color scaleText = colours::muted;
std::filesystem::path musicFolder() { return platform::musicFolder(); }
}

RecordWindow::RecordWindow (Settings& s) : settings (s)
{
    for (auto* l : { &deviceLabel, &channelsLabel, &rateLabel, &bitsLabel, &formatLine, &folderLine, &status, &hint })
    {
        l->setFont (uiFont (13.0f));
        l->setColour (colours::textSoft);
        addAndMakeVisible (*l);
    }
    hint.setColour (colours::muted);
    hint.setFont (uiFont (12.0f));
    hint.setText ("For voice: peaks around -12 dB leave room; the red end means too loud. Speak at a steady distance.");
    formatLine.setColour (colours::muted);
    folderLine.setColour (colours::muted);
    for (auto* c : std::initializer_list<ui::Component*> { &device, &channels, &rate, &bits, &mono, &stereo, &detect, &changeFolder, &record, &close })
        addAndMakeVisible (*c);
    // 0.34.0 (the owner): Mono / Stereo on the top row; the channel menu then lists only single inputs or only proper
    // pairs (left odd, right even: 1+2, 3+4 ...)
    for (auto* b : { &mono, &stereo })
    {
        b->setClickingTogglesState (false);
        b->setColours ({}, colours::cream, {}, colours::creamText);   // 1.1.0: the chosen one lit cream, as a key
    }
    mono.setConnectedEdges (ui::TextButton::right);
    stereo.setConnectedEdges (ui::TextButton::left);
    mono.setTooltip ("Record one input");
    stereo.setTooltip ("Record a pair of inputs: left = the odd one, right = the even one (1+2, 3+4 ...)");
    mono.onClick = [this] { setStereo (false); };
    stereo.onClick = [this] { setStereo (true); };
    record.setRaised (ui::argb (0xffd6342c), colours::white);   // 1.1.0: a raised red key
    record.setTooltip ("Start recording (Space); press again to stop: the take opens in a new tab and this window closes");
    detect.setTooltip ("Play or sing into the input you want: Wuv listens to every input of your audio interfaces "
                       "and picks the loudest clear one; if nothing there, the Mac's other microphones (built-in, display, webcam)");
    // takes are temporary (Wuv's own folder) until saved: Save moves them to the save folder (0.18.0, the owner)
    folder = temporaryRecordingsFolder (settings);
    showSaveFolder();

    device.onChange = [this] { settings.setValue ("recordDevice", device.getText()); fillChannels (settings.getValue ("recordChannels")); openInput(); };
    channels.onChange = [this]
    {
        const int i = channels.getSelectedId() - 1;
        if (i >= 0 && i < (int) options.size()) settings.setValue ("recordChannels", audioinputs::channelsText (options[(size_t) i].channels));
        openInput();
    };
    rate.onChange = [this] { rateChosen(); };
    bits.onChange = [this]
    {
        const int id = bits.getSelectedId();
        settings.setValue (formatKey ("recordBits"), id == automaticId ? 0 : id);
        openInput();
    };
   #if defined (__APPLE__)
    rate.setTooltip ("The rate to record at. Automatic leaves the device as it is. Any other choice switches the device itself, "
                     "for every app that uses it. Wuv remembers it for this device");
   #else
    rate.setTooltip ("The recording's rate. Windows runs the device at its own rate and converts. Wuv remembers it for this device");
   #endif
    bits.setTooltip ("The recording's bit depth. 24-bit suits every microphone; 16-bit makes smaller files; 32-bit float "
                     "helps only with an interface that records in float itself. Wuv remembers it for this device");
    detect.onClick = [this] { if (scanner != nullptr) stopDetect (false); else startDetect(); };
    changeFolder.onClick = [this]
    {
        const auto now = chosenSaveFolder (settings);
        ui::OpenSpec spec;
        spec.title = "The folder Wuv saves your files in";
        spec.startIn = ! now.empty() ? now : musicFolder();
        spec.folders = true;
        ui::chooseToOpen (spec, [this, alive = watch.handle()] (std::vector<std::filesystem::path> chosen)
        {
            if (alive.expired() || chosen.empty()) return;
            settings.setValue ("saveFolder", chosen.front().string());
            showSaveFolder();
        });
    };
    record.onClick = [this] { if (recorder.isRecording()) stopRecording(); else startRecording(); };
    close.onClick = [this] { if (onClose) onClose(); };
    recorder.onDevicesChanged = [this] { devicesChanged = true; quietSince = ui::milliseconds(); };   // (any thread)

    // the last input, else the audio interface with the most inputs, else the Mac's default input
    std::string start = settings.getValue ("recordDevice");
    if (start.empty() || ! contains (recorder.inputDevices(), start))
    {
        int most = -1;
        const auto interfaces = recorder.audioInterfaces();
        for (const auto& c : audioinputs::Recorder::connections())
            if (contains (interfaces, c.name) && c.inputs > most) { most = c.inputs; start = c.name; }
        if (start.empty()) start = audioinputs::Recorder::defaultInput();
    }
    fillDevices (start);
    detect.setEnabled (! recorder.inputDevices().empty());
    setSize (width, height);
    startTimerHz (30);
}

RecordWindow::~RecordWindow()
{
    stopTimer();
    if (scanner != nullptr) scanner->stop();
    if (recorder.isRecording()) stopRecording();
    recorder.close();
}

void RecordWindow::fillDevices (const std::string& select)
{
    device.clear();
    const auto list = recorder.inputDevices();
    for (size_t i = 0; i < list.size(); ++i)
        if (! isTemporaryAggregate (list[i])) device.addItem (list[i], (int) i + 1);
    for (int i = 0; i < device.getNumItems(); ++i)
        if (device.getItemText (i) == select) device.setSelectedId (device.getItemId (i));
    if (device.getSelectedId() == 0 && device.getNumItems() > 0) device.setSelectedId (device.getItemId (0));
    fillChannels (settings.getValue ("recordChannels"));
    openInput();
}

// 1.4.0: the two format menus for the chosen device, with what was chosen for it (nothing: Automatic)
void RecordWindow::fillFormat()
{
    const auto info = recorder.describe (device.getText());
    const auto automatic = audioinputs::chooseFormat (info.rates, info.bits);
    auto kHz = [] (double r) { char t[32]; std::snprintf (t, sizeof (t), "%g kHz", r / 1000.0); return std::string (t); };
    rate.clear();
    rate.addItem ("Automatic (" + kHz (automatic.rate) + ")", automaticId);
    rate.addSeparator();
    for (const double r : recorder.ratesToOffer (device.getText()))
        rate.addItem (kHz (r), (int) std::lround (r));   // (each rate's id is the rate)
    const int wanted = settings.getIntValue (formatKey ("recordRate"), 0);
    rate.setSelectedId (automaticId);
    for (int i = 0; i < rate.getNumItems(); ++i)
        if (wanted > 0 && rate.getItemId (i) == wanted) rate.setSelectedId (wanted);
    bits.clear();
    bits.addItem ("Automatic (" + std::to_string (automatic.bits) + "-bit)", automaticId);
    bits.addSeparator();
    bits.addItem ("16-bit", 16);
    bits.addItem ("24-bit", 24);
    bits.addItem ("32-bit float", 32);
    const int depth = settings.getIntValue (formatKey ("recordBits"), 0);
    bits.setSelectedId (depth == 16 || depth == 24 || depth == 32 ? depth : automaticId);
}

void RecordWindow::rateChosen()
{
    if (recorder.isRecording() || scanner != nullptr) return;
    const auto name = device.getText();
    const int id = rate.getSelectedId();
    const int previous = settings.getIntValue (formatKey ("recordRate"), 0);
    settings.setValue (formatKey ("recordRate"), id == automaticId ? 0 : id);
    if (id == automaticId)
    {
        // back to Automatic: the device goes back to the rate it had before Wuv switched it - unless something else
        // has switched it since
        const int before = settings.getIntValue (formatKey ("recordRateBefore"), 0);
        settings.setValue (formatKey ("recordRateBefore"), 0);
        if (before > 0 && previous > 0 && std::lround (audioinputs::Recorder::deviceRate (name)) == previous)
        {
            recorder.close();
            audioinputs::Recorder::setDeviceRate (name, before);
        }
    }
    openInput();
}

void RecordWindow::selectFormat (double r, int b)
{
    settings.setValue (formatKey ("recordBits"), b);
    fillFormat();
    rate.setSelectedId (r > 0 ? (int) std::lround (r) : automaticId);
    rateChosen();
}

void RecordWindow::setStereo (bool on)
{
    if (recorder.isRecording() || scanner != nullptr) return;
    const int i = channels.getSelectedId() - 1;
    const auto current = i >= 0 && i < (int) options.size() ? options[(size_t) i].channels
                                                            : audioinputs::channelsFrom (settings.getValue ("recordChannels"));
    settings.setValue ("recordStereo", on);
    fillChannels (audioinputs::channelsText (current));
    const int now = channels.getSelectedId() - 1;
    if (now >= 0 && now < (int) options.size()) settings.setValue ("recordChannels", audioinputs::channelsText (options[(size_t) now].channels));
    openInput();
}

void RecordWindow::enableInputs (bool on)
{
    device.setEnabled (on);
    channels.setEnabled (on);
    rate.setEnabled (on);
    bits.setEnabled (on);
    mono.setEnabled (on);
    stereo.setEnabled (on && inputCount >= 2);
}

void RecordWindow::fillChannels (const std::string& select)
{
    fillFormat();
    channels.clear();
    const auto info = recorder.describe (device.getText());
    inputCount = (int) info.channels.size();
    const auto remembered = audioinputs::channelsFrom (select);
    const bool wantStereo = settings.containsKey ("recordStereo") ? settings.getBoolValue ("recordStereo")
                                                                   : recordchannels::startsStereo (remembered, inputCount);
    const bool isStereo = wantStereo && inputCount >= 2;
    mono.setToggleState (! isStereo);
    stereo.setToggleState (isStereo);
    enableInputs (! recorder.isRecording() && scanner == nullptr);
    options.clear();
    for (auto& o : audioinputs::channelOptions (info.channels))
        if ((int) o.channels.size() == (isStereo ? 2 : 1)) options.push_back (o);
    int bank = -1;
    const bool banks = (int) info.channels.size() > audioinputs::bankSize;
    for (size_t i = 0; i < options.size(); ++i)
    {
        if (banks && options[i].bank != bank)
        {
            bank = options[i].bank;
            channels.addSectionHeading ("Inputs " + std::to_string (bank * audioinputs::bankSize + 1) + "-"
                                        + std::to_string (std::min ((int) info.channels.size(), (bank + 1) * audioinputs::bankSize)));
        }
        channels.addItem (options[i].text, (int) i + 1);
    }
    // the remembered input in this mode (a stereo pair always 1+2, 3+4 ...), else the first
    const int match = audioinputs::findOption (options, recordchannels::forMode (remembered, isStereo, inputCount));
    if (! options.empty()) channels.setSelectedId ((match >= 0 ? match : 0) + 1);
}

void RecordWindow::openInput()
{
    if (recorder.isRecording() || scanner != nullptr) return;
    const int i = channels.getSelectedId() - 1;
    if (! (i >= 0 && i < (int) options.size())) { formatLine.setText ("This device has no inputs"); return; }
    error = {};
    const auto name = device.getText();
    recorder.wantedRate = rate.getSelectedId() > automaticId ? (double) rate.getSelectedId() : 0.0;   // 1.4.0 (0: nothing chosen)
    recorder.wantedBits = bits.getSelectedId() > automaticId ? bits.getSelectedId() : 0;
    const int before = recorder.wantedRate > 0 ? (int) std::lround (audioinputs::Recorder::deviceRate (name)) : 0;
    const bool opened = recorder.open (name, options[(size_t) i].channels, error);
    if (before > 0 && std::lround (audioinputs::Recorder::deviceRate (name)) != before
        && settings.getIntValue (formatKey ("recordRateBefore"), 0) == 0)
        settings.setValue (formatKey ("recordRateBefore"), before);   // Wuv switched it: Automatic switches it back
    if (opened)
    {
        const auto format = recorder.recordingFormat();
        auto line = "Records " + audioinputs::formatText (format, recorder.numChannels()) + " WAV";
        if (recorder.wantedRate > 0 && std::abs (format.rate - recorder.wantedRate) > 0.5)
            line += " - the device didn't switch (an outside clock, or another app, may be holding it)";
        else if (const int own = recorder.wantedBits > 16 ? recorder.describe (name).bits : 0; own > 0 && own <= 16)
            line += " - the device itself gives " + std::to_string (own) + "-bit";
        formatLine.setText (line);
    }
    else
        formatLine.setText ("Can't open it: " + error);
    meter = {}; hold = {}; clipped = false;
    recorder.resetPeaks();
    // 0.28.0 (the owner): the room is measured again only when the input or its channels change (not when the device
    // list is merely refreshed), then the thresholds stay put
    const auto input = recorder.isOpen() ? device.getText() + "|" + std::to_string (channels.getSelectedId()) : std::string();
    if (input != roomInput || input.empty())
    {
        roomInput = input;
        lastTick = ui::milliseconds();
        levelWatch.measureRoom();
    }
}

void RecordWindow::selectInput (const std::string& dev, const std::string& chans)
{
    settings.setValue ("recordChannels", chans);
    settings.setValue ("recordStereo", audioinputs::channelsFrom (chans).size() == 2);
    fillDevices (dev);   // (fillChannels picks the remembered input in its mode: "2+3" -> 1+2)
}

void RecordWindow::startRecording()
{
    if (! recorder.isOpen() || recorder.wantedRate > 0) openInput();   // (a chosen rate: another app may have switched the device since)
    if (! recorder.isOpen()) return;
    std::error_code ec;
    std::filesystem::create_directories (folder, ec);
    currentFile = audioinputs::uniqueFile (folder, audioinputs::recordingName (std::chrono::system_clock::now()));
    error = {};
    if (! recorder.startWriting (currentFile, error))
    {
        status.setText ("Can't record: " + error);
        return;
    }
    clipped = false;
    recorder.resetPeaks();
    levelWatch.startTake();
    lastTick = ui::milliseconds();
    record.setButtonText ("Stop");
    enableInputs (false);
    detect.setEnabled (false);
    status.setText ("Recording to " + currentFile.filename().string());
}

void RecordWindow::stopRecording()
{
    if (! recorder.isRecording()) return;
    const double seconds = recorder.seconds();
    const int lost = recorder.dropouts();
    recorder.stopWriting();
    record.setButtonText ("Record");
    enableInputs (true);
    detect.setEnabled (! recorder.inputDevices().empty());
    std::string msg = "Recorded " + text::fixed (seconds, 1) + " s: opened in a new tab - Save keeps it";
    if (lost > 0) msg << " - " << lost << " blocks lost (the disk was too slow)";
    status.setText (msg);
    std::error_code ec;
    if (onRecorded && std::filesystem::is_regular_file (currentFile, ec)) onRecorded (currentFile);
}

// ------------------------------------------------------------------------------------------------ Auto Detect
std::vector<std::string> RecordWindow::otherMicrophones (const std::vector<std::string>& interfaces)
{
    std::vector<std::string> list;
    for (const auto& c : audioinputs::Recorder::connections())
    {
        const auto& name = c.name;
        const auto& transport = c.transport;
        if (c.inputs <= 0 || text::trim (name).empty() || contains (interfaces, name) || isTemporaryAggregate (name)) continue;
        // not virtual (Zoom's, loopbacks), aggregates, Bluetooth (it would switch headphones to call quality) or AirPlay
        if (transport == "Virtual" || transport == "Aggregate" || text::startsWith (transport, "Bluetooth") || transport == "AirPlay") continue;
        list.push_back (name);
    }
    return list;
}

bool RecordWindow::startPhase (int p)
{
    if (scanner != nullptr) scanner->stop();
    scanner = std::make_unique<audioinputs::InputScanner>();
    std::vector<std::string> skipped;
    phase = p;
    detectTicks = 0;
    settle = -1;
    const bool started = scanner->start (phaseDevices[(size_t) p], skipped);
    if (! skipped.empty()) std::cerr << "Auto Detect skipped: " << text::join (skipped, "; ") << std::endl;
    return started;
}

void RecordWindow::startDetect()
{
    recorder.close();   // the scan opens the devices with all their inputs
    phaseDevices[0] = recorder.audioInterfaces();
    phaseDevices[1] = otherMicrophones (phaseDevices[0]);
    found = {};
    const bool started = (! phaseDevices[0].empty() && startPhase (0)) || (! phaseDevices[1].empty() && startPhase (1));
    if (! started)
    {
        scanner.reset();
        status.setText ("Auto Detect couldn't open any input device");
        openInput();
        return;
    }
    detect.setButtonText ("Cancel");
    record.setEnabled (false);
    enableInputs (false);
    status.setText ("Make some noise! Play or sing into the input you want to record.");
}

void RecordWindow::stopDetect (bool use)
{
    if (scanner == nullptr) return;
    scanner->stop();
    scanner.reset();
    detect.setButtonText ("Auto Detect");
    record.setEnabled (true);
    enableInputs (true);
    if (use && ! found.channels.empty())
    {
        // a stereo find is always a proper pair (left odd, right even)
        if (found.channels.size() == 2) found.channels = recordchannels::pairOf (found.channels.front(), found.channels.front() + 2);
        settings.setValue ("recordStereo", found.channels.size() == 2);
        settings.setValue ("recordChannels", audioinputs::channelsText (found.channels));
        fillDevices (found.device);   // (always reopens the input: Chop 0.50.3's lesson)
        status.setText ("Found it: " + found.device + ", " + (found.channels.size() == 2 ? "inputs " : "input ")
                        + audioinputs::channelsText (found.channels));
    }
    else
    {
        openInput();
        if (! use) status.setText ({});
    }
}

// ------------------------------------------------------------------------------------------------ live
void RecordWindow::timerCallback()
{
    if (devicesChanged && scanner == nullptr && ! recorder.isRecording()
        && ui::milliseconds() - quietSince > 1000.0)
    {
        devicesChanged = false;
        fillDevices (device.getText());
    }
    if (scanner != nullptr)
    {
        ++detectTicks;
        // the loudest input right now, and what Auto Detect makes of it
        float best = -120.0f;
        int bestSource = -1, bestChannel = -1;
        const auto& src = scanner->sources();
        for (size_t s2 = 0; s2 < src.size(); ++s2)
            for (int c = 0; c < src[s2].channels; ++c)
                if (const float db = scanner->levelDb ((int) s2, c); db > best) { best = db; bestSource = (int) s2; bestChannel = c; }
        const int secondsLeft = std::max (0, phaseSeconds - detectTicks / 30);
        std::vector<std::string> names;
        for (const auto& x : src) names.push_back (x.device);
        detectLine = (phase == 0 ? "Your audio interface" + std::string (names.size() > 1 ? "s" : "") + ": " : std::string ("The Mac's other microphones: "))
                     + text::join (names, ", ") + "  (" + std::to_string (secondsLeft) + " s)";
        bool sounding = false;
        if (bestSource >= 0 && best > -100.0f)
        {
            const auto* det = scanner->detector (bestSource);
            const bool learned = detectTicks > 15;   // (the detector ignores the first 0.25 s and learns each input's floor)
            const float overFloor = det != nullptr ? best - det->floorDb (bestChannel) : 0.0f;
            const float score = det != nullptr ? det->score (bestChannel) : 0.0f;
            sounding = learned && best >= -70.0f && score >= 3.0f;
            const std::string verdict = best < -70.0f ? "quiet (nothing plugged in or playing?)"
                                      : ! learned ? "listening..."
                                      : score >= 3.0f ? "sounding - listening a moment more"
                                      : overFloor < 6.0f ? "steady (a hum or playback): not counted"
                                      : "listening...";
            detectLine << "\nLoudest: " << src[(size_t) bestSource].device << " - Input " << (bestChannel + 1) << ", "
                       << (int) std::lround (best) << " dB - " << verdict;
        }
        const auto b = scanner->best();
        if (! b.channels.empty() && settle < 0) settle = 12;   // 0.4 s more: a stereo partner, a louder input
        if (settle > 0 && --settle == 0) { found = scanner->best(); stopDetect (true); }
        else if (detectTicks > 30 * (sounding ? phaseSecondsSounding : phaseSeconds))
        {
            if (phase == 0 && ! phaseDevices[1].empty() && startPhase (1))
                status.setText ("Nothing clear on your audio interface: now trying the Mac's other microphones.");
            else
            {
                stopDetect (false);
                status.setText ("Nothing clear heard (only steady sound, or none) on any input: choose the input yourself, or play and try again.");
            }
        }
        repaint();
        return;
    }
    float tickPeak = 0.0f;
    for (int c = 0; c < 2; ++c)
    {
        const float p = c < recorder.numChannels() ? recorder.takePeak (c) : 0.0f;
        tickPeak = std::max (tickPeak, p);
        meter[(size_t) c] = std::max (p, meter[(size_t) c] * 0.85f);
        if (p >= hold[(size_t) c]) { hold[(size_t) c] = p; holdAge[(size_t) c] = 0; }
        else if (++holdAge[(size_t) c] > 45) hold[(size_t) c] = std::max (0.0f, hold[(size_t) c] * 0.9f);
        if (p >= 0.999f) clipped = true;
    }
    {   // 0.27.0: watched while listening too, so the threshold lines know the room; warnings only while recording
        const double t = ui::milliseconds();
        levelWatch.add (tickPeak, lastTick > 0.0 ? (t - lastTick) / 1000.0 : 1.0 / 30.0);
        lastTick = t;
    }
    repaint();   // (the waveform, the meters and the time)
}

void RecordWindow::paint (ui::Painter& g)
{
    // 1.1.0 (the owner's new look): a grey chassis; everything but Record / Close on a dark panel set into it, its
    // sections divided by thin lines
    const auto inner = ui::paintChassis (g, getLocalBox(), 57.0f);
    g.setColour (ui::Color::black().withAlpha (0.55f));
    for (float y : { (folderLine.getBox().getBottom() + timeArea.getY()) / 2, (timeArea.getBottom() + waveArea.getY()) / 2,
                     (waveArea.getBottom() + meterArea.getY()) / 2 - 2.0f })
        g.fillRect (inner.getX(), std::round (y), inner.getWidth(), 1.0f);

    // the rolling waveform: one 10 ms bin per pixel, grey while listening, red while recording. 1.1.0 (the owner's new
    // look): a dark sunken panel with a faint grid
    g.setColour (ui::argb (0xff15171b));   // (as the owner's design: a plain dark panel here, no picture tube)
    g.fillRoundedRect (waveArea, 6.0f);
    g.setColour (ui::Color::black().withAlpha (0.6f));
    g.raw().drawShadow (eacp::UI::ShadowShape (waveArea, 6.0f, { 0.0f, 1.0f }, 5.0f, 0.0f, true));
    g.setColour (ui::argb (0xff2c3037));
    g.drawRoundedRect (waveArea.reduced (0.5f), 6.0f, 1.0f);
    if (scanner != nullptr)
    {
        g.setColour (colours::text);
        g.setFont (uiFont (20.0f, true));
        g.drawText ("Make some noise!", waveArea.withTrimmedBottom (std::floor (waveArea.getHeight() / 2)), ui::Align::centredBottom);
        g.setFont (uiFont (13.5f));
        g.setColour (colours::accentLight);
        g.drawWrapped (detectLine, waveArea.withTrimmedTop (std::floor (waveArea.getHeight() / 2) + 6).reduced (16, 0), ui::Align::centredTop);
    }
    else
    {
        const float mid = waveArea.getCentreY(), half = waveArea.getHeight() * 0.5f - 6.0f;
        // 0.33.0 (the owner): heights are linear, as on the main screen (0.27.0-0.32.1 drew them in dB); the scale names
        // the levels in dB at their linear heights, as the main screen's does
        const auto scale = waveArea.withWidth (waveScaleWidth);
        g.setColour (ui::argb (0xff16181c));
        g.fillRect (scale.reduced (0, 3).withTrimmedLeft (3));
        g.setFont (monoFont (10.0f));
        g.setColour (scaleText);
        auto yOf = [&] (float db, float side) { return mid - side * half * std::clamp (fromDbLin (db), 0.0f, 1.0f); };
        for (int db : { 0, -6, -12 })
            for (float side : { 1.0f, -1.0f })
                g.drawText (std::to_string (db), ui::Box (scale.getX(), yOf ((float) db, side) - 6.0f, (float) waveScaleWidth - 5.0f, 12.0f), ui::Align::right);
        g.drawText ("-inf", ui::Box (scale.getX(), mid - 6.0f, (float) waveScaleWidth - 5.0f, 12.0f), ui::Align::right);

        const auto written = recorder.binsWritten();
        const int x0 = (int) waveArea.getX() + waveScaleWidth + 2, w = (int) waveArea.getRight() - 6 - x0;
        g.setColour (ui::Color::white().withAlpha (0.05f));   // the grid: the scale's levels, and every 10th of the width
        for (int db : { 0, -6, -12 })
            for (float side : { 1.0f, -1.0f })
                g.fillRect ((float) x0, yOf ((float) db, side), (float) w, 1.0f);
        for (int k = 1; k < 10; ++k)
            g.fillRect ((float) x0 + std::round ((float) w * (float) k / 10.0f), waveArea.getY() + 6.0f, 1.0f, waveArea.getHeight() - 12.0f);
        const auto red = ui::argb (0xffff5a4a);
        for (const auto& [spread, alpha] : { std::pair { 4.0f, 0.07f }, std::pair { 2.0f, 0.12f } })   // the glow (as the main window's)
        {
            g.setColour (red.withAlpha (alpha));
            for (int x = 0; x < w; ++x)
            {
                const auto index = written - w + x;
                if (index < 0 || index < written - audioinputs::Recorder::waveBins) continue;
                const auto bin = recorder.bin (index);
                if (! bin.recorded) continue;
                const float a = mid - std::clamp (bin.hi, -1.0f, 1.0f) * half, b = mid - std::clamp (bin.lo, -1.0f, 1.0f) * half;
                g.fillRect ((float) (x0 + x) - spread * 0.5f, std::min (a, b) - spread, 1.0f + spread, std::abs (b - a) + 2 * spread);
            }
        }
        for (int x = 0; x < w; ++x)
        {
            const auto index = written - w + x;
            if (index < 0 || index < written - audioinputs::Recorder::waveBins) continue;
            const auto bin = recorder.bin (index);
            // linear heights, as on the main screen
            auto heightOf = [] (float v) { return std::clamp (std::abs (v), 0.0f, 1.0f); };
            const float top = mid - heightOf (bin.hi) * half * (bin.hi >= 0 ? 1.0f : -1.0f);
            const float bottom = mid - heightOf (bin.lo) * half * (bin.lo >= 0 ? 1.0f : -1.0f);
            g.setColour (bin.recorded ? red : ui::argb (0xff6b727c));
            g.fillRect ((float) (x0 + x), std::min (top, bottom), 1.0f, std::max (1.0f, std::abs (bottom - top)));
        }

        // 0.27.0 (the owner): the warnings' thresholds, mirrored: clipping (red), too quiet (cream since 1.1.2, dashed; it
        // follows the room tone), noisy room (a dim stone since 1.1.2, dashed)
        const float lx0 = (float) x0, lx1 = waveArea.getRight() - 6.0f;
        g.setFont (uiFont (10.5f, true));
        {   // 0.28.0: the room noise, measured once per input (the lines wait for it)
            g.setColour (ui::argb (0xffa0a6ae));
            const auto line = levelWatch.roomMeasured()
                ? "room noise " + (levelWatch.roomDb() < LevelWatch::digitalSilenceDb ? std::string ("silent (gated)")
                                                                                   : std::to_string ((int) std::lround (levelWatch.roomDb())) + " dB")
                : "measuring the room noise... " + std::to_string ((int) std::lround (levelWatch.measuringProgress() * 100.0)) + "%";
            g.drawText (line, ui::Box (lx0 + 6.0f, waveArea.getBottom() - 22.0f, 260.0f, 12.0f), ui::Align::left);
        }
        for (const auto& line : thresholdLines())
            for (float side : { 1.0f, -1.0f })
            {
                const float y = yOf (line.db, side);
                g.setColour (line.colour);
                if (line.dashed) g.drawDashedLine (lx0, y, lx1, y, 6.0f, 4.0f, 1.5f);
                else g.fillRect (lx0, y - 0.75f, lx1 - lx0, 1.5f);
                if (side > 0.0f)   // names above the upper lines; the noisy room's at the left (it can sit on the too quiet line)
                    g.drawText (line.name, ui::Box (line.nameLeft ? lx0 + 6.0f : lx1 - 120.0f, line.db >= -0.5f ? y + 2.0f : y - 14.0f, 114.0f, 12.0f),
                                line.nameLeft ? ui::Align::left : ui::Align::right);
            }
    }

    if (const auto w = levelWarning(); w != LevelWatch::Warning::none) paintLevelWarning (g, w);

    // meters: a bar per channel, -60..0 dB (cream LEDs, red over -3), with a peak-hold line
    const int n = std::max (1, recorder.numChannels());
    auto m = meterArea;
    const float barH = std::floor ((m.getHeight() - 22 - (float) (n - 1) * 6) / (float) n);
    auto xOf = [&] (float lin) { return m.getX() + 30.0f + (m.getWidth() - 30.0f) * std::clamp ((levelDb (lin) + 60.0f) / 60.0f, 0.0f, 1.0f); };
    for (int c = 0; c < n; ++c)
    {
        const ui::Box bar (m.getX() + 30.0f, m.getY() + (float) c * (barH + 6), m.getWidth() - 30.0f, barH);
        g.setColour (colours::field);
        g.fillRoundedRect (bar, 3.0f);
        const float x = xOf (meter[(size_t) c]);
        // 1.1.0 (the owner: not green): LED segments as the main window's meters, dim cream on the left to bright cream (1.1.1), red from -3
        auto leds = [&] (float alpha)
        {
            auto grad = eacp::UI::Gradient::linear ({ bar.getX(), 0.0f }, colours::ledLow.withAlpha (alpha),
                                                    { bar.getRight(), 0.0f }, colours::ledRed.withAlpha (alpha));
            grad.addStop ((xOf (fromDbLin (-36.0f)) - bar.getX()) / bar.getWidth(), colours::ledMid.withAlpha (alpha));
            grad.addStop ((xOf (fromDbLin (-6.0f)) - bar.getX()) / bar.getWidth(), colours::ledHigh.withAlpha (alpha));
            grad.addStop ((xOf (fromDbLin (-3.0f)) - bar.getX()) / bar.getWidth(), colours::ledRed.withAlpha (alpha));
            return grad;
        };
        g.raw().setGradient (leds (0.1f));   // the unlit LEDs
        g.fillRect (bar.reduced (2.0f));
        g.raw().setGradient (leds (1.0f));
        g.fillRect (bar.reduced (2.0f).withRight (std::max (bar.getX() + 2.0f, x)));
        g.setColour (colours::field);        // (ends the gradient) the gaps between segments, every 5 pt
        for (float sx = bar.getX() + 2.0f + 5.0f; sx < bar.getRight() - 2.0f; sx += 5.0f)
            g.fillRect (sx - 1.5f, bar.getY(), 1.5f, bar.getHeight());
        g.setColour (colours::text);
        g.fillRect (xOf (hold[(size_t) c]) - 1.0f, bar.getY(), 2.0f, bar.getHeight());
        g.setColour (colours::muted);
        g.setFont (uiFont (11.0f, true));
        g.drawText (n == 2 ? (c == 0 ? "L" : "R") : "M", ui::Box (m.getX(), bar.getY(), 24.0f, bar.getHeight()), ui::Align::left);
    }
    {   // 0.27.0 (the owner): the same thresholds across the meters
        const float y0 = m.getY() - 2.0f, y1 = m.getY() + (float) n * barH + (float) (n - 1) * 6 + 2.0f;
        for (const auto& line : thresholdLines())
        {
            const float x = std::min (xOf (fromDbLin (line.db)), m.getRight() - 1.0f);
            g.setColour (line.colour);
            if (line.dashed) g.drawDashedLine (x, y0, x, y1, 4.0f, 3.0f, 1.5f);
            else g.fillRect (x - 1.0f, y0, 2.0f, y1 - y0);
        }
    }
    g.setFont (monoFont (10.0f));
    g.setColour (scaleText);
    for (int db : { -60, -48, -36, -24, -12, -6, -3, 0 })
    {
        const float x = xOf (fromDbLin ((float) db));
        g.drawText (std::to_string (db), ui::Box (x - 16.0f, m.getBottom() - 14.0f, 32.0f, 12.0f), ui::Align::centred, false);
    }
    if (clipped)
    {
        g.setColour (colours::danger);
        g.setFont (uiFont (12.0f, true));
        auto top = meterArea;
        g.drawText ("CLIPPED", top.removeFromTop (barH).withTrimmedLeft (meterArea.getWidth() - 70), ui::Align::right);
    }

    // the time and what is happening. 1.1.0 (the owner's new look): red digits on a dark display, a glowing red light
    const bool recording = recorder.isRecording();
    const auto timeText = formatTime ((int64) std::llround (recorder.seconds() * 1000.0), 1000.0);
    const auto timeFont = monoFont (30.0f);
    const auto display = ui::Box (timeArea.getX() - 6.0f, timeArea.getY() - 4.0f, std::ceil (ui::textWidth (timeText, timeFont)) + 16.0f, timeArea.getHeight() + 8.0f);
    g.setColour (ui::argb (0xff0c0d0f));
    g.fillRoundedRect (display, 5.0f);
    if (recording)
    {
        const auto c = display.getCentre();
        g.raw().setGradient (eacp::UI::Gradient::radial (c, colours::ledRed.withAlpha (0.16f), { c.x + display.getWidth() * 0.55f, c.y }, colours::ledRed.withAlpha (0.0f)));
        g.fillRoundedRect (display, 5.0f);
    }
    g.setColour (ui::Color::black().withAlpha (0.6f));   // (ends the gradient) sunk into the panel
    g.raw().drawShadow (eacp::UI::ShadowShape (display, 5.0f, { 0.0f, 1.0f }, 4.0f, 0.0f, true));
    g.setFont (timeFont);
    g.setColour (recording ? colours::ledRed : colours::ledRed.withAlpha (0.45f));
    g.drawText (timeText, timeArea, ui::Align::left);
    g.setFont (uiFont (13.0f, true));
    const std::string state = recording ? std::string ("\xe2\x97\x8f RECORDING") : recorder.isOpen() ? std::string ("Listening") : std::string();
    g.setColour (recording ? colours::ledRed : colours::textSoft);
    g.drawText (state, timeArea, ui::Align::right);
    if (recording)   // the light, left of the words
    {
        const float d = 16.0f, lx = timeArea.getRight() - std::ceil (ui::textWidth (state, uiFont (13.0f, true))) - 14.0f - d;
        const auto led = ui::Box (lx, timeArea.getCentreY() - d / 2, d, d);
        const auto c = led.getCentre();
        g.raw().setGradient (eacp::UI::Gradient::radial (c, colours::ledRed.withAlpha (0.5f), { c.x + d * 1.4f, c.y }, colours::ledRed.withAlpha (0.0f)));
        g.fillEllipse (led.expanded (d * 0.9f));
        g.setColour (colours::ledRed);
        g.fillEllipse (led);
    }
}

std::vector<RecordWindow::ThresholdLine> RecordWindow::thresholdLines() const
{
    if (! levelWatch.roomMeasured()) return { { 0.0f, colours::danger, false, "clipping", false } };
    return { { 0.0f, colours::danger, false, "clipping", false },
             // 1.1.2 (the owner: in the new scheme's colours; told apart by lightness): noisy room a dim stone, too
             // quiet the keys' cream; clipping stays red (the meters' red end)
             { LevelWatch::roomTooLoudDb, ui::argb (0xff9a917f), true, "noisy room", true },
             { levelWatch.quietLineDb(), colours::ledMid, true, "too quiet", false } };
}

LevelWatch::Warning RecordWindow::levelWarning() const
{
    if (forcedWarning != LevelWatch::Warning::none) return forcedWarning;
    return recorder.isRecording() ? levelWatch.warning() : LevelWatch::Warning::none;
}

// Option A of the mockup (the owner, 2026-12-08): the waveform dims, and a dark band across its middle says what is
// wrong (28 pt; red for too loud, amber for a noisy room or too quiet) and what to do. The take goes on.
void RecordWindow::paintLevelWarning (ui::Painter& g, LevelWatch::Warning w)
{
    const bool loud = w == LevelWatch::Warning::tooLoud;
    const auto colour = loud ? colours::danger : colours::amber;
    const auto area = waveArea;
    g.setColour (colours::lane.withAlpha (0.45f));   // the waveform dims a little
    g.fillRoundedRect (area, 6.0f);
    auto band = area.withSizeKeepingCentre (area.getWidth(), 64.0f);
    g.setColour (ui::argb (0xff0e0f12).withAlpha (0.86f));
    g.fillRect (band);
    g.setColour (colour);
    g.fillRect (band.withHeight (1.0f));
    g.fillRect (band.withTop (band.getBottom() - 1.0f));
    auto inner = band.reduced (22.0f, 0.0f);
    // the warning triangle
    auto icon = inner.removeFromLeft (30.0f).withSizeKeepingCentre (30.0f, 30.0f);
    {
        ui::PathBuilder tri;
        tri.moveTo ({ icon.getCentreX(), icon.getY() + 3.0f });
        tri.lineTo ({ icon.getX() + 1.5f, icon.getBottom() - 3.0f });
        tri.lineTo ({ icon.getRight() - 1.5f, icon.getBottom() - 3.0f });
        tri.close();
        g.strokePath (tri, 2.4f);
        g.fillRect (icon.getCentreX() - 1.2f, icon.getY() + 12.0f, 2.4f, 7.0f);
        g.fillEllipse ({ icon.getCentreX() - 1.5f, icon.getY() + 21.5f, 3.0f, 3.0f });
    }
    inner.removeFromLeft (14.0f);
    g.setFont (uiFont (28.0f, true));
    const bool noisy = w == LevelWatch::Warning::noisyRoom;
    g.drawText (loud ? "Too loud: clipping" : noisy ? "Noisy room" : "Too quiet", inner.removeFromTop (inner.getHeight() * 0.6f).withTrimmedTop (6.0f),
                ui::Align::bottomLeft);
    g.setColour (ui::argb (0xffc9ced5));
    g.setFont (uiFont (14.0f));
    // too quiet is measured against the room tone (0.22.0), so the gain doesn't help: being closer does
    g.drawText (loud ? "Turn the input gain down, or move back from the microphone."
                : noisy ? "Loud background noise: turn off fans or air conditioning, or record somewhere quieter."
                        : "Barely above the room's noise: move closer to the microphone, or speak or play louder.",
                inner.withTrimmedTop (3.0f), ui::Align::topLeft);
}

void RecordWindow::resized()
{
    auto r = getLocalBox().reduced (18, 14);
    auto row = r.removeFromTop (30);
    deviceLabel.setBounds (row.removeFromLeft (52));
    detect.setBounds (row.removeFromRight (110));
    row.removeFromRight (10);
    channels.setBounds (row.removeFromRight (200));
    channelsLabel.setBounds (row.removeFromRight (68));
    row.removeFromRight (6);
    stereo.setBounds (row.removeFromRight (62));
    mono.setBounds (row.removeFromRight (56));
    row.removeFromRight (10);
    row.removeFromRight (8);
    device.setBounds (row);
    r.removeFromTop (6);
    auto format = r.removeFromTop (30);   // 1.4.0
    rateLabel.setBounds (format.removeFromLeft (82));
    rate.setBounds (format.removeFromLeft (190));
    format.removeFromLeft (18);
    bitsLabel.setBounds (format.removeFromLeft (68));
    bits.setBounds (format.removeFromLeft (180));
    r.removeFromTop (2);
    formatLine.setBounds (r.removeFromTop (22));
    auto frow = r.removeFromTop (26);
    changeFolder.setBounds (frow.removeFromRight (90).reduced (0, 1));
    folderLine.setBounds (frow);
    r.removeFromTop (10);
    timeArea = r.removeFromTop (40);
    r.removeFromTop (6);
    waveArea = r.removeFromTop (230);
    r.removeFromTop (12);
    meterArea = r.removeFromTop (80);
    r.removeFromTop (6);
    hint.setBounds (r.removeFromTop (20));
    status.setBounds (r.removeFromTop (24));
    auto footer = getLocalBox().removeFromBottom (57).reduced (18, 12);
    record.setBounds (footer.removeFromLeft (120));
    close.setBounds (footer.removeFromRight (90));
}
void RecordWindow::showSaveFolder()
{
    const auto f = chosenSaveFolder (settings);
    folderLine.setText (! f.empty() ? "Takes open in a tab; Save puts them in " + f.string()
                                    : std::string ("Takes open in a tab; Save keeps them (the first Save asks for a folder)"));
    folderLine.setTooltip ("Until you save it, a take is temporary: closing it without saving (or quitting) deletes it");
}
} // namespace wuv
