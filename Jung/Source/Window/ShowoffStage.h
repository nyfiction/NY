// Showoff 2 (0.65.0): a big card with a drummer and a bassist "playing" what Jung plays, for demonstration videos.
// (1.1.0: on eacp.)
//
// The SHOWOFF button cycles Off -> 1 -> 2. In mode 2 this stage covers the window below the top bar (the top bar
// stays usable) while a pattern or a bass line plays, and fades out 2 seconds after everything stops. Showoff 1's
// messages appear in a low strip at the bottom of the card instead of their own big card.
//
// The players are flat figures (clothes, skin, hair, a Jazz Bass, a front-facing kit with a see-through kick):
// - drummer: the snare arm strikes on snare hits (0.65.2: ghost notes - the ghost voice, or a soft snare - only a
//   small tap, without impact marks), the other arm on the hi-hat (crossed over), the ride or toms (to
//   the floor tom), the kick beater swings into the drum head on kick hits; each hit springs back over 120 ms
// - bassist: the plucking hand flicks on each bass note, the fretting hand slides along the neck with the pitch
// A player that isn't playing stands in grey, still.
//
// CPU: no timer of its own and no audio-thread work. The window's 30 Hz timer calls update() with counters the
// engine already keeps (hits per voice, bass notes); the fixed shapes are built once, and only the player that moved
// (or the message strip) is repainted: each is a part of its own (drummer, bassist, strip), so a repaint redraws
// only that part. Idle = no repaint at all.

#pragma once

#include "Look.h"
#include "../Showoff.h"
#include "../Engine/VoiceSettings.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace jung::window
{
class ShowoffStage final : public kit::Component
{
public:
    // What Jung is doing (taken by the window 30 times a second).
    struct Input
    {
        bool drums = false;                       // a pattern plays with its drums
        bool bass = false;                        // the bass line plays (a key set and a pattern running)
        std::array<uint32_t, jung::numVoices> voiceHits {};   // hit counters per drum voice
        std::array<float, jung::numVoices> voiceVelocity {};  // 0.65.2: each voice's last hit velocity (1 when unknown)
        uint32_t bassHits = 0;                    // bass notes played
        int bassNote = -1;                        // the last bass note (MIDI)
        std::string bassKey;                      // e.g. "E dorian"
        std::string title;                        // e.g. "Chorus 5 · Ride Drive"
        std::string info;                         // e.g. "Produce · 132 BPM 4/4"
    };

    static constexpr int cardW = 900, cardH = 470;
    static constexpr double holdMs = 2000.0, fadeMs = 350.0, fadeInMs = 180.0, hitMs = 120.0;

    ShowoffStage();

    void update (const Input& in, double nowMs);
    void showMessage (const showoff::Message& m, double nowMs);
    void hideNow();

    bool isShowing() const { return isVisible() && alpha > 0.0f; }
    bool hasMessage() const { return messageAt >= 0.0; }
    const showoff::Message& currentMessage() const { return message; }
    Box cardBounds() const;
    const std::string& drumsText() const { return drumLabel; }
    std::string bassText() const;
    float snareStroke() const;   // 0.65.2: how far the snare arm is down now (0 rest .. 1 a full backbeat stroke)

    void paint (Painter&) override;
    void resized() override;

private:
    struct Shape
    {
        kit::PathBuilder path;   // already in the figure's place and size
        Color colour;
        float stroke = 0.0f;     // 0 = filled; else the stroke width (already scaled)
    };

    // One part of the card that repaints on its own (a player, the message strip); it takes no clicks.
    class Part final : public kit::Component
    {
    public:
        explicit Part (std::function<void (Painter&)> drawFn) : draw (std::move (drawFn)) { setInterceptsMouseClicks (false); }
        void paint (Painter& g) override { if (draw) draw (g); }
    private:
        std::function<void (Painter&)> draw;
    };

    void buildShapes();
    Box drummerArea() const;
    Box bassistArea() const;
    Box stripArea() const;
    Box headerArea() const;
    void repaintAll();
    void drawShapes (Painter&, const std::vector<Shape>&, bool active) const;
    void drawDrummer (Painter&) const;
    void drawBassist (Painter&) const;
    void drawStrip (Painter&) const;
    void drawLabel (Painter&, const Box& area, const std::string& text, bool on, Color c) const;
    Color faded (Color c) const;
    float envelope (double hitAt) const;
    float messageAlpha() const;

    std::vector<Shape> drummerShapes, bassistShapes;
    Part drummer, bassist, strip;

    Input last;
    bool started = false;
    double now = 0.0, activeSince = -1.0, lastActive = -1.0;
    float alpha = 0.0f;
    std::array<double, jung::numVoices> hitAt {};
    std::array<float, jung::numVoices> hitStrength {};   // 0.65.2: how big the last hit's stroke is (ghosts small)
    double bassHitAt = -1.0e9;
    int leftTarget = 0;          // the drummer's cymbal arm: 0 ride, 1 floor tom, 2 hi-hat (0.65.1)
    float fret = 0.5f;           // the fretting hand, 0 = body end .. 1 = the nut
    std::string drumLabel, bassLabel;

    showoff::Message message;
    double messageAt = -1.0;
};
} // namespace jung::window
