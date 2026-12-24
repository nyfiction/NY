#include <CreditsCard/CreditsCard.h>

#include <eacp/Core/Core.h>

#include <algorithm>
#include <cmath>

namespace ny
{
// (made by creditscard_use: the metal's JPEG, 2 pixels a point, and the plug-in's licences file)
extern const unsigned char creditsMetal[];
extern const int creditsMetalSize;
extern const unsigned char creditsLicences[];
extern const int creditsLicencesSize;

namespace ui = eacp::UI;
using ui::Color;
using ui::Rect;

namespace
{
constexpr float cardW = 590, cardH = 510;   // (smaller in a small window)
constexpr float pad = 24, headH = 104, footH = 52, gapToEdge = 12;
constexpr const char* siteLink = "https://niryaniv.com/";
constexpr const char* appsLink = "https://niryaniv.com/apps/";
constexpr const char* moreText = "For more of Nir's apps and plugins, click";

void openLink (const std::string& address)
{
    if (CreditsCard::opener) CreditsCard::opener (address);
    else eacp::Apps::openExternalURL (address);
}

const eacp::Graphics::Image& metalPicture()
{
    static const auto picture = eacp::Graphics::Image::decode (creditsMetal, creditsMetalSize);
    return picture;
}

ui::Font serif (float size, bool italic)
{
    ui::Font f;
    f.family = "Georgia";
    f.pointSize = size;
    f.style = italic ? ui::FontStyle::BoldItalic : ui::FontStyle::Bold;
    return f;
}

struct Line
{
    std::string text;
    ui::Font font;
    Color colour;
    float indent = 0, height = 12;
};

// some lines of the scrolling text (one component each: those out of sight cost nothing)
struct Block final : ui::Component
{
    std::vector<Line> lines;
    void paint (ui::Graphics& g) override
    {
        float y = 0;
        for (const auto& l : lines)
        {
            if (! l.text.empty())
            {
                g.setFont (l.font);
                g.setColour (l.colour);
                g.drawText (l.text, { l.indent, y, getWidth() - l.indent, l.height }, ui::Justification::Left);
            }
            y += l.height;
        }
    }
};
struct Strip final : ui::Component
{
    std::vector<std::unique_ptr<Block>> blocks;
};

// A word or a button that is clicked: the hand over it, a line under it (a link) while the pointer is there
struct Click final : ui::Component
{
    std::function<void()> onClick;
    std::function<void (ui::Graphics&, Rect, bool over)> draw;
    bool over = false;
    Click()
    {
        setInterceptsMouseClicks (true);
        setMouseCursor (eacp::Graphics::MouseCursor::PointingHand);
    }
    void paint (ui::Graphics& g) override { if (draw) draw (g, getLocalBounds(), over); }
    void mouseUp (const ui::MouseEvent& e) override { if (getLocalBounds().contains (e.position) && onClick) onClick(); }
    void mouseEnter (const ui::MouseEvent&) override { over = true; repaint(); }
    void mouseExit (const ui::MouseEvent&) override { over = false; repaint(); }
};
} // namespace

// ----------------------------------------------------------------------------------------------------------------
CreditsMark::CreditsMark()
{
    setInterceptsMouseClicks (true);
    setMouseCursor (eacp::Graphics::MouseCursor::PointingHand);
}
void CreditsMark::mouseUp (const ui::MouseEvent& e)
{
    if (getLocalBounds().contains (e.position) && onClick) onClick();
}

// ----------------------------------------------------------------------------------------------------------------
std::function<void (const std::string&)> CreditsCard::opener;

struct CreditsCard::Parts
{
    Click name, here, close;
    ui::Viewport view;
    Strip strip;
    float textWidth = 0;    // the width the text was laid out for
    Rect more;              // the last line's words

