#pragma once
// The recording code (InputDetect, RecordSetup, InputScanner, Recorder) lives in a shared library: since 1.1.0
// DEV/Libs/AudioInputsMS (on makeasound; namespace audioinputs). These names keep Chop's code as it was: sc::Recorder,
// sc::InputScanner, sc::record::ChannelDetector, sc::record::channelOptions...
#include <AudioInputsMS/AudioInputs.h>

namespace sc
{
using audioinputs::Recorder;
using audioinputs::InputScanner;
namespace record = audioinputs;

} // namespace sc
