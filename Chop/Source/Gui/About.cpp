#include "About.h"
#include "Look.h"
#include "Platform.h"
#include <algorithm>
#include <iterator>

namespace sc::gui
{
// --- the icon (1.0.1, the owner's choice: Wuv's style, cyan), in a square box ---
void drawIcon (Canvas& g, Box at)
{
    const float s = std::min (at.w, at.h), m = s * 0.09f, u = (s - 2 * m) / 136.0f;
    auto X = [&] (float x) { return (x - 2.0f) * u + m + at.x; };
    auto Y = [&] (float y) { return (y - 2.0f) * u + m + at.y; };
    const auto navy = Rgb::hex (0xff141c33), rim = Rgb::hex (0xff2f3c63), cyan = Rgb::hex (0xff74ddff),
               gold = Rgb::hex (0xffe8bf5a);
    const Box box { at.x + m, at.y + m, s - 2 * m, s - 2 * m };
    g.colour (navy);
    g.fillRound (box, 32.0f * u);
    g.colour (rim);
    g.outlineRound (box.inset (0.75f * u), 31.25f * u, 1.5f * u);
    // the wave: symmetric around y = 70 (the sketch's 140-unit grid)
    Shape wave;
    auto curve = [&] (float a, float b, float c, float d, float e, float f) { wave.curveTo (X (a), Y (b), X (c), Y (d), X (e), Y (f)); };
    wave.moveTo (X (12), Y (70));
    curve (16, 60, 20, 50, 24, 62);
    curve (28, 40, 32, 30, 36, 56);
    curve (40, 14, 46, 12, 50, 52);
    curve (54, 34, 58, 40, 62, 60);
    wave.lineTo (X (66), Y (70));
    wave.lineTo (X (62), Y (80));
    curve (58, 100, 54, 106, 50, 88);
    curve (46, 128, 40, 126, 36, 84);
    curve (32, 110, 28, 100, 24, 78);
    curve (20, 90, 16, 80, 12, 70);
    wave.close();
    g.colour (cyan);
    g.fill (wave);
    g.colour (gold);
    g.line (X (70), Y (16), X (70), Y (124), 3.0f * u, true);
    g.fillRound ({ X (77), Y (34), 14.0f * u, 72.0f * u }, 7.0f * u);
    g.fillRound ({ X (95), Y (20), 14.0f * u, 100.0f * u }, 7.0f * u);
    g.fillRound ({ X (113), Y (42), 13.0f * u, 56.0f * u }, 6.5f * u);
}

namespace
{
constexpr float margin = 36, inner = 22;
const char* const moreText = "For more of Nir's apps and plugins, click";
Type byType() { return Type::plain (14.0f); }
Type nameType() { return Type::strong (14.0f); }
Type moreType() { return Type::plain (13.0f); }

struct Credit
{
    const char* names;
    const char* author;
    bool featured;   // Eyal Amir's: his name in amber
    const char* role;
};

// the same as docs/credits.txt (the web: as Tools/make_credits.sh writes it for the web, what that build holds)
const Credit credits[] = {
#if defined (__EMSCRIPTEN__)
    { "eacp", "Eyal Amir", true, "the window: its drawing, menus and file dialogs" },
    { "EA Data Structures  \xc2\xb7  esimd  \xc2\xb7  miro  \xc2\xb7  resembed", "Eyal Amir", true, "what eacp builds on" },
    { "SampleCore  \xc2\xb7  SamplePlay  \xc2\xb7  EffectsCore  \xc2\xb7  AudioInputsMS", "Nir Yaniv", false,
      "the notes found and measured, played, effects, recording" },
    { "PerKeyPressure  \xc2\xb7  HeardTime  \xc2\xb7  GuideButton", "Nir Yaniv", false,
      "aftertouch, displays in time with the sound, the \"?\"" },
    { "Signalsmith Stretch  \xc2\xb7  stb  \xc2\xb7  DejaVu fonts", "Signalsmith Audio, Sean Barrett, DejaVu", false,
      "pitch, pictures, lettering" },
    { "Emscripten  \xc2\xb7  libc++  \xc2\xb7  compiler-rt  \xc2\xb7  musl  \xc2\xb7  coi-serviceworker", "Emscripten, LLVM, musl, Guido Zuidhof", false,
      "running in the browser" },
#else
#if defined (_WIN32)
    { "MakeASound", "Eyal Amir", true, "the VST3 plug-in, audio devices and MIDI" },
#else
    { "MakeASound", "Eyal Amir", true, "the Audio Unit and the app, audio devices and MIDI" },
#endif
    { "eacp", "Eyal Amir", true, "the window: its drawing, menus and file dialogs" },
    { "EA Data Structures  \xc2\xb7  esimd  \xc2\xb7  miro  \xc2\xb7  resembed", "Eyal Amir", true,
      "what MakeASound and eacp build on" },
    { "SampleCore  \xc2\xb7  SamplePlay  \xc2\xb7  EffectsCore  \xc2\xb7  AudioInputsMS  \xc2\xb7  PerKeyPressure", "Nir Yaniv", false,
      "the notes found and measured, played, effects, recording, aftertouch" },
#if defined (_WIN32)
    { "miniaudio  \xc2\xb7  Signalsmith Stretch  \xc2\xb7  VST 3 SDK", "David Reid, Signalsmith Audio, Steinberg", false,
      "audio devices and FLAC, pitch, the VST3 format" },
#else
    { "miniaudio  \xc2\xb7  Signalsmith Stretch  \xc2\xb7  AudioUnitSDK", "David Reid, Signalsmith Audio, Apple", false,
      "audio devices and FLAC, pitch, the AU format" },
#endif
#endif
};
constexpr int wellHeight = 52 + 54 * (int) std::size (credits);   // 54 a credit
constexpr int baseHeight = 248 + wellHeight, moreHeight = 44;     // moreHeight: the web's last line

// pieces of one line, left to right, each in its own colour; the last one cut to what is left
struct Piece
{
    std::string text;
    Rgb colour;
    Type type;
};

void pieces (Canvas& g, Box line, const std::vector<Piece>& ps)
{
    float x = line.x;
    for (size_t i = 0; i < ps.size(); ++i)
    {
        const auto& p = ps[i];
        const float w = i + 1 < ps.size() ? Canvas::width (p.text, p.type) : line.right() - x;
        if (w <= 0)
            break;
        g.colour (p.colour);
        g.text (p.text, { x, line.y, w + 1, line.h }, p.type, Align::left, 0.85f);
        x += w;
    }
}
} // namespace

AboutPanel::AboutPanel()
{
    setHandlesMouseEvents (true);   // (clicks stop here, not in the window under it)
    closeButton.fillOff = look::accent;
    closeButton.textOff = look::onAccent;
    closeButton.onClick = [this] { if (onClose) onClose(); };
    add (closeButton);
    const bool links = platform().openLink != nullptr;
    moreButton.textSize = 12.5f;
    moreButton.setMouseCursor (eacp::Graphics::MouseCursor::PointingHand);
    moreButton.setTip ("https://niryaniv.com/apps/");
    moreButton.onClick = [] { if (platform().openLink) platform().openLink ("https://niryaniv.com/apps/"); };
    for (Widget* w : { (Widget*) &nameLink, (Widget*) &moreButton })
    {
        w->show (links);
        add (*w);
    }
}

int AboutPanel::height()
{
    return baseHeight + (platform().openLink ? moreHeight : 0);
}

AboutPanel::NameLink::NameLink()
{
    setHandlesMouseEvents (true);
    setMouseCursor (eacp::Graphics::MouseCursor::PointingHand);
    setTip ("https://niryaniv.com/");
}

void AboutPanel::NameLink::draw (Canvas& g)
{
    const auto r = area();
    g.colour (look::accent);
    g.text ("Nir Yaniv", { 0, 0, r.w + 1, r.h }, nameType());
    if (isHovering())
        g.fill ({ 0, r.h - 2, r.w, 1 });
}

void AboutPanel::NameLink::mouseUp (const MouseEvent& e)
{
    if (area().contains (e.position.x, e.position.y) && platform().openLink)
        platform().openLink ("https://niryaniv.com/");
}

bool AboutPanel::key (const KeyEvent& k)
{
    namespace K = KeyCode;
    if (k.keyCode == K::Return || k.keyCode == K::Escape)
    {
        if (onClose)
            onClose();
        return true;
    }
    return false;
}

void AboutPanel::resized()
{
    closeButton.place ({ (float) width - margin - 104, (float) baseHeight - margin - 30, 104, 30 });
    if (! platform().openLink)
        return;
    // over "Nir Yaniv" in "Created by Nir Yaniv" (draw's places)
    nameLink.place ({ margin + 92 + 23 + Canvas::width ("Created by ", byType()), margin + 66, Canvas::width ("Nir Yaniv", nameType()), 20 });
    // the last line, centred: the words and the button after them
    const float wText = Canvas::width (moreText, moreType()), wButton = 52, gap = 9;
    const float x = std::floor (((float) width - wText - gap - wButton) * 0.5f), y = (float) baseHeight - margin + 18;
    moreBox = { x, y, wText + 1, 26 };
    moreButton.place ({ x + wText + gap, y, wButton, 26 });
}

void AboutPanel::draw (Canvas& g)
{
    const auto r = area();
    metal::plate (g, r, 12.0f, metal::place::about);

    // the icon, and beside it NY | CHOP (as at the window's top left), the version, the maker
    const Box iconBox { margin, margin, 92, 92 };
    drawIcon (g, iconBox);
    const float x = iconBox.right() + 22, y = iconBox.y + 4;
    g.colour (look::text);
    g.text ("NY", { x, y, 44, 36 }, Type { 27.0f, true, "Georgia" });
    g.colour (look::dimText.withAlpha (0.6f));
    g.fill ({ x + 47, y + 6, 1, 24 });
    g.colour (look::accent);
    g.text ("CHOP", { x + 59, y, 120, 36 }, Type::strong (31.0f));
    g.colour (look::dimText);
    g.text ("Version " CHOP_VERSION, { x + 1, y + 40, 200, 18 }, Type::plain (12.5f));
    const Box by { x + 1, y + 62, r.w - x - margin, 20 };
    if (platform().openLink)   // (nameLink draws the name)
        pieces (g, by, { { "Created by ", look::softText, byType() } });
    else
        pieces (g, by, { { "Created by ", look::softText, byType() }, { "Nir Yaniv", look::text, nameType() } });

    // the credits, in a well like the window's read-outs
    const Box well { margin, iconBox.bottom() + 28, r.w - 2 * margin, (float) wellHeight };
    g.colour (look::field);
    g.fillRound (well, 8.0f);
    g.colour (look::panelLine);
    g.outlineRound (well.inset (0.5f), 8.0f, 1.0f);
    auto list = well.inset (inner, 18);
    look::title (g, "Built with", list.cutTop (14));
    list.cutTop (14);
    const Type dot = Type::plain (12.5f);
    for (const auto& c : credits)
    {
        g.colour (look::text);
        g.text (c.names, list.cutTop (20), Type::strong (13.5f), Align::left, 0.8f);
        list.cutTop (2);
        pieces (g, list.cutTop (18),
                { { "by ", look::dimText, dot },
                  { c.author, c.featured ? look::accent : look::softText, c.featured ? Type::strong (12.5f) : dot },
                  { "  \xc2\xb7  ", look::dimText, dot },
                  { c.role, look::dimText, dot } });
        list.cutTop (14);
    }

    // the licences, beside Close
    const bool link = platform().openLink && ! platform().licencesUrl.empty();
    g.colour (link ? look::accent : look::dimText);
    g.text (platform().licencesNote, licencesBox(), Type::plain (11.5f));
    if (platform().openLink)
    {
        g.colour (look::softText);
        g.text (moreText, moreBox, moreType());
    }
}

Box AboutPanel::licencesBox() const
{
    return { margin, (float) baseHeight - margin - 30, (float) width - 2 * margin - 120, 30 };
}

void AboutPanel::mouseUp (const MouseEvent& e)
{
    if (platform().openLink && ! platform().licencesUrl.empty() && licencesBox().contains (e.position.x, e.position.y))
        platform().openLink (platform().licencesUrl);
}
} // namespace sc::gui
