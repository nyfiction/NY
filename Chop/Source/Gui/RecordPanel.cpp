#include "RecordPanel.h"
#include "../Export/Writer.h"
#include "../Text.h"
#include "../AppFolders.h"
#include "../Record/NoteSpectrum.h"
#include "../Core.h"
#include <eacp/Core/App/App.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>

namespace sc::gui
{
namespace fs = std::filesystem;
namespace
{
    constexpr Rgb recordRed = Rgb::hex (0xffe5534b), meterGreen = Rgb::hex (0xff6fbf73), meterYellow = Rgb::hex (0xffe0b84a);

    float toDb (float v) { return v > 1.0e-6f ? 20.0f * std::log10 (v) : -120.0f; }

    fs::path downloads() { return folders::downloadsFolder(); }

    std::string tildePath (const fs::path& p)
    {
        std::string s = p.string();
#if ! defined (_WIN32)
        if (const auto home = folders::homeFolder().string(); ! home.empty() && text::startsWith (s, home))
            s = "~" + s.substr (home.size());
#endif
        return s;
    }

    bool contains (const std::vector<std::string>& v, const std::string& s) { return std::find (v.begin(), v.end(), s) != v.end(); }

    double nowMs()
    {
        return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now().time_since_epoch()).count();
    }
}

// The record button: a red circle to record, a square to stop (a dark red while recording).
class RecordPanel::RecordButton final : public Button
{
public:
    void draw (Canvas& g) override
    {
        auto r = area().inset (1.0f);
        const Rgb base = on ? Rgb::hex (0xff3a2224) : look::control;
        g.colour ((isHovering() && activeFlag ? base.lighter (0.08f) : base).fade (activeFlag ? 1.0f : 0.5f));
        g.fillRound (r, 8.0f);
        g.colour (on ? recordRed.withAlpha (0.6f) : look::controlLine);
        g.outlineRound (r, 8.0f, 1.0f);
        const auto iconBox = r.leftPart (r.h);
        const auto icon = iconBox.inset (r.h * 0.28f);
        g.colour (recordRed.fade (activeFlag ? 1.0f : 0.4f));
        if (on)
            g.fillRound (icon.inset (icon.w * 0.08f), 2.0f);   // stop
        else
            g.fillEllipse (icon);                               // record
        g.colour (look::text.fade (activeFlag ? 1.0f : 0.5f));
        g.text (label, r.fromLeft (r.x + r.h), Type::strong (18.0f));
    }
};

// The big meter: one bar per channel on a -60..0 dB scale, falling back smoothly; a peak-hold line (1.5 s); on the
// right the loudest peak since the reset in dB and a CLIP lamp. A click resets the peak and the lamp.
class RecordPanel::Meter final : public Widget
{
public:
    Meter() { setHandlesMouseEvents (true); }
    std::function<void()> onReset;

    void set (int channels, const float* now, const float* top)
    {
        count = std::clamp (channels, 1, 2);
        const double t = nowMs();
        for (int c = 0; c < 2; ++c)
        {
            level[c] = std::max (now[c], level[c] * 0.88f);
            if (now[c] >= hold[c] || t - holdTime[c] > 1500.0)
            {
                hold[c] = now[c];
                holdTime[c] = t;
            }
            peak[c] = top[c];
        }
        repaint();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c)
            level[c] = hold[c] = peak[c] = 0.0f;
        repaint();
    }
    void setStart (float db)   // 2.18.0: where the spectrogram starts a new note (an amber mark)
    {
        if (std::abs (db - startDb) > 0.05f)
        {
            startDb = db;
            repaint();
        }
    }
    void mouseUp (const MouseEvent&) override
    {
        reset();
        if (onReset != nullptr)
            onReset();
    }
    void draw (Canvas& g) override
    {
        auto r = area();
        auto side = r.cutRight (110.0f);
        r.cutRight (10.0f);
        auto scale = r.cutBottom (16.0f);
        r.cutLeft (14.0f);
        const float gap = 6.0f, h = (r.h - gap * (float) (count - 1)) / (float) count;
        auto xOf = [&] (float db) { return r.x + r.w * std::clamp ((db + 60.0f) / 60.0f, 0.0f, 1.0f); };
        for (int c = 0; c < count; ++c)
        {
            const Box bar { r.x, r.y + (float) c * (h + gap), r.w, h };
            const float db = toDb (level[c]);   // 40 segments of 1.5 dB: green, yellow from -12 dB, red from -3 dB
            const float segW = bar.w / 40.0f;
            for (int i = 0; i < 40; ++i)
            {
                const float from = -60.0f + 1.5f * (float) i;
                const bool lit = from < db;
                const auto colour = from >= -3.0f ? recordRed : from >= -12.0f ? meterYellow : meterGreen;
                g.colour (lit ? colour : colour.greyer (0.6f).darker (0.72f));
                g.fillRound ({ bar.x + (float) i * segW + 1.0f, bar.y, segW - 2.0f, bar.h }, 1.5f);
            }
            if (hold[c] > 1.0e-6f)
            {
                g.colour (look::text);
                g.fill ({ xOf (toDb (hold[c])) - 1.0f, bar.y - 2.0f, 2.0f, bar.h + 4.0f });
            }
            if (count == 2)
            {
                g.colour (look::dimText);
                g.text (c == 0 ? "L" : "R", { bar.x - 14.0f, bar.y, 12.0f, bar.h }, Type::strong (10.0f));
            }
        }
        if (startDb > -60.0f)
        {
            const float x = std::floor (xOf (startDb));
            g.colour (look::accent);
            g.fill ({ x - 0.5f, r.y - 4.0f, 2.0f, r.h + 8.0f });
            Shape tri;
            tri.moveTo (x - 4.0f, r.y - 9.0f).lineTo (x + 5.0f, r.y - 9.0f).lineTo (x + 0.5f, r.y - 4.0f).close();
            g.fill (tri);
        }
        for (int db : { -60, -48, -36, -24, -18, -12, -6, -3, 0 })
        {
            g.colour (look::dimText);
            g.text (std::to_string (db), { xOf ((float) db) - 18.0f, scale.y, 36.0f, scale.h }, Type::mono (9.5f), Align::centre);
        }
        const float top = std::max (peak[0], count > 1 ? peak[1] : 0.0f);
        const bool clipped = top >= 0.999f;
        g.colour (clipped ? recordRed : look::field);
        g.fillRound (side, 7.0f);
        g.colour (clipped ? recordRed : look::panelLine);
        g.outlineRound (side.inset (0.5f), 7.0f, 1.0f);
        auto inner = side.inset (4.0f, 6.0f);
        const Rgb white { 1, 1, 1, 1 };
        g.colour (clipped ? white : Rgb::hex (0xff6f6c66));
        g.text ("CLIP", inner.cutTop (14.0f), Type::strong (10.0f), Align::centre);
        g.colour (clipped ? white : top >= 0.708f ? recordRed : top >= 0.251f ? meterYellow : look::text);
        g.text (top > 1.0e-6f ? text::fixed (toDb (top), 1) + " dB" : "-inf dB", inner.cutTop (inner.h * 0.6f), Type::mono (17.0f), Align::centre);
        g.colour (clipped ? white : look::dimText);
        g.text ("click to reset", inner.top (14.0f), Type::plain (10.0f), Align::centre);
    }

