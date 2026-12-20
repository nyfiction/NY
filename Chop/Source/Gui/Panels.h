// The window's side panels and small displays (1.3.0 on eacp; each as it was drawn since its version):
//   EffectsPanel (0.48.0)   Drive, Tone, Chorus, Delay, Reverb knobs (the chain's order)
//   VolumePanel (0.34.0)    the output Volume and the brickwall Limiter
//   EnvelopePanel (0.25.0)  On, the kits, A D S R and Mug Synth's curve with the newest key's dot
//   PressureMonitor (0.19.0) Keys & Aftertouch: a bar per sounding key, the 10 % / 60 % lines, the take over it
//   MiniKeyboard (0.29.0)   three octaves, the held keys lit
//   ShiftBar (0.41.0)       how far each sound is moved from its sample
//   EmptyState (0.35.0)     "Drag audio file here / or record your own", Record, Open, the instrument
//   ProgressOverlay (0.43.0) the processing bar over the whole window

#pragma once

#include "Widgets.h"
#include "Player.h"
#include <HeardTime/HeardTime.h>
#include <eacp/Core/Threads/Timer.h>
#include <array>
#include <bitset>
#include <memory>
#include <optional>

namespace sc::gui
{
class EffectsPanel final : public Widget
{
public:
    explicit EffectsPanel (Player&);
    void draw (Canvas&) override;
    void resized() override;

private:
    void tick();
    static constexpr int tone = Effects::count, knobCount = Effects::count + 1;   // the effects, then Tone
    static params::Id idOf (int knob) { return knob == tone ? params::fxTone : params::effect (knob); }
    Player& player;
    std::array<Knob, knobCount> knobs;
    std::array<Box, knobCount> nameAreas, valueAreas;
    std::array<float, knobCount> shown {};
    eacp::Threads::Timer timer { [this] { tick(); }, 20 };
};

class VolumePanel final : public Widget
{
public:
    explicit VolumePanel (Player&);
    void draw (Canvas&) override;
    void resized() override;

private:
    void tick();
    Player& player;
    Button limiterButton { "LIMITER" };
    VSlider slider;
    std::string valueText;
    float reduction = 1.0f;   // the limiter's deepest gain lately (1 = none), shown as a red mark
    int reductionHold = 0;
    struct Live { float gain = 1.0f; void absorb (const Live& before) { gain = std::min (gain, before.gain); } };
    ny::HeardDelay<Live> heard;   // (2.21.2: each live reading waits until its sound is heard: Player::heardWait)
    eacp::Threads::Timer timer { [this] { tick(); }, 30 };
};

class EnvelopePanel final : public Widget
{
public:
    explicit EnvelopePanel (Player&);
    void draw (Canvas&) override;
    void resized() override;

private:
    void tick();
    std::string valueText (int which) const;
    Box curveArea() const;
    bool usable() const;
    Player& player;
    TickBox onBox { "On" };
    ChoiceBox kitBox;
    std::array<VSlider, 4> sliders;
    std::array<Box, 4> valueAreas;
    float shownA = -1, shownD = -1, shownS = -1, shownR = -1, shownLevel = -1;
    int shownStage = -2;
    struct Live { float level = 0.0f; int stage = -1; void absorb (const Live&) {} };
    ny::HeardDelay<Live> heard;
    bool shownOn = false, shownUsable = true;
    eacp::Threads::Timer timer { [this] { tick(); }, 30 };
};

class PressureMonitor final : public Widget
{
public:
    explicit PressureMonitor (Player& p) : player (p) {}
    void draw (Canvas&) override;

private:
    void tick();
    struct Live { std::array<sampleplay::GeneralInstrument::KeyView, sampleplay::GeneralInstrument::maxVoices> keys {}; int count = 0;
                  void absorb (const Live&) {} };
    Live read() const;
    Player& player;
    ny::HeardDelay<Live> heard;
    std::array<sampleplay::GeneralInstrument::KeyView, sampleplay::GeneralInstrument::maxVoices> keys {};
    int count = 0, shownColumns = 0, shownKind = -1;
    eacp::Threads::Timer timer { [this] { tick(); }, 30 };
};

class MiniKeyboard final : public Widget
{
public:
    explicit MiniKeyboard (Player& p) : player (p) { setHandlesMouseEvents (true); }
    void setLowestC (int key);
    int lowestC() const { return lowest; }
    void draw (Canvas&) override;
    // 2.14.0 (the owner): its keys play when clicked; a drag across them plays each in turn
    std::function<void (int key, bool down)> onKey;
    void mouseDown (const MouseEvent&) override;
    void mouseDrag (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;
    void release();   // the clicked key let go (the window: a modal opened)

private:
    void tick();
    int keyAt (float x, float y) const;   // the MIDI key under a point, -1 none
    Player& player;
    int lowest = 48;   // C3
    int clicked = -1;  // the key held by the mouse
    std::array<bool, 36> shown {};
    struct Live { std::bitset<128> down; void absorb (const Live& before) { down |= before.down; } };   // (a short tap still shows)
    ny::HeardDelay<Live> heard;
    eacp::Threads::Timer timer { [this] { tick(); }, 30 };
};

class ShiftBar final : public Widget
{
public:
    struct Entry
    {
        int shift = 0;        // semitones (+ higher than the sample)
        std::string name;     // the key ("C4"); empty: no name column
        bool held = true;     // false: releasing (grey)
        bool operator== (const Entry&) const = default;
    };
    void setShift (std::optional<int> s) { setEntries (s.has_value() ? std::vector<Entry> { Entry { *s, {}, true } } : std::vector<Entry> {}); }
    void setEntries (std::vector<Entry> e) { if (e != entries) { entries = std::move (e); repaint(); } }
    void draw (Canvas&) override;

private:
    static void drawBar (Canvas&, Box, const Entry*);
    std::vector<Entry> entries;
};

class EmptyState final : public Widget
{
public:
    EmptyState();
    std::function<void()> onRecord, onOpen;
    std::function<void (int)> onInstrument;   // the user picked one (0 General, 1 Bass, 2 Drums, 3 Chords)
    void showInstrument (int c) { instruments.select (c); }
    void setHighlighted (bool);
    void draw (Canvas&) override;
    void resized() override;

private:
    // 2.19.1 (the web page only, platform().openLink): a link in the links frame - the name in amber, "· site" dimmer
    struct Link final : Widget
    {
        Link() { setHandlesMouseEvents (true); }
        std::string name, site, url;
        void mouseDown (const MouseEvent&) override {}
        void draw (Canvas&) override;
        void mouseUp (const MouseEvent&) override;
        void mouseEnter (const MouseEvent&) override { repaint(); }
        void mouseExit (const MouseEvent&) override { repaint(); }
    };
    bool highlighted = false;
    Button recordButton { "      Record" }, openButton { "Open a file..." };
    Segmented instruments { { "General", "Bass", "Drums", "Chords" } };
    Link links[2];
    float centreY = 0;           // the middle of "Drag audio file here" ... INSTRUMENT (moved up for the frames)
    Box playingBox, moreBox;     // the web page's frames (empty: not shown)
    static void frame (Canvas&, Box, const std::string& title);
};

class ProgressOverlay final : public Widget
{
public:
    ProgressOverlay() { setHandlesMouseEvents (true); }   // nothing under it can be clicked
    void setText (const std::string& what) { if (what != titleText) { titleText = what; repaint(); } }
    void setProgress (float p, const std::string& stageText);
    void draw (Canvas&) override;

private:
    std::string titleText, stage;
    float progress = 0.0f;
};

// 2.1.0: a question inside the window (eacp's alerts, shown as Chop's own card: the same in the app and in a host)
class AskCard final : public Widget
{
public:
    AskCard (std::string title, std::string message, const std::vector<std::string>& buttons, int defaultButton);
    std::function<void (int)> onAnswer;   // the button's index
    void draw (Canvas&) override;
    void resized() override;
    bool key (const KeyEvent&);           // Return = the default button, Escape = the last
    float height() const;                 // for its width
    static constexpr float width = 470;

private:
    std::string titleText, message;
    std::vector<std::unique_ptr<Button>> buttons;
    int defaultIndex = 0;
};
} // namespace sc::gui
