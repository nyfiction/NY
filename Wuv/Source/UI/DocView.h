#pragma once
// One tab: an open document with its peaks, the view (which part is shown, how zoomed) and its two views: the
// whole-file overview strip and the main waveform (with the ruler and the dB scale).
#include "Kit/Kit.h"
#include "Core/AudioDocument.h"
#include "Core/PeakCache.h"
#include "Core/TimeFormat.h"
#include "Core/Process.h"
#include "Core/FileIO.h"
#include "Audio/Player.h"
#include "Spectrogram.h"
#include "Core/Chain.h"

namespace wuv
{
class WaveView;
class Overview;

enum class ViewMode { waveform, spectrogram, split };

// What every tab shares: the player and the user's settings
struct AppState
{
    Player& player;
    bool snapToZero = true;
    TimeUnit unit = TimeUnit::time;
    FadeCurve fadeInCurve = FadeCurve::sCurve, fadeOutCurve = FadeCurve::sCurve;   // each fade button has its own
    ViewMode view = ViewMode::waveform;
    SpectrogramSettings spectrogram;
    std::function<void()> changed;   // a setting, selection or view changed: refresh the bars
    // 1.0.7: a new tab's Save settings (the remembered preset or custom choice), and the user's choice to remember
    std::function<void (SaveOptions&, const AudioDocument&)> initialSaveChoice;
    std::function<void (const SaveOptions&, const AudioDocument&)> saveChoiceChosen;
};

class DocView : public ui::Component
{
public:
    DocView (std::unique_ptr<AudioDocument>, AppState&);
    ~DocView() override;

    AudioDocument& document() { return *doc; }
    const PeakCache& peaks() const { return peakCache; }
    // 1.0.6: the waveform shows the document as it is now - its peaks rebuilt and drawn since (the progress card waits)
    bool showsLatest() const;
    AppState& app() { return state; }
    // 0.32.0: the last room-matched chain applied here - the undo depth and name right after it (to warn before
    // another one runs on top of it)
    int roomMatchedDepth = -1;
    std::shared_ptr<const EqShapes> eqShapes;   // (2026-12-17) the last chain's EQ, for the Spectrum panel's curves
    std::string roomMatchedName;

    // --- the view: the sample at the left edge and samples per pixel ---
    double viewStart() const { return start; }
    double samplesPerPixel() const { return spp; }
    float waveWidth() const;
    void setView (double newStart, double newSpp);
    void zoomAround (double sample, double factor);   // factor < 1 zooms in
    void zoomIn();
    void zoomOut();
    void zoomToSelection();
    void zoomToFit();
    void scrollBy (double pixels);
    void ensureVisible (int64 sample);
    void centreOn (double sample);
    bool isPlayingThis() const;
    int64 playhead() const;   // the player's position (if this tab plays), else the cursor

    void resized() override;
    void paint (ui::Painter&) override;

    std::function<void()> onViewChanged;

    // What the bottom bar's Save writes for this tab (0.15.0): starts as the file's own format, rate and bits
    SaveOptions& saveChoice();

private:
    std::unique_ptr<AudioDocument> doc;
    AppState& state;
    PeakCache peakCache;
    int peaksAt = -1;
    double start = 0.0, spp = 1000.0;
    bool fitted = false;   // still showing the whole file (refits on resize)
    std::unique_ptr<Overview> overview;
    std::unique_ptr<WaveView> wave;
    int paintsAtRebuild = 0;

    void documentChanged();   // (coalesced: once per event-loop turn, on the message thread)
    bool updatePending = false;
    ui::Watch watch;
    int watchId = 0;
    double maxSpp() const;
    SaveOptions choice;
    bool choiceSet = false;
};
} // namespace wuv