private:
    int count = 1;
    float startDb = -100.0f;
    float level[2] {}, hold[2] {}, peak[2] {};
    double holdTime[2] {};
};

// The rolling waveform: the input's last few seconds, one 10 ms bin per pixel, newest on the right; grey while
// listening, red while recording; a mark every second; heights linear (2.12.0, the owner: "a linear waveform instead",
// as Wuv's - full scale at the top and bottom; it was dB, -60 at the centre).
class RecordPanel::Wave final : public Widget
{
public:
    explicit Wave (const Recorder& r) : recorder (r) {}
    static float shape (float v) { return std::clamp (v, -1.0f, 1.0f); }
    void draw (Canvas& g) override
    {
        const auto r = area();
        g.colour (look::field);
        g.fillRound (r, 6.0f);
        const float mid = std::floor (r.cy()), half = r.h * 0.5f - 4.0f;
        const int w = (int) r.w;
        const auto total = recorder.binsWritten();
        const int n = (int) std::min<long long> ({ (long long) w, (long long) total, (long long) Recorder::waveBins - 1 });
        g.colour (look::panelLine);
        for (long long b = total - (total % 100); b > total - w; b -= 100)
            g.fill ({ std::floor (r.right() - (float) (total - b)), r.y + 3.0f, 1.0f, r.h - 6.0f });
        g.fill ({ r.x, mid, r.w, 1.0f });
        for (int i = 0; i < n; ++i)
        {
            const auto bin = recorder.bin (total - 1 - i);
            const float x = std::floor (r.right() - 1.0f - (float) i);
            const float y1 = std::min (mid - shape (bin.hi) * half, mid - 0.5f), y2 = std::max (mid - shape (bin.lo) * half, mid + 0.5f);
            g.colour (bin.recorded ? recordRed : look::wave.withAlpha (0.6f));
            g.fill ({ x, y1, 1.0f, y2 - y1 });
        }
        if (total == 0)
        {
            g.colour (look::dimText);
            g.text ("The input's last few seconds show here", r, Type::plain (13.0f), Align::centre);
        }
    }

private:
    const Recorder& recorder;
};

// 2.18.0: the spectrum of the last note (NoteSpectrum; the owner: "the frequencies on the x axis ... very clear which
// freqs are where"): frequency across on a log scale (30 Hz - 16 kHz, labelled 50, 100, 200, 300, 500, 800, 1.5k, 3k,
// 5k, 10k), level up (0 to -96 dBFS, lines every 20 dB). While a note sounds: its spectrum now (filled) and the
// loudest each frequency got (a line); once it ends: its average (filled) and loudest, kept until the next note.
// The note's pitch is marked. Fed from the recorder's tap on the panel's timer.
class RecordPanel::Spectrum final : public Widget
{
public:
    explicit Spectrum (const Recorder& r) : recorder (r) {}
    const NoteSpectrum& analysis() const { return spec; }
    void feedForTest (const std::vector<float>& mono, double rate)   // the snapshot: a recording instead of the input
    {
        demo = true;
        spec.reset (rate, pointsFor());
        spec.feed (mono.data(), (int) mono.size());
        drawnVersion = ~0ull;
    }

    // the new input since the last call (the panel's timer); true when what it shows changed
    bool update()
    {
        if (! demo)
        {
            const auto total = recorder.tapWritten();
            const double rate = recorder.recordingFormat().rate;
            if (total < read || rate != shownRate || pointsFor() != spec.points())   // a new input / size
            {
                spec.reset (rate > 0.0 ? rate : 48000.0, pointsFor());
                shownRate = rate;
                read = total;
            }
            read = recorder.readTap (read, buffer) + (std::int64_t) buffer.size();
            if (! buffer.empty())
                spec.feed (buffer.data(), (int) buffer.size());
        }
        if (std::exchange (drawnVersion, spec.version()) == spec.version())
            return false;
        repaint();
        return true;
    }

