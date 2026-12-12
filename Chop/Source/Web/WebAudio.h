// Chop for the web: the page's audio context, shared by the output (WebMain.cpp) and the recorder (WebRecorder.cpp).
#pragma once
#include <emscripten/webaudio.h>

namespace chopweb
{
EMSCRIPTEN_WEBAUDIO_T audioContext();
void audioReady (EMSCRIPTEN_WEBAUDIO_T);   // the worklet thread runs: the recorder's processor is made
}
