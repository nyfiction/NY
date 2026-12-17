#include "EffectDialog.h"
#include "PluginView.h"
#include <map>
#include "Kit/Window.h"
#include "Core/AudioUnits.h"
#include "Core/Text.h"
#include "Core/Breaths.h"
#include <MakeASound/Hosting/HostedPlugin.h>
#include "Theme.h"
#include <cmath>
#include <locale>
#include <sstream>

namespace wuv
{
namespace
{
constexpr int rowHeight = 34, curveHeight = 170, footerHeight = 58, width = 600, noteHeight = 26, presetHeight = 46;
// 1.1.0 (the owner): knobs. A cell = its name, the knob, its value; columns sit side by side, wrapping to more lines
constexpr float knobW = 96, knobH = 120, knobLabelH = 18, columnGap = 18, lineGap = 10;

// The knobs' order where the effect's own order isn't the clearest: columns of settings that belong together (a
// band's frequency over its gain over its Q; a compressor's threshold and ratio, then its timing, then its makeup).
// Names not listed here follow in the effect's own order, each in a column of its own; any effect not listed: one
// column per setting, in the effect's order (already sound-shaping first, levels last).
const std::map<std::string, std::vector<std::vector<std::string>>>& knobLayout()
{
    static const std::map<std::string, std::vector<std::vector<std::string>>> table {
        { "Parametric EQ", { { "Low shelf", "Low gain" }, { "Mid 1", "Mid 1 gain", "Mid 1 Q" }, { "Mid 2", "Mid 2 gain", "Mid 2 Q" },
                             { "High shelf", "High gain" }, { "Output" } } },
        { "Voice Tone", { { "Low shelf", "Low gain" }, { "Mid 1", "Mid 1 gain", "Mid 1 Q" }, { "Mid 2", "Mid 2 gain", "Mid 2 Q" },
                          { "High shelf", "High gain" }, { "Output" } } },   // (1.2.0: the same bands as the EQ)
        { "Voice Presence", { { "Low shelf", "Low gain" }, { "Mid 1", "Mid 1 gain", "Mid 1 Q" }, { "Mid 2", "Mid 2 gain", "Mid 2 Q" },
                              { "High shelf", "High gain" }, { "Output" } } },   // (1.2.3)
        { "Compressor", { { "Threshold", "Ratio" }, { "Attack", "Release" }, { "Makeup" } } },
        { "Noise Gate", { { "Threshold", "Ratio" }, { "Attack", "Release" } } },
        { "Brickwall", { { "Gain", "Ceiling" }, { "Release", "Look-ahead" } } },
        { "Reverb", { { "Room size", "Damping" }, { "Width" }, { "Wet", "Dry" } } },
        { "Phaser", { { "Rate", "Depth" }, { "Centre", "Feedback" }, { "Mix" } } },
    };
    return table;
}

// A dialog's content and its window, kept alive together; close() hides the window and lets both go soon after
// (never from inside the callback that is running)
template <typename Content>
struct OpenDialog
{
    std::unique_ptr<Content> content;
    std::unique_ptr<ui::Window> window;   // (declared after the content: goes first)
    std::shared_ptr<OpenDialog> self;     // keeps it alive while it is open
    bool closing = false;