    void draw (Canvas& g) override
    {
        const auto all = area();
        g.colour (look::field);
        g.fillRound (all, 6.0f);
        const auto plot = plotArea();
        auto xOf = [&] (float hz) { return plot.x + plot.w * NoteSpectrum::positionOf (hz); };
        auto yOf = [&] (float db) { return plot.y + plot.h * std::clamp (-db / -bottomDb, 0.0f, 1.0f); };
        // the grid: faint lines at every 10 / 100 / 1000 Hz step, labelled ones brighter
        for (float decade : { 10.0f, 100.0f, 1000.0f, 10000.0f })
            for (int k = 1; k <= 9; ++k)
            {
                const float hz = decade * (float) k;
                if (hz < NoteSpectrum::lowHz || hz > NoteSpectrum::highHz)
                    continue;
                g.colour (Rgb::hex (0x14ffffff));
                g.fill ({ std::floor (xOf (hz)), plot.y, 1.0f, plot.h });
            }
        const std::pair<float, const char*> labels[] { { 50, "50" }, { 100, "100" }, { 200, "200" }, { 300, "300" }, { 500, "500" },
                                                        { 800, "800" }, { 1500, "1.5k" }, { 3000, "3k" }, { 5000, "5k" }, { 10000, "10k" } };
        for (const auto& [hz, name] : labels)
        {
            const float x = std::floor (xOf (hz));
            g.colour (Rgb::hex (0x2effffff));
            g.fill ({ x, plot.y, 1.0f, plot.h });
            g.colour (look::dimText);
            g.text (name, { x - 20.0f, plot.bottom() + 2.0f, 40.0f, 12.0f }, Type::mono (9.5f), Align::centre);
        }
        g.colour (look::dimText);
        g.text ("Hz", { plot.right() - 18.0f, plot.bottom() + 2.0f, 18.0f, 12.0f }, Type::mono (9.5f), Align::right);
        for (int db = 0; db >= -80; db -= 20)
        {
            const float y = std::floor (yOf ((float) db));
            g.colour (Rgb::hex (db == 0 ? 0x2effffff : 0x1effffff));
            g.fill ({ plot.x, y, plot.w, 1.0f });
            g.colour (look::dimText);
            g.text (db == 0 ? "0 dB" : std::to_string (db), { all.x + 2.0f, y - 6.0f, plot.x - all.x - 5.0f, 12.0f }, Type::mono (9.5f), Align::right);
        }
        // 2.18.1: drawn as 1-pixel columns and short segments (boxes), not as one path: a path that changes every paint
        // is prepared for the next one, so while a note sounded it was never shown in the browser
        const auto state = spec.state();
        const int n = std::min (spec.points(), (int) plot.w);
        auto curve = [&] (const std::vector<float>& v, Rgb fillColour, Rgb lineColour, float thick)
        {
            float before = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                const float x = plot.x + (float) i, y = yOf (v[(size_t) i]);
                if (fillColour.a > 0.0f && y < plot.bottom())
                {
                    g.colour (fillColour);
                    g.fill ({ x, y, 1.0f, plot.bottom() - y });
                }
                const float from = i == 0 ? y : std::min (y, before), to = i == 0 ? y : std::max (y, before);
                if (y < plot.bottom() - 0.5f || before < plot.bottom() - 0.5f)
                {
                    g.colour (lineColour);
                    g.fill ({ x, from - thick * 0.5f, 1.0f, to - from + thick });
                }
                before = y;
            }
        };
        g.save();
        g.clip (plot);
        if (state == NoteSpectrum::State::waiting)   // nothing to hold yet: what comes in, dimmed
        {
            curve (spec.current(), look::wave.withAlpha (0.12f), look::wave.withAlpha (0.35f), 1.0f);
            g.restore();
            g.colour (look::dimText);
            g.text ("Play a note louder than the amber mark on the meter: its spectrum shows here, and stays until the next one",
                    { plot.x, plot.y + 4.0f, plot.w, 14.0f }, Type::plain (11.5f), Align::centre, 0.8f);
            return;
        }
        const bool live = state == NoteSpectrum::State::live;
        curve (live ? spec.current() : spec.average(), look::accent.withAlpha (0.28f), look::accent, 1.3f);
        curve (spec.peak(), Rgb {}.withAlpha (0.0f), Rgb::hex (0xb0f4ead8), 1.0f);
        if (spec.noteHz() > 0.0f)   // the note's pitch
        {
            const float x = std::floor (xOf (spec.noteHz()));
            g.colour (Rgb::hex (0xffffffff).withAlpha (0.6f));
            g.dashedLine (x, plot.y, x, plot.bottom(), 1.0f, 3.0f, 3.0f);
        }
        g.restore();
    }

private:
    static constexpr float bottomDb = -96.0f;
    Box plotArea() const
    {
        auto r = area();
        return { r.x + 34.0f, r.y + 6.0f, r.w - 42.0f, r.h - 22.0f };
    }
    int pointsFor() const { return std::max (2, (int) plotArea().w); }

    const Recorder& recorder;
    NoteSpectrum spec;
    std::vector<float> buffer;
    std::int64_t read = 0;
    double shownRate = 0.0;
    std::uint64_t drawnVersion = ~0ull;
    bool demo = false;
};