    // Adds text broken into lines of at most `width`
    void add (std::vector<Line>& out, const ui::Component& measure, std::string words, const Line& style, float width)
    {
        const auto spaces = std::min (words.find_first_not_of (' '), words.size());
        Line line = style;
        line.indent += 3.0f * (float) spaces;
        words.erase (0, spaces);
        const float room = width - line.indent;
        while (! words.empty() && measure.measureText (words, line.font) > room)
        {
            size_t cut = std::string::npos;
            for (size_t at = words.find (' '); at != std::string::npos; at = words.find (' ', at + 1))
            {
                if (measure.measureText (words.substr (0, at), line.font) > room) break;
                cut = at;
            }
            if (cut == std::string::npos || cut == 0) break;   // (one long word: cut by the well's edge)
            line.text = words.substr (0, cut);
            out.push_back (line);
            words.erase (0, cut + 1);
        }
        line.text = words;
        out.push_back (line);
    }
};

CreditsCard::CreditsCard (CreditsText t, CreditsLook l) : text (std::move (t)), look (std::move (l)), parts (std::make_unique<Parts>())
{
    if (! look.font)
        look.font = [] (float size, bool bold)
        {
            ui::Font f;
            f.family = ui::defaultUIFontFamily();
            f.pointSize = size;
            f.style = bold ? ui::FontStyle::Bold : ui::FontStyle::Regular;
            return f;
        };
    setInterceptsMouseClicks (true);   // (the panel under it gets no clicks)
    setVisible (false);
    auto& p = *parts;
    p.name.onClick = [] { openLink (siteLink); };
    p.name.draw = [this] (ui::Graphics& g, Rect b, bool over)
    {
        g.setColour (look.accent);
        g.setFont (look.font (13.0f, true));
        g.drawText ("Nir Yaniv", { 0, 0, b.w + 2, b.h }, ui::Justification::Left);
        g.fillRect ({ 0, b.h - 2, b.w, over ? 1.5f : 0.6f });
    };
    p.here.onClick = [] { openLink (appsLink); };
    p.here.draw = [this] (ui::Graphics& g, Rect b, bool over)
    {
        const Rect r { 1, 1, b.w - 2, b.h - 2 };
        g.setGradient (ui::Gradient::linear ({ 0, r.y }, look.buttonTop, { 0, r.bottom() }, over ? look.buttonTop : look.buttonBottom));
        g.fillRoundedRect (r, 4);
        g.clearGradient();
        g.setColour (look.line);
        g.drawRoundedRect (r, 4, 1);
        g.setColour (look.buttonInk);
        g.setFont (look.font (11.5f, true));
        g.drawText ("here", r, ui::Justification::Centred);
    };
    p.close.onClick = [this] { close(); };
    p.close.draw = [this] (ui::Graphics& g, Rect b, bool over)
    {
        const float d = 5.0f, x = b.w / 2, y = b.h / 2;
        g.setColour (over ? look.accent : look.text);
        g.drawLine ({ x - d, y - d }, { x + d, y + d }, 1.8f);
        g.drawLine ({ x - d, y + d }, { x + d, y - d }, 1.8f);
    };
    ui::ScrollbarStyle bar;
    bar.track = look.line;
    bar.thumb = look.dim;
    bar.thickness = 7.0f;
    p.view.setScrollbarStyle (bar);
    p.view.setDrawsBackground (false);
    p.view.setScrollbarsShown (false, true);
    p.view.setContent (p.strip);
    for (ui::Component* c : { (ui::Component*) &p.name, (ui::Component*) &p.here, (ui::Component*) &p.close, (ui::Component*) &p.view })
        addAndMakeVisible (*c);
}
CreditsCard::~CreditsCard() = default;

void CreditsCard::open()
{
    auto* parent = getParentComponent();
    if (parent == nullptr || isOpen()) return;
    pressedOutside = false;
    setBounds (parent->getLocalBounds());
    toFront();
    setVisible (true);
    layout();
    parts->view.setViewPosition ({ 0, 0 });
    repaint();
}
void CreditsCard::close()
{
    if (! isOpen()) return;
    setVisible (false);
    if (auto* parent = getParentComponent()) parent->repaint();
}
void CreditsCard::resized() { if (isOpen()) layout(); }

void CreditsCard::layout()
{
    auto& p = *parts;
    const auto b = getLocalBounds();
    const float w = std::min (cardW, b.w - 2 * gapToEdge), h = std::min (cardH, b.h - 2 * gapToEdge);
    card = { std::floor ((b.w - w) / 2), std::floor ((b.h - h) / 2), w, h };
    p.close.setBounds ({ card.right() - 34, card.y + 10, 24, 24 });
    const float byW = measureText ("Created by ", look.font (13.0f, false));
    p.name.setBounds ({ card.x + pad + byW, card.y + 72, std::ceil (measureText ("Nir Yaniv", look.font (13.0f, true))), 20 });
    // the last line, centred: the words, then the button
    const float words = std::ceil (measureText (moreText, look.font (12.0f, false))), button = 48, between = 8;
    const float x = std::floor (card.x + (card.w - words - between - button) / 2), y = card.bottom() - footH + 14;
    p.more = { x, y, words + 2, 24 };
    p.here.setBounds ({ x + words + between, y, button, 24 });
    const Rect well { card.x + pad, card.y + headH, card.w - 2 * pad, card.h - headH - footH };
    p.view.setBounds ({ well.x + 14, well.y + 6, well.w - 18, well.h - 12 });

    const float width = p.view.getWidth() - 18;
    if (width == p.textWidth) return;
    p.textWidth = width;
    std::vector<Line> lines;
    const Line title { "", look.font (12.0f, true), look.accent, 0, 20 }, names { "", look.font (11.5f, true), look.text, 0, 15 },
               by { "", look.font (11.0f, false), look.dim, 0, 14 }, body { "", look.font (10.0f, false), look.dim, 0, 13 };
    const auto space = [&] (float height) { lines.push_back ({ "", body.font, body.colour, 0, height }); };
    space (4);
    p.add (lines, *this, "Built with", title, width);
    for (const auto& lib : text.builtWith)
    {
        p.add (lines, *this, lib.names, names, width);
        p.add (lines, *this, lib.by, by, width);
        space (6);
    }
    if (! text.note.empty()) { p.add (lines, *this, text.note, by, width); space (6); }
    space (6);
    p.add (lines, *this, "Licences", title, width);
    // the licences file as it is; a line of dashes becomes space, a line between two of them (or over ====) a heading
    std::vector<std::string> file (1);
    for (int i = 0; i < creditsLicencesSize; ++i)
    {
        const char c = (char) creditsLicences[i];
        if (c == '\n') file.emplace_back();
        else if (c != '\r') file.back() += c;
    }
    const auto ruler = [&file] (size_t i)
    {
        return i < file.size() && file[i].size() > 20 && (file[i][0] == '-' || file[i][0] == '=')
            && file[i].find_first_not_of (file[i][0]) == std::string::npos;
    };
    for (size_t i = 0; i < file.size(); ++i)
    {
        if (ruler (i)) space (ruler (i + 2) ? 8.0f : 4.0f);
        else if (file[i].empty()) space (6);
        else p.add (lines, *this, file[i], ruler (i + 1) ? names : body, width);
    }
    // into blocks
    p.strip.blocks.clear();
    float top = 0;
    for (size_t i = 0; i < lines.size(); i += 24)
    {
        auto block = std::make_unique<Block>();
        block->lines.assign (lines.begin() + (long) i, lines.begin() + (long) std::min (lines.size(), i + 24));
        float height = 0;
        for (const auto& l : block->lines) height += l.height;
        p.strip.addAndMakeVisible (*block);
        block->setBounds ({ 0, top, width, height });
        top += height;
        p.strip.blocks.push_back (std::move (block));
    }
    p.strip.setBounds ({ 0, 0, width, top + 4 });
    p.view.contentResized();
}

void CreditsCard::paint (ui::Graphics& g)
{
    g.setColour (Color::black().withAlpha (0.6f));
    g.fillRect (getLocalBounds());
    for (int i = 5; i > 0; --i)   // a soft shadow
    {
        g.setColour (Color::black().withAlpha (0.10f));
        const float s = 2.0f * (float) i;
        g.fillRoundedRect ({ card.x - s, card.y - s + 3, card.w + 2 * s, card.h + 2 * s }, 8 + s);
    }
    g.setColour (Color::fromARGB (0xff2f3236));
    g.fillRoundedRect (card, 8);
    if (const auto& metal = metalPicture(); metal.isValid())
        if (auto* host = getHost())
            g.drawImage (host->getImageCache().get (metal), { 0, 0, card.w * 2, card.h * 2 }, card, ui::RoundedRect { card, ui::CornerRadii::all (8) });
    g.setColour (look.light);
    g.drawRoundedRect ({ card.x + 1, card.y + 1, card.w - 2, card.h - 2 }, 7, 1);
    g.setColour (look.line);
    g.drawRoundedRect (card, 8, 1);

    // NY | Name, as on the panel
    const float x = card.x + pad, y = card.y + 8;
    const auto nyFont = serif (22, false);
    g.setColour (look.text);
    g.setFont (nyFont);
    g.drawText ("NY", { x, y + 5, 40, 30 }, ui::Justification::Left);
    const float lineX = x + std::round (g.measureText ("NY")) + 6;
    g.setColour (look.text.withAlpha (0.5f));
    g.fillRect ({ lineX, y + 9.5f, 1, 21 });
    g.setColour (look.accent);
    g.setFont (serif (30, true));
    g.drawText (text.name, { lineX + 7, y, card.right() - 40 - lineX, 40 }, ui::Justification::Left);
    g.setColour (look.text);
    g.setFont (look.font (12.0f, false));
    g.drawText ("Version " + text.version, { x, card.y + 51, 300, 18 }, ui::Justification::Left);
    g.setFont (look.font (13.0f, false));
    g.drawText ("Created by ", { x, card.y + 72, 120, 20 }, ui::Justification::Left);
    // the well
    const Rect well { card.x + pad, card.y + headH, card.w - 2 * pad, card.h - headH - footH };
    g.setColour (look.well);
    g.fillRoundedRect (well, 6);
    g.setColour (look.line);
    g.drawRoundedRect (well, 6, 1);
    g.setColour (look.text);
    g.setFont (look.font (12.0f, false));
    g.drawText (moreText, parts->more, ui::Justification::Left);
}

void CreditsCard::mouseDown (const ui::MouseEvent& e) { pressedOutside = ! card.contains (e.position); }
void CreditsCard::mouseUp (const ui::MouseEvent& e)
{
    if (pressedOutside && ! card.contains (e.position)) close();
    pressedOutside = false;
}

bool CreditsCard::keyDown (const eacp::Graphics::KeyEvent& key)
{
    if (! isOpen() || key.keyCode != eacp::Graphics::KeyCode::Escape) return false;
    escapeDown = true;
    close();
    return true;
}
bool CreditsCard::keyUp (const eacp::Graphics::KeyEvent& key)   // (the host hears of neither half of that Esc)
{
    if (! escapeDown || key.keyCode != eacp::Graphics::KeyCode::Escape) return false;
    escapeDown = false;
    return true;
}

Rect CreditsCard::linkBounds() const { return parts->name.getBounds(); }
Rect CreditsCard::hereBounds() const { return parts->here.getBounds(); }
Rect CreditsCard::closeBounds() const { return parts->close.getBounds(); }
Rect CreditsCard::textBounds() const { return parts->view.getBounds(); }
float CreditsCard::scrolled() const { return parts->view.getViewPosition().y; }
std::string CreditsCard::shownText() const
{
    std::string all;
    for (const auto& b : parts->strip.blocks)
        for (const auto& l : b->lines) all += l.text + "\n";
    return all;
}
} // namespace ny