    static OpenDialog& open (std::unique_ptr<Content> c, const std::string& title)
    {
        auto d = std::make_shared<OpenDialog>();
        d->content = std::move (c);
        ui::WindowSpec spec;
        spec.title = title;
        spec.width = d->content->getWidth();
        spec.height = d->content->getHeight();
        spec.modal = true;
        spec.background = colours::window;
        d->window = std::make_unique<ui::Window> (*d->content, spec);
        d->self = d;
        return *d;
    }
    void show()
    {
        window->centre();
        window->setVisible (true);
    }
    void close()
    {
        if (closing) return;
        closing = true;
        window->setVisible (false);
        ui::callAsync ([keep = self] () mutable { keep.reset(); });
        self.reset();
    }
};

// A number typed into a slider's text ("12.5 dB" reads 12.5); text that isn't one leaves the value as it was
double readNumber (const std::string& t, double otherwise)
{
    std::istringstream in (t);
    in.imbue (std::locale::classic());
    double v = 0;
    return (in >> v) ? v : otherwise;
}

// ------------------------------------------------------------------------------------------ asking for a name
class NamePanel : public ui::Component
{
public:
    NamePanel (const std::string& title, const std::string& message, const std::string& initial)
        : heading (title), text (message), nameLabel ("Name"), field (initial)
    {
        heading.setFont (uiFont (15.0f, true));
        heading.setColour (colours::text);
        text.setFont (uiFont (13.0f));
        text.setColour (colours::textSoft);
        text.setWrapping (true);
        text.setJustification (ui::Align::topLeft);
        nameLabel.setFont (uiFont (12.0f));
        nameLabel.setColour (colours::muted);

        save.onClick = [this] { finish (true); };
        cancel.onClick = [this] { finish (false); };
        field.onReturnKey = [this] { finish (true); };
        field.onEscapeKey = [this] { finish (false); };
        for (auto* c : std::initializer_list<ui::Component*> { &heading, &text, &nameLabel, &field, &save, &cancel })
            addAndMakeVisible (*c);
        setSize (440, 200);
    }
    std::function<void (bool ok, std::string name)> onDone;
    void focusField() { field.focus(); field.selectAll(); }
    void finish (bool ok)
    {
        if (onDone) onDone (ok, text::trim (field.getText()));
    }
    void resized() override
    {
        auto r = getLocalBox().reduced (20, 16);
        heading.setBounds (r.removeFromTop (22));
        r.removeFromTop (6);
        text.setBounds (r.removeFromTop (36));
        r.removeFromTop (8);
        nameLabel.setBounds (r.removeFromTop (18));
        field.setBounds (r.removeFromTop (28));
        auto buttons = r.removeFromBottom (30);
        save.setBounds (buttons.removeFromRight (90));
        buttons.removeFromRight (8);
        cancel.setBounds (buttons.removeFromRight (84));
    }
private:
    ui::Label heading, text, nameLabel;
    ui::TextField field;
    ui::TextButton save { "Save" }, cancel { "Cancel" };
};
} // namespace

void EffectDialog::askName (const std::string& title, const std::string& message, const std::string& initial,
                            std::function<void (std::string)> onSave)
{
    auto& d = OpenDialog<NamePanel>::open (std::make_unique<NamePanel> (title, message, initial), title);
    auto* dialog = &d;
    d.content->onDone = [dialog, onSave] (bool ok, std::string name)
    {
        if (dialog->closing) return;
        dialog->close();
        if (ok && ! name.empty() && onSave) onSave (name);
    };
    d.window->onClose = [dialog] { dialog->content->finish (false); };
    d.window->onUnhandledKey = [dialog] (const ui::Key& k)
    {
        if (k.key == ui::Key::escape) { dialog->content->finish (false); return true; }
        if (k.key == ui::Key::returnKey) { dialog->content->finish (true); return true; }
        return false;
    };
    d.show();
    d.content->focusField();
}

// ------------------------------------------------------------------------------------------ the effect's window
EffectDialog::EffectDialog (std::shared_ptr<Effect> fx, AudioDocument& d, Player& p, bool tailDefault, UserPresets* up)
    : effect (std::move (fx)), doc (d), player (p), userPresets (up)
{
    presetLabel.setFont (uiFont (13.0f));
    presetLabel.setColour (colours::textSoft);
    presetBox.setTextWhenNothingSelected ("Your settings");
    presetBox.onChange = [this] { presetChosen(); };
    savePreset.setTooltip ("Keep the current settings as a preset of your own");
    deletePreset.setTooltip ("Delete this preset of yours");
    savePreset.onClick = [this] { askPresetName(); };
    deletePreset.onClick = [this]
    {
        const int i = presetBox.getSelectedId() - 2000;
        if (userPresets == nullptr || i < 0 || i >= (int) shownUser.size()) return;
        userPresets->remove (effect->name(), shownUser[(size_t) i].name);
        fillPresets();
    };
    for (auto* c : std::initializer_list<ui::Component*> { &presetLabel, &presetBox, &savePreset, &deletePreset }) addAndMakeVisible (*c);
    savePreset.setVisible (userPresets != nullptr);
    deletePreset.setVisible (userPresets != nullptr);
    fillPresets();
    hasCurve = effect->magnitudeAt (1000.0, 48000.0) >= 0.0;
    const auto& specs = effect->params();
    for (size_t i = 0; i < specs.size(); ++i)
    {
        const auto& s = specs[i];
        auto row = std::make_unique<Row>();
        row->label.setText (s.name);
        row->label.setFont (uiFont (13.0f));
        row->label.setColour (colours::textSoft);
        addAndMakeVisible (row->label);
        const int index = (int) i;
        if (! s.choices.empty())
        {
            row->box = std::make_unique<ui::ComboBox>();
            for (size_t k = 0; k < s.choices.size(); ++k) row->box->addItem (s.choices[k], (int) k + 1);
            row->box->setSelectedId ((int) effect->get (index) + 1, false);
            row->box->onChange = [this, index, b = row->box.get()]
            {
                effect->set (index, (float) (b->getSelectedId() - 1));
                presetBox.setSelectedId (0, false);   // now it's the user's own settings
                deletePreset.setEnabled (false);
            };
            addAndMakeVisible (*row->box);
        }
        else
        {
            row->slider = std::make_unique<ui::Slider>();
            auto* sl = row->slider.get();
            const double step = s.decimals == 0 ? 1.0 : std::pow (10.0, -s.decimals);
            sl->setRange (s.min, s.max, step);
            if (s.skewCentre > s.min && s.skewCentre < s.max) sl->setSkewFromMidPoint (s.skewCentre);
            const auto suffix = s.unit.empty() ? std::string() : (text::startsWith (s.unit, ":") ? s.unit : " " + s.unit);
            sl->textFromValue = [decimals = s.decimals, suffix] (double v) { return text::fixed (v, decimals) + suffix; };
            sl->valueFromText = [sl] (const std::string& t) { return readNumber (t, sl->getValue()); };
            sl->setTextBoxWidth (90);
            sl->setDefault (s.def);   // a double-click goes back to it
            sl->setValue (effect->get (index), false);
            sl->onValueChange = [this, index, sl]
            {
                effect->set (index, (float) sl->getValue());
                presetBox.setSelectedId (0, false);
                deletePreset.setEnabled (false);
            };
            addAndMakeVisible (*sl);
        }
        if (row->slider)
        {
            row->slider->setKnobStyle (true);
            row->label.setJustification (ui::Align::centred);
            row->label.setFont (uiFont (12.0f));
        }
        rows.push_back (std::move (row));
    }
    {   // the knobs' columns: the table's groups first, then every other knob in a column of its own
        std::vector<bool> placed (rows.size(), false);
        auto indexOf = [&] (const std::string& name) {
            for (size_t i = 0; i < specs.size(); ++i) if (specs[i].name == name && rows[i]->slider && ! placed[i]) return (int) i;
            return -1;
        };
        if (auto it = knobLayout().find (effect->name()); it != knobLayout().end())
            for (const auto& group : it->second)
            {
                std::vector<int> column;
                for (const auto& name : group)
                    if (const int i = indexOf (name); i >= 0) { column.push_back (i); placed[(size_t) i] = true; }
                if (! column.empty()) knobColumns.push_back (column);
            }
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i]->slider && ! placed[i]) knobColumns.push_back ({ (int) i });
    }
    preview.setClickingTogglesState (true);
    bypass.setClickingTogglesState (true);
    preview.setTooltip ("Play the selection in a loop through the effect (Space)");
    bypass.setTooltip ("Hear the selection without the effect, to compare");
    preview.onClick = [this] { if (preview.getToggleState()) startPreview(); else stopPreview(); };
    bypass.onClick = [this] { player.setPreviewBypass (bypass.getToggleState()); };
    reset.onClick = [this] { effect->resetParams(); syncFromEffect(); presetBox.setSelectedId (1, false); };
    cancel.onClick = [this] { if (onClose) onClose (false); };
    apply.onClick = [this] { if (onClose) onClose (true); };

    tail.setToggleState (tailDefault);
    tail.setVisible (effect->tailSeconds() > 0.0);   // only effects that ring on (echo, reverb...) offer it
    for (auto* c : std::initializer_list<ui::Component*> { &preview, &bypass, &reset, &cancel, &apply, &info })
        addAndMakeVisible (*c);
    addChildComponent (markThem);
    markThem.setVisible (effect->name() == "Breath Reduction");
    markThem.setTooltip ("Put a region on every breath and mouth noise it would treat (Breath 1, Mouth noise 1...): listen, delete any it shouldn't touch, then Apply");
    markThem.onClick = [this] { markBreaths(); };
    addChildComponent (tail);
    note.setText (effect->note());
    note.setFont (uiFont (12.5f));
    note.setColour (colours::accentLight);
    note.setJustification (ui::Align::left);
    addChildComponent (note);
    note.setVisible (! effect->note().empty());
    info.setFont (uiFont (12.0f));
    info.setColour (colours::muted);
    info.setText (std::string (doc.selection.hasRange() ? "Applies to the selection" : "Applies to the whole file")
                  + (doc.selection.allChannels (doc.numChannels()) ? "" : " (one channel)"));
    if (auto* plugin = hostedPluginOf (*effect))
    {
        editor = std::make_unique<PluginView> (*plugin);   // its own window, or a list of its settings
        addAndMakeVisible (*editor);
        editor->onSizeChanged = [this] { updateSize(); resized(); };   // the plug-in changed its window's size
        reset.setVisible (false);   // an Audio Unit's starting point is its first preset, in the menu
        fillPresets();
    }
    updateSize();
    startTimerHz (20);
}