RecordPanel::RecordPanel (const fs::path& settingsFile, bool keepDeviceSettings)
    : settings (std::make_unique<Settings> (settingsFile)), recordButton (std::make_unique<RecordButton>()),
      meter (std::make_unique<Meter>()), wave (std::make_unique<Wave> (recorder)), spectrum (std::make_unique<Spectrum> (recorder))
{
    recorder.keepDeviceSettings = keepDeviceSettings;
    instruments.setTip ("What the keyboard plays the takes as: General (any instrument or voice), Bass (Jung's bass voice), "
                        "Drums (one hit per key), Chords (chord takes: a key plays its major chord, keys their chord)");
    instruments.onPick = [this] (int i) { if (setInstrument) setInstrument (i); };
    add (instruments);
    detectButton.onClick = [this] { autoDetect(); };
    add (detectButton);
    for (auto* b : { &deviceBox, &channelBox })
    {
        b->setHandlesMouseEvents (true);
        add (*b);
    }
    deviceBox.onPick = [this] (int id) { deviceBox.select (id); deviceChanged (true); };
    channelBox.onPick = [this] (int id) { channelBox.select (id); channelsChanged (true); };
    channelBox.show (false);
    changeButton.onClick = [this] { chooseFolder(); };
    add (changeButton);
    changeButton.show (platform().canChooseFolders);   // 2.10.0: the web has no folders to choose
    add (*wave);
    add (*spectrum);
    spectrum->setTip ("The last note's spectrum: frequency across (Hz), level up (dB). While it sounds: the spectrum now (filled) "
                      "and the loudest each frequency got (the thin line); after it: its average and loudest, kept until a new "
                      "note starts - quiet for 0.15 s, then over the start level (the amber mark on the meter) for 10 ms. The "
                      "dashed line: the note's pitch.");
    add (*meter);
    meter->onReset = [this] { recorder.resetPeaks(); };
    recordButton->onClick = [this] { mode == State::recording ? stopRecording() : startRecording(); };
    add (*recordButton);
    saveButton.fillOff = look::accent;
    saveButton.textOff = look::onAccent;
    saveButton.onClick = [this]
    {
        if (const auto f = saveTake(); ! f.empty() && onProcess != nullptr)
            onProcess (f);
    };
    add (saveButton);
    discardButton.onClick = [this] { discardTake(); };
    add (discardButton);
    closeButton.onClick = [this] { if (onClose != nullptr) onClose(); };
    add (closeButton);
    recorder.onDevicesChanged = [weak = std::weak_ptr<bool> (alive), this]
    {
        onPage ([weak, this] { if (weak.lock() && mode != State::recording) fillDevices(); });
    };
    setFolder (settings->get ("recordFolder", downloads().string()));
    fillDevices();
    updateState();
}

RecordPanel::~RecordPanel()
{
    *alive = false;
    detector.reset();
    keepPendingTake();
    recorder.onDevicesChanged = nullptr;
    recorder.close();
}

void RecordPanel::remember (const std::string& key, const std::string& value) { settings->set (key, value); }

void RecordPanel::fillDevices()
{
    // Only when the list really changed: looking a device up (describe) makes macOS report "the device list changed"
    // too, and rebuilding each time looped forever and undid the owner's pick (0.11.1).
    const auto now = recorder.inputDevices();
    if (now == devices && ! deviceBox.items.empty())
        return;
    const auto shown = deviceBox.textOf (deviceBox.selectedId);
    devices = now;
    std::vector<MenuItem> items;
    for (size_t i = 0; i < devices.size(); ++i)
        items.push_back ({ (int) i + 1, devices[i] });
    deviceBox.setItems (items);
    if (devices.empty())
    {
        deviceBox.placeholder = "No audio input found";
        deviceBox.select (0);
        recorder.close();
        device.clear();
        info = {};
        options.clear();
        updateFormat();
        updateState();
        return;
    }
    const auto saved = settings->get ("recordDevice");
    interfaceNames = recorder.audioInterfaces();   // 0.50.0
    auto wanted = contains (devices, shown) ? shown : contains (devices, device) ? device : saved;
    if (! contains (devices, wanted))   // 0.50.0: an audio interface (the one with most inputs), else the Mac's own input
    {
        wanted = Recorder::defaultInput();
        int most = 0;
        for (const auto& c : Recorder::connections())
            if (contains (interfaceNames, c.name) && c.inputs > most)
            {
                most = c.inputs;
                wanted = c.name;
            }
    }
    const auto it = std::find (devices.begin(), devices.end(), wanted);
    deviceBox.select (it == devices.end() ? 1 : (int) (it - devices.begin()) + 1);
    deviceChanged (false);   // a fallback is not remembered: the saved device comes back when plugged in
}

void RecordPanel::selectDevice (const std::string& name)
{
    if (const auto it = std::find (devices.begin(), devices.end(), name); it != devices.end())
    {
        deviceBox.select ((int) (it - devices.begin()) + 1);
        deviceChanged (true);
    }
}

void RecordPanel::deviceChanged (bool byOwner)
{
    const int i = deviceBox.selectedId - 1;
    device = i >= 0 && i < (int) devices.size() ? devices[(size_t) i] : std::string();
    info = recorder.describe (device);
    options = record::channelOptions (info.channels);
    std::vector<MenuItem> items;
    if ((int) info.channels.size() > record::bankSize)   // banks of 16, each a sub-menu
    {
        for (int bank = 0; bank * record::bankSize < (int) info.channels.size(); ++bank)
        {
            MenuItem sub;
            for (size_t k = 0; k < options.size(); ++k)
                if (options[k].bank == bank)
                {
                    if (options[k].channels.size() == 2 && (k == 0 || options[k - 1].channels.size() == 1))
                        sub.sub.push_back (MenuItem::separator());
                    sub.sub.push_back ({ (int) k + 1, options[k].text });
                }
            const int from = bank * record::bankSize + 1, to = std::min ((int) info.channels.size(), from + record::bankSize - 1);
            sub.text = "Inputs " + std::to_string (from) + "-" + std::to_string (to);
            items.push_back (sub);
        }
    }
    else
        for (size_t k = 0; k < options.size(); ++k)
        {
            if (options[k].channels.size() == 2 && k > 0 && options[k - 1].channels.size() == 1)
                items.push_back (MenuItem::separator());
            items.push_back ({ (int) k + 1, options[k].text });
        }
    channelBox.setItems (items);
    auto savedChannels = settings->get ("recordChannels/" + device);
    if (savedChannels.empty() && settings->get ("recordDevice") == device)
        savedChannels = settings->get ("recordChannels");   // 0.11's single setting
    int pick = record::findOption (options, record::channelsFrom (savedChannels));
    if (pick < 0)
        pick = options.empty() ? -1 : 0;
    channelBox.select (pick + 1);
    const bool many = info.channels.size() > 1;
    channelBox.show (many);
    if (byOwner)
        remember ("recordDevice", device);
    channelsChanged (false);
    resized();
    repaint();
}

void RecordPanel::channelsChanged (bool byOwner)
{
    if (byOwner)
        remember ("recordChannels/" + device, record::channelsText (chosenChannels()));
    openInput();
    updateFormat();
    updateState();
}

