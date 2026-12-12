// The colours and type every MeterViews display draws with. An app sets its own; the default is a dark console with
// amber accents (Ox's and Mug Synth's look).
#pragma once

#include <eacp/UI/UI.h>
#include <string>
#include <vector>

namespace meterviews
{
using Colour = eacp::UI::Color;

struct Theme
{
    Colour background = Colour::fromARGB (0xff0f0f0e);   // a display's glass
    Colour frame = Colour::fromARGB (0xff3b3834);
    Colour grid = Colour::fromARGB (0xff2a2826);
    Colour gridStrong = Colour::fromARGB (0xff3a3733);
    Colour label = Colour::fromARGB (0xff8f887c);        // scale numbers
    Colour text = Colour::fromARGB (0xffece5d3);         // readouts
    Colour curve = Colour::fromARGB (0xfff2a33a);        // the main curve (amber)
    Colour spectrumBefore = Colour::fromARGB (0x2245c6cf);   // the signal before (a faint teal fill)
    Colour spectrumAfter = Colour::fromARGB (0xb045c6cf);    // and after (a teal line)
    Colour reduction = Colour::fromARGB (0xffff8a3d);    // gain reduction (orange)
    Colour level = Colour::fromARGB (0xff7fd36b);        // a level meter's body
    Colour levelHot = Colour::fromARGB (0xfff2d23a);     // near the top
    Colour clip = Colour::fromARGB (0xffff4a2a);
    std::vector<Colour> bands { Colour::fromARGB (0xffe4573d), Colour::fromARGB (0xfff2a33a), Colour::fromARGB (0xff7fd36b),
                                Colour::fromARGB (0xff45c6cf), Colour::fromARGB (0xff8b7cf6), Colour::fromARGB (0xffd46bc9) };
    std::string fontFamily;   // empty: the system's UI font
    float fontSize = 8.5f;

    eacp::UI::Font font (float size = 0.0f, bool bold = false) const
    {
        eacp::UI::Font f;
        f.family = fontFamily.empty() ? eacp::UI::defaultUIFontFamily() : fontFamily;
        f.pointSize = size > 0.0f ? size : fontSize;
        f.style = bold ? eacp::UI::FontStyle::Bold : eacp::UI::FontStyle::Regular;
        return f;
    }
};
} // namespace meterviews
