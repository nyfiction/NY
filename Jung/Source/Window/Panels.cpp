#include "Panels.h"
#include "../Engine/ParamIds.h"
#include <cmath>

namespace jung::window
{
// What the VELOCITY knobs do (Engine/Velocity.h)
static constexpr const char* velocityTip = "Velocity: how hard this voice is played. 0 = as the pattern is written; up = harder, down = softer";

namespace
{
    constexpr int noneItem = 1;   // sample menu: id 1 = "(none)", library entry i = i + 2
    constexpr float titleH = 24.0f, pad = 10.0f, kw = Knob::width, kh = Knob::height;
    constexpr float row1 = titleH, row2 = titleH + Knob::height + 6.0f;

    void place (kit::Component& c, float x, float y, float w, float h) { c.setBounds (Box { x, y, w, h }); }

    std::string fixed (double v, int decimals)
    {
        char b[32];
        std::snprintf (b, sizeof (b), "%.*f", decimals, v);
        return b;
    }

    // What the sample menu chose: "Import audio file..." asks the window for a file; otherwise the slot loads it.
    void chooseSample (Context& context, int slot, kit::ComboBox& box, int& menuRevision, const std::function<void()>& onImport, const std::function<void()>& onSeveral = {})
    {
        const int item = box.getSelectedId();
        if (item == severalMenuItem)   // 1.12.0
        {
            box.setSelectedId (0);
            menuRevision = -1;
            if (onSeveral)
                onSeveral();
            return;
        }
        if (item == importMenuItem)
        {
            box.setSelectedId (0);
            menuRevision = -1;   // the next refresh shows the current sample again
            if (onImport)
                onImport();
            return;
        }
        const auto& lib = context.engine.getLibrary().all();
        const auto id = item >= 2 && item - 2 < (int) lib.size() ? lib[(size_t) item - 2].id : std::string();
        if (id != context.engine.getSamples().getSampleId (slot))
            context.engine.getSamples().setSampleAsync (slot, id);
    }
}

void showSampleIn (Context& context, int slot, kit::ComboBox& box, Caption& status, kit::TextButton& zones, int& menuRevision, bool bass)
{
    auto& engine = context.engine;
    if (const int rev = engine.getLibrary().getRevision(); rev != menuRevision)   // 0.76.0: a user sample was saved
    {
        menuRevision = rev;
        fillSampleMenu (box, engine.getLibrary().all(), noneItem, ! bass);
    }
    auto& samples = engine.getSamples();
    const auto id = samples.getSampleId (slot);
    const auto& lib = engine.getLibrary().all();
    int item = noneItem;
    for (size_t i = 0; i < lib.size(); ++i)
        if (lib[i].id == id)
            item = (int) i + 2;
    if (! id.empty() && item == noneItem)
    {
        const auto colon = id.find (':');
        box.setText (colon == std::string::npos ? id : id.substr (colon + 1));
    }
    else if (box.getSelectedId() != item)
        box.setSelectedId (item);

    using S = SampleManager::Status;
    const auto st = samples.getStatus (slot);
    zones.setEnabled (st == S::ok);
    std::string text;
    Color colour = colours::dimText;
    switch (st)
    {
        case S::empty:   text = "Choose a sample from the library."; break;
        case S::loading: text = "Loading..."; break;
        case S::ok:
            if (const auto info = engine.getLibrary().find (id))
            {
                if (bass)
                    text = info->roots.empty() ? info->category + "  -  played from C2"
                                               : info->category + "  -  " + std::to_string (info->roots.size()) + " zones, tuned";
                else
                    text = info->category + (info->bpm > 0 ? "  -  " + fixed (info->bpm, 0) + " bpm" : std::string())
                           + (info->markers.empty() ? std::string() : "  -  " + std::to_string (info->markers.size()) + " markers");
            }
            break;
        case S::missing: text = "MISSING: " + samples.getError (slot); colour = colours::warning; break;
        case S::error:   text = "ERROR: " + samples.getError (slot); colour = colours::warning; break;
    }
    if (status.getText() != text)
    {
        status.setText (text);
        status.setColour (colour);
    }
}

//==============================================================================
// VoicePanel

namespace { constexpr float sourceW = 380.0f, voiceW = 146.0f, filterW = 204.0f, gap = 8.0f; }

VoicePanel::VoicePanel (Context& c, int v)
    : context (c), voice (v),
      model (c, voiceParamKey (v, id::model), "MODEL"),
      freq (c, voiceParamKey (v, id::freq), "FREQ"),
      pitchEnv (c, voiceParamKey (v, id::pitchEnv), "PITCH ENV"),
      pitchDecay (c, voiceParamKey (v, id::pitchDecay), "P. DECAY"),
      noise (c, voiceParamKey (v, id::noiseMix), "NOISE"),
      noiseDecay (c, voiceParamKey (v, id::noiseDecay), "N. DECAY"),
      noiseTone (c, voiceParamKey (v, id::noiseTone), "N. TONE"),
      click (c, voiceParamKey (v, id::click), "CLICK"),
      start (c, voiceParamKey (v, id::sampleStart), "START"),
      attack (c, voiceParamKey (v, id::sampleAttack), "ATTACK"),
      hold (c, voiceParamKey (v, id::sampleHold), "HOLD"),
      sampleDecay (c, voiceParamKey (v, id::sampleDecay), "DECAY"),
      slices (c, voiceParamKey (v, id::slices), "SLICES"),
      slice (c, voiceParamKey (v, id::slice), "SLICE"),
      samplePitch (c, voiceParamKey (v, id::samplePitch), "PITCH", true),
      sampleLp (c, voiceParamKey (v, id::sampleLp), "LO-PASS"),
      sampleLpRes (c, voiceParamKey (v, id::sampleLpRes), "RESO"),
      tune (c, voiceParamKey (v, id::tune), "TUNE", true),
      decay (c, voiceParamKey (v, id::decay), "DECAY"),
      velocity (c, voiceParamKey (v, id::velPush), "VELOCITY", true),
      choke (c, voiceParamKey (v, id::choke), "CHOKE"),
      filterType (c, voiceParamKey (v, id::filterType), "TYPE"),
      cutoff (c, voiceParamKey (v, id::cutoff), "CUTOFF"),
      resonance (c, voiceParamKey (v, id::resonance), "RESO"),
      drive (c, voiceParamKey (v, id::drive), "DRIVE"),
      lfoRate (c, voiceParamKey (v, id::lfoRate), "LFO RATE"),
      lfoShape (c, voiceParamKey (v, id::lfoShape), "SHAPE"),
      lfoSync (c, voiceParamKey (v, id::lfoSync), "SYNC"),
      lfoRetrig (c, voiceParamKey (v, id::lfoRetrig), "RESTART"),
      envAttack (c, voiceParamKey (v, id::modEnvAttack), "ENV ATT"),
      envDecay (c, voiceParamKey (v, id::modEnvDecay), "ENV DEC")
{
    c.bindings.insert (voiceParamKey (v, id::velSens));   // no control since 1.8.0: part of the kit
    velocity.setTooltip (velocityTip);
    for (auto* k : std::initializer_list<kit::Component*> {
             &model, &freq, &pitchEnv, &pitchDecay, &noise, &noiseDecay, &noiseTone, &click,
             &start, &attack, &hold, &sampleDecay, &slices, &slice, &samplePitch, &sampleLp, &sampleLpRes, &tune, &decay, &velocity, &choke,
             &filterType, &cutoff, &resonance, &drive, &lfoRate, &lfoShape, &lfoSync, &lfoRetrig, &envAttack, &envDecay, &slotCaption })
        addAndMakeVisible (*k);
    cutoff.showValueAsCaption();   // 1.2.1 (the owner): the cutoff's caption is its value

    fillSampleMenu (sampleBox, c.engine.getLibrary().all(), noneItem, true);
    menuRevision = c.engine.getLibrary().getRevision();
    sampleBox.setTextWhenNothingSelected ("(none)");
    sampleBox.onChange = [this] { chooseSample (context, voice, sampleBox, menuRevision, onImportAudio, onSounds); };
    styleButton (soundsButton);
    soundsButton.setTooltip ("This voice's sounds: their recordings, their own level, pan and tuning, and what plays them");
    soundsButton.onClick = [this] { if (onSounds) onSounds(); };
    addHidden (soundsButton);
    addHidden (sampleBox);
    styleButton (zonesButton);
    zonesButton.setTooltip ("See the sample's slices and zones");
    zonesButton.onClick = [this] { if (onShowZones) onShowZones(); };
    addHidden (zonesButton);
    sampleStatus.setTextSize (12.0f);
    addHidden (sampleStatus);

    for (int s = 0; s < numModSlots; ++s)
    {
        auto& slot = slots[(size_t) s];
        slot.source = std::make_unique<Choice> (c, modParamKey (v, s, id::modSource), "");
        slot.dest = std::make_unique<Choice> (c, modParamKey (v, s, id::modDest), "");
        slot.amount = std::make_unique<Knob> (c, modParamKey (v, s, id::modAmount), "", true);
        slot.amount->setTooltip ("Mod " + std::to_string (s + 1) + " amount (double-click: 0)");
        addAndMakeVisible (*slot.source);
        addAndMakeVisible (*slot.dest);
        addAndMakeVisible (*slot.amount);
    }
    refresh();
}

void VoicePanel::refresh()
{
    const bool wantSample = (int) std::lround (context.real (voiceParamKey (voice, id::mode))) == (int) VoiceMode::sample;
    std::vector<std::pair<std::string, std::string>> lines;   // 1.12.0: the sounds it holds
    if (wantSample)
    {
        const auto list = context.engine.getSounds();
        for (const auto& s : list)
            if (s.voice == voice)
            {
                const auto info = context.engine.getLibrary().find (s.sample);
                const int n = info ? std::max (1, (int) info->markers.size()) : 0;
                lines.push_back ({ s.name, n == 0 ? std::string ("MISSING") : std::to_string (n) + (n == 1 ? " recording" : " recordings") });
            }
    }
    const bool several = ! lines.empty(), other = several != ! soundLines.empty();
    if (lines != soundLines)
    {
        soundLines = std::move (lines);
        repaint();
    }
    if (wantSample != sampleMode || other || firstRefresh)
    {
        firstRefresh = false;
        sampleMode = wantSample;
        for (auto* k : std::initializer_list<kit::Component*> { &model, &freq, &pitchEnv, &pitchDecay, &noise, &noiseDecay, &noiseTone, &click })
            k->setVisible (! sampleMode);
        for (auto* k : std::initializer_list<kit::Component*> { &sampleBox, &sampleStatus, &zonesButton, &start, &attack, &hold,
                                                                &sampleDecay, &slices, &slice, &samplePitch, &sampleLp, &sampleLpRes })
            k->setVisible (sampleMode && ! several);
        soundsButton.setVisible (several);
        decay.setEnabled (! sampleMode);   // the amp decay shapes synth hits; samples use their own
        repaint();
    }
    if (sampleMode && ! several)
        showSampleIn (context, voice, sampleBox, sampleStatus, zonesButton, menuRevision, false);
}

Box VoicePanel::sourceArea() const { return { 0.0f, 0.0f, sourceW, getHeight() }; }
Box VoicePanel::voiceArea() const  { return { sourceW + gap, 0.0f, voiceW, getHeight() }; }
Box VoicePanel::filterArea() const { return { sourceW + voiceW + 2 * gap, 0.0f, filterW, getHeight() }; }
Box VoicePanel::modArea() const
{
    const float x = sourceW + voiceW + filterW + 3 * gap;
    return { x, 0.0f, getWidth() - x, getHeight() };
}

void VoicePanel::paint (Painter& g)
{
    drawSectionTitle (g, sourceArea(), ! soundLines.empty() ? "SOURCE  -  " + std::to_string (soundLines.size()) + (soundLines.size() == 1 ? " SOUND" : " SOUNDS")
                                       : sampleMode ? std::string ("SOURCE  -  SAMPLE") : std::string ("SOURCE  -  SYNTH"));
    if (! soundLines.empty())
    {
        const float x = sourceArea().x + pad;
        const bool few = soundLines.size() <= 4;
        const float pitch = few ? 29.0f : std::min (17.0f, 118.0f / (float) soundLines.size());
        for (size_t i = 0; i < soundLines.size(); ++i)
        {
            const float y = titleH + (float) i * pitch;
            g.setColour (colours::voice (voice));
            g.fillRoundedRect (Box { x + 1.0f, y + (few ? 3.0f : 2.0f), 4.0f, few ? 23.0f : pitch - 4.0f }, 2.0f);
            g.setColour (colours::text);
            g.setFont (font (13.0f, true));
            g.drawFittedText (soundLines[i].first, few ? Box { x + 13.0f, y + 1.0f, 230.0f, 14.0f } : Box { x + 13.0f, y, 150.0f, pitch }, kit::Align::left);
            g.setColour (soundLines[i].second == "MISSING" ? colours::warning : colours::dimText);
            g.setFont (font (12.0f));
            g.drawText (soundLines[i].second, few ? Box { x + 13.0f, y + 14.0f, 230.0f, 14.0f } : Box { x + 168.0f, y, 80.0f, pitch }, kit::Align::left, false);
        }
        g.setColour (colours::dimText);
        g.setFont (font (12.0f));
        g.drawText ("The controls here and above work on the whole voice; each sound", Box { x, 146.0f, sourceW - 2.0f * pad, 15.0f }, kit::Align::left);
        g.drawText ("has settings of its own on its page.", Box { x, 161.0f, sourceW - 2.0f * pad, 15.0f }, kit::Align::left);
    }
    drawSectionTitle (g, voiceArea(), "VOICE");
    drawSectionTitle (g, filterArea(), "FILTER");
    drawSectionTitle (g, modArea(), "MODULATION");
    g.setColour (colours::panelEdge);
    const auto m = modArea();
    g.fillRect (Box { m.x + pad + 3 * kw + 8.0f, m.y + titleH, 1.0f, m.h - titleH - pad });
}

void VoicePanel::resized()
{
    {   // SOURCE
        const float x = sourceArea().x + pad;
        place (model, x, row1 + 6, 100, 43);
        float kx = x + 108;
        for (auto* k : { &freq, &pitchEnv, &pitchDecay }) { place (*k, kx, row1, kw, kh); kx += kw + 4; }
        kx = x;
        for (auto* k : { &noise, &noiseDecay, &noiseTone, &click }) { place (*k, kx, row2, kw, kh); kx += kw + 4; }
        place (sampleBox, x, row1 + 6, 142, 26);
        place (zonesButton, x + 146, row1 + 6, 50, 26);
        place (soundsButton, sourceArea().getRight() - pad - 108, row1 + 2, 108, 26);
        place (sampleStatus, x, row1 + 34, 196, 32);
        place (slices, x + 204, row1 + 6, 72, 43);
        place (slice, x + 282, row1, kw, kh);
        kx = x;
        for (auto* k : { &start, &attack, &hold, &sampleDecay, &samplePitch, &sampleLp, &sampleLpRes }) { place (*k, kx, row2, 51, kh); kx += 51; }
    }
    {   // VOICE
        const float x = voiceArea().x + pad;
        place (tune, x, row1, kw, kh);
        place (decay, x + kw + 2, row1, kw, kh);
        place (velocity, x, row2, kw, kh);
        place (choke, x + kw + 4, row2 + 14, kw - 4, 43);
    }
    {   // FILTER
        const float x = filterArea().x + pad;
        place (filterType, x, row1 + 6, 130, 43);
        float kx = x;
        for (auto* k : { &cutoff, &resonance, &drive }) { place (*k, kx, row2, kw, kh); kx += kw; }
    }
    {   // MODULATION: LFO + envelope on the left, the 4 slots on the right
        const auto m = modArea();
        const float x = m.x + pad;
        place (lfoRate, x, row1, kw, kh);
        place (envAttack, x + kw, row1, kw, kh);
        place (envDecay, x + 2 * kw, row1, kw, kh);
        place (lfoShape, x, row2 + 14, kw - 2, 43);
        place (lfoSync, x + kw, row2 + 14, kw - 2, 43);
        place (lfoRetrig, x + 2 * kw, row2 + 14, kw - 2, 43);
        const float sx = x + 3 * kw + 18;
        const float sw = m.getRight() - pad - sx;
        place (slotCaption, sx, row1 - 2, sw, 16);
        for (int s = 0; s < numModSlots; ++s)
        {
            auto& slot = slots[(size_t) s];
            const float y = row1 + 15 + (float) s * 36.0f;
            const float comboW = std::floor ((sw - 52) / 2) - 4;
            place (*slot.source, sx, y + 3, comboW, 26);
            place (*slot.dest, sx + comboW + 6, y + 3, comboW, 26);
            place (*slot.amount, sx + 2 * comboW + 14, y - 2, 36, 36);
        }
    }
}

//==============================================================================
// BassPanel

namespace
{
    constexpr float widths[] { 200, 146, 192, 146, 84, 200 };
    constexpr float knobPad = 5.0f;
}

BassPanel::BassPanel (Context& c)
    : context (c),
      wave (c, id::bass::wave, "WAVE"),
      detune (c, id::bass::detune, "DETUNE"),
      sub (c, id::bass::sub, "SUB"),
      drive (c, id::bass::drive, "DRIVE"),
      tune (c, id::bass::tune, "TUNE", true),
      glide (c, id::bass::glide, "GLIDE"),
      velocity (c, id::bass::velPush, "VELOCITY", true),
      vibrato (c, id::bass::vibrato, "VIB"),
      filterType (c, id::bass::filterType, { "LP", "BP", "HP" }, true),
      cutoff (c, id::bass::cutoff, "CUTOFF"),
      resonance (c, id::bass::resonance, "RESO"),
      filterEnv (c, id::bass::filterEnv, "ENV"),
      filterDecay (c, id::bass::filterDecay, "ENV DEC"),
      attack (c, id::bass::attack, "ATTACK"),
      decay (c, id::bass::decay, "DECAY"),
      sustain (c, id::bass::sustain, "SUSTAIN"),
      release (c, id::bass::release, "RELEASE"),
      compThreshold (c, id::bass::compThreshold, "COMP"),
      duck (c, id::bass::duck, "DUCK"),
      lowGain (c, id::bass::lowGain, "LOW", true),
      lowFreq (c, id::bass::lowFreq, "FREQ"),
      lowShape (c, id::bass::lowShape, { "SHELF", "BELL" }, false),
      midGain (c, id::bass::midGain, "LoMID", true),
      midFreq (c, id::bass::midFreq, "FREQ"),
      hiMidGain (c, id::bass::hiMidGain, "HiMID", true),
      hiMidFreq (c, id::bass::hiMidFreq, "FREQ"),
      lfoShape (c, id::bass::lfoShape, "SHAPE"),
      lfoSync (c, id::bass::lfoSync, "SYNC"),
      lfoRate (c, id::bass::lfoRate, "LFO RATE"),
      lfoCutoff (c, id::bass::lfoCutoff, "TO CUTOFF", true),
      lfoPitch (c, id::bass::lfoPitch, "TO PITCH")
{
    c.bindings.insert (id::bass::velSens);   // no control since 1.8.0
    velocity.setTooltip (velocityTip);
    for (auto* k : std::initializer_list<kit::Component*> { &wave, &detune, &sub, &drive, &tune, &glide, &velocity, &vibrato, &filterType,
                                                           &cutoff, &resonance, &filterEnv, &filterDecay, &attack, &decay, &sustain, &release,
                                                           &compThreshold, &duck, &lowGain, &lowFreq, &lowShape, &midGain, &midFreq, &hiMidGain,
                                                           &hiMidFreq, &filterTypeCaption, &lfoShape, &lfoSync, &lfoRate, &lfoCutoff, &lfoPitch })
        addAndMakeVisible (*k);
    fillSampleMenu (sampleBox, c.engine.getLibrary().all(), noneItem);
    menuRevision = c.engine.getLibrary().getRevision();
    sampleBox.setTextWhenNothingSelected ("(none)");
    sampleBox.setTooltip ("The bass sample: pitched to every note from its root");
    sampleBox.onChange = [this] { chooseSample (context, SampleManager::bassSlot, sampleBox, menuRevision, onImportAudio); };
    addHidden (sampleBox);
    compThreshold.setTooltip ("Compressor threshold: lower = denser, fuller bass (make-up gain keeps the level); 0 dB = off");
    lowGain.setTooltip ("Low band: cut or boost; 0 dB = off. SHELF moves everything below FREQ (weight, rumble), "
                        "BELL only the area around it (a cut at 200-300 Hz clears mud)");
    lowFreq.setTooltip ("Low band frequency: the shelf's corner or the bell's centre");
    // 1.2.1 (the owner): frequency and cutoff knobs show their value as the caption (no value replacing it while they move)
    for (auto* k : { &lowFreq, &midFreq, &hiMidFreq, &cutoff })
        k->showValueAsCaption();
    midFreq.setTooltip ("Low mid band frequency (its centre)");
    hiMidFreq.setTooltip ("High mid band frequency (its centre)");
    cutoff.setTooltip ("Filter cutoff");
    midGain.setTooltip ("Low mid band: cut or boost around FREQ (about 1.5 octaves wide); 0 dB = off");
    hiMidGain.setTooltip ("High mid band: cut or boost around FREQ (about 1.5 octaves wide); 0 dB = off");
    duck.setTooltip ("Duck by the kick: every kick pulls the bass down (up to 20 dB at full amount), back within about 150 ms");
    if (c.engine.bassOnly)
    {
        duck.setTooltip ("Duck by the side chain: choose its source in your music app's Side Chain menu (Jung's track, a kick, a bus); "
                         "whenever it sounds the bass goes down, by up to 20 dB at full amount. The light: it is pulling now");
        duckKey = std::make_unique<ChoiceButtons> (c, id::jungbass::duckKey, std::vector<std::string> { "Kick", "All" }, false);
        duckKey->getButton (0).setTooltip ("Only the side chain's low end ducks the bass: the kick of a whole drum track");
        duckKey->getButton (1).setTooltip ("Everything in the side chain ducks the bass");
        addAndMakeVisible (*duckKey);
    }
    sampleStatus.setTextSize (12.0f);
    addHidden (sampleStatus);
    styleButton (zonesButton);
    zonesButton.setTooltip ("See the sample's zones: which take each note plays");
    zonesButton.onClick = [this] { if (onShowZones) onShowZones(); };
    addHidden (zonesButton);
    styleButton (suggestButton);
    suggestButton.setTooltip ("Jung listens to this bass in the preset's patterns and proposes LOW, LoMID, HiMID and CUTOFF "
                              "(against basses you approved); nothing changes until you press Apply");
    suggestButton.onClick = [this] { if (onSuggestEq) onSuggestEq(); };
    addAndMakeVisible (suggestButton);
    refresh();
}

void BassPanel::refresh()
{
    const bool wantSample = (int) std::lround (context.real (id::bass::mode)) == (int) VoiceMode::sample;
    if (wantSample != sampleMode || firstRefresh)
    {
        firstRefresh = false;
        sampleMode = wantSample;
        for (auto* k : std::initializer_list<kit::Component*> { &wave, &detune, &sub })
            k->setVisible (! sampleMode);
        for (auto* k : std::initializer_list<kit::Component*> { &sampleBox, &sampleStatus, &zonesButton })
            k->setVisible (sampleMode);
        repaint();
    }
    if (const bool lit = duckKey != nullptr && context.live.sideChain > 0.05f; lit != duckLit)
    {
        duckLit = lit;
        repaint();
    }
    if (sampleMode)
        showSampleIn (context, SampleManager::bassSlot, sampleBox, sampleStatus, zonesButton, menuRevision, true);
}

Box BassPanel::area (int section) const
{
    float x = 0.0f;
    for (int i = 0; i < section; ++i)
        x += widths[i] + gap;
    return { x, 0.0f, section < 6 ? widths[section] : getWidth() - x, getHeight() };
}

void BassPanel::paint (Painter& g)
{
    drawSectionTitle (g, area (0), sampleMode ? "BASS SOURCE  -  SAMPLE" : "BASS SOURCE  -  SYNTH", colours::bass);
    drawSectionTitle (g, area (1), "NOTE", colours::bass);
    drawSectionTitle (g, area (2), "FILTER", colours::bass);
    drawSectionTitle (g, area (3), "AMP", colours::bass);
    drawSectionTitle (g, area (4), "DYNAMICS", colours::bass);
    drawSectionTitle (g, area (5), "EQ", colours::bass);
    drawSectionTitle (g, area (6), "LFO", colours::bass);
    if (duckKey != nullptr)
    {
        const Box light { area (4).getRight() - 17.0f, row2 + kh - 13.0f, 9.0f, 9.0f };
        g.setColour (duckLit ? colours::bass : colours::black);
        g.fillRoundedRect (light, 4.5f);
        g.setColour (colours::panelEdge);
        g.drawRoundedRect (light.reduced (0.5f), 4.0f, 1.0f);
    }
}

void BassPanel::resized()
{
    const float step = kw + 2;
    {
        const float x = area (0).x + pad, kx = area (0).x + knobPad;
        place (wave, x, row1 + 6, 110, 43);
        place (sampleBox, x, row1 + 6, 180, 26);
        place (sampleStatus, x, row1 + 34, 180, 30);
        place (drive, kx, row2, kw, kh);
        place (detune, kx + step, row2, kw, kh);
        place (sub, kx + 2 * step, row2, kw, kh);
        place (zonesButton, x + 180 - 50, row2 + 11, 50, 26);
    }
    {
        const float x = area (1).x + pad;
        place (tune, x, row1, kw, kh);
        place (glide, x + step, row1, kw, kh);
        place (velocity, x, row2, kw, kh);
        place (vibrato, x + step, row2, kw, kh);
    }
    {
        const float x = area (2).x + pad;
        place (filterTypeCaption, x, row1, 40, 15);
        place (filterType, x + 2, row1 + 17, 36, row2 + kh - 16 - (row1 + 17));
        place (cutoff, x + 46, row1, kw, kh);
        place (resonance, x + 46 + step, row1, kw, kh);
        place (filterEnv, x + 46, row2, kw, kh);
        place (filterDecay, x + 46 + step, row2, kw, kh);
    }
    {
        const float x = area (3).x + pad;
        place (attack, x, row1, kw, kh);
        place (decay, x + step, row1, kw, kh);
        place (sustain, x, row2, kw, kh);
        place (release, x + step, row2, kw, kh);
    }
    {
        const float x = area (4).x + pad;
        place (compThreshold, x, row1, kw, kh);
        place (duck, x, row2, kw, kh);
        if (duckKey != nullptr)
            place (*duckKey, area (4).x + 4, row2 + kh + 4, area (4).w - 8, 20);
    }
    {
        const float x = area (5).x + knobPad;
        place (lowGain, x, row1, kw, kh);
        place (lowFreq, x, row2, kw, kh);
        place (lowShape, x - 2, row2 + kh + 4, kw + 4, 20);
        place (midGain, x + step, row1, kw, kh);
        place (midFreq, x + step, row2, kw, kh);
        place (hiMidGain, x + 2 * step, row1, kw, kh);
        place (hiMidFreq, x + 2 * step, row2, kw, kh);
        place (suggestButton, x + 2 * step + kw + 2 - 78, row2 + kh + 4, 78, 20);
    }
    {
        const float x = area (6).x + pad;
        place (lfoShape, x, row1 + 6, 90, 43);
        place (lfoSync, x + 96, row1 + 6, 90, 43);
        place (lfoRate, x, row2, kw, kh);
        place (lfoCutoff, x + step, row2, kw, kh);
        place (lfoPitch, x + 2 * step, row2, kw, kh);
    }
}
} // namespace jung::window
