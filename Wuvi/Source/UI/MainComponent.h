#pragma once
// Wuvi's window (the owner's design, 2026-12-13): the top bar; the shot list on the left (active on top, inactive
// below); the main panel showing one shot (its picture as large as possible, then its sources and its mixer side by
// side) or a gallery of every active shot. It owns the project and the engine, keeps them in step, and saves the
// project a moment after every change.
#include "App.h"
#include "Dialogs.h"
#include "StreamDialog.h"
#include "ChatPanel.h"
#include "GalleryView.h"
#include "Kit/Menus.h"
#include "MixerPanel.h"
#include "BigMixer.h"
#include "ShotList.h"
#include "LayoutPanel.h"
#include "ShotView.h"
#include "SourcesPanel.h"
#include "ColourPicker.h"
#include "LookPanel.h"
#include <map>
#include "TextPanel.h"
#include "TopBar.h"
#include <filesystem>
#include <map>

namespace wuvi
{
namespace cmd
{
enum : int { record = 1, newShot, newProject, open, saveAs, gallery, shotView, revealTakes };
}

// A gap between two bottom panels, dragged sideways to resize them (the owner, 2026-12-15)
class PanelDivider : public ui::Component
{
public:
    PanelDivider() { setMouseCursor (eacp::Graphics::MouseCursor::ResizeLeftRight); }
    std::function<void()> onStart, onEnd;
    std::function<void (float)> onDrag;   // how far from where it was taken (points)
    void mouseDown (const ui::Mouse& m) override { startX = m.x() + getBox().x; held = true; if (onStart) onStart(); repaint(); }
    void mouseDrag (const ui::Mouse& m) override { if (onDrag) onDrag (m.x() + getBox().x - startX); }
    void mouseUp (const ui::Mouse&) override { held = false; if (onEnd) onEnd(); repaint(); }
    void mouseEnter (const ui::Mouse&) override { hover = true; repaint(); }
    void mouseExit (const ui::Mouse&) override { hover = false; repaint(); }
    void paint (ui::Painter&) override;
    bool isHeld() const { return held; }
private:
    float startX = 0;
    bool held = false, hover = false;
};

class MainComponent : public ui::Component, public App, public ui::Timer, public ui::CommandTarget
{
public:
    // `projectFile`: where the project is kept (opened if it exists); `autosave` off for snapshots
    MainComponent (ui::Commands&, std::filesystem::path projectFile, bool autosave);
    ~MainComponent() override;

    // ---- App ----
    Project& project() override { return proj; }
    Engine& engine() override { return *eng; }
    Shot* currentShot() override;
    void selectShot (const std::string&) override;
    void showGallery (bool) override;
    bool galleryShown() const override { return gallery; }
    void changed (bool structural) override;
    bool recording() const override { return eng->isRecording(); }
    void editSource (const std::string&) override;
    void sourceChanged (const std::string&) override;
    void openMixer (const std::string& channelId) override;
    float meterLevel (const std::string& channelId) override { return mixer.level (channelId); }
    void shotDialog (const std::string&) override;
    void showCredits() override;
    bool tryCredits();   // (a check: the title, the links, the x, a click outside, Escape, scrolling; says what it finds)
    void editText (const std::string& sourceId) override;
    void endTextEditing() override;
    std::pair<int, int> textSize (const VideoSource&) override;
    ui::Box shotToWindow (const Layer&) override;
    double shotScale() override;
    // The window's content view (NSView), for the text editor
    void attachNativeView (void* view) { textEditor.attach (view); chat.web().attach (view); }
    bool keepWritingOnResize = false;
    void showColourPicker (bool background);   // (the text panel's; public for the snapshot mode)   // (the snapshot mode: its off-screen render resizes the window)
    void message (const std::string&) override;
    const eacp::Graphics::Image& preview (const std::string& shotId) override;

    // ---- commands, menus ----
    std::vector<int> allCommands() override;
    void commandInfo (int, ui::CommandInfo&) override;
    bool perform (int) override;
    std::function<void()> onTitleChanged;
    // The view changed (the shot shown, shot / gallery) or the project's file did: the app keeps them for next time
    std::function<void()> onStateChanged;
    const std::filesystem::path& projectFile() const { return file; }
    const std::string& shownShot() const { return current; }
    // Back to a view kept from last time (a shot no longer there: the first)
    void restoreView (const std::string& shotId, bool gallery);
    // Writes a pending change to the project file now (quitting)
    void saveNow() { if (saveAt > 0) save(); }
    std::string windowTitle() const;

    // ---- the project ----
    bool setProject (Project, std::filesystem::path file);   // (false: not while recording or streaming)
    bool openProject (const std::filesystem::path&);
    void toggleRecord();
    // Something asks Wuvi to quit (Cmd-Q, the menu, the Dock, the window's close button): true if it may. While
    // recording or streaming, or while a file is being completed, false: the dialog asks (or it quits by itself once
    // the file is complete), and then onQuit
    bool mayQuit();
    std::function<void()> onQuit;
    std::function<void()> onNeedsWindow;   // (the window in front: the question is in it)
    QuitDialog& quitQuestion() { return quitDialog; }
    void finishForced();                   // (a logout, nothing can be asked: the take is completed first, a few seconds)

