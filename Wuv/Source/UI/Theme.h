#pragma once
// Wuv's dark look (the mockup's colours) and fonts. 0.45.0: on Wuv's UI kit (eacp), no JUCE.
#include "Kit/Kit.h"
#include "Kit/Metal.h"

namespace wuv
{
namespace colours
{
    inline const ui::Color window      = ui::argb (0xff1b1d22);   // main background
    inline const ui::Color chrome      = ui::argb (0xff141619);   // tab strip, status bar
    inline const ui::Color panel       = ui::argb (0xff17191d);   // side panel, transport
    inline const ui::Color lane        = ui::argb (0xff111316);   // behind the waveform
    inline const ui::Color field       = ui::argb (0xff15171b);   // text fields, meters
    inline const ui::Color button      = ui::argb (0xff24272d);
    inline const ui::Color buttonOn    = ui::argb (0xff2b3a3f);
    inline const ui::Color border      = ui::argb (0xff2c3037);
    inline const ui::Color line        = ui::argb (0xff262a30);
    inline const ui::Color grid        = ui::argb (0xff1e2126);
    inline const ui::Color text        = ui::argb (0xffe8ebef);
    inline const ui::Color textSoft    = ui::argb (0xffc9ced6);
    inline const ui::Color muted       = ui::argb (0xff9aa1ab);
    inline const ui::Color faint       = ui::argb (0xff6b727c);
    inline const ui::Color accent      = ui::argb (0xff2fbfa5);   // waveform, primary buttons
    inline const ui::Color accentLight = ui::argb (0xff7fe3d0);   // selected waveform, toggles on
    inline const ui::Color amber       = ui::argb (0xffffb547);   // playhead, position, unsaved dot
    inline const ui::Color marker      = ui::argb (0xffb893ff);
    inline const ui::Color danger      = ui::argb (0xffff6b6b);
    // 1.1.0 (the owner's new look): cream hardware buttons, a warm glass screen behind the waveform, LED meters
    inline const ui::Color cream       = ui::argb (0xffcdc6b6);   // raised buttons (labelled buttons, transport); the owner chose this calmer one
    inline const ui::Color creamText   = ui::argb (0xff1d1e22);   // text and icons on them
    inline const ui::Color screenGlow  = ui::argb (0xff362a1d);   // the screen's middle
    inline const ui::Color screenEdge  = ui::argb (0xff130e0b);   // its corners
    inline const ui::Color screenGrid  = ui::argb (0x1cffd6a0);   // warm grid lines on it
    // the level meters' LEDs (the owner chose cream over amber, 1.1.1): dim cream at the bottom, the keys' cream, bright
    inline const ui::Color ledLow      = ui::argb (0xff7d7566);
    inline const ui::Color ledMid      = ui::argb (0xffcdc6b6);
    inline const ui::Color ledHigh     = ui::argb (0xfff4efe4);
    inline const ui::Color ledRed      = ui::argb (0xffff4a3a);
    inline const ui::Color white       = ui::Color::white();
    inline const ui::Color black       = ui::Color::black();
    inline const ui::Color transparent = ui::Color::transparent();
}

// 1.0.20 (the owner): everything aligned to the window's right side ends on the same x - the top bar's Loop, the
// toolbar's chain editor, the right column's boxes, the bottom bar's Save, the status line's text
namespace layout
{
    inline constexpr float rightMargin = 12;
}

using ui::uiFont;
using ui::monoFont;
} // namespace wuv
