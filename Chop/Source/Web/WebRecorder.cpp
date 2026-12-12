// Chop for the web: the Record panel's recorder on the browser's audio inputs (2.10.0). The same class the Mac's
// AudioInputsMS has (Recorder.h), so the Record panel is unchanged: the browser's input devices by name (their names
// appear once the page may use the microphone; the menu refreshes then, and when a device comes or goes), inputs 1
// and 2 of the chosen one (a browser gives at most two), the browser's own processing (echo cancelling, noise
// suppression, gain) off. The sound comes in through a Wasm Audio
// Worklet (the audio thread runs Recorder::process: meters, the rolling waveform, the take kept in memory) and is
// written as a 24-bit WAV when the take stops. No Auto Detect on the web (the owner): the scanner finds nothing.
#include "Web/WebAudio.h"
#include <AudioInputsMS/Recorder.h>
#include <AudioInputsMS/InputScanner.h>
#include <SampleCore/Files.h>
#include <emscripten/em_asm.h>
#include <emscripten/em_js.h>
#include <algorithm>
#include <cmath>
#include <mutex>

namespace audioinputs::ms
{
namespace
{
    std::atomic<bool> inputProcessorReady { false };
    Recorder* current = nullptr;   // the recorder whose node is listening (one at a time)
    std::vector<Recorder*> recorders;   // every one alive (told when the device list changes)

    // the page's audio inputs, "id\tname" lines (Module.chopWeb.inputs, from enumerateDevices)
    EM_JS (char*, pageInputs, (), { return stringToNewUTF8 (Module.chopWeb.inputList()); });

    struct Input { std::string id, name; };
    std::vector<Input> inputs()
    {
        std::vector<Input> list;
        char* text = pageInputs();
        std::string all (text != nullptr ? text : "");
        free (text);
        size_t at = 0;
        while (at < all.size())
        {
            const auto end = all.find ('\n', at);
            const auto line = all.substr (at, end == std::string::npos ? std::string::npos : end - at);
            if (const auto tab = line.find ('\t'); tab != std::string::npos)
                list.push_back ({ line.substr (0, tab), line.substr (tab + 1) });
            if (end == std::string::npos)
                break;
            at = end + 1;
        }
        return list;
    }
}
}

// the page: the browser's device list changed (a device plugged in or out, or the page may now read their names)
extern "C" EMSCRIPTEN_KEEPALIVE void chopDevicesChanged()
{
    for (auto* r : audioinputs::ms::recorders)
        if (r->onDevicesChanged)
            r->onDevicesChanged();
}

namespace chopweb
{
void audioReady (EMSCRIPTEN_WEBAUDIO_T context)
{
    WebAudioWorkletProcessorCreateOptions o { .name = "chop-input" };
    emscripten_create_wasm_audio_worklet_processor_async (context, &o,
        [] (EMSCRIPTEN_WEBAUDIO_T, bool ok, void*) { audioinputs::ms::inputProcessorReady = ok; }, nullptr);
}
}

namespace audioinputs::ms
{
struct Recorder::Impl
{
    EMSCRIPTEN_AUDIO_WORKLET_NODE_T node = 0;
    std::vector<int> channels;
    std::filesystem::path file;
    std::vector<std::vector<float>> take;   // the take in progress (the audio thread appends; read after it stops)
    std::mutex takeLock;