void RecordPanel::openInput()
{
    inputError.clear();
    if (device.empty() || ! info.error.empty() || chosenChannels().empty())
    {
        recorder.close();
        return;
    }
    std::string why;
    if (! recorder.open (device, chosenChannels(), why))
        inputError = why.empty() ? std::string ("it didn't open") : why;
    if (! inputError.empty())
        setStatus ("Can't open " + device + ": " + inputError, true);
    else if (text::startsWith (statusText, "Can't open"))
        setStatus ({});
    meter->reset();
    sawSignal = false;
}

bool RecordPanel::selectChannels (const std::vector<int>& channels)
{
    const int i = record::findOption (options, channels);
    if (i < 0)
        return false;
    channelBox.select (i + 1);
    channelsChanged (true);
    return true;
}

std::vector<int> RecordPanel::chosenChannels() const
{
    const int i = channelBox.selectedId - 1;
    return i >= 0 && i < (int) options.size() ? options[(size_t) i].channels : std::vector<int> {};
}

void RecordPanel::updateFormat()
{
    if (device.empty())
        formatText = "Connect an audio interface or allow a microphone.";
    else if (! info.error.empty())
        formatText = info.error;
    else
    {
        auto f = recorder.isOpen() ? recorder.recordingFormat() : record::chooseFormat (info.rates, info.bits);
        if (recorder.keepDeviceSettings && ! recorder.isOpen() && info.currentRate > 0.0)
            f.rate = info.currentRate;
        formatText = "Records " + record::formatText (f, std::max (1, (int) chosenChannels().size()));
        if (recorder.keepDeviceSettings)
#if defined (_WIN32)
            formatText += " (the interface's own rate: inside your music app it isn't changed)";
#else
            formatText += " (the interface's own rate: inside Logic it isn't changed)";
#endif
        else if (std::abs (f.rate - record::defaultRate) > 0.5 || f.bits != record::defaultBits)
            formatText += " (the best " + device + " can do; 48 kHz / 24-bit is the default)";
    }
    repaint();
}

void RecordPanel::setFolder (const fs::path& f)
{
    folder = fs::is_directory (f) ? f : downloads();
    showNextName();
    remember ("recordFolder", folder.string());
}

fs::path RecordPanel::nextFolder() const
{
    // 0.55.0: "Chop <Mode> Notes N", by the instrument chosen now (renamed at the first Write if it changes)
    return nextRecordingFolder (folder, modeNames()[(size_t) (getInstrument ? std::clamp (getInstrument(), 0, 3) : 0)]);
}

void RecordPanel::showNextName()
{
    const auto next = nextFolder();
    folderText = tildePath (folder) + " / " + text::name (next) + " / " + text::name (next) + " Original.wav";
    repaint();
}

void RecordPanel::chooseFolder()
{
    if (const auto chosen = eacp::Apps::chooseDirectory(); chosen && fs::is_directory (*chosen))
        setFolder (*chosen);
}

void RecordPanel::setStatus (const std::string& t, bool warning)
{
    statusText = t;
    statusWarning = warning;
    repaint();
}

void RecordPanel::startRecording()
{
    if (mode != State::idle || device.empty())
        return;
    std::string error;
    if (! recorder.isOpen() && ! recorder.open (device, chosenChannels(), error))
    {
        setStatus ("Couldn't record: " + error, true);
        return;
    }
    take = folder / ("." + text::name (nextFolder()) + " Original.recording.wav");
    if (! recorder.startWriting (take, error))
    {
        setStatus ("Couldn't record: " + error, true);
        take.clear();
        return;
    }
    mode = State::recording;
    sawSignal = false;
    meter->reset();
    setStatus ("Recording " + record::channelsText (chosenChannels()) + " of " + device + "...");
    updateFormat();
    updateState();
}

void RecordPanel::stopRecording()
{
    if (mode != State::recording)
        return;
    recorder.stopWriting();
    mode = State::stopped;
    std::string t = "Recorded " + text::fixed (recorder.seconds(), 1) + " s.";
    const bool clipped = recorder.maxPeak (0) >= 0.999f || recorder.maxPeak (1) >= 0.999f;
    if (clipped)
        t += " It clipped (the CLIP lamp lit): record it again with the input gain lower?";
    if (recorder.dropouts() > 0)
        t += " " + std::to_string (recorder.dropouts()) + " blocks were lost (the disk was too slow).";
    if (! sawSignal)
        t += " It is silent.";
    setStatus (t, ! sawSignal || clipped || recorder.dropouts() > 0);
    updateState();
}

fs::path RecordPanel::saveTake()
{
    std::error_code ec;
    if (mode != State::stopped || ! fs::is_regular_file (take, ec))
        return {};
    // 0.23.0: the take goes into a new folder of its own (0.55.0: "Chop <Mode> Notes N") in the Save to folder
    const auto cutFolder = nextFolder();
    if (! fs::create_directories (cutFolder, ec) && ! fs::is_directory (cutFolder))
    {
        setStatus ("Couldn't create " + cutFolder.string(), true);
        return {};
    }
    const auto target = cutFolder / (text::name (cutFolder) + " Original.wav");
    fs::rename (take, target, ec);
    if (ec)
    {
        fs::remove (cutFolder, ec);   // (still empty)
        setStatus ("Couldn't save " + target.string(), true);
        return {};
    }
    take.clear();
    mode = State::idle;
    setFolder (folder);   // the next name
    setStatus ("Saved " + text::name (target) + " in " + text::name (cutFolder) + ".");
    updateState();
    return target;
}

void RecordPanel::discardTake()
{
    if (mode != State::stopped)
        return;
    std::error_code ec;
    fs::remove (take, ec);
    take.clear();
    mode = State::idle;
    timeText = "0:00.0";
    setStatus ("Discarded.");
    updateState();
}

void RecordPanel::keepPendingTake()
{
    if (mode == State::recording)
        stopRecording();
    if (mode == State::stopped)
        saveTake();
}

