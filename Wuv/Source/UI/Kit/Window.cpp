#include "Window.h"
#include <map>
#include <sstream>

namespace wuv::ui
{
namespace
{
std::map<const eacp::UI::ComponentHost*, Window*>& registry()
{
    static std::map<const eacp::UI::ComponentHost*, Window*> r;
    return r;
}
std::vector<Window*>& modals()
{
    static std::vector<Window*> m;
    return m;
}

// The window's root: the content filling it, and a tooltip floating over it. Keys nobody took end here.
struct Frame final : Component
{
    Component& content;
    std::function<bool (const Key&)>* unhandled = nullptr;
    explicit Frame (Component& c) : content (c)
    {
        setInterceptsMouseClicks (false);
        addAndMakeVisible (content);
    }
    void resized() override { content.setBounds (getLocalBox()); }
    bool keyPressed (const Key& k) override { return unhandled != nullptr && *unhandled && (*unhandled) (k); }
};
} // namespace

// ------------------------------------------------------------------------------------------ tooltips
struct Window::Tip final : Component, Timer
{
    Component* waitingFor = nullptr;
    Point mouse;
    std::string text;
    Tip() { setInterceptsMouseClicks (false); setVisible (false); }
    void paint (Painter& g) override
    {
        g.setColour (argb (0xff20232a));
        g.fillRoundedRect (getLocalBox(), 4.f);
        g.setColour (argb (0xff2c3037));
        g.drawRoundedRect (getLocalBox().reduced (0.5f), 4.f, 1.f);
        g.setColour (argb (0xffe8ebef));
        g.setFont (uiFont (12.5f));
        g.drawWrapped (text, getLocalBox().reduced (8.f, 5.f));
    }
    void timerCallback() override
    {
        stopTimer();
        if (waitingFor == nullptr || waitingFor->getTooltip().empty() || getParentComponent() == nullptr) return;
        text = waitingFor->getTooltip();
        auto* frame = getParentComponent();
        const float maxW = 320.f;
        const float w = std::min (maxW, textWidth (text, uiFont (12.5f)) + 18.f);
        int lines = 1;
        for (const char c : text) if (c == '\n') ++lines;
        lines = std::max (lines, (int) std::ceil (textWidth (text, uiFont (12.5f)) / (maxW - 18.f)));
        const float h = 10.f + 16.f * (float) lines;
        float x = std::min (mouse.x + 12.f, frame->getWidth() - w - 4.f), y = mouse.y + 20.f;
        if (y + h > frame->getHeight()) y = mouse.y - h - 8.f;
        setBounds (std::max (4.f, x), std::max (4.f, y), w, h);
        setVisible (true);
        toFront();
        repaint();
    }
};

// ------------------------------------------------------------------------------------------ the host (one GPU view)
struct Window::Host final : eacp::UI::ComponentHost
{
    Window& owner;
    Frame frame;
    explicit Host (Window& w) : owner (w), frame (w.content)
    {
        frame.unhandled = &w.onUnhandledKey;
        setFontPointSize (13.f);
        setFontFamily (eacp::UI::defaultUIFontFamily());
        setBackgroundColour (w.spec.background);
        setRootComponent (frame);
    }
    bool blocked()
    {
        if (modals().empty() || std::find (modals().begin(), modals().end(), &owner) != modals().end()) return false;
        modals().back()->toFront();
        return true;
    }
    void mouseDown (const eacp::Graphics::MouseEvent& e) override { hideTip(); if (! blocked()) ComponentHost::mouseDown (e); }
    void mouseUp (const eacp::Graphics::MouseEvent& e) override { if (modals().empty() || ! blocked()) ComponentHost::mouseUp (e); }
    void mouseDragged (const eacp::Graphics::MouseEvent& e) override { if (modals().empty() || ! blocked()) ComponentHost::mouseDragged (e); }
    void mouseMoved (const eacp::Graphics::MouseEvent& e) override
    {
        if (owner.tip != nullptr) owner.tip->mouse = e.pos;
        ComponentHost::mouseMoved (e);
    }
    void mouseWheel (const eacp::Graphics::MouseEvent& e) override { hideTip(); if (modals().empty() || ! blocked()) ComponentHost::mouseWheel (e); }
    void keyDown (const eacp::Graphics::KeyEvent& e) override { hideTip(); if (modals().empty() || ! blocked()) ComponentHost::keyDown (e); }
    void hideTip()
    {
        if (owner.tip == nullptr) return;
        owner.tip->stopTimer();
        owner.tip->setVisible (false);
    }
};

// ------------------------------------------------------------------------------------------ Window
Window::Window (Component& c, const WindowSpec& s) : content (c), spec (s)
{
    host = std::make_unique<Host> (*this);
    tip = std::make_unique<Tip>();
    host->frame.addChildComponent (*tip);
    registry()[host.get()] = this;

    eacp::Graphics::WindowOptions o;
    o.title = spec.title;
    o.width = (int) spec.width;
    o.height = (int) spec.height;
    o.minWidth = (int) spec.minWidth;
    o.minHeight = (int) spec.minHeight;
    o.isPrimary = false;          // Wuv decides when to quit (unsaved files)
    o.hidesOnClose = true;        // the close button only asks; onClose decides
    o.backgroundColor = spec.background;
    o.flags = { eacp::Graphics::WindowFlags::Titled, eacp::Graphics::WindowFlags::Closable, eacp::Graphics::WindowFlags::Miniaturizable };
    if (spec.resizable) o.flags.add (eacp::Graphics::WindowFlags::Resizable);
    if (spec.utility) o.flags.add (eacp::Graphics::WindowFlags::UtilityWindow);
    o.allowsFullScreen = spec.primary;
    window = std::make_unique<eacp::Graphics::Window> (*host, o);
    window->events.onHidden = [this]
    {
        if (onClose) callAsync ([this, alive = std::weak_ptr<bool> (alive_)] { if (alive.lock()) { if (onClose) onClose(); } });
    };
    if (spec.modal) modals().push_back (this);
}

Window::~Window()
{
    modals().erase (std::remove (modals().begin(), modals().end(), this), modals().end());
    registry().erase (host.get());
    window.reset();
    host.reset();
}

Window* Window::of (const eacp::UI::ComponentHost* h)
{
    const auto it = registry().find (h);
    return it != registry().end() ? it->second : nullptr;
}

eacp::UI::ComponentHost& Window::componentHost() { return *host; }

bool Window::anyModalOpen() { return ! modals().empty(); }

void Window::setTitle (const std::string& t) { window->setTitle (t); }
void Window::setVisible (bool v) { window->setVisible (v); if (v) window->toFront(); }
bool Window::isVisible() { return window->isVisible(); }
void Window::toFront() { window->toFront(); }

void Window::centre()
{
    const auto d = eacp::Graphics::primaryDisplay().workArea;
    const auto size = window->getSize();
    window->setPosition ({ d.x + (d.w - size.x) * 0.5f, d.y + (d.h - size.y) * 0.4f });
}

void Window::setContentSize (float w, float h) { window->setSize ({ w, h }); }

Box Window::getFrame() const
{
    const auto p = window->getPosition();
    const auto s = window->getSize();
    return { p.x, p.y, s.x, s.y };
}

void Window::setFrame (const Box& b)
{
    window->setSize ({ b.w, b.h });
    window->setPosition ({ b.x, b.y });
}

std::string Window::stateString() const
{
    const auto f = getFrame();
    std::ostringstream s;
    s << (int) f.x << " " << (int) f.y << " " << (int) f.w << " " << (int) f.h;
    return s.str();
}

void Window::restoreState (const std::string& state)
{
    std::istringstream in (state);
    float x, y, w, h;
    if (! (in >> x >> y >> w >> h)) return;
    const auto d = eacp::Graphics::primaryDisplay().frame;
    if (w < spec.minWidth || h < spec.minHeight || w > 20000 || h > 20000) return;
    if (x + 80 > d.x + d.w || y + 40 > d.y + d.h || x + w < d.x + 80) return;   // (only the primary display is checked)
    setFrame ({ x, y, w, h });
}

void Window::hovered (Component* c)
{
    if (tip == nullptr) return;
    tip->setVisible (false);
    tip->waitingFor = c;
    if (! c->getTooltip().empty()) tip->startTimer (650);
}

void Window::unhovered (Component* c)
{
    if (tip == nullptr || tip->waitingFor != c) return;
    tip->stopTimer();
    tip->setVisible (false);
    tip->waitingFor = nullptr;
}

// ------------------------------------------------------------------------------------------ snapshots
eacp::Graphics::Image renderImage (Component& c, float scale)
{
    auto* parent = c.getParentComponent();
    const auto bounds = c.getBox();
    if (parent != nullptr) parent->removeChildComponent (c);
    Component placeholder;   // (declared first: it outlives the host, which holds it last)
    eacp::UI::ComponentHost host;
    host.setFontPointSize (13.f);
    host.setFontFamily (eacp::UI::defaultUIFontFamily());
    host.setBackgroundColour (argb (0xff1b1d22));
    host.setRootComponent (c);
    host.setBounds ({ 0.f, 0.f, std::max (1.f, bounds.w), std::max (1.f, bounds.h) });
    host.resized();
    host.renderToImage (scale);   // (the first frame lays out paths and text; the second draws them)
    auto image = host.renderToImage (scale);
    host.setRootComponent (placeholder);   // (lets go of c)
    if (parent != nullptr) parent->addAndMakeVisible (c);
    c.setBounds (bounds);
    return image;
}

bool snapshot (Component& c, const std::filesystem::path& png, float scale)
{
    auto image = renderImage (c, scale);
    if (! image.isValid()) return false;
    image.save (eacp::FilePath (png.string()));
    return true;
}
} // namespace wuv::ui