std::string EffectDialog::pluginViewSummary() const
{
    auto* view = dynamic_cast<PluginView*> (editor.get());
    return view != nullptr ? view->describe() : std::string();
}

EffectDialog::~EffectDialog()
{
    stopPreview();
    if (editor != nullptr) editor->onSizeChanged = nullptr;
}

std::vector<std::vector<std::vector<int>>> EffectDialog::knobLines() const
{
    const float inner = std::max ((float) width, getWidth()) - 32;
    const int perLine = std::max (1, (int) ((inner + columnGap) / (knobW + columnGap)));
    std::vector<std::vector<std::vector<int>>> lines;
    for (const auto& column : knobColumns)
    {
        if (lines.empty() || (int) lines.back().size() >= perLine) lines.emplace_back();
        lines.back().push_back (column);
    }
    return lines;
}

float EffectDialog::knobsHeight() const
{
    float h = 0;
    for (const auto& line : knobLines())
    {
        size_t tallest = 0;
        for (const auto& column : line) tallest = std::max (tallest, column.size());
        h += (float) tallest * knobH + lineGap;
    }
    return h;
}

void EffectDialog::updateSize()
{
    const float w = editor != nullptr ? std::max ((float) width, editor->getWidth() + 32) : (float) width;
    int menus = 0;
    for (const auto& row : rows) if (row->box) ++menus;
    setSize (w, (float) (20 + presetHeight + (hasCurve ? curveHeight + 14 : 0) + menus * rowHeight) + knobsHeight()
                    + (menus > 0 && ! knobColumns.empty() ? 10.0f : 0.0f)
                    + (editor != nullptr ? editor->getHeight() + 14 : 0.0f) + 30 + (note.isVisible() ? noteHeight : 0) + footerHeight);
}