void RecordPanel::updateState()
{
    const bool recording = mode == State::recording, stopped = mode == State::stopped;
    recordButton->setLabel (recording ? "Stop" : "Record");
    recordButton->setOn (recording);
    recordButton->setActive (! stopped && ! device.empty() && info.error.empty() && ! options.empty() && inputError.empty());
    for (auto* w : std::initializer_list<Widget*> { &deviceBox, &channelBox, &changeButton })
        w->setActive (mode == State::idle);
    detectButton.show (platform().canAutoDetect);
    detectButton.setActive (mode == State::idle && ! interfaceNames.empty());
    detectButton.setTip (interfaceNames.empty() ? 
#if defined (_WIN32)
                                                  "No audio interface connected: the computer's own input is used."
#else
                                                  "No audio interface connected: the Mac's own input is used."
#endif

                                                : "Play or sing: Chop finds the interface and input it comes in on.");
    footerText = stopped ? "Save and Process writes the folder at once: the recording, the zone file, its Cut Notes."
                         : recording ? "Recording: Stop when you're done." : "Pick the input, set the level, then Record.";
    saveButton.show (stopped);
    discardButton.show (stopped);
    closeButton.show (! stopped);   // after a take: Discard instead
    closeButton.setActive (! recording);
    if (mode == State::idle && statusText.empty())
        setStatus (device.empty() ? "No audio input." : "Listening.");
    repaint();
}

void RecordPanel::autoDetect()
{
    if (mode != State::idle || interfaceNames.empty() || detector != nullptr)
        return;
    recorder.close();   // the scan opens the interfaces itself (every input)
    detector = std::make_unique<DetectDialog> (interfaceNames);
    detector->onDone = [this, weak = std::weak_ptr<bool> (alive)] (const std::string& d, const std::vector<int>& ch)
    {
        // after the dialog's own call has returned (it is being closed)
        onPage ([this, weak, d, ch]
        {
            if (! weak.lock())
                return;
            detector.reset();
            detected (d, ch);
        });
    };
    add (*detector);
    resized();
}

void RecordPanel::detected (const std::string& name, const std::vector<int>& channels)
{
    if (name.empty() || channels.empty() || ! contains (devices, name))
    {
        openInput();   // cancelled / nothing heard: as it was
        updateState();
        return;
    }
    if (name != device)
        selectDevice (name);   // (the owner's pick: remembered)
    if (selectChannels (channels))
        remember ("recordChannels/" + device, record::channelsText (chosenChannels()));
    // 0.50.3: the scan had closed this panel's input: always reopen (opening the input that is open does nothing)
    openInput();
    updateFormat();
    updateState();
    setStatus ("Auto Detect: " + device + ", " + (channels.size() == 2 ? "inputs " : "input ") + record::channelsText (channels) + ".");
}

bool RecordPanel::key (const KeyEvent& k)
{
    if (detector != nullptr && k.keyCode == KeyCode::Escape)
    {
        detector->cancel();
        return true;
    }
    return true;   // (nothing else: keys mustn't reach the window under the panel)
}

void RecordPanel::syncInstrument()
{
    const int c = getInstrument ? getInstrument() : 0;
    if (std::exchange (shownInstrument, c) != c && mode == State::idle)
        showNextName();   // 0.55.0: the next folder's name follows the instrument
    instruments.setActive (getInstrument != nullptr);
    instruments.select (c);
}

void RecordPanel::feedSpectrumForTest (const std::vector<float>& mono, double rate)
{
    spectrum->feedForTest (mono, rate);
    if (spectrum->update())
        meter->setStart (spectrum->analysis().startLevelDb());
    repaint();
}

void RecordPanel::tick()
{
    syncInstrument();
    if (! recorder.isOpen())
        return;
    const float now[2] { recorder.takePeak (0), recorder.takePeak (1) }, top[2] { recorder.maxPeak (0), recorder.maxPeak (1) };
    meter->set (recorder.numChannels(), now, top);
    wave->repaint();
    if (spectrum->update())
    {
        meter->setStart (spectrum->analysis().startLevelDb());
        repaint();   // the spectrum's title row (live / holding, the note)
    }
    if (mode != State::recording)
        return;
    const double s = recorder.seconds();
    timeText = std::to_string ((int) s / 60) + ":" + text::padLeft (text::fixed (std::fmod (s, 60.0), 1), 4);
    for (auto& c : timeText)
        if (c == ' ')
            c = '0';
    if (now[0] > 1.0e-5f || now[1] > 1.0e-5f)
        sawSignal = true;
    if (! sawSignal && s > 2.0)
        setStatus ("No signal yet. Check the input and channel, and that Chop may use audio inputs "
                   "(System Settings > Privacy & Security > Microphone).", true);
    else if (sawSignal && text::startsWith (statusText, "No signal"))
        setStatus ("Recording " + record::channelsText (chosenChannels()) + " of " + device + "...");
    repaint();
}

