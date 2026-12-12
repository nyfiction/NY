#pragma once
// Every menu item, shortcut and toolbar button is one of these commands (MainComponent performs them).

namespace wuv::cmd
{
enum : int
{
    open = 0x1000, close, save, saveAs, revert, clearRecent, recordNew, batch,
    undo = 0x2000, redo, cut, copy, paste, pasteNew, pasteMix, del, crop, silence, insertSilence, selectAll, selectNone,
    snapToZero, selectLeft, selectRight, selectBoth,
    gain = 0x3000, generate, normalize, fadeIn, fadeOut, curveLinear, curveFast, curveSlow, curveS, reverse, invert, dcOffset,
    resample, toMono, toStereo, swapChannels, leftOnly, rightOnly, statistics,
    zoomIn = 0x4000, zoomOut, zoomSel, zoomFit, unitTime, unitSamples, viewWaveform, viewSpectrogram, viewSplit,
    spectrumWindow, loudnessWindow,
    playStop = 0x5000, playSelection, playFromStart, loop, toStart, toEnd, stop,
    nextTab = 0x6000, prevTab,
    addMarker = 0x8000, addRegion, prevMarker, nextMarker, markerList, exportRegions, clearMarkers,
    effectsMenu = 0x7000, repeatEffect, applyToolbarChain, timeStretch, changeSpeed, captureNoise, effectChain
};
} // namespace wuv::cmd
