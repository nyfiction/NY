#include "ProgressWindow.h"
#include <algorithm>
#include <cmath>

namespace wuv
{
namespace
{
std::string elapsedText (double seconds)
{
    const int s = (int) seconds;
    return s < 60 ? std::to_string (s) + " s" : std::to_string (s / 60) + " min " + (s % 60 < 10 ? "0" : "") + std::to_string (s % 60) + " s";
}
} // namespace

ProgressWindow::ProgressWindow() { setVisible (false); }
ProgressWindow::~ProgressWindow() { stopTimer(); }

void ProgressWindow::start (std::string t, std::shared_ptr<RenderProgress> p)
{
    title = std::move (t);
    progress = std::move (p);
    started = ui::milliseconds();
    shown = false;
    setVisible (true);   // (invisible until showAfterMs, but already taking the clicks)
    toFront();
    startTimerHz (15);
}

void ProgressWindow::finish()
{
    stopTimer();
    shown = false;
    ready = nullptr;
    setVisible (false);
    if (auto g = std::move (gone)) { gone = nullptr; g(); }
}

void ProgressWindow::finishWhen (std::function<bool()> r, std::function<void()> g)
{
    ready = std::move (r);
    gone = std::move (g);
    waitingSince = ui::milliseconds();
    startTimerHz (60);   // (a frame at a time now)
}

void ProgressWindow::timerCallback()
{
    if (ready && (ready() || ui::milliseconds() - waitingSince > waitMs)) { finish(); return; }
    if (! shown && ui::milliseconds() - started >= showAfterMs) shown = true;
    if (shown) repaint();
}

void ProgressWindow::drawCard (ui::Painter& g, const ui::Box& c, const std::string& title, int step, int steps, const std::string& stepName, double seconds)
{
    g.setColour (colours::window);
    g.fillRoundedRect (c, 12);
    g.setColour (colours::border);
    g.drawRoundedRect (c, 12, 1.0f);
    const float x = c.getX() + 22, inner = c.getWidth() - 44, y = c.getY();
    g.setColour (colours::text);
    g.setFont (uiFont (14, true));
    g.drawText (title, { x, y + 18, inner, 20 });
    g.setColour (colours::textSoft);
    g.setFont (uiFont (12.5f));
    const std::string what = steps > 1 ? "Step " + std::to_string (step) + " of " + std::to_string (steps) + ": " + stepName
                           : ! stepName.empty() ? stepName + "..." : std::string ("Working on it...");
    g.drawText (what, { x, y + 46, inner, 18 });

    // the bar: the steps done, and the current one half-filled; one step (an effect): a band that sweeps
    const ui::Box bar { x, y + 76, inner, 10 };
    g.setColour (colours::field);
    g.fillRoundedRect (bar, 5);
    g.setColour (colours::border);
    g.drawRoundedRect (bar, 5, 1);
    g.setColour (colours::accent);
    if (steps > 1)
    {
        const float done = std::clamp (((float) step - 0.5f) / (float) steps, 0.0f, 1.0f);
        g.fillRoundedRect ({ bar.getX(), bar.getY(), std::max (10.0f, bar.getWidth() * done), bar.getHeight() }, 5);
    }
    else
    {
        const float band = bar.getWidth() * 0.25f;
        const float phase = (float) std::fmod (seconds / 1.6, 1.0);
        const float left = bar.getX() - band + (bar.getWidth() + band) * phase;
        g.save();
        g.clipTo (bar);
        g.fillRoundedRect ({ left, bar.getY(), band, bar.getHeight() }, 5);
        g.restore();
    }
    g.setColour (colours::faint);
    g.setFont (uiFont (11));
    g.drawText ("Wuv is working: " + elapsedText (seconds) + " so far", { x, y + 98, inner, 16 });
}

void ProgressWindow::paint (ui::Painter& g)
{
    if (! shown) return;
    g.fillAll (colours::black.withAlpha (0.45f));
    const ui::Box card { std::round ((getWidth() - cardW) / 2), std::round ((getHeight() - cardH) / 2), cardW, cardH };
    const auto now = progress ? progress->now() : RenderProgress::Now {};
    drawCard (g, card, title, now.step, now.steps, now.name, (ui::milliseconds() - started) / 1000.0);
}
} // namespace wuv