void RecordPanel::draw (Canvas& g)
{
    metal::panel (g, area(), 10.0f);
    for (const auto& [m, at] : { std::pair<Box, metal::Place> { sourceArea, metal::place::source }, { savesArea, metal::place::savesAs },
                                 { waveArea, metal::place::waves }, { meterArea, metal::place::meter }, { transportArea, metal::place::transport } })
    {
        metal::shadow (g, m, 9.0f);
        look::module (g, m, at);
    }
    g.colour (recordRed);   // the title's red dot
    g.fillEllipse ({ titleBox.x - 18.0f, titleBox.cy() - 6.0f, 12.0f, 12.0f });
    g.colour (look::text);
    g.text ("RECORD", titleBox, Type::strong (12.5f));
    g.colour (look::dimText);
    g.text ("INSTRUMENT", instrumentLabelBox, look::titleType(), Align::right);
    auto titleOf = [] (Box m) { return Box { m.x + 14, m.y + 8, m.w - 28, 16 }; };
    look::title (g, "Source", titleOf (sourceArea));
    look::title (g, "Saves as", titleOf (savesArea));
    look::title (g, "Last 7 seconds", titleOf (waveArea));
    if (mode != State::idle)
    {
        g.colour (recordRed.lighter (0.2f));
        g.text (mode == State::recording ? "RECORDING" : "RECORDED", titleOf (waveArea), look::titleType(), Align::right);
    }
    {   // 2.18.0: the spectrum's title: LIVE / HOLDING LAST NOTE, and the note's length and pitch
        const auto& a = spectrum->analysis();
        const auto state = a.state();
        auto row = spectrumTitle;
        look::title (g, "Spectrum", row.cutLeft (80));
        if (state != NoteSpectrum::State::waiting)
        {
            const bool live = state == NoteSpectrum::State::live;
            const std::string chip = live ? "LIVE" : "HOLDING LAST NOTE";
            const float cw = Canvas::width (chip, Type::strong (9.5f)) + 12.0f;
            const Box c { row.x, row.y, cw, row.h };
            g.colour (live ? recordRed.withAlpha (0.22f) : look::accent.withAlpha (0.18f));
            g.fillRound (c, 3.0f);
            g.colour (live ? recordRed.lighter (0.25f) : look::accent);
            g.text (chip, c, Type::strong (9.5f), Align::centre);
            std::string info = text::fixed (a.noteSeconds(), 1) + " s long";
            if (a.noteHz() > 0.0f)
            {
                const double note = 69.0 + 12.0 * std::log2 (a.noteHz() / 440.0);
                info += "  \xc2\xb7  " + std::string (noteName ((int) std::lround (note)).text()) + "  "
                        + std::to_string ((int) std::lround (a.noteHz())) + " Hz";
            }
            g.colour (look::dimText);
            g.text (info, row, Type::mono (10.5f), Align::right);
            row.cutLeft (cw + 14.0f);   // the key: what the fill and the line are
            const Box swatch { row.x, row.cy() - 4.0f, 14.0f, 8.0f };
            g.colour (look::accent.withAlpha (0.45f));
            g.fill (swatch);
            g.colour (look::dimText);
            g.text (live ? "now" : "average", { swatch.right() + 5.0f, row.y, 60.0f, row.h }, Type::plain (10.5f));
            const float lx = swatch.right() + 5.0f + Canvas::width (live ? "now" : "average", Type::plain (10.5f)) + 14.0f;
            g.colour (Rgb::hex (0xb0f4ead8));
            g.fill ({ lx, row.cy() - 0.5f, 14.0f, 1.5f });
            g.colour (look::dimText);
            g.text ("loudest", { lx + 19.0f, row.y, 60.0f, row.h }, Type::plain (10.5f));
        }
    }
    g.colour (look::dimText);
    g.text ("Input", inputLabelBox, Type::plain (11.5f));
    if (channelBox.isVisible())
        g.text ("Channels", channelLabelBox, Type::plain (11.5f));
    g.text (formatText, formatBox, Type::mono (11.0f), Align::left, 0.8f);
    g.colour (look::text);
    g.text (folderText, folderBox, Type::mono (12.0f), Align::left, 0.6f);
    g.text (timeText, timeBox, Type::mono (30.0f), Align::right);
    g.colour (statusWarning ? Rgb::hex (0xffe8a05a) : look::dimText);
    g.wrapped (statusText, statusBox.inset (0, std::max (0.0f, (statusBox.h - 2 * Canvas::lineHeight (Type::plain (12.0f))) * 0.5f)),
               Type::plain (12.0f), Align::left, 1.0f, 2);
    g.colour (look::dimText);
    g.text (footerText, footerBox, Type::plain (11.5f));
}

void RecordPanel::resized()
{
    auto r = area().inset (16);
    auto head = r.cutTop (28);
    head.cutLeft (20);
    titleBox = head.cutLeft (200);
    instruments.place (head.cutRight (320));
    head.cutRight (10);
    instrumentLabelBox = head.cutRight (100);
    r.cutTop (10);
    sourceArea = r.cutTop (100);
    r.cutTop (10);
    {
        auto m = Box { sourceArea.x + 14, sourceArea.y + 28, sourceArea.w - 28, sourceArea.h - 38 };
        auto labels = m.cutTop (16);
        auto row = m.cutTop (30);
        detectButton.place (row.cutRight (120));
        row.cutRight (12);
        labels.cutRight (132);
        const float split = std::floor (channelBox.isVisible() ? row.w * 0.55f : row.w);
        inputLabelBox = labels.cutLeft (split);
        deviceBox.place (row.cutLeft (split));
        row.cutLeft (10);
        labels.cutLeft (10);
        channelLabelBox = labels;
        channelBox.place (row);
        formatBox = m.fromTop (m.y + 2);
    }
    savesArea = r.cutTop (60);
    r.cutTop (10);
    {
        auto m = Box { savesArea.x + 14, savesArea.y + 24, savesArea.w - 28, savesArea.h - 32 };
        const auto c = m.cutRight (96);
        changeButton.place ({ c.x, c.y - 6, 96, 28 });
        m.cutRight (10);
        folderBox = m;
    }
    waveArea = r.cutTop (310);   // 2.12.0 (the owner): taller; 2.18.0: the wave 110 px, the spectrum 130 under it
    r.cutTop (10);
    wave->place ({ waveArea.x + 14, waveArea.y + 28, waveArea.w - 28, 110 });
    spectrumTitle = { waveArea.x + 14, waveArea.y + 146, waveArea.w - 28, 16 };
    spectrum->place ({ waveArea.x + 14, waveArea.y + 168, waveArea.w - 28, 130 });
    meterArea = r.cutTop (86);
    r.cutTop (10);
    meter->place ({ meterArea.x + 28, meterArea.y + 10, meterArea.w - 42, meterArea.h - 20 });
    transportArea = r.cutTop (64);
    {
        auto m = transportArea.inset (12, 10);
        recordButton->place (m.cutLeft (124));
        auto save = m.cutRight (160);
        saveButton.place (save);
        closeButton.place (save.fromLeft (save.right() - 100));
        m.cutRight (10);
        discardButton.place (m.cutRight (100));
        m.cutRight (14);
        timeBox = m.cutRight (112);
        m.cutLeft (14);
        statusBox = m;
    }
    footerBox = r.bottomPart (24);
    if (detector != nullptr)
        detector->place (area().centred (DetectDialog::width, DetectDialog::height));
}

