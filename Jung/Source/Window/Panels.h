// The panel under the strips (1.1.0, on eacp): the selected voice's sound, or the bass's.
//
// VoicePanel
//   SOURCE  synth: model, freq, pitch env + decay, noise mix / decay / tone, click
//           sample: sample menu + status + ZONES, slices, slice, start, attack, hold, decay, pitch, low-pass, resonance
//   VOICE   tune, decay, velocity, choke group
//   FILTER  type, cutoff, resonance, drive
//   MOD     LFO (rate, shape, sync, restart), mod envelope (attack, decay), 4 slots (source, destination, amount)
// BassPanel
//   SOURCE  synth: wave, drive, detune, sub / sample: sample menu + status, drive, ZONES
//   NOTE tune, glide, velocity, vibrato   FILTER LP/BP/HP, cutoff, reso, env, env decay   AMP attack .. release
//   DYNAMICS comp, duck   EQ LOW (shelf / bell), LoMID, HiMID, SUGGEST   LFO shape, sync, rate, to cutoff, to pitch

#pragma once

#include "Controls.h"

#include <array>
#include <memory>

namespace jung::window
{
class VoicePanel final : public kit::Component
{
public:
    static constexpr float panelHeight = 190.0f;

    VoicePanel (Context&, int voice);
    void refresh();   // the window's timer: synth / sample controls, sample status
    void paint (Painter&) override;
    void resized() override;

    bool showsSampleControls() const { return sampleBox.isVisible(); }
    std::function<void()> onShowZones, onImportAudio, onSounds;   // onSounds (1.12.0): the SOUNDS page
    kit::TextButton& getZonesButton() { return zonesButton; }
    kit::TextButton& getSoundsButton() { return soundsButton; }
    kit::ComboBox& getSampleBox() { return sampleBox; }
    Knob& getCutoff() { return cutoff; }       // (tests, 1.2.1)
    Knob& getSampleLp() { return sampleLp; }

private:
    struct Slot
    {
        std::unique_ptr<Choice> source, dest;
        std::unique_ptr<Knob> amount;
    };
    void selectSample();
    Box sourceArea() const, voiceArea() const, filterArea() const, modArea() const;

    Context& context;
    const int voice;
    Choice model;
    Knob freq, pitchEnv, pitchDecay, noise, noiseDecay, noiseTone, click;
    kit::ComboBox sampleBox;
    Caption sampleStatus { {}, kit::Align::topLeft };
    kit::TextButton zonesButton { "ZONES" }, soundsButton { "EDIT SOUNDS..." };
    std::vector<std::pair<std::string, std::string>> soundLines;   // name, recordings
    Knob start, attack, hold, sampleDecay;
    Choice slices;
    Knob slice, samplePitch, sampleLp, sampleLpRes;
    Knob tune, decay, velocity;
    Choice choke;
    Choice filterType;
    Knob cutoff, resonance, drive;
    Knob lfoRate;
    Choice lfoShape, lfoSync, lfoRetrig;
    Knob envAttack, envDecay;
    std::array<Slot, numModSlots> slots;
    Caption slotCaption { "SOURCE                       DESTINATION            AMOUNT", kit::Align::left };
    bool sampleMode = false, firstRefresh = true;
    int menuRevision = 0;
};

class BassPanel final : public kit::Component
{
public:
    static constexpr float panelHeight = 190.0f;

    explicit BassPanel (Context&);   // (JungBass: DUCK listens to the side chain: Kick / All, and a light)
    void refresh();
    void paint (Painter&) override;
    void resized() override;

    bool showsSampleControls() const { return sampleBox.isVisible(); }
    std::function<void()> onShowZones, onImportAudio, onSuggestEq;
    kit::TextButton& getZonesButton() { return zonesButton; }
    kit::TextButton& getSuggestButton() { return suggestButton; }
    kit::ComboBox& getSampleBox() { return sampleBox; }
    ChoiceButtons* getDuckKey() { return duckKey.get(); }
    bool isDuckLit() const { return duckLit; }
    Knob& getLowFreq() { return lowFreq; }   // (tests, 1.2.1)
    Knob& getMidFreq() { return midFreq; }
    Knob& getHiMidFreq() { return hiMidFreq; }
    Knob& getCutoff() { return cutoff; }
    Knob& getResonance() { return resonance; }

private:
    void selectSample();
    Box area (int section) const;   // 0 source .. 5 EQ, 6 LFO

    Context& context;
    Choice wave;
    Knob detune, sub, drive;
    kit::ComboBox sampleBox;
    Caption sampleStatus { {}, kit::Align::topLeft };
    kit::TextButton zonesButton { "ZONES" }, suggestButton { "SUGGEST" };
    Knob tune, glide, velocity, vibrato;
    ChoiceButtons filterType;
    Caption filterTypeCaption { "TYPE" };
    Knob cutoff, resonance, filterEnv, filterDecay;
    Knob attack, decay, sustain, release;
    Knob compThreshold, duck;
    std::unique_ptr<ChoiceButtons> duckKey;   // JungBass
    bool duckLit = false;
    Knob lowGain, lowFreq;
    ChoiceButtons lowShape;
    Knob midGain, midFreq, hiMidGain, hiMidFreq;
    Choice lfoShape, lfoSync;
    Knob lfoRate, lfoCutoff, lfoPitch;
    bool sampleMode = false, firstRefresh = true;
    int menuRevision = 0;
};

// The sample menu's choice and the status line under it, shared by both panels.
void showSampleIn (Context&, int slot, kit::ComboBox&, Caption& status, kit::TextButton& zones, int& menuRevision, bool bass);
} // namespace jung::window
