#include "TonePanel.h"
#include "../Text.h"

#include <algorithm>
#include <cmath>

namespace jung::window
{
namespace
{
    constexpr float boxW = 860.0f, boxH = 660.0f;
    const char* const bullet = "\xe2\x80\xa2 ";

    std::string gainText (float db) { return std::abs (db) < 0.05f ? std::string ("off") : (db > 0.0f ? "+" : "") + text::fixed (db, 1) + " dB"; }
    std::string hzText (float hz)
    {
        return hz >= 1000.0f ? text::fixed (hz / 1000.0f, 2) + " kHz" : std::to_string ((long) std::lround (hz)) + " Hz";
    }

    std::string lowText (const tonecore::EqSettings& e)
    {
        return std::abs (e.lowGainDb) < 0.05f ? std::string ("off")
                                              : gainText (e.lowGainDb) + " at " + hzText (e.lowFreqHz) + (e.lowBell ? "  bell" : "  shelf");
    }
    std::string midText (float g, float hz) { return std::abs (g) < 0.05f ? std::string ("off") : gainText (g) + " at " + hzText (hz); }
    std::string cutoffText (float hz) { return hz >= 19999.0f ? std::string ("open") : hzText (hz); }

    std::string joinLines (const std::vector<std::string>& lines)
    {
        std::string out;
        for (size_t i = 0; i < lines.size(); ++i)
            out += (i > 0 ? "\n" : "") + lines[i];
        return out;
    }

    // An arrow along y from x0 to x1: a 2-unit shaft and a head 9 wide and 7 long.
    kit::PathBuilder arrowPath (float x0, float x1, float y)
    {
        const float dir = x1 >= x0 ? 1.0f : -1.0f;
        const float headLength = std::min (7.0f, std::abs (x1 - x0));
        const float base = x1 - dir * headLength;
        kit::PathBuilder p;
        p.moveTo ({ x0, y - 1.0f });
        p.lineTo ({ base, y - 1.0f });
        p.lineTo ({ base, y - 4.5f });
        p.lineTo ({ x1, y });
        p.lineTo ({ base, y + 4.5f });
        p.lineTo ({ base, y + 1.0f });
        p.lineTo ({ x0, y + 1.0f });
        p.close();
        return p;
    }
} // namespace

// The report's text: wrapped lines in a dark box, scrolled with the wheel or the trackpad.
struct TonePanel::TextView final : kit::Component
{
    std::string text;
    float scroll = 0.0f, contentHeight = 0.0f;

