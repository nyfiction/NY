#pragma once
// The window's dialogs, drawn over it (the rest dimmed): a source's details (its Edit button) and a shot's name and
// size (+ New shot, or a shot's menu). Escape cancels, Return confirms. The card is dragged by its background, to
// see what it covers (the owner, 2026-12-15); each opening starts in the middle.
#include "App.h"

namespace wuvi
{
class Overlay : public ui::Component
{
public:
    Overlay() { setVisible (false); }
    void paint (ui::Painter&) override;
    void resized() override;
    bool keyPressed (const ui::Key&) override;
    void mouseDown (const ui::Mouse&) override;   // (clicks outside the card do nothing)
    void mouseDrag (const ui::Mouse&) override;
    void mouseUp (const ui::Mouse&) override { grabbing = false; }
protected:
    virtual float cardHeight() const = 0;
    virtual void layoutCard (ui::Box card) = 0;
    virtual void confirm() = 0;
    void cancel() { cancelled(); setVisible (false); }
    virtual void cancelled() {}   // (Cancel or Escape: a dialog that changed something live puts it back)
    ui::Box card() const;
    static constexpr float cardW = 440;
    ui::TextButton cancelButton { "Cancel" }, okButton { "Done" };
    void setUpButtons();
    void centreCard() { moved = {}; }   // (each open)
private:
    ui::Point moved, movedAtGrab;   // the card's offset from the middle
    bool grabbing = false;
};

class SourceDialog : public Overlay
{
public:
    explicit SourceDialog (App&);
    void open (const std::string& sourceId);
    void paint (ui::Painter&) override;
private:
    float cardHeight() const override;
    void layoutCard (ui::Box) override;
    void confirm() override;
    void fillChannels();
    void fillChannelList (int firstChannel);   // the channels (mono) or pairs (stereo), `firstChannel` kept if it can be
    App& app;
    std::string id;
    bool video = true;
    VideoKind vkind = VideoKind::display;
    AudioKind akind = AudioKind::input;
    ui::Label nameLabel { "Name" }, captureLabel { "Capture" }, channelsLabel { "Channels" }, info;
    ui::Label widthLabel { "Mono / stereo" };
    ui::ComboBox stereo;        // an input with several channels: 1 mono, 2 stereo
    ui::Label modeLabel { "Shows" };
    ui::ComboBox mode;          // a display source: Desktop / App / Window
    void fillVideoChoices (VideoKind, const VideoSource&);
    ui::Label delayLabel { "Picture delay (ms)" }, delayNote;
    ui::TextField name, delay;
    ui::ComboBox capture, channels;
    ui::ToggleButton cursor { "Show the mouse pointer" };
    ui::TextButton measureButton { "Measure\xE2\x80\xA6" };   // a camera's picture delay, from claps
    void measureDelay();
    bool measuring = false;
    ui::TextButton settingsButton { "Open Privacy Settings\xE2\x80\xA6" };
    // Sharpness (the owner, 2026-12-17): after the picture is made smaller; seen live, put back by Cancel
    ui::Label sharpLabel { "Sharpness (when the picture is made smaller)" };
    ui::Slider sharp;
    ui::TextButton sharpAuto { "Auto" };
    double sharpWas = -1;
    void setSharpness (double value);   // -1: Auto
    void showSharpness();
    void cancelled() override;
    // A camera's mode (the owner, 2026-12-17): its picture sizes, under the camera; Auto first
    ui::Label sizeLabel { "Picture size" };
    ui::ComboBox cameraMode;
    std::vector<CameraMode> modeList;
    void fillModes (int keepW, int keepH);   // for the camera chosen in the menu now (keep: the size to select)
    std::vector<Choice> choices;
    // An audio source's capture menu: every input device, the Mac's sound, each app's sound (and a test tone)
    struct AudioChoice
    {
        AudioKind kind = AudioKind::input;
        std::string device, name;
        std::vector<std::string> channels;   // an input's channels' names
        bool available = true;
    };
    std::vector<AudioChoice> audioChoices;
    const AudioChoice* selectedAudio() const;
};

// Quitting while recording or streaming (the owner, 2026-12-18): asks first. "Stop recording and quit" stops what runs,
// waits for the files to be complete, then quits. Return does nothing here (a stray key must not end a take); Escape
// is Cancel
class QuitDialog : public Overlay
{
public:
    QuitDialog();
    void open (bool recording, bool streaming);
    void show (bool recording, bool streaming);   // (what runs now: the words follow it)
    void finishing();                             // (stopped, the file being completed: nothing left to choose)
    bool isFinishing() const { return waiting; }
    void press() { confirm(); }
    std::function<void()> onStopAndQuit;
    void paint (ui::Painter&) override;
    bool keyPressed (const ui::Key&) override;
private:
    float cardHeight() const override { return 172; }
    void layoutCard (ui::Box) override;
    void confirm() override { if (! waiting && onStopAndQuit) onStopAndQuit(); }
    std::string title;
    ui::Label text;
    bool waiting = false;
};

class ShotDialog : public Overlay
{
public:
    explicit ShotDialog (App&);
    void open (const std::string& shotId);   // empty: a new shot
    void paint (ui::Painter&) override;
private:
    float cardHeight() const override { return id.empty() ? 318 : 252; }
    void layoutCard (ui::Box) override;
    void confirm() override;
    void presetChosen();
    std::string freeShotName (const std::string& stem) const;
    void addPresetSources (Shot&, int presetIndex);
    App& app;
    std::string id;
    std::string autoName;       // the name the dialog suggested (replaced when the preset changes, unless typed over)
    float noteY = 180;
    ui::Label presetLabel { "Start from" }, nameLabel { "Name" }, sizeLabel { "Size (pixels)" }, timesLabel { "\xC3\x97" };
    ui::TextField name, width, height;
    ui::ComboBox presets, shotPreset;
};
} // namespace wuvi
