#include "TransportBar.h"
#include "Core/Platform.h"
#include "Theme.h"
#include "Core/Text.h"
#include <algorithm>
#include <cmath>

namespace wuv
{
namespace
{
std::string upper (std::string s)
{
    std::transform (s.begin(), s.end(), s.begin(), [] (unsigned char c) { return (char) std::toupper (c); });
    return s;
}
// a text field gives up the keyboard (its editor is its child)
void unfocus (ui::TextField& f)
{
    for (auto* c : f.getChildren()) if (c->hasKeyboardFocus()) c->giveAwayKeyboardFocus();
}
// 1.0.23 (the owner): the captions in the right column's title style (LEVELS, SPECTRUM: bold); 1.0.25 (the owner): at the
// size of the meter boxes' "Peak" / "Short LUFS" (10.5 pt)
ui::Font labelFont() { return uiFont (10.5f, true); }
const char* const unitsCaption = "DISPLAY UNITS";   // (1.0.24, the owner; "UNITS" before)
template <typename T> bool contains (const std::vector<T>& v, const T& x) { return std::find (v.begin(), v.end(), x) != v.end(); }
}

TransportBar::TransportBar (ui::Commands& cm, AppState& s) : commands (cm), state (s)
{
    position.setFont (monoFont (13.0f));   // as the selection fields, in the playhead's amber
    position.setTextColour (colours::amber);
    position.setReadOnly (true);
    addAndMakeVisible (position);
    setupField (selStart, "Sel start", true);
    setupField (selEnd, "Sel end", true);
    setupField (selLength, "Length", true);
    viewWave = std::make_unique<IconButton> (Icon::viewWave, "Waveform (Opt-Cmd-1)");
    viewSpectro = std::make_unique<IconButton> (Icon::viewSpectro, "Spectrogram: frequency up, time across, level as colour (Opt-Cmd-2)");
    viewSplit = std::make_unique<IconButton> (Icon::viewSplit, "Waveform above, spectrogram below (Opt-Cmd-3)");
    for (auto [b, id] : { std::pair<IconButton*, int> { viewWave.get(), cmd::viewWaveform }, { viewSpectro.get(), cmd::viewSpectrogram },
                          { viewSplit.get(), cmd::viewSplit } })
    {
        addAndMakeVisible (*b);
        b->onClick = [this, id = id] { commands.invoke (id); };
    }
    for (auto* l : { &unitCaption, &positionCaption })
    {
        l->setFont (labelFont());
        l->setColour (colours::muted);
        addAndMakeVisible (*l);
    }
    addAndMakeVisible (unitToggle);
    unitToggle.setColours (colours::button);   // 1.1.0: a switch, dark (the action keys are cream)
    unitToggle.setTooltip ("Times as minutes:seconds or as sample numbers: click to switch");
    unitToggle.onClick = [this]
    {
        commands.invoke (state.unit == TimeUnit::time ? cmd::unitSamples : cmd::unitTime);
    };

    addAndMakeVisible (save);
    save.onClick = [this] { if (onSave) onSave(); };
    for (auto [c, caption] : { std::pair<Choice*, const char*> { &preset, "Preset" }, { &format, "Format" }, { &rate, "Rate" }, { &detail, "Bits" } })
    {
        c->caption.setText (upper (caption));
        c->caption.setFont (labelFont());
        c->caption.setColour (colours::muted);
        addAndMakeVisible (c->caption);
        addAndMakeVisible (c->box);
    }
    {   // 1.0.7 (the owner): ready settings; "Custom" when the menus to the right were set by hand
        int id = 1;
        for (const auto& p : savePresets()) preset.box.addItem (p.name, id++);
        preset.box.addSeparator();
        preset.box.addItem ("Custom", customId);
        preset.box.setTooltip ("Ready Save settings; Wuv remembers your last choice for the next files");
        preset.box.onChange = [this] { presetChosen(); };
    }
    int formatId = 1;   // id = FileKind + 1
    for (const char* f : { "WAV", "AIFF", "FLAC", "MP3", "AAC" }) format.box.addItem (f, formatId++);
    format.box.setTooltip ("The format Save writes");
    rate.box.setTooltip ("Sample rate: another rate than the file's saves a resampled copy (this tab keeps its audio)");
    format.box.onChange = [this] { choiceChanged(); };
    rate.box.onChange = [this] { choiceChanged(); };
    detail.box.onChange = [this] { choiceChanged(); };
    showSaveChoice();
}

// MP3 / AAC bitrates; for MP3 the last item is variable bitrate (VBR, best quality)
static const int bitrates[] = { 128, 192, 256, 320 };

namespace
{
AudioTraits traitsOf (const AudioDocument& d) { return { d.sampleRate(), d.bitsPerSample, d.floatingPoint }; }
}

void TransportBar::presetChosen()
{
    if (view == nullptr) return;
    const int id = preset.box.getSelectedId();
    if (id <= 0 || id > (int) savePresets().size()) { showSaveChoice(); return; }   // (Custom: set the menus to the right)
    applySavePreset (savePresets()[(size_t) id - 1], view->saveChoice(), traitsOf (view->document()));
    showSaveChoice();
    remember();
}

void TransportBar::remember()
{
    if (view != nullptr && state.saveChoiceChosen) state.saveChoiceChosen (view->saveChoice(), view->document());
}

void TransportBar::fillDetail()
{
    detail.box.clear();
    if (view == nullptr) return;
    const auto& o = view->saveChoice();
    if (o.kind == FileKind::mp3 || o.kind == FileKind::aac)
    {
        detail.caption.setText ("BITRATE");
        for (int i = 0; i < 4; ++i) detail.box.addItem (std::to_string (bitrates[i]) + " kbps", bitrates[i]);
        if (o.kind == FileKind::mp3) detail.box.addItem ("VBR (best)", 1);
        const int kbps = o.kind == FileKind::aac ? o.aacBitrate : o.mp3Bitrate;
        detail.box.setSelectedId (o.kind == FileKind::mp3 && o.mp3Vbr ? 1 : kbps);
        if (detail.box.getSelectedId() == 0) detail.box.setSelectedId (256);
    }
    else
    {
        detail.caption.setText ("BITS");
        detail.box.addItem ("16-bit", 16);
        detail.box.addItem ("24-bit", 24);
        if (o.kind != FileKind::flac) detail.box.addItem (o.kind == FileKind::wav ? "32-bit float" : "32-bit", 32);
        detail.box.setSelectedId (o.bitsPerSample);
        if (detail.box.getSelectedId() == 0) detail.box.setSelectedId (24);
    }
}

void TransportBar::showSaveChoice()
{
    const bool on = view != nullptr;
    for (ui::Component* c : { (ui::Component*) &save, (ui::Component*) &preset.box, (ui::Component*) &format.box, (ui::Component*) &rate.box, (ui::Component*) &detail.box })
        c->setEnabled (on);
    rate.box.clear();
    if (! on) { preset.box.setSelectedId (0); format.box.setSelectedId (0); detail.box.clear(); return; }
    auto& o = view->saveChoice();
    format.box.setSelectedId ((int) o.kind + 1);
    const double own = view->document().sampleRate();
    auto rates = sampleRatesFor (o.kind);
    if (o.kind != FileKind::mp3 && o.kind != FileKind::aac && ! contains (rates, own)) rates.push_back (own);
    std::sort (rates.begin(), rates.end());
    if (! contains (rates, o.sampleRate)) o.sampleRate = contains (rates, own) ? own : (std::lround (own) % 11025 == 0 ? 44100.0 : 48000.0);
    for (auto r : rates)
    {
        auto text = text::fixed (r / 1000.0, std::fmod (r, 1000.0) == 0 ? 0 : 1) + " kHz";
        rate.box.addItem (text, (int) std::lround (r));
    }
    rate.box.setSelectedId ((int) std::lround (o.sampleRate));
    fillDetail();
    {   // which preset this is (or Custom)
        const auto name = matchingSavePreset (o, traitsOf (view->document()));
        int id = customId;
        for (size_t i = 0; i < savePresets().size(); ++i) if (savePresets()[i].name == name) id = (int) i + 1;
        preset.box.setSelectedId (id);
        preset.box.setTooltip (id == customId ? std::string ("Custom: the format, rate and bits to the right, as you set them")
                                              : savePresets()[(size_t) id - 1].about + ". Wuv remembers your last choice for the next files");
    }
    const auto& d = view->document();
    const bool inPlace = ! d.file.empty() && o.kind == kindForName (d.formatName) && std::abs (o.sampleRate - own) < 0.5
                         && (o.kind == FileKind::wav || o.kind == FileKind::aiff || o.kind == FileKind::flac);
    save.setTooltip (inPlace ? "Save " + d.file.filename().string() + " as " + format.box.getText() + ", " + detail.box.getText()
                             : "Save as a new " + format.box.getText() + " file (asks where)");
}

void TransportBar::choiceChanged()
{
    if (view == nullptr) return;
    auto& o = view->saveChoice();
    const auto kind = (FileKind) std::max (0, format.box.getSelectedId() - 1);
    if (kind != o.kind)
    {
        o.kind = kind;
        if (kind == FileKind::flac) o.bitsPerSample = std::min (24, o.bitsPerSample);
        showSaveChoice();   // its own rates and settings
        remember();
        return;
    }
    o.sampleRate = rate.box.getSelectedId();
    const int id = detail.box.getSelectedId();
    if (kind == FileKind::mp3) { o.mp3Vbr = id == 1; if (id > 1) o.mp3Bitrate = id; }
    else if (kind == FileKind::aac) { if (id > 1) o.aacBitrate = id; }
    else if (id > 0) o.bitsPerSample = id;
    showSaveChoice();
    remember();
}

void TransportBar::setupField (Field& f, const std::string& caption, bool editable)
{
    f.caption.setText (upper (caption));
    f.caption.setFont (labelFont());
    f.caption.setColour (colours::muted);
    addAndMakeVisible (f.caption);
    f.editor.setFont (monoFont (13.0f));
    f.editor.setReadOnly (! editable);
    f.editor.onReturnKey = [this, &f] { commit (f); unfocus (f.editor); };
    f.editor.onEscapeKey = [this, &f] { unfocus (f.editor); refresh(); };
    f.editor.onFocusLost = [this] { refresh(); };
    addAndMakeVisible (f.editor);
}

void TransportBar::commit (Field& f)
{
    if (view == nullptr) return;
    auto& doc = view->document();
    const auto value = parseTime (f.editor.getText(), doc.sampleRate(), state.unit);
    if (value < 0) { platform::playAlertSound(); return; }   // the system's alert sound
    auto s = doc.selection;
    if (&f == &selStart) { s.start = value; if (s.end < s.start) s.end = s.start; }
    else if (&f == &selEnd) { s.end = value; if (s.end < s.start) s.start = s.end; }
    else if (&f == &selLength) s.end = s.start + value;
    doc.setSelection (s);
    view->ensureVisible (doc.selection.start);
}

void TransportBar::refresh()
{
    // as wide as the DISPLAY UNITS caption (1.0.23 / 1.0.24, the owner); the word shrinks to fit if it must, down to 8 pt
    const std::string unitText = state.unit == TimeUnit::samples ? "Samples" : "Time";
    if (unitToggle.getButtonText() != unitText)
    {
        unitToggle.setButtonText (unitText);
        const float room = unitToggle.getWidth() - 10;   // (the button draws its text 4 pt in from each side)
        float size = 11.5f;
        while (size > 8.0f && ui::textWidth (unitText, uiFont (size, true)) > room) size -= 0.5f;
        unitToggle.setFont (uiFont (size, true));
        unitToggle.setTooltip (std::string ("Times shown as ") + (state.unit == TimeUnit::samples ? "sample numbers" : "minutes:seconds")
                               + ": click to switch to " + (state.unit == TimeUnit::samples ? "minutes:seconds" : "sample numbers"));
    }
    for (auto [b, id] : { std::pair<IconButton*, int> { viewWave.get(), cmd::viewWaveform }, { viewSpectro.get(), cmd::viewSpectrogram },
                          { viewSplit.get(), cmd::viewSplit } })
        b->setToggleState (commands.info (id).ticked);
    if (view == nullptr)
    {
        position.setText ({});   // (1.0.23: empty, no placeholder dashes)
        for (auto* f : { &selStart, &selEnd, &selLength }) f->editor.setText ({});
        return;
    }
    auto& doc = view->document();
    const double rate = doc.sampleRate();
    position.setText (formatTime (view->playhead(), rate, state.unit));
    const auto& sel = doc.selection;
    auto set = [&] (Field& f, const std::string& t) { if (! f.editor.hasFocus()) f.editor.setText (t); };
    set (selStart, formatTime (sel.start, rate, state.unit));
    set (selEnd, formatTime (sel.end, rate, state.unit));
    set (selLength, formatTime (sel.length(), rate, state.unit));
}

void TransportBar::paint (ui::Painter& g)
{
    g.fillAll (colours::panel);
    g.setColour (colours::line);
    g.drawHorizontalLine (0, 0.0f, getWidth());
}

void TransportBar::resized()
{
    // every item: a 14 px caption over a 26 px box, so captions and values share two lines across the bar.
    // 0.20.0 (the owner): left, close together: the clock, units, selection, then the view switch; right: Save and its format
    auto r = getLocalBox().withTrimmedLeft (14).withTrimmedRight (layout::rightMargin);   // (1.0.20: the shared right edge)
    r = r.withSizeKeepingCentre (r.getWidth(), 40);
    const float fieldW = 90;
    {
        // 1.0.23 (the owner): a framed field like the selection's
        auto col = r.removeFromLeft (fieldW);
        positionCaption.setBounds (col.removeFromTop (14));
        position.setBounds (col.removeFromTop (26));
    }
    r.removeFromLeft (12);
    {
        // 1.0.23 (the owner): exactly as wide as its caption (DISPLAY UNITS since 1.0.24), on the same left edge
        const float w = std::ceil (ui::textWidth (unitsCaption, labelFont()));
        auto col = r.removeFromLeft (w);
        unitCaption.setBounds (col.removeFromTop (14).withWidth (w + 4));
        unitToggle.setBounds (col.removeFromTop (26));
        unitToggle.setButtonText ({});   // (refresh fits the word to the new width)
        refresh();
    }
    r.removeFromLeft (16);   // (1.0.24: the longer caption needs air before SEL START)
    {
        // (1.0.7: the preset menu; on a narrow window a selection field gives way - narrower menus would cut their text)
        const float wPreset = 128, wFormat = 74, wRate = 84, wDetail = 100, wSave = 58;
        auto group = r.removeFromRight (wPreset + wFormat + wRate + wDetail + wSave + 24);
        r.removeFromRight (14);
        auto put = [&] (Choice& c, float w)
        {
            auto col = group.removeFromLeft (w);
            c.caption.setBounds (col.removeFromTop (14));
            c.box.setBounds (col.removeFromTop (26));
            group.removeFromLeft (6);
        };
        put (preset, wPreset);   // (1.0.7)
        put (format, wFormat);
        put (rate, wRate);
        put (detail, wDetail);
        save.setBounds (group.removeFromLeft (wSave).withTrimmedTop (14).withHeight (26));
    }
    const float viewW = 3 * 32 + 2 * 2;
    for (auto* f : { &selStart, &selEnd, &selLength })
    {
        // a very narrow window: the view switch keeps its place, a field gives way
        if (r.getWidth() < fieldW + 18 + viewW) { f->caption.setVisible (false); f->editor.setVisible (false); continue; }
        f->caption.setVisible (true); f->editor.setVisible (true);
        auto col = r.removeFromLeft (fieldW);
        f->caption.setBounds (col.removeFromTop (14));
        f->editor.setBounds (col.removeFromTop (26));
        r.removeFromLeft (10);
    }
    r.removeFromLeft (8);
    auto line = r.withTrimmedTop (14).withHeight (26);
    for (auto* b : { viewWave.get(), viewSpectro.get(), viewSplit.get() })
    {
        b->setBounds (line.removeFromLeft (32));
        line.removeFromLeft (2);
    }
}
} // namespace wuv
