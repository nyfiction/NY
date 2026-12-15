#pragma once
// The main waveform: the time ruler on top, the dB scale on the left, one lane per channel; the selection, the
// cursor and the playhead. Mouse: click = cursor, drag = select (top quarter of the left lane / bottom quarter of the
// right lane = that channel only), shift-click = extend, drag an edge = move it, double-click = all; wheel = scroll,
// cmd + wheel or pinch = zoom. View: waveform, spectrogram, or split (waveform above, spectrogram below in each lane). Markers and regions: flags in the ruler ("1 · Intro"), dashed lines through the
// lanes; drag a flag to move it, double-click to rename, right-click for more. Pencil: zoomed in until the samples
// show (2 px per sample or more), Option-drag redraws them (one undo step). Several ranges: Cmd-drag adds one, Cmd-click
// inside one removes it, a plain click starts over.
#include "DocView.h"
#include <map>

namespace wuv
{
class WaveView : public ui::Component, private ui::Timer
{
public:
    explicit WaveView (DocView&);
    int paintCount = 0;   // (1.0.6: the progress card waits for a paint after an edit)
    static constexpr int rulerHeight = 24, scaleWidth = 44;
    ui::Box laneArea() const { return getLocalBox().withTrimmedTop ((float) rulerHeight).withTrimmedLeft ((float) scaleWidth); }

    void paint (ui::Painter&) override;
    void mouseDown (const ui::Mouse&) override;
    void mouseDrag (const ui::Mouse&) override;
    void mouseUp (const ui::Mouse&) override;
    void mouseDoubleClick (const ui::Mouse&) override;
    void mouseMove (const ui::Mouse&) override;
    bool wantsWheel() const override { return true; }
    void mouseWheelMove (const ui::Mouse&) override;
    void mouseMagnify (const ui::Mouse&) override;

private:
    DocView& owner;
    enum class Drag { none, select, startEdge, endEdge, ruler, marker, pencil } drag = Drag::none;
    // the pencil (zoomed in to the samples, Option-drag): the drawn values, committed as one edit on release
    std::map<int64, float> pencil;
    int pencilChannel = 0;
    int64 lastPencil = -1;
    std::vector<ui::Box> waveRects;   // where each channel's waveform is (for the pencil)
    std::vector<float> gridXs;        // 1.1.0: the ruler's main marks, carried down the screen as grid lines
    bool pencilAllowed() const { return owner.samplesPerPixel() <= 0.5; }
    void pencilTo (ui::Point);
    // markers: the flags as drawn (for clicks), and the one being dragged
    std::vector<std::pair<int, ui::Box>> flags;
    std::vector<SpectrogramPainter> spectrograms;   // one per channel
    int dragMarkerId = -1;
    int64 dragMarkerPos = 0;
    float dragGrab = 0;
    bool markerMoved = false;
    int markerAt (ui::Point) const;
    void paintMarkers (ui::Painter&);
    void renameMarker (int id);
    void markerMenu (int id, const ui::Mouse&);   // (shown at the mouse)
    int64 anchor = 0;
    int dragMask = -1;
    float lastDragX = 0;
    int64 lastPlayhead = -1;

    double xToSample (float x) const;
    float sampleToX (double s) const;
    int maskAt (float y) const;
    void selectTo (float x);
    void timerCallback() override;
    void paintRuler (ui::Painter&, ui::Box);
    // spans: the selected ranges in this channel, as x from / to (several with Cmd-drag)
    void paintLane (ui::Painter&, int channel, ui::Box, const std::vector<std::pair<float, float>>& spans);
    bool cmdClickRemoves = false;   // Cmd-click inside an extra range: removes it (if the mouse doesn't move)
    int64 cmdClickAt = 0;
    ui::Watch watch;   // for menu items and the rename window, which may answer after this view is gone
};
} // namespace wuv
