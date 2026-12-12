#include "Keymap.h"
#include "Look.h"
#include "TypingKeys.h"
#include "../Core.h"

namespace sc::gui
{
namespace
{
constexpr float margin = 32.0f, cap = 48.0f, capH = 54.0f, gap = 6.0f;

// a key cap: its letter, and under it what it does (a note, or a word)
void keyCap (Canvas& g, Box b, const std::string& letter, const std::string& below, bool whiteNote, bool blackNote)
{
    const Rgb fill = whiteNote ? Rgb::hex (0xffd9d5cc) : blackNote ? look::panel : look::field;
    const Rgb ink = whiteNote ? look::onAccent : look::text;
    g.colour (fill);
    g.fillRound (b, 6.0f);
    g.colour (whiteNote ? Rgb::hex (0xffb9b4a9) : look::panelLine);
    g.outlineRound (b.inset (0.5f), 6.0f, 1.0f);
    const bool plays = whiteNote || blackNote;
    g.colour (plays ? ink : look::dimText);
    g.text (letter, { b.x, b.y + 6, b.w, 20 }, Type::strong (16.0f), Align::centre);
    if (! below.empty())
    {
        g.colour (whiteNote ? look::onAccent.withAlpha (0.75f) : plays ? look::accent : look::softText);
        g.text (below, { b.x + 2, b.y + 30, b.w - 4, 16 }, plays ? Type::mono (11.0f) : Type::plain (10.0f), Align::centre, 0.8f);
    }
}
} // namespace

KeymapPanel::KeymapPanel()
{
    setHandlesMouseEvents (true);   // (clicks stop here)
    closeButton.fillOff = look::accent;
    closeButton.textOff = look::onAccent;
    closeButton.onClick = [this] { if (onClose) onClose(); };
    add (closeButton);
}

void KeymapPanel::setState (int baseKey, int vel)
{
    if (baseKey != base || vel != velocity)
    {
        base = baseKey;
        velocity = vel;
        repaint();
    }
}

bool KeymapPanel::key (const KeyEvent& k)
{
    if (k.keyCode == KeyCode::Return || k.keyCode == KeyCode::Escape)
    {
        if (onClose)
            onClose();
        return true;
    }
    return false;
}

void KeymapPanel::resized()
{
    closeButton.place ({ (float) width - margin - 104, (float) height - margin - 30, 104, 30 });
}

void KeymapPanel::draw (Canvas& g)
{
    const auto r = area();
    g.colour (look::panel);
    g.fillRound (r, 12.0f);
    g.colour (look::panelLine);
    g.outlineRound (r.inset (0.5f), 12.0f, 1.0f);

    auto top = Box { margin, margin, r.w - 2 * margin, 16 };
    look::title (g, "Play from the computer's keys", top);
    g.colour (look::dimText);
    g.text ("The same keys as Logic Pro and Ableton Live. Click the small keyboard's keys to play them too.",
            { margin, margin + 22, r.w - 2 * margin, 18 }, Type::plain (12.5f));

    // the two rows as on the keyboard: the home row the white keys, the row above it the black ones (R and I play
    // nothing: no black key between E and F, or between B and C)
    auto noteText = [this] (int semitone)
    {
        const int k = base + semitone;
        return k >= 0 && k <= 127 ? std::string (noteName (k).text()) : std::string ("-");
    };
    const float rowW = 11 * cap + 10 * gap, x0 = std::floor ((r.w - rowW) / 2), homeY = margin + 132, upperY = homeY - capH - gap;
    static const char* home[] { "A", "S", "D", "F", "G", "H", "J", "K", "L", ";", "'" };
    static const int homeSteps[] { 0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17 };
    for (int i = 0; i < 11; ++i)
        keyCap (g, { x0 + (float) i * (cap + gap), homeY, cap, capH }, home[i], noteText (homeSteps[i]), true, false);
    static const char* upper[] { "W", "E", "R", "T", "Y", "U", "I", "O", "P" };
    static const int upperSteps[] { 1, 3, -1, 6, 8, 10, -1, 13, 15 };
    for (int i = 0; i < 9; ++i)
    {
        const Box b { x0 + (float) i * (cap + gap) + (cap + gap) / 2, upperY, cap, capH };
        if (upperSteps[i] < 0)
            keyCap (g, b, upper[i], {}, false, false);
        else
            keyCap (g, b, upper[i], noteText (upperSteps[i]), false, true);
    }

    // the row below: octave and velocity
    const float lowY = homeY + capH + 22;
    static const char* low[] { "Z", "X", "C", "V" };
    static const char* what[] { "octave -", "octave +", "softer", "louder" };
    for (int i = 0; i < 4; ++i)
        keyCap (g, { x0 + (cap + gap) * 0.75f + (float) i * (cap + gap), lowY, cap, capH }, low[i], what[i], false, false);
    {   // beside them: where they are now
        const float x = x0 + (cap + gap) * 0.75f + 4 * (cap + gap) + 12;
        g.colour (look::text);
        g.text ("A plays " + noteText (0) + "   \xc2\xb7   velocity " + std::to_string (velocity),
                { x, lowY + 8, r.right() - margin - x, 18 }, Type::strong (13.5f));
        g.colour (look::softText);
        g.text ("Hold Shift: an octave higher (these keys only).", { x, lowY + 30, r.right() - margin - x, 18 },
                Type::plain (12.5f));
    }

    // the editing keys that moved
    g.colour (look::dimText);
    g.wrapped ("X and L play notes, so leaving a note out is Option-X and long / short Option-L. Space, the arrows, R and "
               "1-8 work as before.",
               { margin, (float) height - margin - 34, r.w - 2 * margin - 130, 36 }, Type::plain (11.5f));
}
} // namespace sc::gui
