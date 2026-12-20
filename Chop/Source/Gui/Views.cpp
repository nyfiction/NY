#include "Views.h"
#include "../Text.h"
#include <algorithm>
#include <cmath>

namespace sc::gui
{
float wheelSteps (const MouseEvent& e, bool horizontal)
{
    const float d = horizontal ? e.wheelDelta.x : e.wheelDelta.y;
    return e.preciseWheel ? d : d * 16.0f;   // a mouse wheel's notch moves about 16 points
}

namespace
{
    std::string fixedText (double v, int places) { return text::fixed (v, places); }
    std::string plusMinus (float v) { return v >= 0.0f ? "+" : ""; }
}

// --- the overview ---
void WaveformView::setAudio (std::shared_ptr<const Audio> a)
{
    audio = std::move (a);
    blockMin.clear();
    blockMax.clear();
    if (audio != nullptr)
    {
        const auto mono = audio->mono();
        for (size_t s = 0; s < mono.size(); s += blockSize)
        {
            float lo = 0.0f, hi = 0.0f;
            for (size_t i = s; i < std::min (mono.size(), s + blockSize); ++i)
            {
                lo = std::min (lo, mono[i]);
                hi = std::max (hi, mono[i]);
            }
            blockMin.push_back (lo);
            blockMax.push_back (hi);
        }
        viewStart = 0.0;
        viewLength = std::max (1, audio->frames());
    }
    repaint();
}

double WaveformView::frameAtX (float x) const { return viewStart + (double) x / std::max (1.0f, area().w) * viewLength; }
float WaveformView::xOfFrame (double frame) const { return (float) ((frame - viewStart) / viewLength * area().w); }

void WaveformView::clampView()
{
    if (audio == nullptr)
        return;
    const double total = std::max (1, audio->frames());
    viewLength = std::clamp (viewLength, std::min (total, 0.05 * audio->rate), total);
    viewStart = std::clamp (viewStart, 0.0, total - viewLength);
}

void WaveformView::showFrame (int frame)
{
    if (frame < viewStart || frame > viewStart + viewLength)
    {
        viewStart = frame - 0.25 * viewLength;
        clampView();
        repaint();
    }
}

void WaveformView::zoomAround (float x, double factor)
{
    const double anchor = frameAtX (x);
    viewLength *= factor;
    clampView();
    viewStart = anchor - (double) x / std::max (1.0f, area().w) * viewLength;
    clampView();
    repaint();
}

int WaveformView::noteAt (float x) const
{
    if (notes == nullptr)
        return -1;
    const double f = frameAtX (x);
    for (size_t k = 0; k < notes->size(); ++k)
        if (f >= (*notes)[k].onset && f < (*notes)[k].end)
            return (int) k;
    return -1;
}

void WaveformView::draw (Canvas& g)
{
    const auto r = area();
    look::screen (g, r, 5.0f);
    if (audio == nullptr)
        return;
    const bool thin = r.h < 60.0f;   // 2.4.0: the recording strip: no names over the notes, no time line
    const float h = r.h, top = thin ? 0.0f : 18.0f, mid = top + (h - top) * 0.5f, half = (h - top) * 0.5f - (thin ? 1.0f : 2.0f);
    if (notes != nullptr)
        for (size_t k = 0; k < notes->size(); ++k)
        {
            const auto& n = (*notes)[k];
            const float x0 = xOfFrame (n.onset), x1 = xOfFrame (n.end);
            if (x1 < 0.0f || x0 > r.w)
                continue;
            const auto c = look::noteColour (n);
            g.colour (c.withAlpha (n.excluded ? 0.18f : 0.28f));
            g.fill ({ x0, top, std::max (1.0f, x1 - x0), h - top });
            g.colour (c);
            g.fill ({ x0, top, 1.0f, h - top });
            if (! thin && x1 - x0 > 22.0f)
                g.text (noteText (n), { x0 + 2.0f, 2.0f, x1 - x0 - 2.0f, 14.0f }, Type::plain (11.0f));
        }
    // the waveform: min / max per pixel
    g.colour (look::wave.withAlpha (0.85f));
    const int width = (int) r.w;
    const double framesPerPixel = viewLength / std::max (1, width);
    for (int x = 0; x < width; ++x)
    {
        const int b0 = (int) ((viewStart + x * framesPerPixel) / blockSize);
        const int b1 = std::max (b0 + 1, (int) ((viewStart + (x + 1) * framesPerPixel) / blockSize));
        float lo = 0.0f, hi = 0.0f;
        for (int b = std::max (0, b0); b < std::min ((int) blockMin.size(), b1); ++b)
        {
            lo = std::min (lo, blockMin[(size_t) b]);
            hi = std::max (hi, blockMax[(size_t) b]);
        }
        const float y0 = mid - hi * half, y1 = mid - lo * half + 1.0f;
        g.fill ({ (float) x, y0, 1.0f, std::max (1.0f, y1 - y0) });
    }
    if (notes != nullptr && selected >= 0 && selected < (int) notes->size())
    {
        const auto& n = (*notes)[(size_t) selected];
        g.colour (look::selection);
        g.outline ({ xOfFrame (n.onset), top, std::max (2.0f, xOfFrame (n.end) - xOfFrame (n.onset)), h - top }, 1.5f);
    }
    if (notes != nullptr && playingNote >= 0 && playingNote < (int) notes->size())
    {
        const auto& n = (*notes)[(size_t) playingNote];
        g.colour (Rgb::hex (0xff6fe08a));
        g.outline ({ xOfFrame (n.onset), top, std::max (2.0f, xOfFrame (n.end) - xOfFrame (n.onset)), h - top }, 2.5f);
    }
    if (playhead >= 0)
    {
        g.colour (look::playhead);
        g.fill ({ xOfFrame (playhead), 0.0f, 1.5f, h });
    }
    if (! thin)
    {
        g.colour (look::dimText);
        g.text (fixedText (viewStart / audio->rate, 1) + " - " + fixedText ((viewStart + viewLength) / audio->rate, 1) + " s",
                r.bottomPart (14).rightPart (120), Type::plain (11.0f), Align::right);
    }
}

void WaveformView::mouseDown (const MouseEvent& e)
{
    const int k = noteAt (e.position.x);
    if (k < 0)
        return;
    if (e.clickCount >= 2)
    {
        if (onPlay)
            onPlay (k);
    }
    else if (onSelect)
        onSelect (k);
}

bool WaveformView::mouseWheelMove (const MouseEvent& e)
{
    // as a fraction: 512 points of trackpad movement = half the view
    const float dy = wheelSteps (e, false) / 512.0f, dx = wheelSteps (e, true) / 512.0f;
    if (e.modifiers.command)
    {
        zoomAround (e.position.x, std::pow (2.0, -dy * 2.0));
        return true;
    }
    const float d = std::abs (dx) > std::abs (dy) ? dx : dy;
    const auto before = viewStart;
    viewStart -= d * viewLength * 0.5;
    clampView();
    repaint();
    return viewStart != before;   // (nothing left to scroll: the web page may)
}

bool WaveformView::mouseMagnify (const MouseEvent& e)
{
    zoomAround (e.position.x, 1.0 / std::max (0.01f, e.magnifyScale));
    return true;
}

// --- 2.4.0: the playable takes, packed ---
const Note& SamplesView::noteAt (int k) const
{
    return isGenerated (k) ? processed->generated[(size_t) k - notes->size()] : (*notes)[(size_t) k];
}

void SamplesView::rebuild()
{
    entries.clear();
    blockMin.clear();
    blockMax.clear();
    if (notes != nullptr && processed != nullptr && processed->audio != nullptr)
    {
        for (int k = 0; k < (int) notes->size(); ++k)
        {
            const auto& n = (*notes)[(size_t) k];
            const auto* p = n.excluded ? nullptr : processed->of (n);
            if (p == nullptr || p->length <= 0)
                continue;
            entries.push_back ({ k, 0, p->length, p->from });
        }
        for (size_t j = 0; j < processed->generated.size(); ++j)   // 2.16.0: the generated takes, among them by pitch
            if (const auto* p = processed->of (processed->generated[j]); p != nullptr && p->length > 0)
                entries.push_back ({ (int) (notes->size() + j), 0, p->length, p->from });
        // 2.7.0 (the owner): low to high, left to right - by the pitch each take plays at (its root; a chord by its root
        // note), then recording order
        std::stable_sort (entries.begin(), entries.end(), [this] (const Entry& a, const Entry& b)
                          { return noteAt (a.note).root < noteAt (b.note).root; });
        int start = 0;
        for (auto& e : entries)
        {
            e.start = start;
            start += e.length;
        }
        const auto& chans = processed->audio->channels;
        const float perChannel = 1.0f / (float) std::max<size_t> (1, chans.size());
        auto sample = [&] (int packed)   // the mono value at a packed frame
        {
            const auto it = std::upper_bound (entries.begin(), entries.end(), packed, [] (int f, const Entry& e) { return f < e.start; }) - 1;
            const int i = it->from + (packed - it->start);
            float v = 0.0f;
            for (const auto& c : chans)
                v += c[(size_t) i];
            return v * perChannel;
        };
        for (int b = 0; b < total(); b += blockSize)
        {
            float lo = 0.0f, hi = 0.0f;
            for (int i = b; i < std::min (total(), b + blockSize); ++i)
            {
                const float v = sample (i);
                lo = std::min (lo, v);
                hi = std::max (hi, v);
            }
            blockMin.push_back (lo);
            blockMax.push_back (hi);
        }
    }
    // 2.13.0 (the owner: the Nir Voice preset showed one sample): whenever the samples change (another recording, a
    // preset, a note left out or back), all of them; the view kept an earlier, shorter range and hid the rest
    if (total() != fittedTotal)
    {
        fittedTotal = total();
        viewStart = 0.0;
        viewLength = std::max (1, total());
    }
    clampView();
    repaint();
}

double SamplesView::seconds() const
{
    return processed != nullptr && processed->audio != nullptr && processed->audio->rate > 0.0 ? total() / processed->audio->rate : 0.0;
}

void SamplesView::clampView()
{
    const double all = std::max (1, total());
    const double rate = processed != nullptr && processed->audio != nullptr ? processed->audio->rate : 48000.0;
    viewLength = std::clamp (viewLength, std::min (all, 0.05 * rate), all);
    viewStart = std::clamp (viewStart, 0.0, all - viewLength);
}

void SamplesView::zoomAround (float x, double factor)
{
    const double anchor = frameAtX (x);
    viewLength *= factor;
    clampView();
    viewStart = anchor - (double) x / std::max (1.0f, area().w) * viewLength;
    clampView();
    repaint();
}

void SamplesView::showNote (int index)
{
    for (const auto& e : entries)
        if (e.note == index && (e.start < viewStart || e.start + e.length > viewStart + viewLength))
        {
            viewStart = e.start - 0.25 * viewLength;
            clampView();
            repaint();
        }
}

int SamplesView::entryAt (float x) const
{
    const double f = frameAtX (x);
    for (const auto& e : entries)
        if (f >= e.start && f < e.start + e.length)
            return e.note;
    return -1;
}

void SamplesView::draw (Canvas& g)
{
    const auto r = area();
    look::screen (g, r, 5.0f);
    if (notes == nullptr)
        return;
    const float h = r.h, top = 18.0f, mid = top + (h - top) * 0.5f, half = (h - top) * 0.5f - 2.0f;
    if (entries.empty())
    {
        g.colour (look::dimText);
        g.text (processed == nullptr ? "Preparing the samples..." : "No playable samples", r, Type::plain (13.0f), Align::centre);
        return;
    }
    for (const auto& e : entries)
    {
        const auto& n = noteAt (e.note);
        const float x0 = xOfFrame (e.start), x1 = xOfFrame (e.start + e.length);
        if (x1 < 0.0f || x0 > r.w)
            continue;
        const auto c = look::noteColour (n);
        if (n.generatedShift != 0)
        {   // 2.16.0: a generated take - a lighter, neutral ground with its kind's colour only at its edge, and its source
            g.colour (look::generated);
            g.fill ({ x0, top, std::max (1.0f, x1 - x0), h - top });
            g.colour (c);
            g.fill ({ x0, top, 1.0f, h - top });
            const std::string from = std::string (noteName (n.root - n.generatedShift).text());
            const std::string label = x1 - x0 > 110.0f ? noteText (n) + "  made from " + from : x1 - x0 > 60.0f ? noteText (n) + " made" : noteText (n);
            g.colour (look::softText);
            if (x1 - x0 > 22.0f)
                g.text (label, { x0 + 2.0f, 2.0f, x1 - x0 - 2.0f, 14.0f }, Type::plain (11.0f));
            continue;
        }
        g.colour (c.withAlpha (0.28f));
        g.fill ({ x0, top, std::max (1.0f, x1 - x0), h - top });
        g.colour (c);
        g.fill ({ x0, top, 1.0f, h - top });
        if (x1 - x0 > 22.0f)
            g.text (noteText (n), { x0 + 2.0f, 2.0f, x1 - x0 - 2.0f, 14.0f }, Type::plain (11.0f));
    }
    g.colour (look::wave.withAlpha (0.85f));
    const int width = (int) r.w;
    const double framesPerPixel = viewLength / std::max (1, width);
    for (int x = 0; x < width; ++x)
    {
        const int b0 = (int) ((viewStart + x * framesPerPixel) / blockSize);
        const int b1 = std::max (b0 + 1, (int) ((viewStart + (x + 1) * framesPerPixel) / blockSize));
        float lo = 0.0f, hi = 0.0f;
        for (int b = std::max (0, b0); b < std::min ((int) blockMin.size(), b1); ++b)
        {
            lo = std::min (lo, blockMin[(size_t) b]);
            hi = std::max (hi, blockMax[(size_t) b]);
        }
        const float y0 = mid - hi * half, y1 = mid - lo * half + 1.0f;
        g.fill ({ (float) x, y0, 1.0f, std::max (1.0f, y1 - y0) });
    }
    for (const auto& e : entries)
    {
        const float x0 = xOfFrame (e.start), w = std::max (2.0f, xOfFrame (e.start + e.length) - x0);
        if (e.note == selected)
        {
            g.colour (look::selection);
            g.outline ({ x0, top, w, h - top }, 1.5f);
        }
        if (e.note == playingNote)
        {
            g.colour (Rgb::hex (0xff6fe08a));
            g.outline ({ x0, top, w, h - top }, 2.5f);
        }
        if (playhead >= e.from && playhead < e.from + e.length)
        {
            g.colour (look::playhead);
            g.fill ({ xOfFrame (e.start + (playhead - e.from)), 0.0f, 1.5f, h });
        }
    }
    const double rate = processed->audio->rate;
    g.colour (look::dimText);
    g.text (fixedText (viewStart / rate, 1) + " - " + fixedText ((viewStart + viewLength) / rate, 1) + " s",
            r.bottomPart (14).rightPart (120), Type::plain (11.0f), Align::right);
}

void SamplesView::mouseDown (const MouseEvent& e)
{
    const int k = entryAt (e.position.x);
    if (k < 0)
        return;
    if (isGenerated (k))   // 2.16.0: no row in the list to select; a double-click plays it
    {
        if (e.clickCount >= 2 && onPlayPlace)
            for (const auto& en : entries)
                if (en.note == k)
                    onPlayPlace (en.from, en.from + en.length);
        return;
    }
    if (e.clickCount >= 2)
    {
        if (onPlay)
            onPlay (k);
    }
    else if (onSelect)
        onSelect (k);
}

bool SamplesView::mouseWheelMove (const MouseEvent& e)
{
    const float dy = wheelSteps (e, false) / 512.0f, dx = wheelSteps (e, true) / 512.0f;
    if (e.modifiers.command)
    {
        zoomAround (e.position.x, std::pow (2.0, -dy * 2.0));
        return true;
    }
    const float d = std::abs (dx) > std::abs (dy) ? dx : dy;
    const auto before = viewStart;
    viewStart -= d * viewLength * 0.5;
    clampView();
    repaint();
    return viewStart != before;   // (nothing left to scroll: the web page may)
}

bool SamplesView::mouseMagnify (const MouseEvent& e)
{
    zoomAround (e.position.x, 1.0 / std::max (0.01f, e.magnifyScale));
    return true;
}

// --- the note close up ---
void NoteDetailView::draw (Canvas& g)
{
    auto zone = area();
    look::screen (g, zone, 6.0f);
    zone = zone.inset (8, 6);
    if (audio == nullptr || note == nullptr)
    {
        g.colour (look::dimText);
        g.text ("Select a note to see it close up", zone, Type::plain (14.0f), Align::centre);
        return;
    }
    const auto& n = *note;
    const double rate = audio->rate;
    auto info = zone.cutLeft (230);
    zone.cutLeft (8);
    std::vector<std::string> lines;
    lines.push_back ("#" + std::to_string (noteIndex + 1) + "   " + noteText (n) + "  " + typeOf (n));
    if (n.chord.valid())   // 0.37.0: a chord take
    {
        const auto& c = n.chord;
        static const char* inversions[] { "root position", "1st inversion", "2nd inversion", "3rd inversion" };
        std::string notesText;
        for (int m : c.notes)
            notesText += (notesText.empty() ? "" : " ") + std::string (noteName (m).text());
        lines.push_back (std::string (pitchClassName (c.root)) + " " + c.qualityName() + ", "
                         + (c.inversion >= 0 ? inversions[std::min (c.inversion, 3)] : "another note in the bass")
                         + ", bass " + noteName (c.bass).text() + ", position " + noteName ((int) std::lround (c.position)).text());
        lines.push_back ("notes " + notesText + ";  " + plusMinus (n.cents) + fixedText (n.cents, 1) + " c, fit "
                         + std::to_string ((int) std::lround (c.confidence * 100.0f)) + " %");
    }
    else if (n.chordCents.size() == 2 && n.chordNotes.size() == 2)
        lines.push_back (std::string (noteName (n.chordNotes[0]).text()) + " " + plusMinus (n.chordCents[0]) + fixedText (n.chordCents[0], 0)
                         + " c, " + noteName (n.chordNotes[1]).text() + " " + plusMinus (n.chordCents[1]) + fixedText (n.chordCents[1], 0)
                         + " c: tuned by " + fixedText (-n.cents, 0) + " c");
    else if (n.root >= 0)
        lines.push_back (plusMinus (n.cents) + fixedText (n.cents, 1) + " cents (tuned to " + noteName (n.root).text() + ")");
    lines.push_back (fixedText (n.seconds, 2) + " s at " + fixedText (n.onset / rate, 2) + " s, level " + fixedText (n.levelDb, 1) + " dB");
    if (n.vibratoSwings > 0 && ! n.processed)
        lines.push_back ("swings " + std::to_string ((int) std::lround (n.vibratoDepth)) + " c at " + fixedText (n.vibratoRate, 1) + " Hz (x"
                         + std::to_string (n.vibratoSwings) + ")");
    if (n.departure >= 0.0)
        lines.push_back ("leaves the note at " + fixedText (n.departure, 2) + " s" + (n.slideTo >= 0 ? " to " + std::string (noteName (n.slideTo).text()) : std::string()));
    if (n.endClick >= 0)
        lines.push_back ("end click at " + fixedText ((n.endClick - n.onset) / rate, 2) + " s: cut off");
    if (n.excluded)
        lines.push_back ("LEFT OUT: " + (n.reason.empty() ? std::string ("by you") : n.reason));
    for (size_t i = 0; i < lines.size(); ++i)
    {
        g.colour (i == 0 ? look::noteColour (n).lighter (0.3f) : (text::startsWith (lines[i], "LEFT OUT") ? look::orange : look::text));
        g.text (lines[i], info.cutTop (19), Type::plain (13.0f), Align::left, 0.7f);
    }

    // the plot: the take (2.2.0: as the keys play it), where its note is in the recording
    g.fillAll (look::background, zone);
    const auto* place = processed != nullptr ? processed->of (n) : nullptr;
    auto shownFrame = [&] (double frame) { return place != nullptr ? Processed::toShown (*place, frame) : frame; };
    const int pad = (int) (0.03 * rate);
    const int takeEnd = place != nullptr ? place->end() : n.end;
    const int from = std::max (0, std::min (n.onset, place != nullptr ? place->from : n.onset) - pad);
    const int to = std::min (audio->frames(), std::max (n.end, takeEnd) + pad);
    const double span = std::max (1, to - from);
    auto xOf = [&] (double frame) { return zone.x + (float) ((frame - from) / span * zone.w); };
    const float mid = std::floor (zone.cy()), half = zone.h * 0.5f - 4.0f;
    if (place != nullptr)
    {
        g.colour (look::noteColour (n).withAlpha (0.16f));
        g.fill ({ xOf (place->from), zone.y, xOf (takeEnd) - xOf (place->from), zone.h });
        g.colour (look::wave.withAlpha (0.7f));
        const auto& chans = processed->audio->channels;
        const float perChannel = 1.0f / (float) std::max<size_t> (1, chans.size());
        const int width = (int) zone.w;
        const double perPixel = span / std::max (1, width);
        for (int x = 0; x < width; ++x)
        {
            const int a = from + (int) (x * perPixel), b = std::max (a + 1, from + (int) ((x + 1) * perPixel));
            float lo = 0.0f, hi = 0.0f;
            for (int i = std::max (a, place->from); i < std::min ({ b, to, takeEnd, processed->audio->frames() }); ++i)
            {
                float v = 0.0f;
                for (const auto& c : chans)
                    v += c[(size_t) i];
                v *= perChannel;
                lo = std::min (lo, v);
                hi = std::max (hi, v);
            }
            const float y0 = mid - hi * half, y1 = mid - lo * half + 1.0f;
            g.fill ({ zone.x + (float) x, y0, 1.0f, std::max (1.0f, y1 - y0) });
        }
    }
    else
    {
        g.colour (look::dimText);
        g.text (n.excluded ? "Left out: no take (\xe2\x96\xb6 plays the original)" : "No take yet", zone, Type::plain (13.0f), Align::centre);
    }
    // the pitch as the take holds it: moved by its retuning
    const double shift = place != nullptr && place->speed != 1.0 ? 12.0 * std::log2 (place->speed) : 0.0;
    const double ref = n.root >= 0 ? n.root : n.guessRoot >= 0 ? n.guessRoot : std::round (n.trackNote);
    auto yOfCents = [&] (double c) { return mid - (float) (std::clamp (c, -150.0, 150.0) / 150.0) * half; };
    g.colour (look::dimText.withAlpha (0.6f));
    g.fill ({ zone.x, std::floor (yOfCents (0.0)), zone.w, 1.0f });
    for (double c : { -100.0, 100.0 })
        g.dashedLine (zone.x, yOfCents (c), zone.right(), yOfCents (c), 1.0f, 4.0f, 4.0f);
    g.text ("+100 c", { zone.x + 2, std::floor (yOfCents (100.0)) - 12, 50, 11 }, Type::plain (10.0f));
    g.text ("-100 c", { zone.x + 2, std::floor (yOfCents (-100.0)) + 1, 50, 11 }, Type::plain (10.0f));
    if (! n.track.empty() && ref > 0.0)
    {
        Shape p;
        double lastT = -1.0;
        for (const auto& t : n.track)
        {
            const float x = xOf (shownFrame (t.time * rate)), y = yOfCents ((t.note + shift - ref) * 100.0);
            if (lastT < 0.0 || t.time - lastT > 0.03)
                p.moveTo (x, y);
            else
                p.lineTo (x, y);
            lastT = t.time;
        }
        g.colour (Rgb::hex (0xffffd166));
        g.stroke (p, 2.0f);
    }
    auto marker = [&] (double frame, Rgb c, const std::string& label)
    {
        const float x = xOf (shownFrame (frame));
        g.colour (c);
        g.fill ({ x, zone.y, 1.5f, zone.h });
        g.text (label, { std::floor (x) + 3, zone.bottom() - 13, 80, 12 }, Type::plain (10.0f));
    };
    marker (n.attack, look::dimText, "attack");
    if (n.departure >= 0.0)
        marker (n.onset + n.departure * rate, look::orange, n.slideTo >= 0 ? "slides" : "leaves");
    if (n.endClick >= 0)
        marker (n.endClick, Rgb::hex (0xffff5f5f), "click");
    if (playhead >= from && playhead <= to)
    {
        g.colour (look::playhead);
        g.fill ({ xOf (playhead), zone.y, 1.5f, zone.h });
    }
}

// --- the note list ---
const NoteTable::ColumnInfo NoteTable::columns[columnCount] {
    { "#", 36, Align::right }, { "Time", 56, Align::right }, { "Note", 64, Align::left }, { "Cents", 50, Align::right },
    { "Length", 56, Align::right }, { "Play", 42, Align::centre }, { "Incl.", 44, Align::left }, { "Long", 72, Align::left },
    { "Label", 92, Align::left }, { "Level", 62, Align::right }, { "Vibrato", 92, Align::right }, { "Remark", 220, Align::left } };

NoteTable::NoteTable() { setHandlesMouseEvents (true); }

void NoteTable::order()
{
    rows.clear();
    leftOutCount = 0;
    if (notes == nullptr)
        return;
    for (int k = 0; k < (int) notes->size(); ++k)
        if (! (*notes)[(size_t) k].excluded)
            rows.push_back (k);
    for (int k = 0; k < (int) notes->size(); ++k)
        if ((*notes)[(size_t) k].excluded)
        {
            if (leftOutCount++ == 0)
                rows.push_back (-1);
            rows.push_back (k);
        }
}

int NoteTable::rowOf (int k) const
{
    if (k < 0)
        return -1;
    const auto it = std::find (rows.begin(), rows.end(), k);
    return it != rows.end() ? (int) (it - rows.begin()) : -1;
}

int NoteTable::neighbour (int k, int step) const
{
    int row = rowOf (k);
    if (row < 0)
        return rows.empty() ? k : rows[rows[0] < 0 && rows.size() > 1 ? 1 : 0];
    for (int r = row + step; r >= 0 && r < (int) rows.size(); r += step)
        if (rows[(size_t) r] >= 0)
            return rows[(size_t) r];
    return k;
}

void NoteTable::setNotes (const std::vector<Note>* n, double r)
{
    notes = n;
    rate = r;
    order();
    if (notes == nullptr || selected >= (int) notes->size())
        selected = -1;
    clampScroll();
    repaint();
}

void NoteTable::setChordMode (bool chords)
{
    if (chords != chordMode)
    {
        chordMode = chords;
        clampScroll();
        repaint();
    }
}

void NoteTable::setPlaying (int k)
{
    if (k != playingNote)
    {
        playingNote = k;
        repaint();
    }
}

float NoteTable::contentWidth() const
{
    float w = 0;
    for (int c = 0; c < columnCount; ++c)
        if (visible (c))
            w += columns[c].width;
    return w;
}

float NoteTable::rowsHeight() const { return rowHeight * (float) rows.size(); }

Box NoteTable::rowsArea() const
{
    auto r = area();
    r.cutTop (headerHeight);
    if (contentWidth() > r.w)
        r.cutBottom (barSize);
    if (rowsHeight() > r.h)
        r.cutRight (barSize);
    return r;
}

void NoteTable::clampScroll()
{
    const auto r = rowsArea();
    scrollY = std::clamp (scrollY, 0.0f, std::max (0.0f, rowsHeight() - r.h));
    scrollX = std::clamp (scrollX, 0.0f, std::max (0.0f, contentWidth() - r.w));
}

void NoteTable::select (int k)
{
    selected = k;
    if (const int row = rowOf (k); row >= 0)   // into view
    {
        const auto r = rowsArea();
        const float top = rowHeight * (float) row;
        if (top < scrollY)
            scrollY = top;
        else if (top + rowHeight > scrollY + r.h)
            scrollY = top + rowHeight - r.h;
        clampScroll();
    }
    repaint();
}

Box NoteTable::cellBox (int row, int column) const
{
    const auto r = rowsArea();
    float x = r.x - scrollX;
    for (int c = 0; c < column; ++c)
        if (visible (c))
            x += columns[c].width;
    return { x, r.y + rowHeight * (float) row - scrollY, columns[column].width, rowHeight };
}

int NoteTable::rowAt (float y) const
{
    const auto r = rowsArea();
    if (y < r.y || y >= r.bottom())
        return -1;
    const int row = (int) std::floor ((y - r.y + scrollY) / rowHeight);
    return note (row) != nullptr ? row : -1;
}

int NoteTable::columnAt (float x) const
{
    float left = rowsArea().x - scrollX;
    for (int c = 0; c < columnCount; ++c)
        if (visible (c))
        {
            if (x >= left && x < left + columns[c].width)
                return c;
            left += columns[c].width;
        }
    return -1;
}

std::string NoteTable::cellText (int row, int column) const
{
    const auto* n = note (row);
    if (n == nullptr)
        return {};
    switch (column)
    {
        case colNumber:  return std::to_string (noteAt (row) + 1) + (isEdited && isEdited (noteAt (row)) ? " \xe2\x80\xa2" : "");
        case colTime:    return fixedText (n->onset / rate, 2);
        case colNote:    return noteText (*n) + (n->slideTo >= 0 ? "-" + std::string (noteName (n->slideTo).text()) : std::string());
        case colCents:   return n->root >= 0 && ! (n->excluded && n->tunedNote <= 0.0) ? plusMinus (n->cents) + std::to_string ((int) std::lround (n->cents)) : "-";
        case colSeconds: return fixedText (n->seconds, 2) + " s";
        case colLevel:   return fixedText (n->levelDb, 1) + " dB";
        case colVibrato: return n->vibratoSwings >= 4 && ! n->processed ? std::to_string ((int) std::lround (n->vibratoDepth)) + " c " + fixedText (n->vibratoRate, 1) + " Hz" : std::string();
        case colRemark:
        {
            std::string s;
            if (n->excluded)
                s = n->reason.empty() ? std::string ("left out by you") : n->reason;
            else if (n->departure >= 0.0)
                s = std::string (n->slideTo >= 0 ? "slides at " : "leaves the note at ") + fixedText (n->departure, 2) + " s"
                  + (n->departureAtRelease ? " (release)" : "") + ": trimmed in the zone file";
            if (n->endClick >= 0)
                s += (s.empty() ? "" : "; ") + std::string ("end click cut off");
            return s;
        }
        default: return {};
    }
}

void NoteTable::draw (Canvas& g)
{
    const auto all = area();
    const auto r = rowsArea();
    g.fillAll (look::field, all.fromTop (headerHeight));   // (the header lies on the module's steel)
    // the header
    {
        g.save();
        g.clip ({ r.x, 0, r.w, headerHeight });
        float x = r.x - scrollX;
        for (int c = 0; c < columnCount; ++c)
            if (visible (c))
            {
                g.colour (look::dimText);
                g.text (look::upper (columns[c].title), { x + 8, 0, columns[c].width - 10, headerHeight }, look::titleType());
                x += columns[c].width;
            }
        g.restore();
        g.colour (look::panelLine);
        g.fill ({ 0, headerHeight - 1, all.w, 1 });
    }
    if (notes == nullptr)
        return;
    g.save();
    g.clip (r);
    const int first = std::max (0, (int) (scrollY / rowHeight)), last = std::min ((int) rows.size() - 1, (int) ((scrollY + r.h) / rowHeight));
    for (int row = first; row <= last; ++row)
    {
        const Box rowBox { r.x, r.y + rowHeight * (float) row - scrollY, r.w, rowHeight };
        const int k = noteAt (row);
        if (k < 0)   // 2.3.0: the heading over the left-out notes
        {
            g.fillAll (look::field, rowBox);
            g.colour (look::panelLine);
            g.fill ({ rowBox.x, rowBox.y + 0.5f, rowBox.w, 1.0f });
            g.colour (look::dimText);
            g.text (look::upper ("Left out") + "   " + std::to_string (leftOutCount)
                        + (leftOutCount == 1 ? " note" : " notes") + "  \xc2\xb7  not played by the keys or written; \xe2\x96\xb6 plays the original",
                    { rowBox.x + 12 - scrollX, rowBox.y, std::max (rowBox.w, contentWidth()) - 12, rowBox.h }, look::titleType());
            continue;
        }
        const auto& n = (*notes)[(size_t) k];
        if (k == playingNote)
            g.fillAll (look::good.withAlpha (k == selected ? 0.28f : 0.16f), rowBox);
        else if (k == selected)
            g.fillAll (look::accent.withAlpha (0.22f), rowBox);
        else if (row % 2 == 1)
            g.fillAll (Rgb { 1, 1, 1, 0.03f }, rowBox);
        for (int c = 0; c < columnCount; ++c)
        {
            if (! visible (c))
                continue;
            const auto cell = cellBox (row, c);
            if (cell.right() < r.x || cell.x > r.right())
                continue;
            if (c == colPlay)
            {
                const auto b = cell.inset (0.5f);
                g.colour (look::control);
                g.fillRound (b, 6.0f);
                g.colour (look::controlLine);
                g.outlineRound (b, 6.0f, 1.0f);
                g.colour (look::text);
                g.text ("\xe2\x96\xb6", b, Type::strong (11.5f), Align::centre);
            }
            else if (c == colInclude)
            {
                const bool on = ! n.excluded, usable = n.root >= 0 || n.guessRoot >= 0;
                const Box box { cell.x + 1.0f, cell.cy() - 7.0f, 14.0f, 14.0f };
                g.colour (on ? look::accent : look::field);
                g.fillRound (box, 3.5f);
                if (! on)
                {
                    g.colour (look::controlLine);
                    g.outlineRound (box.inset (0.5f), 3.5f, 1.0f);
                }
                else
                {
                    Shape tick;
                    tick.moveTo (box.x + 3.5f, box.cy()).lineTo (box.x + 6.0f, box.bottom() - 4.0f).lineTo (box.right() - 3.0f, box.y + 3.5f);
                    g.colour (look::onAccent);
                    g.stroke (tick, 1.8f);
                }
                if (! usable)
                {
                    g.colour (look::field.withAlpha (0.5f));
                    g.fillRound (box, 3.5f);
                }
            }
            else if (c == colLong || c == colLabel)
            {
                const auto b = cell.inset (0.5f);
                g.colour (look::field);
                g.fillRound (b, 6.0f);
                g.colour (look::panelLine);
                g.outlineRound (b, 6.0f, 1.0f);
                Shape chevron;
                const float cx = b.right() - 14.0f, cy = b.cy();
                chevron.moveTo (cx - 4.0f, cy - 2.0f).lineTo (cx, cy + 2.0f).lineTo (cx + 4.0f, cy - 2.0f);
                g.colour (look::dimText);
                g.stroke (chevron, 1.5f);
                g.colour (c == colLabel ? look::labelColour (n.label).lighter (0.2f) : look::text);
                g.text (c == colLong ? (n.isLong ? "long" : "short") : labelName (n.label), { b.x + 9, b.y, b.w - 9 - 26, b.h },
                        Type::strong (11.5f), Align::left, 0.85f);
            }
            else
            {
                g.colour (n.excluded ? look::dimText : look::text);
                if (c == colNote && ! n.excluded)
                    g.colour (look::labelColour (n.label).lighter (0.3f));
                g.text (cellText (row, c), cell.inset (4, 0), Type::plain (13.0f), columns[c].align == Align::left ? Align::left : Align::right);
            }
        }
    }
    g.restore();
    // the scroll bars
    const auto thumbColour = Rgb::hex (0xff3a3c41);
    if (rowsHeight() > r.h)
    {
        const float track = r.h, size = std::max (20.0f, track * r.h / rowsHeight());
        const float pos = (track - size) * scrollY / std::max (1.0f, rowsHeight() - r.h);
        g.colour (dragging == Drag::vertical ? thumbColour.lighter (0.25f) : thumbColour);
        g.fillRound ({ r.right() + 2, r.y + pos, barSize - 4, size }, 3.0f);
    }
    if (contentWidth() > r.w)
    {
        const float track = r.w, size = std::max (20.0f, track * r.w / contentWidth());
        const float pos = (track - size) * scrollX / std::max (1.0f, contentWidth() - r.w);
        g.colour (dragging == Drag::horizontal ? thumbColour.lighter (0.25f) : thumbColour);
        g.fillRound ({ r.x + pos, r.bottom() + 2, size, barSize - 4 }, 3.0f);
    }
}

void NoteTable::mouseDown (const MouseEvent& e)
{
    const auto r = rowsArea();
    if (e.position.x >= r.right() && e.position.y >= r.y && rowsHeight() > r.h)
    {
        dragging = Drag::vertical;
        dragStart = e.position.y;
        dragScrollStart = scrollY;
        repaint();
        return;
    }
    if (e.position.y >= r.bottom() && contentWidth() > r.w)
    {
        dragging = Drag::horizontal;
        dragStart = e.position.x;
        dragScrollStart = scrollX;
        repaint();
        return;
    }
    const int row = rowAt (e.position.y), column = columnAt (e.position.x), k = noteAt (row);
    if (row < 0 || k < 0)
        return;
    if (k != selected)
    {
        select (k);
        if (onSelect)
            onSelect (k);
    }
    if (e.clickCount >= 2 && column != colPlay && column != colInclude && column != colLong && column != colLabel)
    {
        if (onPlay)
            onPlay (k);
        return;
    }
    const auto* n = note (row);
    if (column == colPlay)
    {
        if (onPlay)
            onPlay (k);
    }
    else if (column == colInclude)
    {
        if ((n->root >= 0 || n->guessRoot >= 0) && onInclude)
            onInclude (k, n->excluded);   // toggles
    }
    else if (column == colLong)
    {
        popUp (*this, cellBox (row, column), { { 1, "long", true, n->isLong, {} }, { 2, "short", true, ! n->isLong, {} } }, 0,
               [this, k] (int chosen) { if (chosen > 0 && onLong) onLong (k, chosen == 1); });
    }
    else if (column == colLabel)
    {
        std::vector<MenuItem> items;
        for (int i = 0; i < (int) std::size (allLabels); ++i)
            items.push_back ({ i + 1, labelName (allLabels[i]), true, allLabels[i] == n->label, {} });
        popUp (*this, cellBox (row, column), items, 0,
               [this, k] (int chosen) { if (chosen > 0 && onLabel) onLabel (k, allLabels[chosen - 1]); });
    }
}

void NoteTable::mouseDrag (const MouseEvent& e)
{
    const auto r = rowsArea();
    if (dragging == Drag::vertical)
    {
        const float size = std::max (20.0f, r.h * r.h / std::max (1.0f, rowsHeight()));
        scrollY = dragScrollStart + (e.position.y - dragStart) * (rowsHeight() - r.h) / std::max (1.0f, r.h - size);
    }
    else if (dragging == Drag::horizontal)
    {
        const float size = std::max (20.0f, r.w * r.w / std::max (1.0f, contentWidth()));
        scrollX = dragScrollStart + (e.position.x - dragStart) * (contentWidth() - r.w) / std::max (1.0f, r.w - size);
    }
    else
        return;
    clampScroll();
    repaint();
}

void NoteTable::mouseUp (const MouseEvent&)
{
    if (dragging != Drag::none)
    {
        dragging = Drag::none;
        repaint();
    }
}

bool NoteTable::mouseWheelMove (const MouseEvent& e)
{
    const float beforeX = scrollX, beforeY = scrollY;
    scrollY -= wheelSteps (e, false);
    scrollX -= wheelSteps (e, true);
    clampScroll();
    repaint();
    return scrollX != beforeX || scrollY != beforeY;   // (nothing left to scroll: the web page may)
}
} // namespace sc::gui
