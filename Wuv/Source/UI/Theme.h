#pragma once
// Wuv's dark look (the mockup's colours) and fonts. 0.45.0: on Wuv's UI kit (eacp), no JUCE.
#include "Kit/Kit.h"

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