    void setText (std::string t)
    {
        text = std::move (t);
        scroll = 0.0f;
        repaint();
    }
    float visibleHeight() const { return getHeight() - 10.0f; }
    bool wantsWheel() const override { return true; }
    void mouseWheelMove (const kit::Mouse& m) override
    {
        const float step = (m.preciseWheel ? m.wheelY : m.wheelY * 40.0f) / kit::designScale();
        scroll = std::clamp (scroll - step, 0.0f, std::max (0.0f, contentHeight - visibleHeight()));
        repaint();
    }
    void paint (Painter& g) override
    {
        const auto r = getLocalBox();
        g.setColour (colours::control);
        g.fillRect (r);
        const Box inner = r.reduced (5.0f);
        g.save();
        g.clipTo (inner);
        g.setColour (colours::text);
        g.setFont (font (14.5f));   // 0.117.0: was 13
        contentHeight = g.drawWrapped (text, Box { inner.x, inner.y - scroll, inner.w - 8.0f, 100000.0f });
        g.restore();
        if (contentHeight > visibleHeight())
        {
            const float track = visibleHeight(), thumb = std::max (20.0f, track * track / contentHeight);
            const float y = inner.y + (track - thumb) * scroll / std::max (1.0f, contentHeight - track);
            g.setColour (colours::dimText.withAlpha (0.5f));
            g.fillRoundedRect (Box { r.getRight() - 8.0f, y, 5.0f, thumb }, 2.5f);
        }
        g.setColour (colours::panelEdge);
        g.drawRect (r, 1.0f);
    }
};

TonePanel::TonePanel (Context& c) : context (c), detailText (std::make_unique<TextView>())
{
    setWantsKeyboardFocus (true);
    applyButton.onClick = [this] { apply(); };
    cancelButton.onClick = [this] { close(); };
    applyButton.setTooltip ("Set the proposed LOW, LoMID, HiMID and CUTOFF");
    styleButton (applyButton);
    styleButton (cancelButton);
    for (auto* child : std::initializer_list<kit::Component*> { &applyButton, &cancelButton, detailText.get() })
        addAndMakeVisible (*child);
}

TonePanel::~TonePanel() { stopWorker(); }

std::string TonePanel::getDetailText() const { return detailText->text; }

Box TonePanel::box() const
{
    const float h = std::min (boxH, getHeight() - 16.0f);   // (JungBass's window is lower)
    return { std::floor ((getWidth() - boxW) / 2.0f), std::floor ((getHeight() - h) / 2.0f), boxW, h };
}

// 0.117.0: the layout of Jung's window: a title row, then sections (drawSection) holding the content.
Box TonePanel::verdictArea() const { return box().reduced (20.0f).withTrimmedTop (34.0f).withHeight (44.0f); }
Box TonePanel::tableArea() const { return box().reduced (20.0f).withTrimmedTop (86.0f).withHeight (222.0f); }
Box TonePanel::textArea() const
{
    const auto t = tableArea();
    return { t.x, t.getBottom() + 10.0f, t.w, box().reduced (20.0f).getBottom() - 40.0f - t.getBottom() - 10.0f };
}

void TonePanel::resized()
{
    const auto b = box().reduced (20.0f);
    detailText->setBounds (textArea().reduced (10.0f).withTrimmedTop (22.0f));
    const float y = b.getBottom() - 28.0f;
    cancelButton.setBounds (Box { b.getRight() - 90.0f, y, 90.0f, 26.0f });
    applyButton.setBounds (Box { b.getRight() - 90.0f - 98.0f, y, 90.0f, 26.0f });
}

TonePanel::Verdict TonePanel::verdict() const
{
    if (report == nullptr)
        return Verdict::none;
    if (report->synth)
        return Verdict::synth;
    const auto& sg = report->suggestion;
    if (! sg.changed)
        return Verdict::fine;
    // big: a band moved 5 dB or more, the cutoff by more than an octave, or a part of the sound 4 dB or more off its range
    const auto& a = sg.before.eq;
    const auto& b = sg.after.eq;
    const float bandMove = std::max ({ std::abs (b.lowGainDb - a.lowGainDb), std::abs (b.loMidGainDb - a.loMidGainDb),
                                       std::abs (b.hiMidGainDb - a.hiMidGainDb) });
    const double cutoffOctaves = std::abs (std::log2 (std::max (20.0f, sg.after.cutoffHz) / std::max (20.0f, sg.before.cutoffHz)));
    double worst = 0.0;
    for (const auto& r : sg.checkBefore)
        worst = std::max (worst, (double) std::abs (r.offBy));
    return bandMove >= 5.0f || cutoffOctaves > 1.0 || worst >= 4.0 ? Verdict::major : Verdict::minor;
}

std::string TonePanel::getVerdictText() const
{
    switch (verdict())
    {
        case Verdict::synth: return "Synth bass";
        case Verdict::fine:  return "Sounds right";
        case Verdict::minor: return "Small touch-up";
        case Verdict::major: return "Needs work";
        case Verdict::none:  break;
    }
    return {};
}

// One control: its name, a scale (gain -12..+12 dB, or the cutoff 20 Hz..20 kHz) with where it is now (grey) and where
// the proposal puts it (amber, an arrow from now), and the two values in words.
void TonePanel::paintCard (Painter& g, Box r, const char* name, float nowGain, float nowHz, float toGain, float toHz,
                           const std::string& nowText, const std::string& toText, bool cutoffCard) const
{
    const bool changed = nowText != toText;
    g.setColour (colours::control);
    g.fillRoundedRect (r, 5.0f);
    g.setColour (changed ? colours::accent.withAlpha (0.8f) : colours::panelEdge);
    g.drawRoundedRect (r.reduced (0.5f), 5.0f, changed ? 1.5f : 1.0f);
    auto in = r.reduced (12.0f, 8.0f);
    g.setColour (colours::bass);
    g.setFont (font (15.0f, true));
    g.drawText (name, in.removeFromTop (20.0f), kit::Align::left);

    // the scale
    const auto scale = in.removeFromTop (34.0f).reduced (2.0f, 9.0f);
    g.setColour (colours::track);
    g.fillRoundedRect (scale, 3.0f);
    auto xOf = [&] (float gainDb, float hz)
    {
        const float t = cutoffCard ? (float) (std::log (std::clamp (hz, 20.0f, 20000.0f) / 20.0f) / std::log (1000.0f))
                                   : (std::clamp (gainDb, -12.0f, 12.0f) + 12.0f) / 24.0f;
        return scale.x + t * scale.w;
    };
    if (! cutoffCard)
    {
        g.setColour (colours::dimText.withAlpha (0.6f));
        g.drawVerticalLine (std::floor (scale.getCentreX()), scale.y - 3.0f, scale.getBottom() + 3.0f);   // 0 dB
    }
    const float x0 = xOf (nowGain, nowHz), x1 = xOf (toGain, toHz);
    if (changed && std::abs (x1 - x0) > 3.0f)
    {
        g.setColour (colours::accent.withAlpha (0.85f));
        g.fillPath (arrowPath (x0, x1, scale.getCentreY()));
    }
    g.setColour (colours::dimText);
    g.fillEllipse (Box { x0 - 5.0f, scale.getCentreY() - 5.0f, 10.0f, 10.0f });
    if (changed)
    {
        g.setColour (colours::accent);
        g.fillEllipse (Box { x1 - 6.0f, scale.getCentreY() - 6.0f, 12.0f, 12.0f });
    }
    g.setFont (font (11.0f));
    g.setColour (colours::dimText);
    const auto ends = in.removeFromTop (14.0f);
    g.drawText (cutoffCard ? "20 Hz" : "-12", ends, kit::Align::left);
    g.drawText (cutoffCard ? "20 kHz" : "+12 dB", ends, kit::Align::right);

    // the words
    in.removeFromTop (6.0f);
    g.setFont (font (12.0f));
    g.setColour (colours::dimText);
    g.drawText ("NOW", in.removeFromTop (16.0f), kit::Align::left);
    g.setFont (font (14.0f));
    g.setColour (colours::text);
    g.drawText (nowText, in.removeFromTop (20.0f), kit::Align::left);
    in.removeFromTop (4.0f);
    g.setFont (font (12.0f));
    g.setColour (colours::dimText);
    g.drawText ("PROPOSED", in.removeFromTop (16.0f), kit::Align::left);
    g.setFont (font (14.0f, changed));
    g.setColour (changed ? colours::accent : colours::dimText);
    g.drawText (changed ? toText : std::string ("no change"), in.removeFromTop (20.0f), kit::Align::left);
}

void TonePanel::paint (Painter& g)
{
    g.fillAll (colours::black.withAlpha (0.55f));
    const auto r = box();
    g.setColour (colours::background);   // the window's own background, sections on it (0.117.0)
    g.fillRoundedRect (r, 8.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRect (r.reduced (0.5f), 8.0f, 1.0f);
    const auto inner = r.reduced (20.0f);

    // the title row: SUGGEST EQ, then the kind
    g.setColour (colours::bass);
    g.setFont (font (20.0f, true));
    const std::string title ("SUGGEST EQ");
    g.drawText (title, inner.withHeight (28.0f), kit::Align::left);
    if (report != nullptr)
    {
        const float w = std::round (kit::textWidth (title, font (20.0f, true)));
        std::string sample;
        if (const auto slash = report->sampleId.find ('/'); slash != std::string::npos)
            sample = report->sampleId.substr (slash + 1);
        g.setColour (colours::dimText);
        g.setFont (font (15.0f));
        g.drawText (std::string (report->synth ? "synth bass" : tonecore::instrumentName (report->instrument))
                        + (! report->sampleId.empty() ? "   " + sample : std::string()),
                    inner.withHeight (28.0f).withTrimmedLeft (w + 14.0f), kit::Align::left);
    }

    // the verdict, big
    {
        const auto v = verdict();
        Color c = colours::dimText;
        std::string text = "Listening" + std::string ((size_t) (1 + dots % 3), '.');
        if (v == Verdict::fine)       c = colours::bass;
        else if (v == Verdict::minor) c = colours::accent;
        else if (v == Verdict::major) c = colours::warning;
        if (v != Verdict::none)
            text = getVerdictText();
        else if (stage == Stage::failed)
            text = "Could not listen";
        g.setColour (c);
        g.setFont (font (32.0f, true));
        g.drawText (text, verdictArea(), kit::Align::left);
    }

    drawSection (g, tableArea(), "PROPOSAL", colours::bass);
    drawSection (g, textArea(), "WHAT JUNG HEARD", colours::bass);
    if (report == nullptr)
        return;
    const auto& now = report->current;
    const auto& to = report->suggestion.after;
    auto cards = tableArea().reduced (10.0f).withTrimmedTop (22.0f);
    const float gap = 10.0f, w = std::floor ((cards.w - 3.0f * gap) / 4.0f);
    paintCard (g, cards.removeFromLeft (w), "LOW", now.eq.lowGainDb, now.eq.lowFreqHz, to.eq.lowGainDb, to.eq.lowFreqHz,
               lowText (now.eq), lowText (to.eq), false);
    cards.removeFromLeft (gap);
    paintCard (g, cards.removeFromLeft (w), "LoMID", now.eq.loMidGainDb, now.eq.loMidFreqHz, to.eq.loMidGainDb, to.eq.loMidFreqHz,
               midText (now.eq.loMidGainDb, now.eq.loMidFreqHz), midText (to.eq.loMidGainDb, to.eq.loMidFreqHz), false);
    cards.removeFromLeft (gap);
    paintCard (g, cards.removeFromLeft (w), "HiMID", now.eq.hiMidGainDb, now.eq.hiMidFreqHz, to.eq.hiMidGainDb, to.eq.hiMidFreqHz,
               midText (now.eq.hiMidGainDb, now.eq.hiMidFreqHz), midText (to.eq.hiMidGainDb, to.eq.hiMidFreqHz), false);
    cards.removeFromLeft (gap);
    paintCard (g, cards, "CUTOFF", 0.0f, now.cutoffHz, 0.0f, to.cutoffHz,
               report->filterIsLowPass ? cutoffText (now.cutoffHz) : std::string ("not a low-pass"),
               report->filterIsLowPass ? cutoffText (to.cutoffHz) : std::string ("not a low-pass"), true);
}

void TonePanel::mouseDown (const kit::Mouse& m)
{
    if (! box().contains (m.position))
        close();
}

bool TonePanel::keyPressed (const kit::Key& k)
{
    if (k.key == kit::Key::escape)
    {
        close();
        return true;
    }
    return false;
}

void TonePanel::stopWorker()
{
    ++generation;
    if (worker.joinable())
    {
        stopping.store (true);
        worker.join();   // (the check can't be interrupted: this waits for it to finish, its report is dropped)
    }
    stopping.store (false);
    listener.reset();
}

void TonePanel::open()
{
    stopWorker();
    report.reset();
    stage = Stage::listening;
    detailText->setText ({});
    applyButton.setEnabled (false);
    setVisible (true);
    toFront();
    grabKeyboardFocus();
    startTimerHz (4);
    repaint();
    // The copy is made on the message thread (it loads the samples), a moment after "Listening..." is drawn.
    const int gen = generation;
    kit::callAfter (30, kit::ifAlive (watch, [this, gen]
    {
        if (generation != gen || ! isVisible())
            return;
        listener = tone::makeListener (context.engine.saveState());
        auto& engine = listener->engine;
        auto back = [alive = watch.handle(), this, gen] (std::shared_ptr<tone::Report> rep)
        {
            if (auto token = alive.lock(); token && *token && generation == gen)
                show (std::make_unique<tone::Report> (std::move (*rep)));
        };
        // The check off the message thread, on the listener (a copy of the state); its report is handed back on the
        // message thread (the panel may be gone by then: the watch).
        worker = std::thread ([&engine, back, this]
        {
            auto rep = std::make_shared<tone::Report> (tone::check (engine));
            if (stopping.load())
                return;
            kit::callAsync ([back, rep] { back (rep); });
        });
    }));
}

void TonePanel::runNow()
{
    stopWorker();
    setVisible (true);
    auto l = tone::makeListener (context.engine.saveState());
    show (std::make_unique<tone::Report> (tone::check (l->engine)));
}

void TonePanel::show (std::unique_ptr<tone::Report> rep)
{
    stopTimer();
    if (worker.joinable())
        worker.join();   // it has handed its report over: it is ending
    listener.reset();
    report = std::move (rep);
    stage = report != nullptr ? Stage::ready : Stage::failed;
    std::vector<std::string> lines;
    if (report != nullptr)
    {
        const auto& sg = report->suggestion;
        if (report->synth)
            lines.push_back ("This is a synth bass: its sound is designed, not recorded, so there is nothing to compare it with. "
                             "SUGGEST EQ is made for sampled basses (electric, fretless, upright).");
        else if (sg.changed)
            for (const auto& s : sg.reasons)
                lines.push_back (bullet + s);
        else
            lines.push_back ("Nothing to change: every part of the sound is within the range of the basses you approved.");
        for (const auto& s : sg.notes)
            if (! report->synth)
                lines.push_back (bullet + s);
        lines.push_back ({});
        if (! context.engine.bassOnly)
            lines.push_back ("The bass against the drums: " + text::fixed (report->bassVsDrumsLu, 1) + " LU (loudness).");
        lines.push_back (report->synth ? "Its sound, region by region (against an electric bass's, for information):"
                                       : "Its sound, region by region (now  ->  with the proposal):");
        for (size_t i = 0; i < sg.checkBefore.size(); ++i)
        {
            const auto& b = sg.checkBefore[i];
            const auto& a = i < sg.checkAfter.size() ? sg.checkAfter[i] : b;
            auto st = [] (const tonecore::RegionCheck& c)
            {
                return c.status == tonecore::Status::ok ? std::string ("ok")
                                                        : std::string (c.status == tonecore::Status::high ? "too strong by " : "too weak by ")
                                                              + text::fixed (std::abs (c.offBy), 1) + " dB";
            };
            lines.push_back ("   " + b.name + ":  " + st (b) + (report->synth ? std::string() : "  ->  " + st (a)));
        }
        if (! report->sampleIssues.empty())
        {
            lines.push_back ({});
            lines.push_back ("The sample itself (things the EQ can't fix):");
            for (const auto& i : report->sampleIssues)
                lines.push_back (bullet + i.title + ": " + i.detail + ". " + i.treatment);
        }
    }
    detailText->setText (joinLines (lines));
    applyButton.setEnabled (report != nullptr && ! report->synth && report->suggestion.changed);
    repaint();
}

void TonePanel::apply()
{
    if (report == nullptr || report->synth || ! report->suggestion.changed)
        return;
    tone::applySettings (context.engine, report->suggestion.after, report->filterIsLowPass);
    if (onApplied)
        onApplied();
    close();
}

void TonePanel::close()
{
    stopTimer();
    stopWorker();
    setVisible (false);
}

void TonePanel::timerCallback()
{
    ++dots;
    repaint();
}
} // namespace jung::window