    static bool listen (int numInputs, const AudioSampleFrame* inputs, int numOutputs, AudioSampleFrame* outputs, int, const AudioParamFrame*, void* user)
    {
        for (int o = 0; o < numOutputs; ++o)   // the silent output
            std::fill (outputs[o].data, outputs[o].data + outputs[o].samplesPerChannel * outputs[o].numberOfChannels, 0.0f);
        auto* r = static_cast<Recorder*> (user);
        if (numInputs < 1 || inputs[0].numberOfChannels < 1)
            return true;
        const auto& in = inputs[0];
        const int frames = in.samplesPerChannel;
        const float* chosen[2] {};
        for (int c = 0; c < r->channelCount && c < 2; ++c)
        {
            const int source = std::clamp (r->impl->channels[(size_t) c] - 1, 0, in.numberOfChannels - 1);
            chosen[c] = in.data + source * frames;
        }
        r->process (chosen, r->channelCount, frames);
        return true;
    }
};

Recorder::Recorder() : impl (std::make_unique<Impl>()) { recorders.push_back (this); }
Recorder::~Recorder()
{
    close();
    recorders.erase (std::remove (recorders.begin(), recorders.end(), this), recorders.end());
}

std::vector<std::string> Recorder::inputDevices() const
{
    std::vector<std::string> names;
    for (const auto& i : inputs())
        if (std::find (names.begin(), names.end(), i.name) == names.end())
            names.push_back (i.name);
    return names;
}

Recorder::DeviceInfo Recorder::describe (const std::string&) const
{
    DeviceInfo d;
    d.channels = { "Input 1", "Input 2" };
    const double rate = emscripten_audio_context_sample_rate (chopweb::audioContext());
    d.rates = { rate };
    d.currentRate = rate;
    d.bits = 24;
    return d;
}

std::vector<Recorder::Connection> Recorder::connections() { return {}; }
std::vector<std::string> Recorder::audioInterfaces() const { return {}; }
std::string Recorder::defaultInput()
{
    // the browser's default input (Chrome lists it first as "Default - ..."), else the first
    const auto list = inputs();
    for (const auto& i : list)
        if (i.id == "default")
            return i.name;
    return list.empty() ? std::string() : list.front().name;
}
std::vector<int> Recorder::skippedInputsOf (const std::string&) { return {}; }
bool Recorder::isSafeToOpen (const std::string&, std::string*) { return true; }

bool Recorder::open (const std::string& device, const std::vector<int>& channels, std::string& error)
{
    close();
    if (! inputProcessorReady)
    {
        error = "The browser's audio is still starting: click anywhere in the page, then try again.";
        return false;
    }
    impl->channels = channels.empty() ? std::vector<int> { 1 } : channels;
    channelCount = std::min (2, (int) impl->channels.size());
    format.rate = emscripten_audio_context_sample_rate (chopweb::audioContext());
    format.bits = 24;
    binSamples = std::max (1, (int) std::lround (binSeconds * format.rate));
    tapCount = 0;
    std::string id;
    for (const auto& i : inputs())
        if (i.name == device)
            id = i.id;
    // one silent output: a node the graph pulls (connected to a muted gain), so the browser keeps running it
    int outs[1] { 1 };
    EmscriptenAudioWorkletNodeCreateOptions o { .numberOfInputs = 1, .numberOfOutputs = 1, .outputChannelCounts = outs };
    impl->node = emscripten_create_wasm_audio_worklet_node (chopweb::audioContext(), "chop-input", &o, &Impl::listen, this);
    current = this;
    // the page asks for the device (the browser's question the first time) and connects it to the node
    EM_ASM ({ Module.chopWeb.listen (emscriptenGetAudioObject ($0), UTF8ToString ($1)); }, impl->node, id.c_str());
    return true;
}

void Recorder::close()
{
    if (impl->node == 0)
        return;
    stopWriting();
    EM_ASM ({ Module.chopWeb.stopListening (emscriptenGetAudioObject ($0)); }, impl->node);
    impl->node = 0;
    channelCount = 0;
    if (current == this)
        current = nullptr;
}

bool Recorder::isOpen() const { return impl->node != 0; }

bool Recorder::startWriting (const std::filesystem::path& file, std::string& error)
{
    if (! isOpen())
    {
        error = "The microphone isn't open.";
        return false;
    }
    // the take's folder may not exist yet (a fresh browser's home folder is empty): made here, and the file tried now,
    // so a problem shows in the panel instead of a take that silently isn't there
    std::error_code ec;
    std::filesystem::create_directories (file.parent_path(), ec);
    if (! samplecore::writeWav (file, std::vector<std::vector<float>> ((size_t) channelCount), format.rate, 24, false, error))
        return false;
    {
        std::lock_guard<std::mutex> l (impl->takeLock);
        impl->take.assign ((size_t) channelCount, {});
        for (auto& c : impl->take)
            c.reserve ((size_t) (format.rate * 120.0));
    }
    impl->file = file;
    frames = 0;
    dropped = 0;
    writing = true;
    return true;
}

void Recorder::stopWriting()
{
    if (! writing.exchange (false))
        return;
    std::vector<std::vector<float>> take;
    {
        std::lock_guard<std::mutex> l (impl->takeLock);
        take.swap (impl->take);
    }
    std::string error;
    if (! samplecore::writeWav (impl->file, take, format.rate, 24, false, error))
        EM_ASM ({ console.log ('Chop: the take could not be written: ' + UTF8ToString ($0)); }, error.c_str());
}

float Recorder::takePeak (int channel) { return peaks[(size_t) std::clamp (channel, 0, 1)].exchange (0.0f); }

void Recorder::resetPeaks()
{
    for (size_t c = 0; c < 2; ++c)
        peaks[c] = maxPeaks[c] = 0.0f;
}

Recorder::Bin Recorder::bin (std::int64_t index) const
{
    const auto i = (size_t) (index % waveBins);
    return { waveLo[i].load(), waveHi[i].load(), waveRec[i].load() };
}

void Recorder::process (const float* const* in, int numIn, int numSamples)
{
    if (numIn < channelCount || channelCount == 0 || in == nullptr)
        return;
    const bool rec = writing.load();
    if (rec)
    {
        std::unique_lock<std::mutex> lock (impl->takeLock, std::try_to_lock);
        if (lock.owns_lock() && (int) impl->take.size() == channelCount)
        {
            for (int c = 0; c < channelCount; ++c)
                impl->take[(size_t) c].insert (impl->take[(size_t) c].end(), in[c], in[c] + numSamples);
            frames += numSamples;
        }
        else
            ++dropped;
    }
    pushTap (in, numSamples);   // the spectrogram's input (2.18.0)
    for (int c = 0; c < channelCount && c < 2; ++c)
    {
        float p = 0.0f;
        for (int i = 0; i < numSamples; ++i)
            p = std::max (p, std::abs (in[c][i]));
        auto& peak = peaks[(size_t) c];
        auto& top = maxPeaks[(size_t) c];
        for (float old = peak.load(); p > old && ! peak.compare_exchange_weak (old, p);) {}
        for (float old = top.load(); p > old && ! top.compare_exchange_weak (old, p);) {}
    }
    for (int i = 0; i < numSamples; ++i)   // the rolling waveform: min / max of each 10 ms over the channels
    {
        float lo = in[0][i], hi = lo;
        if (channelCount > 1)
        {
            lo = std::min (lo, in[1][i]);
            hi = std::max (hi, in[1][i]);
        }
        binLo = binFill == 0 ? lo : std::min (binLo, lo);
        binHi = binFill == 0 ? hi : std::max (binHi, hi);
        if (++binFill >= binSamples)
        {
            const auto n = waveCount.load();
            const auto slot = (size_t) (n % waveBins);
            waveLo[slot] = binLo;
            waveHi[slot] = binHi;
            waveRec[slot] = rec;
            waveCount = n + 1;
            binFill = 0;
        }
    }
}

// --- Auto Detect: not on the web ---
struct InputScanner::Listener {};
InputScanner::InputScanner() = default;
InputScanner::~InputScanner() = default;
bool InputScanner::start (const std::vector<std::string>&, std::vector<std::string>&) { return false; }
void InputScanner::stop() {}
float InputScanner::levelDb (int, int) const { return -120.0f; }
const ChannelDetector* InputScanner::detector (int) const { return nullptr; }
double InputScanner::rate (int) const { return 0.0; }
int InputScanner::skippedInputs() const { return 0; }
InputScanner::Found InputScanner::best() const { return {}; }
}