void EffectDialog::show (std::shared_ptr<Effect> fx, AudioDocument& d, Player& p, bool tailDefault, UserPresets* up,
                         std::function<void (std::shared_ptr<Effect>, bool)> onApply)
{
    auto& open = OpenDialog<EffectDialog>::open (std::make_unique<EffectDialog> (fx, d, p, tailDefault, up),
                                                 fx->displayName() + " - " + d.title());
    auto* o = &open;
    auto* dialog = open.content.get();
    dialog->onClose = [o, dialog, fx, onApply] (bool applyIt)
    {
        if (o->closing) return;
        const bool withTail = dialog->tailWanted();
        dialog->stopPreview();
        if (applyIt && onApply) onApply (fx, withTail);
        o->close();   // (the window and the dialog go right after this)
    };
    dialog->onSizeChanged = [o, dialog] { o->window->setContentSize (dialog->getWidth(), dialog->getHeight()); };
    open.window->onClose = [dialog] { if (dialog->onClose) dialog->onClose (false); };
    open.window->onUnhandledKey = [dialog] (const ui::Key& k)
    {
        if (k.key != ui::Key::escape) return false;   // Escape = Cancel
        if (dialog->onClose) dialog->onClose (false);
        return true;
    };
    open.show();
}

void EffectDialog::showForChainStep (std::shared_ptr<Effect> fx, AudioDocument& d, Player& p, UserPresets* up,
                                     std::function<void (bool, std::string)> onDone)
{
    auto& open = OpenDialog<EffectDialog>::open (std::make_unique<EffectDialog> (fx, d, p, false, up),
                                                 fx->displayName() + " (in the chain)");
    auto* o = &open;
    auto* dialog = open.content.get();
    dialog->setChainStepMode();
    std::vector<float> before;
    for (size_t i = 0; i < fx->params().size(); ++i) before.push_back (fx->get ((int) i));
    const auto stateBefore = fx->getState();   // an Audio Unit's settings
    dialog->onClose = [o, dialog, fx, before, stateBefore, onDone] (bool keep)
    {
        if (o->closing) return;
        if (! keep)
        {
            for (size_t i = 0; i < before.size(); ++i) fx->set ((int) i, before[i]);
            if (! stateBefore.empty()) fx->setState (stateBefore);
        }
        if (onDone) onDone (keep, keep ? dialog->currentPresetName() : std::string());
        o->close();
    };
    dialog->onSizeChanged = [o, dialog] { o->window->setContentSize (dialog->getWidth(), dialog->getHeight()); };
    open.window->onClose = [dialog] { if (dialog->onClose) dialog->onClose (false); };
    open.window->onUnhandledKey = [dialog] (const ui::Key& k)
    {
        if (k.key != ui::Key::escape) return false;
        if (dialog->onClose) dialog->onClose (false);
        return true;
    };
    open.show();
}

