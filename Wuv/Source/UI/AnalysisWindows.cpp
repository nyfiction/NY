#include "AnalysisWindows.h"
#include "Theme.h"
#include "Core/Text.h"
#include "Core/TimeFormat.h"
#include <cmath>
#include <sstream>

namespace wuv
{
namespace
{
std::string whatIsMeasured (const AudioDocument& d)
{
    const auto r = d.rangeOrAll();
    std::string w = d.selection.hasRange() ? "Selection, " + formatTime (r.length(), d.sampleRate()) : "Whole file, " + formatTime (r.length(), d.sampleRate());
    return w + " - " + d.title();
}
std::string signatureOf (const AudioDocument* d, const std::string& extra)
{
    if (d == nullptr) return "none";
    const auto r = d->rangeOrAll();
    std::ostringstream s;
    s << (const void*) d << ":" << d->changeCount() << ":" << r.start << ":" << r.end << ":" << r.channelMask << ":" << extra;
    return s.str();
}
std::string fmt (double v, int decimals, const char* unit)
{
    return std::isfinite (v) ? text::fixed (v, decimals) + unit : std::string ("-\xe2\x88\x9e") + unit;
}
const ui::Color scaleText = ui::argb (0xff8d949e);
} // namespace

// ------------------------------------------------------------------------------------------------ spectrum
SpectrumView::SpectrumView (DocumentSource s) : source (std::move (s))
{
    for (int order = 10; order <= 15; ++order) size.addItem (std::to_string (1 << order) + " points", order);
    size.setSelectedId (13);
    size.setTooltip ("Bigger: finer in frequency (low notes apart), smoother; smaller: follows changes faster");
    channels.addItem ("Both channels", 1);
    channels.addItem ("Left", 2);
    channels.addItem ("Right", 3);
    channels.setSelectedId (1);
    title.setFont (uiFont (12.5f));
    title.setColour (colours::muted);
    for (auto* c : std::initializer_list<ui::Component*> { &size, &channels, &title }) addAndMakeVisible (*c);
    size.onChange = channels.onChange = [this] { signature = {}; };
    startTimer (250);
    setSize (760, 420);
}

void SpectrumView::timerCallback()
{
    auto* d = source();
    const auto sig = signatureOf (d, std::to_string (size.getSelectedId()) + "/" + std::to_string (channels.getSelectedId()));
    if (sig != signature) { signature = sig; refreshNow(); }
}

void SpectrumView::refreshNow()
{
    auto* d = source();
    spectrum.clear();
    if (d == nullptr || d->numSamples() == 0) { measuredWhat = "No file open"; repaint(); return; }
    const auto r = d->rangeOrAll();
    int mask = channels.getSelectedId() == 2 ? 1 : channels.getSelectedId() == 3 ? 2 : -1;
    if (d->numChannels() < 2) mask = -1;
    rate = d->sampleRate();
    spectrum = averageSpectrum (d->audio(), rate, r.start, r.length(), mask, size.getSelectedId());
    measuredWhat = whatIsMeasured (*d);
    title.setText (measuredWhat);
    repaint();
}

float SpectrumView::xForHz (double hz) const
{
    const double lo = 20.0, hi = std::max (1000.0, rate * 0.5);
    return graph.getX() + graph.getWidth() * (float) (std::log (std::max (hz, lo) / lo) / std::log (hi / lo));
}
double SpectrumView::hzForX (float x) const
{
    const double lo = 20.0, hi = std::max (1000.0, rate * 0.5);
    return lo * std::pow (hi / lo, (double) ((x - graph.getX()) / graph.getWidth()));
}
float SpectrumView::yForDb (float db) const
{
    return graph.getY() + graph.getHeight() * std::clamp (-db / 120.0f, 0.0f, 1.0f);
}

void SpectrumView::resized()
{
    auto r = getLocalBox().reduced (14, 10);
    auto top = r.removeFromTop (28);
    channels.setBounds (top.removeFromRight (140));
    top.removeFromRight (8);
    size.setBounds (top.removeFromRight (130));
    title.setBounds (top);
    r.removeFromTop (8);
    graph = r.withTrimmedLeft (36).withTrimmedBottom (18);
}

void SpectrumView::paint (ui::Painter& g)
{
    ui::paintChassis (g, getLocalBox(), 0.0f);   // 1.1.0: the owner's window frame
    g.setColour (colours::lane);
    g.fillRect (graph);
    g.setFont (monoFont (10.0f));
    for (int db = 0; db >= -120; db -= 20)
    {
        const float y = yForDb ((float) db);
        g.setColour (colours::grid);
        g.drawHorizontalLine (std::floor (y), graph.getX(), graph.getRight());
        g.setColour (scaleText);
        g.drawText (std::to_string (db), ui::Box (graph.getX() - 36.0f, y - 6.0f, 32.0f, 12.0f), ui::Align::right);
    }
    for (auto [hz, label] : { std::pair { 50.0, "50" }, std::pair { 100.0, "100" }, std::pair { 200.0, "200" }, std::pair { 500.0, "500" },
                              std::pair { 1000.0, "1k" }, std::pair { 2000.0, "2k" }, std::pair { 5000.0, "5k" }, std::pair { 10000.0, "10k" },
                              std::pair { 20000.0, "20k" } })
    {
        if (hz >= rate * 0.5) continue;
        const float x = xForHz (hz);
        g.setColour (colours::grid);
        g.drawVerticalLine (std::floor (x), graph.getY(), graph.getBottom());
        g.setColour (scaleText);
        g.drawText (label, ui::Box (x - 20.0f, graph.getBottom() + 3.0f, 40.0f, 12.0f), ui::Align::centred);
    }
    if (spectrum.empty())
    {
        g.setColour (colours::muted);
        g.setFont (uiFont (13.0f));
        g.drawText (! measuredWhat.empty() ? measuredWhat : std::string ("Measuring..."), graph, ui::Align::centred);
        return;
    }
    // the curve: per pixel, the loudest bin it covers
    const int n = ((int) spectrum.size() - 1) * 2;
    ui::PathBuilder fill;
    std::vector<ui::Point> line;
    for (float x = graph.getX(); x <= graph.getRight(); x += 1.0f)
    {
        const double f0 = hzForX (x), f1 = hzForX (x + 1.0f);
        int b0 = (int) std::floor (f0 / rate * n), b1 = (int) std::ceil (f1 / rate * n);
        b0 = std::clamp (b0, 1, (int) spectrum.size() - 1);
        b1 = std::clamp (b1, b0, (int) spectrum.size() - 1);
        float db = -200.0f;
        if ((f1 - f0) / rate * n < 1.0)   // narrower than a bin (the low end): between the two nearest bins
        {
            const double fb = 0.5 * (f0 + f1) / rate * n;
            const int a = std::clamp ((int) fb, 1, (int) spectrum.size() - 2);
            const float k = (float) std::clamp (fb - a, 0.0, 1.0);
            db = spectrum[(size_t) a] * (1.0f - k) + spectrum[(size_t) a + 1] * k;
        }
        else
            for (int b = b0; b <= b1; ++b) db = std::max (db, spectrum[(size_t) b]);
        const float y = yForDb (db);
        if (line.empty()) { fill.moveTo ({ x, graph.getBottom() }); fill.lineTo ({ x, y }); }
        else fill.lineTo ({ x, y });
        line.push_back ({ x, y });
    }
    fill.lineTo ({ graph.getRight(), graph.getBottom() });
    fill.close();
    g.setColour (colours::accent.withAlpha (0.22f));
    g.fillPath (fill);
    g.setColour (colours::accentLight);
    g.drawPolyline (line, 1.6f);
    // under the mouse: frequency, note, level
    if (graph.contains (mouse))
    {
        const double hz = hzForX (mouse.x);
        const int bin = std::clamp ((int) std::lround (hz / rate * n), 0, (int) spectrum.size() - 1);
        g.setColour (ui::withMultipliedAlpha (colours::amber, 0.7f));
        g.drawVerticalLine (std::floor (mouse.x), graph.getY(), graph.getBottom());
        const std::string label = (hz >= 1000.0 ? text::fixed (hz / 1000.0, 2) + " kHz" : text::fixed (hz, 0) + " Hz") + "  " + noteName (hz)
                                  + "  " + text::fixed (spectrum[(size_t) bin], 1) + " dB";
        const auto font = uiFont (12.5f, true);
        g.setFont (font);
        const float w = ui::textWidth (label, font) + 16.0f;
        const ui::Box box (std::min (mouse.x + 8.0f, graph.getRight() - w), graph.getY() + 6.0f, w, 22.0f);
        g.setColour (colours::panel.withAlpha (0.95f));
        g.fillRoundedRect (box, 4.0f);
        g.setColour (colours::text);
        g.drawText (label, box, ui::Align::centred, false);
    }
}

void SpectrumView::mouseMove (const ui::Mouse& e) { mouse = e.position; repaint(); }
void SpectrumView::mouseExit (const ui::Mouse&) { mouse = { -1.0f, -1.0f }; repaint(); }

// ------------------------------------------------------------------------------------------------ loudness
LoudnessView::LoudnessView (DocumentSource s) : source (std::move (s))
{
    addChildComponent (measure);
    measure.onClick = [this] { refreshNow(); };
    startTimer (300);
    setSize (760, 560);
}

void LoudnessView::timerCallback()
{
    auto* d = source();
    const auto sig = signatureOf (d, {});
    if (sig == signature) return;
    signature = sig;
    // long stretches (over 20 minutes) wait for the Measure button, so editing stays quick
    tooLongForAuto = d != nullptr && (double) d->rangeOrAll().length() / d->sampleRate() > 20.0 * 60.0;
    measure.setVisible (tooLongForAuto);
    if (tooLongForAuto) { hasReport = false; measuredWhat = whatIsMeasured (*d); repaint(); return; }
    refreshNow();
}

void LoudnessView::refreshNow()
{
    auto* d = source();
    hasReport = false;
    if (d != nullptr && d->numSamples() > 0)
    {
        const auto r = d->rangeOrAll();
        report = loudnessReport (d->audio(), d->sampleRate(), r.start, r.length(), r.channelMask);
        hasReport = true;
        measuredWhat = whatIsMeasured (*d);
        measure.setVisible (false);
    }
    else measuredWhat = "No file open";
    repaint();
}

void LoudnessView::resized() { measure.setBounds (getLocalBox().withSizeKeepingCentre (120, 32)); }

void LoudnessView::paint (ui::Painter& g)
{
    ui::paintChassis (g, getLocalBox(), 0.0f);   // 1.1.0: the owner's window frame
    auto r = getLocalBox().reduced (16, 12);
    g.setColour (colours::muted);
    g.setFont (uiFont (12.5f));
    g.drawText (measuredWhat, r.removeFromTop (20), ui::Align::left);
    if (! hasReport)
    {
        if (tooLongForAuto)
        {
            g.drawText ("Over 20 minutes: press Measure (it takes a few seconds)", getLocalBox().withTrimmedTop (std::floor (getHeight() / 2) + 24),
                        ui::Align::centredTop);
        }
        return;
    }
    r.removeFromTop (8);
    // the numbers: three big, five small
    struct Big { const char* label; std::string value; };
    const Big big[] = { { "Integrated", fmt (report.integrated, 1, " LUFS") }, { "True peak", fmt (report.truePeakDb, 1, " dBTP") },
                        { "Loudness range", text::fixed (report.range, 1) + " LU" } };
    auto row = r.removeFromTop (64);
    const float bw = std::floor (row.getWidth() / 3);
    for (const auto& b : big)
    {
        auto cell = row.removeFromLeft (bw).reduced (4, 0);
        g.setColour (colours::field);
        g.fillRoundedRect (cell, 6.0f);
        g.setColour (colours::muted);
        g.setFont (uiFont (11.5f));
        g.drawText (b.label, cell.reduced (10, 6).removeFromTop (14), ui::Align::left);
        g.setColour (colours::text);
        g.setFont (monoFont (22.0f));
        g.drawText (b.value, cell.reduced (10, 6).withTrimmedTop (16), ui::Align::left);
    }
    r.removeFromTop (10);
    g.setFont (uiFont (12.5f));
    std::string small;
    small << "Max momentary " << fmt (report.momentaryMax, 1, " LUFS") << "    Max short-term " << fmt (report.shortTermMax, 1, " LUFS")
          << "    Sample peak " << fmt (report.samplePeakDb, 1, " dBFS") << "    RMS " << fmt (report.rmsDb, 1, " dB");
    g.setColour (colours::textSoft);
    g.drawText (small, r.removeFromTop (18), ui::Align::left);
    g.setColour (report.clippedSamples > 0 ? colours::danger : colours::muted);
    g.drawText (report.clippedSamples > 0 ? std::to_string (report.clippedSamples) + " samples at full scale (clipping)" : std::string ("No clipping"),
                r.removeFromTop (18), ui::Align::left);
    r.removeFromTop (8);

    // short-term loudness over time, with the integrated level
    auto curve = r.removeFromTop (150);
    g.setColour (colours::lane);
    g.fillRoundedRect (curve, 6.0f);
    auto plot = curve.reduced (36.0f, 10.0f).withTrimmedRight (-26.0f);
    const float lo = -50.0f, hi = 0.0f;
    auto yOf = [&] (double lufs) { return plot.getY() + plot.getHeight() * (float) ((hi - std::clamp (lufs, (double) lo, (double) hi)) / (hi - lo)); };
    g.setFont (monoFont (10.0f));
    for (int l = 0; l >= -50; l -= 10)
    {
        g.setColour (colours::grid);
        g.drawHorizontalLine (std::floor (yOf (l)), plot.getX(), plot.getRight());
        g.setColour (scaleText);
        g.drawText (std::to_string (l), ui::Box (curve.getX() + 2.0f, yOf (l) - 6.0f, 28.0f, 12.0f), ui::Align::right);
    }
    const auto& c = report.shortTermCurve;
    if (c.size() > 1)
    {
        // the curve in pieces (gaps where it is silent or under the scale)
        std::vector<ui::Point> piece;
        auto flush = [&] { if (piece.size() > 1) { g.setColour (colours::accentLight); g.drawPolyline (piece, 1.5f); } piece.clear(); };
        for (size_t i = 0; i < c.size(); ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (float) i / (float) (c.size() - 1);
            if (! std::isfinite (c[i]) || c[i] < lo) { flush(); continue; }
            piece.push_back ({ x, yOf (c[i]) });
        }
        flush();
    }
    if (std::isfinite (report.integrated))
    {
        g.setColour (colours::amber.withAlpha (0.8f));
        const float y = yOf (report.integrated);
        g.drawDashedLine (plot.getX(), y, plot.getRight(), y, 5.0f, 4.0f, 1.0f);
        g.setFont (uiFont (11.0f));
        g.drawText ("integrated", ui::Box (plot.getRight() - 70.0f, y - 15.0f, 70.0f, 13.0f), ui::Align::right);
    }
    g.setColour (colours::muted);
    g.setFont (uiFont (11.0f));
    g.drawText ("Short-term loudness (3 s) over " + formatTime ((int64) std::llround (report.seconds * 1000.0), 1000.0),
                curve.withTrimmedLeft (40.0f).withHeight (14.0f).translated (0.0f, -1.0f), ui::Align::left);
    r.removeFromTop (12);

    // targets
    g.setFont (uiFont (12.5f, true));
    g.setColour (colours::textSoft);
    g.drawText ("Against loudness targets", r.removeFromTop (20), ui::Align::left);
    for (const auto& t : loudnessTargets())
    {
        auto line = r.removeFromTop (22);
        const double value = t.rmsBased ? report.rmsDb : report.integrated;
        const double diff = value - t.lufs;
        const bool levelOk = std::isfinite (value) && std::abs (diff) <= t.tolerance;
        const bool peakOk = t.rmsBased ? report.samplePeakDb <= t.maxTruePeak : report.truePeakDb <= t.maxTruePeak;
        g.setColour (levelOk && peakOk ? colours::accentLight : colours::amber);
        g.setFont (uiFont (12.5f, true));
        g.drawText (levelOk && peakOk ? "\xe2\x9c\x93" : "\xe2\x80\xa2", line.removeFromLeft (20), ui::Align::centred);
        g.setColour (colours::text);
        g.setFont (uiFont (12.5f));
        g.drawText (t.name, line.removeFromLeft (190), ui::Align::left);
        std::string what;
        what << (t.rmsBased ? "RMS " : "") << text::fixed (t.lufs, 1) << (t.rmsBased ? " dB" : " LUFS") << ", peaks under " << text::fixed (t.maxTruePeak, 0) << (t.rmsBased ? " dBFS" : " dBTP");
        g.setColour (colours::muted);
        g.drawText (what, line.removeFromLeft (230), ui::Align::left);
        std::string verdict;
        if (! std::isfinite (value)) verdict = "silent";
        else if (levelOk && peakOk) verdict = "fits";
        else
        {
            if (! levelOk) verdict << text::fixed (std::abs (diff), 1) << (t.rmsBased ? " dB" : " LU") << (diff > 0 ? " too loud" : " too quiet");
            if (! peakOk) verdict << (verdict.empty() ? "" : ", ") << "peaks too high";
        }
        g.setColour (levelOk && peakOk ? colours::accentLight : colours::amber);
        g.drawText (verdict, line, ui::Align::left);
    }
}

// ------------------------------------------------------------------------------------------------ window
ToolWindow::ToolWindow (const std::string& title, ui::Component* c, int w, int h) : content (c)
{
    ui::WindowSpec spec;
    spec.title = title;
    spec.width = (float) w;
    spec.height = (float) h;
    spec.minWidth = 480;
    spec.minHeight = 320;
    spec.resizable = true;
    spec.utility = true;
    spec.background = colours::window;
    content->setSize ((float) w, (float) h);
    win = std::make_unique<ui::Window> (*content, spec);
    win->onClose = [this] { if (win->isVisible()) win->setVisible (false); };   // closing just hides it
    win->centre();
}

ToolWindow::~ToolWindow()
{
    win.reset();   // (the window first: it shows the content)
    content.reset();
}

void ToolWindow::setVisible (bool v) { win->setVisible (v); }
bool ToolWindow::isVisible() { return win->isVisible(); }
void ToolWindow::toFront (bool) { win->toFront(); }
} // namespace wuv