// --- Auto Detect ---
namespace
{
constexpr int ticksPerSecond = 30;
constexpr int settleTicks = 12;    // after the first sound: 0.4 s more listening (a stereo partner, a louder input)
constexpr int showTicks = 36;      // "Found it" shown 1.2 s, then used
}

DetectDialog::DetectDialog (const std::vector<std::string>& interfaces)
{
    setHandlesMouseEvents (true);
    cancelButton.onClick = [this] { finish (false); };
    add (cancelButton);
    std::vector<std::string> skipped;
    if (! scanner.start (interfaces, skipped))
        problem = skipped.empty() ? std::string ("No audio interface could be opened.") : "Can't listen: " + skipped[0];
    timer = std::make_unique<eacp::Threads::Timer> ([this] { tick(); }, ticksPerSecond);
}

DetectDialog::~DetectDialog()
{
    timer.reset();
    scanner.stop();
}

void DetectDialog::finish (bool use)
{
    if (done)
        return;
    done = true;
    timer.reset();
    scanner.stop();
    const auto r = result;
    if (onDone != nullptr)
        onDone (use ? r.device : std::string(), use ? r.channels : std::vector<int> {});
}

void DetectDialog::tick()
{
    if (done)
        return;
    ++ticks;
    const auto& src = scanner.sources();
    int total = 0;
    for (const auto& s : src)
        total += s.channels;
    if (foundTicks < 0)
    {
        if (total > 0)
            cursor = (cursor + 1) % total;   // the scan line steps through every input (all are heard all the time)
        if (! scanner.best().channels.empty())
            foundTicks = ticks;
    }
    else if (ticks - foundTicks == settleTicks)
        result = scanner.best();
    else if (ticks - foundTicks >= settleTicks + showTicks)
    {
        finish (true);
        return;
    }
    repaint();
}

void DetectDialog::draw (Canvas& g)
{
    metal::panel (g, area(), 10.0f);
    auto r = area().inset (24, 18);
    g.colour (look::accent);
    g.text ("Make some noise!", r.cutTop (34), Type::strong (24.0f));
    g.colour (look::softText);
    g.text ("Sing or play your instrument, and I'll find the input it's plugged into.", r.cutTop (22), Type::plain (13.5f));
    r.cutTop (14);
    auto box = r.cutTop (78);
    look::module (g, box, metal::place::detect);
    auto in = box.inset (16, 12);
    const auto& src = scanner.sources();
    std::string deviceName, input;
    int source = -1, channel = -1;
    if (! result.channels.empty())
    {
        deviceName = result.device;
        input = (result.channels.size() == 2 ? "Inputs " : "Input ") + record::channelsText (result.channels);
    }
    else if (! src.empty())
    {
        int k = cursor;
        for (size_t s = 0; s < src.size(); ++s)
        {
            if (k < src[s].channels)
            {
                source = (int) s;
                channel = k;
                break;
            }
            k -= src[s].channels;
        }
        if (source >= 0)
        {
            deviceName = src[(size_t) source].device;
            input = "Input " + record::channelsText ({ channel });
        }
    }
    const bool foundIt = ! result.channels.empty();
    auto line = in.cutTop (26);
    if (! problem.empty())
    {
        g.colour (look::warn);
        g.wrapped (problem, line.sized (line.w, 40), Type::plain (13.0f), Align::left, 1.0f, 2);
    }
    else
    {
        g.colour (foundIt ? look::accent : look::text);
        g.text ((foundIt ? "Found it: " : "") + deviceName, line.cutLeft (std::floor (line.w * 2 / 3)), Type::strong (17.0f));
        g.text (input, line, Type::mono (14.0f), Align::right);
        in.cutTop (10);
        const auto bar = in.cutTop (12);
        g.colour (look::field);
        g.fillRound (bar, 3.0f);
        float db = -120.0f;
        if (foundIt)
        {
            for (size_t s = 0; s < src.size(); ++s)
                if (src[s].device == result.device)
                    for (int c : result.channels)
                        db = std::max (db, scanner.levelDb ((int) s, c));
        }
        else if (source >= 0)
            db = scanner.levelDb (source, channel);
        const float w = std::clamp ((db + 60.0f) / 60.0f, 0.0f, 1.0f);
        g.colour (foundIt ? look::accent : look::softText.withAlpha (0.8f));
        g.fillRound (bar.sized (bar.w * w, bar.h), 3.0f);
    }
    r.cutTop (14);
    auto foot = r.cutTop (28);
    foot.cutRight (100);
    int total = 0;
    for (const auto& s : src)
        total += s.channels;
    std::string t;
    if (foundIt)
        t = "Using it...";
    else if (! src.empty())
        t = ticks > 15 * ticksPerSecond ? std::string ("Nothing heard yet: is it plugged in, switched on and turned up?")
                                        : "Listening to " + std::to_string (src.size()) + (src.size() == 1 ? " interface (" : " interfaces (")
                                              + std::to_string (total) + (total == 1 ? " input" : " inputs")
                                              + (scanner.skippedInputs() > 0 ? ", " + std::to_string (scanner.skippedInputs()) + " skipped)." : ").");
    g.colour (look::dimText);
    g.wrapped (t, foot, Type::plain (12.0f), Align::left, 1.0f, 2);
}

void DetectDialog::resized()
{
    auto r = area().inset (24, 18);
    cancelButton.place (r.cutBottom (28).rightPart (90));
}
} // namespace sc::gui