    // ---- for the snapshot mode ----
    void openLayerDialog (const std::string& sourceId) { shotView.openLayer (sourceId); }
    void pressLayout (const std::string& id) { layouts.press (id); }
    void setFill (bool f) { layouts.setFill (f); }
    void showToneCurve() { lookPanel.holdCurve(); }
    void openStreamDialog() { streamDialog.setBounds (getLocalBox()); streamDialog.open(); }
    bool streamDialogShown() const { return streamDialog.isVisible(); }
    void pressStream();          // the Stream button: opens the dialog; while streaming, stops the stream
    bool startStream (const streaming::Preset&, const std::string& key, std::string& error);
    void pumpPreviews();   // takes the engine's latest pictures now

    void paint (ui::Painter&) override;
    void resized() override;
    void timerCallback() override;
    bool keyPressed (const ui::Key&) override;

private:
    ui::Commands& commands;
    std::unique_ptr<Engine> eng;
    Project proj;
    std::filesystem::path file;
    bool autosave = true;
    std::string current;
    bool gallery = false;

    TopBar top;
    ShotList list;
    ui::TextButton tabShot { "Shot" }, tabGallery { "Gallery" };
    // on the shot row (the owner, 2026-12-13): the shot count, the time, the big Record button, at its right
    RecordButton record;
    StreamButton streamButton;   // (left of Record: the shot shown, live)
    StreamHealth streamHealth;   // (between them, while streaming: the upload)
    int streamDropped = 0;       // (pictures left out so far, and when the last one was)
    double streamDroppedAt = -1e9;
    ScreenshotButton shotButton; // (left of Stream: the shot shown, saved as a PNG)
    void screenshot();
    std::string streamShot;      // the shot streaming (it stays chosen)
    void updateStream();
    void stopStream();
    ChatPanel chat;              // (beside the shot, while streaming)
    ChatButton chatButton;
    streaming::Service chatService = streaming::Service::other;
    std::string chatChannel, chatPreset;
    bool chatWanted = false;
    void showChat (bool);
    void chatTick();
    bool streamWasLive = false, streamLost = false;   // (what was told)
    ui::Label time, count;
    ShotView shotView;
    SourcesPanel sources;   // the project's sound (the bottom bar)
    LayoutPanel layouts;    // the shot's layouts (between the shot list and its pictures)
    SourcesPanel pictures;  // the shot's pictures (under the layouts)
    MixerPanel mixer;
    PanelDivider leftDivider, rightDivider;   // (between sources and mixer, mixer and look)
    double widthAtDrag = 0;
    GalleryView galleryView;
    SourceDialog sourceDialog;
    StreamDialog streamDialog { *this };
    ShotDialog shotDialogView;
    QuitDialog quitDialog;
    Credits credits;
    bool completing = false;     // a stopped take's files are being completed
    bool quitWhenDone = false;
    bool streamOn() const;
    void stopAndQuit();
    TextEditor textEditor;
    TextPanel textPanel { textEditor };
    ColourPicker colourPicker;
    LookPanel lookPanel { *this };
    std::map<std::string, std::uint64_t> lookSequences;
    std::uint64_t fastTicks = 0;   // (the timer's: 60 a second; `ticks` counts every second one)   // (the Look panel's pictures, per shot)
    std::string editingText;   // the text element being written (empty: none)
    void applyText (VideoSource&, const std::string& rtf, const std::string& family);
    void textTyped();
    std::pair<float, float> lastSize { -1, -1 };

    std::map<std::string, eacp::Graphics::Image> previews;
    std::map<std::string, std::uint64_t> sequences;
    std::map<std::string, std::vector<double>> cameraRates;
    std::string note;
    double noteUntil = 0, saveAt = 0;
    int ticks = 0;
    std::filesystem::path lastTake;

    std::set<std::string> shownShots() const;
    void syncEngine();
    void refreshAll();
    void placeLeftColumn();    // the shots, the layouts, the shot's pictures
    void updateRates();
    void updatePreviewSizes();
    void checkFrameSizes();
    // Every second: a window source whose window is gone takes it again once it's open (Core/Windows); an app that
    // was restarted is captured anew (the owner, 2026-12-21)
    void findWindows();
    struct Seen { std::set<std::string> beside; int pid = 0; double renewedAt = -1e9; bool toldSeveral = false; };
    std::map<std::string, Seen> windowsSeen;   // source id -> the other windows open next to it, its app's process
    void save();
    void keepPluginStates();
    ui::Box mainArea() const;
    bool editOpening = false;
    std::map<std::string, double> lineUpPending;   // source id -> until when its real size still lines it up   // (an Edit dialog waiting for the window's still)
    void placeLayerDialog();   // at the picture's left (or where it was dragged, kept in the window)
    void updateOwnCover();     // tells the engine where the layer dialog is: a recording of this window leaves it out
    BigMixerWindow bigMixer { *this };
    ui::Watch alive;           // (last: gone first)
};
} // namespace wuvi
