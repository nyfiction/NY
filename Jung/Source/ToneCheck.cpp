#include "ToneCheck.h"
#include <SampleCore/SampleCore.h>

namespace jung::tone
{
namespace
{
    void setParam (JungEngine& p, const char* pid, float value) { p.getParams().setReal (pid, value); }
    float getParam (JungEngine& p, const char* pid)
    {
        const int i = params::indexOf (pid);
        return i < 0 ? 0.0f : p.getParams().real (i);
    }

    int keyFor (int low, int pitchClass)   // the lowest note of `pitchClass` at or above `low`
    {
        int n = low;
        while ((n % 12 + 12) % 12 != pitchClass)
            ++n;
        return n;
    }

    std::string fixed (double v, int places) { char b[64]; std::snprintf (b, sizeof (b), "%.*f", places, v); return b; }
    std::string whole (double v) { char b[64]; std::snprintf (b, sizeof (b), "%g", v); return b; }
    std::string padRight (std::string s, size_t n) { if (s.size() < n) s.append (n - s.size(), ' '); return s; }
    std::string padLeft (std::string s, size_t n) { if (s.size() < n) s.insert (0, n - s.size(), ' '); return s; }
}

std::unique_ptr<Listener> makeListener (const std::vector<uint8_t>& state)
{
    auto l = std::make_unique<Listener>();
    l->engine.allowDeviceListening = false;
    l->engine.loadState (state.data(), state.size());
    l->engine.setSecondKeyboard (false);   // its notes all reach the patterns and the bass
    return l;
}

Render render (JungEngine& p)
{
    Render r;
    const double rate = r.rate;
    double bpm = 120.0;
    int numerator = 4;
    {
        const auto tempo = p.getGrooves().getTempo();
        bpm = tempo.bpm > 0.0 ? tempo.bpm : 120.0;
        numerator = tempo.numerator > 0 ? tempo.numerator : 4;
    }
    setParam (p, id::outputMode, 1.0f);
    setParam (p, id::varAmount, 0.0f);
    setParam (p, id::varFills, 0.0f);
    setParam (p, id::playMode, 0.0f);   // it listens to patterns, also while Jung is in NOTES mode
    p.prepare (rate, 512);

    // Multi-Output: every bus stereo, bus b on channels 2b, 2b + 1.
    OutputLayout layout;
    for (int b = 0; b < numOutputBuses; ++b)
        layout.busLeftChannel[(size_t) b] = 2 * b;
    constexpr int channels = 2 * numOutputBuses;

    const double bar = numerator * 60.0 / bpm;
    const int low = (int) std::lround (getParam (p, id::patternKeyLow));
    const int verse = keyFor (low, 0), chorus = keyFor (low, 4), bassKey = 40;   // C (pattern 1), E (pattern 5), E1
    struct Ev { double t; MidiMessage3 m; };
    const auto on = [] (int note) { return MidiMessage3::make (0x90, note, 102); };   // velocity 0.8
    const auto off = [] (int note) { return MidiMessage3::make (0x80, note, 0); };
    std::vector<Ev> events {
        { 0.0, on (bassKey) },
        { 0.0, on (verse) },
        { 4.0 * bar - 0.05, on (chorus) },
        { 4.0 * bar - 0.04, off (verse) },
        { 8.0 * bar - 0.02, off (chorus) },
        { 8.0 * bar - 0.02, off (bassKey) },
    };
    const int total = (int) ((8.0 * bar + 0.5) * rate);
    r.bass.assign (2, std::vector<float> ((size_t) total, 0.0f));
    r.drums.assign (2, std::vector<float> ((size_t) total, 0.0f));
    std::vector<std::vector<float>> block ((size_t) channels, std::vector<float> (512, 0.0f));
    std::vector<float*> pointers;
    for (auto& ch : block)
        pointers.push_back (ch.data());
    std::vector<MidiEvent> midi;
    int64_t sample = 0;
    for (int pos = 0; pos < total; pos += 512)
    {
        const int n = std::min (512, total - pos);
        midi.clear();
        for (const auto& e : events)
            if (const int at = (int) std::lround (e.t * rate); at >= pos && at < pos + n)
                midi.push_back ({ at - pos, e.m });
        std::stable_sort (midi.begin(), midi.end(), [] (const MidiEvent& a, const MidiEvent& b) { return a.offset < b.offset; });
        // A host transport that plays from bar 1 at the Groove's tempo, in n/4.
        HostInfo host;
        host.playing = true;
        host.bpm = bpm;
        host.timeInSamples = sample;
        host.hasTimeInSamples = true;
        host.ppq = (double) sample * bpm / (60.0 * rate);
        host.hasPpq = true;
        host.numerator = numerator;
        host.denominator = 4;
        host.barStartPpq = std::floor (host.ppq / numerator) * numerator;
        host.hasBarStart = true;
        p.process (pointers.data(), channels, n, midi.data(), (int) midi.size(), host, layout);
        sample += n;
        for (int side = 0; side < 2; ++side)
        {
            std::copy (block[(size_t) (16 + side)].begin(), block[(size_t) (16 + side)].begin() + n, r.bass[(size_t) side].begin() + pos);
            for (int b = 0; b < 8; ++b)
            {
                const float* src = block[(size_t) (2 * b + side)].data();
                auto* dst = r.drums[(size_t) side].data() + pos;
                for (int i = 0; i < n; ++i)
                    dst[i] += src[i];
            }
        }
    }
    p.release();
    return r;
}

tonecore::ToneSettings currentSettings (JungEngine& p)
{
    tonecore::ToneSettings s;
    auto gain = [&] (const char* pid) { const float v = getParam (p, pid); return std::abs (v) < 0.05f ? 0.0f : v; };
    s.eq.lowGainDb = gain (id::bass::lowGain);
    s.eq.lowFreqHz = getParam (p, id::bass::lowFreq);
    s.eq.lowBell = std::lround (getParam (p, id::bass::lowShape)) == 1;
    s.eq.loMidGainDb = gain (id::bass::midGain);
    s.eq.loMidFreqHz = getParam (p, id::bass::midFreq);
    s.eq.hiMidGainDb = gain (id::bass::hiMidGain);
    s.eq.hiMidFreqHz = getParam (p, id::bass::hiMidFreq);
    const bool lowPass = std::lround (getParam (p, id::bass::filterType)) == 0;
    s.cutoffHz = lowPass ? getParam (p, id::bass::cutoff) : 20000.0f;
    s.resonance = lowPass ? getParam (p, id::bass::resonance) : 0.0f;
    return s;
}

void applySettings (JungEngine& p, const tonecore::ToneSettings& s, bool withCutoff)
{
    setParam (p, id::bass::lowGain, s.eq.lowGainDb);
    setParam (p, id::bass::lowFreq, s.eq.lowFreqHz);
    setParam (p, id::bass::lowShape, s.eq.lowBell ? 1.0f : 0.0f);
    setParam (p, id::bass::midGain, s.eq.loMidGainDb);
    setParam (p, id::bass::midFreq, s.eq.loMidFreqHz);
    setParam (p, id::bass::hiMidGain, s.eq.hiMidGainDb);
    setParam (p, id::bass::hiMidFreq, s.eq.hiMidFreqHz);
    if (withCutoff && std::lround (getParam (p, id::bass::filterType)) == 0)
        setParam (p, id::bass::cutoff, s.cutoffHz);
}

Report check (JungEngine& p, bool sampleIssues, const tonecore::Instrument* kind)
{
    Report rep;
    rep.current = currentSettings (p);
    rep.filterIsLowPass = std::lround (getParam (p, id::bass::filterType)) == 0;
    const bool sampleMode = std::lround (getParam (p, id::bass::mode)) == (int) VoiceMode::sample;
    rep.sampleId = sampleMode ? p.getSamples().getSampleId (SampleManager::bassSlot) : std::string();
    rep.synth = ! sampleMode;
    rep.instrument = kind != nullptr ? *kind : tonecore::guessInstrument (rep.sampleId);
    const auto r = render (p);
    rep.profile = tonecore::measure (r.bass, r.rate);
    rep.bassVsDrumsLu = tonecore::loudness (r.bass, r.rate) - tonecore::loudness (r.drums, r.rate);
    rep.suggestion = tonecore::suggest (rep.profile, rep.current, rep.instrument, r.rate);
    if (! rep.filterIsLowPass)
        rep.suggestion.after.cutoffHz = rep.current.cutoffHz;
    // Listening again: the prediction can't know everything Jung does (the filter's envelope opens the cutoff on every
    // note, the compressor), so the suggestion is applied to this processor, played and measured, and refined: twice
    // at most. The processor's own settings are put back afterwards.
    if (! rep.synth)
    {
        for (int round = 0; round < 2 && rep.suggestion.changed; ++round)
        {
            applySettings (p, rep.suggestion.after);
            const auto again = render (p);
            auto refined = tonecore::refine (rep.suggestion, tonecore::measure (again.bass, again.rate), again.rate);
            if (! rep.filterIsLowPass)
                refined.after.cutoffHz = rep.current.cutoffHz;
            const bool moved = std::abs (refined.after.eq.lowGainDb - rep.suggestion.after.eq.lowGainDb) > 0.01f
                            || std::abs (refined.after.eq.loMidGainDb - rep.suggestion.after.eq.loMidGainDb) > 0.01f
                            || std::abs (refined.after.eq.hiMidGainDb - rep.suggestion.after.eq.hiMidGainDb) > 0.01f
                            || std::abs (refined.after.cutoffHz - rep.suggestion.after.cutoffHz) > 0.5f;
            rep.suggestion = refined;
            if (! moved)
                break;
        }
        applySettings (p, rep.current);
    }
    if (rep.synth)
    {
        auto& sg = rep.suggestion;
        sg.after = sg.before;
        sg.reasons.clear();
        sg.notes = { "A synth bass: its sound is designed, not recorded, so there are no targets to compare it with (they come "
                     "from played basses). The regions are shown against the electric bass's for information only." };
        sg.predicted = rep.profile;
        sg.checkAfter = sg.checkBefore;
        sg.changed = false;
    }
    if (sampleIssues && ! rep.sampleId.empty())
        if (const auto info = p.getLibrary().find (rep.sampleId); info && std::filesystem::is_regular_file (info->file))
        {
            samplecore::Audio audio;
            std::string error;
            if (samplecore::loadAudio (info->file, audio, error))
            {
                const auto an = samplecore::analyse (audio);
                rep.sampleIssues = tonecore::findIssues (audio, &an, rep.instrument);
            }
        }
    return rep;
}

std::vector<std::string> describe (const Report& r)
{
    std::vector<std::string> out;
    out.push_back (std::string (r.synth ? "synth bass" : tonecore::instrumentName (r.instrument)) + (! r.sampleId.empty() ? " (" + r.sampleId + ")" : std::string()));
    out.push_back ("bass against the drums: " + fixed (r.bassVsDrumsLu, 1) + " LU; centroid " + whole (r.profile.centroidHz) + " Hz");
    for (size_t i = 0; i < r.suggestion.checkBefore.size(); ++i)
    {
        const auto& b = r.suggestion.checkBefore[i];
        const auto& a = r.suggestion.checkAfter[i];
        auto st = [] (const tonecore::RegionCheck& c) { return c.status == tonecore::Status::ok ? std::string ("ok") : (c.status == tonecore::Status::high ? "HIGH " : "LOW ") + fixed (c.offBy, 1); };
        out.push_back ("  " + padRight (b.name, 28) + padLeft (fixed (b.db, 1), 6) + " dB  ["
                       + whole (b.minDb) + ", " + whole (b.maxDb) + "]  " + padRight (st (b), 10)
                       + " -> " + fixed (a.db, 1) + " " + st (a));
    }
    for (const auto& s : r.suggestion.reasons) out.push_back ("suggest: " + s);
    for (const auto& s : r.suggestion.notes) out.push_back ("note: " + s);
    if (! r.suggestion.changed && ! r.synth) out.push_back ("suggest: nothing (every region within its range)");
    for (const auto& i : r.sampleIssues)
        out.push_back ("sample " + std::string (tonecore::severityName (i.severity)) + ": " + i.title + " - " + i.detail
                       + " => " + i.treatment);
    return out;
}
} // namespace jung::tone
