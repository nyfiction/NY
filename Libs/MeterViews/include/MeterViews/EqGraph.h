// EqGraph: an equaliser's response on a log frequency axis, over the live spectrum of the sound before it (a dim fill)
// and after it (a line), with a handle per band to drag (frequency and gain), wheel (Q) or double-click (reset).
//
// The app supplies the curves as functions (dB at a frequency) and calls responseChanged() when its settings move;
// it hands in spectra (levels at frequencies, e.g. EffectsCore's SpectrumAnalyzer) as often as it likes. Curves are
// built as vector shapes only when what they show changes.
#pragma once

#include "MeterViews/Scale.h"
#include "MeterViews/Theme.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace meterviews
{
class EqGraph : public eacp::UI::Component
{
public:
    explicit EqGraph (Theme theme = {});

    struct Handle
    {
        float hz = 1000.0f, db = 0.0f;
        bool active = true;       // drawn full (else hollow: the band does nothing now)
        bool gainFixed = false;   // a filter: only its frequency moves (drawn on the 0 dB line)
        Colour colour;
        std::string label;
    };

    std::function<float (float hz)> totalDb;                      // the whole response
    std::vector<std::function<float (float hz)>> bandDb;          // each band's own (optional; colours: the handles')
    void responseChanged();                                       // rebuild the curves
    void setHandles (std::vector<Handle> handles);
    void setSpectrum (const std::vector<float>& freqs, const std::vector<float>& beforeDb, const std::vector<float>& afterDb);
    void clearSpectrum();
    // 1.6.0: a hint over the spectrum: a lightly shaded band (lowHz..highHz, dashed edges; none when lowHz >= highHz)
    // and a dashed line, another spectrum on spectrumScale (Ox: what a stereo track's sides would add up to with one
    // flipped, where they now cancel). Built as a shape when it changes; clearHint() takes it away.
    void setHint (float lowHz, float highHz, const std::vector<float>& freqs, const std::vector<float>& db);
    void clearHint();
    bool hintShown() const { return hasHint; }
    eacp::UI::Color hintColour = eacp::UI::Color::fromARGB (0xfffff1cc);   // cream: lighter than every spectrum

    std::function<void (int)> onHandleBegin, onHandleEnd, onHandleReset;
    std::function<void (int, float hz, float db)> onHandleDrag;
    std::function<void (int, float steps)> onHandleWheel;

    FrequencyAxis frequency;
    DbAxis eqScale { 18.0f, -18.0f };
    DbAxis spectrumScale { 0.0f, -84.0f };
    bool spectrumLabels = false;   // 1.3.0: label the side with the spectrum's dB (a spectrum-only display: no
                                   // totalDb, no handles) instead of the equaliser's

    void paint (eacp::UI::Graphics& g) override;
    void resized() override;
    void mouseDown (const eacp::UI::MouseEvent& e) override;
    void mouseDrag (const eacp::UI::MouseEvent& e) override;
    void mouseUp (const eacp::UI::MouseEvent& e) override;
    void mouseDoubleClick (const eacp::UI::MouseEvent& e) override;
    bool mouseWheelMove (const eacp::UI::MouseEvent& e) override;

    eacp::UI::Rect plotArea() const;   // inside the labels
    int handleAt (eacp::UI::Point p) const;   // -1: none

private:
    Theme theme;
    std::vector<Handle> handles;
    eacp::UI::PathShape totalLine { *this }, totalFill { *this }, beforeFill { *this }, afterLine { *this };
    std::vector<std::unique_ptr<eacp::UI::PathShape>> bandLines;
    bool hasSpectrum = false, hasHint = false;
    eacp::UI::PathShape hintLine { *this };
    float hintLowHz = 0, hintHighHz = 0;
    int dragging = -1;
    eacp::UI::Point dragStart;
    float startHz = 0, startDb = 0;
    eacp::UI::Point handlePoint (const Handle& h) const;
};
} // namespace meterviews
