#include "DocView.h"
#include "WaveView.h"
#include "Overview.h"
#include "Theme.h"
#include <algorithm>
#include <cmath>

namespace wuv
{
DocView::DocView (std::unique_ptr<AudioDocument> d, AppState& s) : doc (std::move (d)), state (s)
{
    peakCache.build (doc->audio());
    peaksAt = doc->changeCount();
    overview = std::make_unique<Overview> (*this);
    wave = std::make_unique<WaveView> (*this);
    addAndMakeVisible (*overview);
    addAndMakeVisible (*wave);
    watchId = doc->watch ([this]
    {
        if (updatePending) return;   // one refresh per event-loop turn, however many changes come in
        updatePending = true;
        ui::callAsync (ui::ifAlive (watch, [this] { updatePending = false; documentChanged(); }));
    });
    fitted = true;
}

DocView::~DocView()
{
    if (state.player.document() == doc.get())
        state.player.setDocument (nullptr);
    doc->unwatch (watchId);
}

void DocView::paint (ui::Painter& g) { g.fillAll (colours::window); ui::paintFrameMetal (g, getLocalBox().withHeight (54), { 90, 380 }); }

void DocView::resized()
{
    auto r = getLocalBox();
    auto top = r.removeFromTop (54).reduced (0, 6);
    overview->setBounds (top.withTrimmedLeft (WaveView::scaleWidth).withTrimmedRight (8));
    wave->setBounds (r);
    if (fitted) zoomToFit();
    else setView (start, spp);
}

float DocView::waveWidth() const { return std::max (1.f, wave != nullptr ? wave->laneArea().getWidth() : getWidth() - (float) WaveView::scaleWidth); }

double DocView::maxSpp() const { return std::max (1.0, (double) doc->numSamples() / waveWidth()); }

void DocView::setView (double newStart, double newSpp)
{
    newSpp = std::clamp (newSpp, 1.0 / 64.0, std::max (1.0 / 64.0, maxSpp()));
    const double visible = newSpp * waveWidth();
    newStart = std::clamp (newStart, 0.0, std::max (0.0, (double) doc->numSamples() - visible));
    fitted = newSpp >= maxSpp() * 0.999;
    if (newStart == start && newSpp == spp) return;
    start = newStart;
    spp = newSpp;
    repaint();
    if (onViewChanged) onViewChanged();
    if (state.changed) state.changed();
}

void DocView::zoomAround (double sample, double factor)
{
    const double x = (sample - start) / spp;   // keep `sample` under the same pixel
    const double newSpp = std::clamp (spp * factor, 1.0 / 64.0, std::max (1.0 / 64.0, maxSpp()));
    setView (sample - x * newSpp, newSpp);
}

void DocView::zoomIn()
{
    const auto& sel = doc->selection;
    const double centre = isPlayingThis() ? (double) playhead()
                        : sel.hasRange() ? (double) (sel.start + sel.end) / 2.0
                        : (sel.start >= start && sel.start <= start + spp * waveWidth()) ? (double) sel.start
                        : start + spp * waveWidth() / 2.0;
    zoomAround (centre, 0.5);
    if (! sel.hasRange() || isPlayingThis()) centreOn (centre);
}

void DocView::zoomOut() { zoomAround (start + spp * waveWidth() / 2.0, 2.0); }

void DocView::zoomToSelection()
{
    const auto& sel = doc->selection;
    if (! sel.hasRange()) return;
    const double len = (double) sel.length();
    const double newSpp = len * 1.1 / waveWidth();
    setView ((double) sel.start - len * 0.05, newSpp);
}

void DocView::zoomToFit() { setView (0.0, maxSpp()); fitted = true; }

void DocView::scrollBy (double pixels) { setView (start + pixels * spp, spp); }

void DocView::centreOn (double sample) { setView (sample - spp * waveWidth() / 2.0, spp); }

void DocView::ensureVisible (int64 sample)
{
    const double visible = spp * waveWidth();
    if ((double) sample < start || (double) sample > start + visible)
        setView ((double) sample - visible * 0.05, spp);
}

bool DocView::isPlayingThis() const { return state.player.document() == doc.get() && state.player.isPlaying(); }

int64 DocView::playhead() const { return isPlayingThis() ? state.player.position() : doc->selection.start; }

bool DocView::showsLatest() const { return peaksAt == doc->changeCount() && wave->paintCount > paintsAtRebuild; }

void DocView::documentChanged()
{
    if (doc->changeCount() != peaksAt)
    {
        peakCache.build (doc->audio(), doc->firstChangedSample());
        peaksAt = doc->changeCount();
        paintsAtRebuild = wave->paintCount;
        if (fitted) zoomToFit();
        else setView (start, spp);   // clamps to the new length
    }
    repaint();
    if (state.changed) state.changed();
}
SaveOptions& DocView::saveChoice()
{
    if (! choiceSet)
    {
        choiceSet = true;
        const auto& d = *doc;
        if (state.initialSaveChoice) { state.initialSaveChoice (choice, d); return choice; }   // (1.0.7: the remembered choice)
        choice.kind = d.file.empty() || d.formatName.empty() ? FileKind::wav : kindForName (d.formatName);
        const bool lossy = choice.kind == FileKind::mp3 || choice.kind == FileKind::aac;
        choice.bitsPerSample = d.floatingPoint && ! lossy ? 32 : std::clamp (d.bitsPerSample, 16, 32);
        if (lossy || d.bitsPerSample <= 0) choice.bitsPerSample = 24;
        if (choice.kind == FileKind::flac) choice.bitsPerSample = std::min (24, choice.bitsPerSample);
        if (choice.kind == FileKind::aiff && d.floatingPoint) choice.bitsPerSample = 24;
        choice.sampleRate = d.sampleRate();
        if (lossy && [&] { const auto rates = sampleRatesFor (choice.kind); return std::find (rates.begin(), rates.end(), choice.sampleRate) == rates.end(); }())
            choice.sampleRate = std::lround (d.sampleRate()) % 11025 == 0 ? 44100.0 : 48000.0;
    }
    return choice;
}
} // namespace wuv