void EffectDialog::setChainStepMode()
{
    preview.setVisible (false);
    bypass.setVisible (false);
    tail.setVisible (false);
    apply.setButtonText ("Done");
    info.setText ("Part of the chain: its preview hears your changes");
}

std::string EffectDialog::currentPresetName() const
{
    return presetBox.getSelectedId() > 1 ? presetBox.getText() : std::string();
}

void EffectDialog::fillPresets (const std::string& select)
{
    presetBox.clear();
    auto* plugin = hostedPluginOf (*effect);
    if (plugin == nullptr) presetBox.addItem ("Default settings", 1);
    if (plugin != nullptr && plugin->numPrograms() > 1)   // the Audio Unit's own presets
    {
        presetBox.addSectionHeading ("The plug-in's presets");
        for (int i = 0; i < std::min (plugin->numPrograms(), 500); ++i)
        {
            const auto n = plugin->programName (i);
            presetBox.addItem (! n.empty() ? n : "Preset " + std::to_string (i + 1), 3000 + i);
        }
    }
    const auto& factory = factoryPresets (effect->name());
    std::string group;
    for (size_t i = 0; i < factory.size(); ++i)
    {
        if (factory[i].group != group) { group = factory[i].group; presetBox.addSectionHeading (group); }
        presetBox.addItem (factory[i].name, 1000 + (int) i);
    }
    shownUser = userPresets != nullptr ? userPresets->forEffect (effect->name()) : std::vector<Preset> {};
    if (! shownUser.empty())
    {
        presetBox.addSectionHeading ("Yours");
        for (size_t i = 0; i < shownUser.size(); ++i) presetBox.addItem (shownUser[i].name, 2000 + (int) i);
    }
    bool atDefaults = true;
    for (size_t i = 0; i < effect->params().size(); ++i)
        atDefaults = atDefaults && std::abs (effect->get ((int) i) - effect->params()[i].def) < 1.0e-6f;
    presetBox.setSelectedId (atDefaults && plugin == nullptr ? 1 : 0, false);
    for (size_t i = 0; i < shownUser.size(); ++i)
        if (! select.empty() && shownUser[i].name == select) presetBox.setSelectedId (2000 + (int) i, false);
    deletePreset.setEnabled (presetBox.getSelectedId() >= 2000);
}

void EffectDialog::presetChosen()
{
    const int id = presetBox.getSelectedId();
    const auto& factory = factoryPresets (effect->name());
    if (id == 1) effect->resetParams();
    else if (id >= 3000)
    {
        if (auto* plugin = hostedPluginOf (*effect)) plugin->setCurrentProgram (id - 3000);
    }
    else if (id >= 2000 && id - 2000 < (int) shownUser.size()) applyPreset (*effect, shownUser[(size_t) (id - 2000)]);
    else if (id >= 1000 && id - 1000 < (int) factory.size()) applyPreset (*effect, factory[(size_t) (id - 1000)]);
    else return;
    deletePreset.setEnabled (id >= 2000);
    syncFromEffect();
}

