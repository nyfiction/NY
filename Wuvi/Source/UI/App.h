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
    // The graphite look (2026-12-14, colours measured from the owner's design): cool greys, cards lighter at the top, the picture in a dark well
    inline const ui::Color textSource  = ui::argb (0xffc9b3ff);   // text elements (lilac)
    inline const ui::Color window      = ui::argb (0xff282b30);   // the main area (a gradient from windowTop)
    inline const ui::Color windowTop   = ui::argb (0xff30343a);
    inline const ui::Color chrome      = ui::argb (0xff2b2e33);   // the top bar (from chromeTop)
    inline const ui::Color chromeTop   = ui::argb (0xff36393e);
    inline const ui::Color panel       = ui::argb (0xff23262b);   // the shot list
    inline const ui::Color cardTop     = ui::argb (0xff3c4146);   // panels and cards: a gradient, top to bottom
    inline const ui::Color cardBottom  = ui::argb (0xff282b30);
    inline const ui::Color lane        = ui::argb (0xff15181b);   // behind the video (a well)
    inline const ui::Color field       = ui::argb (0xff1a1d21);
    inline const ui::Color button      = ui::argb (0xff43474d);
    inline const ui::Color buttonOn    = ui::argb (0xff2b3e3d);
    inline const ui::Color border      = ui::argb (0xff4a4f55);
    inline const ui::Color cardBorder  = ui::argb (0xff44494f);
    inline const ui::Color line        = ui::argb (0xff3a3e43);
    inline const ui::Color text        = ui::argb (0xffe8eaed);
    inline const ui::Color textSoft    = ui::argb (0xffc9ccd1);
    inline const ui::Color muted       = ui::argb (0xff9a9fa6);
    inline const ui::Color faint       = ui::argb (0xff6e737a);
    inline const ui::Color accent      = ui::argb (0xff2fbfa5);
    inline const ui::Color accentLight = ui::argb (0xff7fe3d0);
    inline const ui::Color amber       = ui::argb (0xffffb547);   // audio sources
    inline const ui::Color danger      = ui::argb (0xffff5a5a);   // recording, problems
    // the shot row's buttons, calm (the owner, 2026-12-18: less saturated, fitting each other): Record a muted brick
    // red, Stream a muted slate violet, Screenshot graphite
    inline const ui::Color record      = ui::argb (0xff9c4545);   // the Record button (a gradient from recordTop)
    inline const ui::Color recordTop   = ui::argb (0xffb05656);
    inline const ui::Color recordEdge  = ui::argb (0xffc27c7c);
    inline const ui::Color recordBg    = ui::argb (0xff3a2226);
    inline const ui::Color stream      = ui::argb (0xff5c5a8e);   // the Stream button (slate violet, from streamTop)
    inline const ui::Color streamTop   = ui::argb (0xff706ea2);
    inline const ui::Color streamEdge  = ui::argb (0xff9290be);
    inline const ui::Color mixStrip    = ui::argb (0xff23302f);
    inline const ui::Color power       = ui::argb (0xff3ad47e);   // a shot that's on (green, glowing)
    inline const ui::Color led         = ui::argb (0xffff3b3b);   // the time's digits
    inline const ui::Color meterLow    = ui::argb (0xff3fcf6e);   // meters: green, yellow, red
    inline const ui::Color meterMid    = ui::argb (0xffe8d04a);
    inline const ui::Color meterHigh   = ui::argb (0xffff4d4d);
}

using ui::uiFont;

// A card (a panel of the bottom bar, a gallery card, a shot in the list): a metal plate (Metal.h)
void drawPanelCard (ui::Painter&, ui::Box, float radius = 6);
// A small heading ("SOURCES", "AUDIO MIXER"): 11 pt, bold, spaced, muted
void drawHeading (ui::Painter&, std::string_view, ui::Box, ui::Color colour = colours::textSoft);
// The layer-settings icon (three sliders), drawn in a box
void drawSlidersIcon (ui::Painter&, ui::Box, ui::Color);
// "1920 × 1080"
std::string sizeText (int w, int h);
// The macOS permission a source is missing, if that's why it can't run
std::optional<PrivacyPane> permissionNeeded (Engine&, const Project&, const Shot&, const std::string& sourceId);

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
    // A picture source now captures something else: lined up again with the shot's small pictures, now and once more
    // when its real picture size arrives (the owner, 2026-12-15)
    virtual void sourceChanged (const std::string& sourceId) = 0;
    // The big mixer, with this channel chosen (an audio source's id, or "master")
    virtual void openMixer (const std::string& channelId) = 0;
    // A channel's meter as the small mixer shows it (0..1, falling); "master": the Master's
    virtual float meterLevel (const std::string& channelId) = 0;
    // The shot dialog: a new shot (empty id) or that shot's name and size
    virtual void shotDialog (const std::string& shotId) = 0;
    // Wuvi's credits (a click on the title)
    virtual void showCredits() = 0;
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
