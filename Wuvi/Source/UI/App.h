#pragma once
// What the window's panels share: the colours (Wuv's dark look, the mockup's), and the App, the main component the
// panels talk to (the project, the shot on screen, the engine, the dialogs).
#include "Core/Model.h"
#include "Engine/Engine.h"
#include "Kit/Widgets.h"

namespace wuvi
{
namespace colours
{
    inline const ui::Color textSource  = ui::argb (0xffc9b3ff);   // text elements (lilac)
    inline const ui::Color window      = ui::argb (0xff1b1d22);
    inline const ui::Color chrome      = ui::argb (0xff141619);   // the top bar
    inline const ui::Color panel       = ui::argb (0xff17191d);   // the shot list, panels
    inline const ui::Color lane        = ui::argb (0xff111316);   // behind the video
    inline const ui::Color field       = ui::argb (0xff15171b);
    inline const ui::Color button      = ui::argb (0xff24272d);
    inline const ui::Color buttonOn    = ui::argb (0xff2b3a3f);
    inline const ui::Color border      = ui::argb (0xff2c3037);
    inline const ui::Color line        = ui::argb (0xff262a30);
    inline const ui::Color text        = ui::argb (0xffe8ebef);
    inline const ui::Color textSoft    = ui::argb (0xffc9ced6);
    inline const ui::Color muted       = ui::argb (0xff9aa1ab);
    inline const ui::Color faint       = ui::argb (0xff6b727c);
    inline const ui::Color accent      = ui::argb (0xff2fbfa5);
    inline const ui::Color accentLight = ui::argb (0xff7fe3d0);
    inline const ui::Color amber       = ui::argb (0xffffb547);   // audio sources
    inline const ui::Color danger      = ui::argb (0xffff6b6b);   // recording, problems
    inline const ui::Color recordBg    = ui::argb (0xff3a2226);
    inline const ui::Color mixStrip    = ui::argb (0xff1d2a2d);
}

using ui::uiFont;

// A small heading ("SOURCES", "AUDIO MIXER"): 11 pt, bold, spaced, muted
void drawHeading (ui::Painter&, std::string_view, ui::Box);
// The layer-settings icon (three sliders), drawn in a box
void drawSlidersIcon (ui::Painter&, ui::Box, ui::Color);
// "1920 × 1080"
std::string sizeText (int w, int h);
// The macOS permission a source is missing, if that's why it can't run
std::optional<PrivacyPane> permissionNeeded (Engine&, const Shot&, const std::string& sourceId);

class App
{
public:
    virtual ~App() = default;
    virtual Project& project() = 0;
    virtual Engine& engine() = 0;
    // The shot on screen (the Shot view's), never null while the project has shots
    virtual Shot* currentShot() = 0;
    virtual void selectShot (const std::string& id) = 0;
    virtual void showGallery (bool) = 0;
    virtual bool galleryShown() const = 0;
    // After any change to the project: `structural` when sources / shots / settings changed (the engine re-syncs),
    // not for a layer's place or a fader (they only reach the engine)
    virtual void changed (bool structural) = 0;
    virtual bool recording() const = 0;
    // The source edit dialog, a short message under the top bar
    virtual void editSource (const std::string& sourceId) = 0;
    // The shot dialog: a new shot (empty id) or that shot's name and size
    virtual void shotDialog (const std::string& shotId) = 0;
    // A text element: edited in place (rich text, the floating text panel); ended by Done, Escape or a click elsewhere
    virtual void editText (const std::string& sourceId) = 0;
    virtual void endTextEditing() = 0;
    // A text's natural size (shot pixels)
    virtual std::pair<int, int> textSize (const VideoSource&) = 0;
    virtual bool textIsEmpty (const VideoSource& v) { return engine().textIsEmpty (v.richText.empty() ? defaultTitleRtf() : v.richText); }
    // Where the shot view draws a shot pixel (window points): for the text editor
    virtual ui::Box shotToWindow (const Layer&) = 0;
    virtual double shotScale() = 0;   // window points per shot pixel
    virtual void message (const std::string&) = 0;
    // The latest preview of a shot (empty if none yet)
    virtual const eacp::Graphics::Image& preview (const std::string& shotId) = 0;
};
} // namespace wuvi