bool EffectDialog::choosePreset (const std::string& name)
{
    for (int i = 0; i < presetBox.getNumItems(); ++i)
        if (presetBox.getItemText (i) == name)
        {
            presetBox.setSelectedId (presetBox.getItemId (i), true);
            return true;
        }
    return false;
}

void EffectDialog::askPresetName()
{
    if (userPresets == nullptr) return;
    const auto current = presetBox.getSelectedId() >= 2000 ? presetBox.getText() : std::string();
    askName ("Save Preset", "A name for these " + effect->name() + " settings. "
             "Using a name you already have replaces that preset.", current,
             [this, alive = lifetime.handle()] (std::string name)
             {
                 if (alive.expired()) return;
                 userPresets->save (effect->name(), presetFromEffect (*effect, name));
                 fillPresets (name);
             });
}

void EffectDialog::syncFromEffect()
{
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (rows[i]->slider) rows[i]->slider->setValue (effect->get ((int) i), false);
        if (rows[i]->box) rows[i]->box->setSelectedId ((int) effect->get ((int) i) + 1, false);
    }
    repaint();
}

void EffectDialog::startPreview()
{
    player.setDocument (&doc);
    player.setPreviewBypass (bypass.getToggleState());
    player.setPreviewEffect (effect);
    const auto r = doc.rangeOrAll();
    player.play (r.start, r.end, true);
    ownsPreview = true;
}

void EffectDialog::stopPreview()
{
    preview.setToggleState (false);
    if (! ownsPreview) return;   // someone else's preview (a chain's): leave it playing
    ownsPreview = false;
    player.stop();
    player.setPreviewEffect (nullptr);
    player.setPreviewBypass (false);
    preview.setToggleState (false);
}

void EffectDialog::timerCallback()
{
    if (preview.getToggleState() && ! player.isPlaying())   // stopped elsewhere
        preview.setToggleState (false);
    if (hasCurve) repaint();   // (the curve follows the settings)
}

void EffectDialog::paint (ui::Painter& g)
{
    ui::paintChassis (g, getLocalBox(), footerHeight - 1.0f);   // 1.1.0: the owner's window frame
    if (hasCurve)
    {
        const auto r = curveArea;
        g.setColour (colours::lane);
        g.fillRoundedRect (r, 8.0f);
        g.setColour (colours::line);
        g.drawRoundedRect (r.reduced (0.5f), 8.0f, 1.0f);
        const double lo = 20.0, hi = 20000.0, range = 24.0;
        const double rate = std::max (44100.0, doc.sampleRate());
        auto xOf = [&] (double f) { return r.getX() + r.getWidth() * (float) (std::log (f / lo) / std::log (hi / lo)); };
        auto yOf = [&] (double db) { return r.getCentreY() - (float) (db / range) * (r.getHeight() * 0.5f - 8.0f); };
        g.setFont (monoFont (10.0f));
        for (double db : { 18.0, 12.0, 6.0, 0.0, -6.0, -12.0, -18.0 })
        {
            g.setColour (db == 0.0 ? ui::argb (0xff2c3037) : colours::grid);
            g.drawHorizontalLine ((float) (int) yOf (db), r.getX() + 1, r.getRight() - 1);
            g.setColour (ui::argb (0xff7a818b));
            g.drawText ((db > 0 ? "+" : "") + std::to_string ((int) db), ui::Box (r.getX() + 4, yOf (db) - 6, 30, 12), ui::Align::left);
        }
        for (auto [f, t] : { std::pair { 50.0, "50" }, std::pair { 100.0, "100" }, std::pair { 200.0, "200" }, std::pair { 500.0, "500" },
                             std::pair { 1000.0, "1k" }, std::pair { 2000.0, "2k" }, std::pair { 5000.0, "5k" }, std::pair { 10000.0, "10k" } })
        {
            g.setColour (colours::grid);
            g.drawVerticalLine ((float) (int) xOf (f), r.getY() + 1, r.getBottom() - 16);
            g.setColour (ui::argb (0xff7a818b));
            g.drawText (t, ui::Box (xOf (f) - 20, r.getBottom() - 15, 40, 12), ui::Align::centred);
        }
        ui::PathBuilder curve;
        for (int i = 0; i <= 300; ++i)
        {
            const double f = lo * std::pow (hi / lo, i / 300.0);
            const double m = f < rate * 0.5 ? effect->magnitudeAt (f, rate) : 1.0;
            const double db = std::clamp (20.0 * std::log10 (std::max (1.0e-6, m)), -range - 6.0, range + 6.0);
            const float x = xOf (f), y = yOf (db);
            if (i == 0) curve.moveTo ({ x, y }); else curve.lineTo ({ x, y });
        }
        g.save();
        g.clipTo (curveArea.reduced (1));
        g.setColour (colours::accentLight);
        g.strokePath (curve, 2.2f);
        g.restore();
    }
}

void EffectDialog::resized()
{
    auto r = getLocalBox().reduced (16, 0);
    r.removeFromTop (16);
    {
        auto line = r.removeFromTop (presetHeight).withTrimmedBottom (12);
        presetLabel.setBounds (line.removeFromLeft (130));
        deletePreset.setBounds (line.removeFromRight (74));
        line.removeFromRight (8);
        savePreset.setBounds (line.removeFromRight (74));
        line.removeFromRight (12);
        presetBox.setBounds (line);
    }
    if (hasCurve)
    {
        curveArea = r.removeFromTop (curveHeight);
        r.removeFromTop (14);
    }
    if (editor != nullptr)
    {
        editor->setTopLeftPosition (r.getX() + (float) (int) ((r.getWidth() - editor->getWidth()) / 2), r.getY());
        r.removeFromTop (editor->getHeight() + 14);
    }
    for (auto& row : rows)   // the menus first
        if (row->box)
        {
            auto line = r.removeFromTop (rowHeight).reduced (0, 4);
            row->label.setBounds (line.removeFromLeft (130));
            row->box->setBounds (line.removeFromLeft (220));
        }
    if (r.getY() > 0 && ! knobColumns.empty() && std::any_of (rows.begin(), rows.end(), [] (const auto& row) { return row->box != nullptr; }))
        r.removeFromTop (10);   // a little room between the menus and the knobs' names
    for (const auto& line : knobLines())   // then the knobs, each line of columns centred
    {
        const float lineW = (float) line.size() * knobW + (float) (line.size() - 1) * columnGap;
        float x = r.getX() + std::floor ((r.getWidth() - lineW) / 2);
        size_t tallest = 0;
        for (const auto& column : line)
        {
            float y = r.getY();
            for (int i : column)
            {
                rows[(size_t) i]->label.setBounds (x, y, knobW, knobLabelH);
                rows[(size_t) i]->slider->setBounds (x, y + knobLabelH, knobW, knobH - knobLabelH - 6);
                y += knobH;
            }
            tallest = std::max (tallest, column.size());
            x += knobW + columnGap;
        }
        r.removeFromTop ((float) tallest * knobH + lineGap);
    }
    if (note.isVisible()) note.setBounds (r.removeFromTop (noteHeight));
    auto lower = r.removeFromTop (30);
    if (tail.isVisible()) tail.setBounds (lower.removeFromLeft (300));
    info.setBounds (lower);
    auto footer = getLocalBox().removeFromBottom (footerHeight).reduced (16, 13);
    preview.setBounds (footer.removeFromLeft (96));
    footer.removeFromLeft (8);
    bypass.setBounds (footer.removeFromLeft (84));
    footer.removeFromLeft (8);
    reset.setBounds (footer.removeFromLeft (74));
    if (markThem.isVisible()) { footer.removeFromLeft (8); markThem.setBounds (footer.removeFromLeft (104)); }
    apply.setBounds (footer.removeFromRight (90));
    footer.removeFromRight (8);
    cancel.setBounds (footer.removeFromRight (84));
}
void EffectDialog::markBreaths()
{
    const auto range = doc.rangeOrAll();
    if (range.length() <= 0) return;
    const auto found = findBreaths (copyRange (doc.audio(), range.start, range.length()), doc.sampleRate(), breathOptionsOf (*effect));
    doc.setMarkers ("Mark Breaths", markersForBreaths (doc.markers(), found, range.start));
    info.setText (found.events.empty() ? std::string ("Nothing found to treat")
                  : found.markedText());
}
} // namespace wuv
