#include "ChainDialog.h"
#include "EffectDialog.h"
#include "Kit/Window.h"
#include "Theme.h"
#include "Dialogs.h"
#include "Notes.h"
#include "Core/AudioUnits.h"
#include "Core/RoomTone.h"
#include "Core/Text.h"
#include <cmath>
#include <locale>
#include <sstream>

namespace wuv
{
namespace
{
constexpr int width = 560, headerHeight = 54, rowHeight = 52, rowGap = 8, addHeight = 38, flowHeight = 96,
              tailHeight = 30, footerHeight = 58;

// The little on/off switch of a step (as in the mockup)
class Switch : public ui::Component
{
public:
    std::function<void()> onClick;
    void setToggleState (bool on) { if (state != on) { state = on; repaint(); } }
    bool getToggleState() const { return state; }
    void paint (ui::Painter& g) override
    {
        auto r = getLocalBox().withSizeKeepingCentre (30.0f, 18.0f);
        g.setColour (state ? colours::accent : ui::argb (0xff3a3f48));
        g.fillRoundedRect (r, 9.0f);
        const float x = state ? r.getRight() - 16.0f : r.getX() + 2.0f;
        g.setColour (over ? colours::white : ui::argb (0xfff1f3f5));
        g.fillEllipse ({ x, r.getY() + 2.0f, 14.0f, 14.0f });
    }
    void mouseEnter (const ui::Mouse&) override { over = true; repaint(); }
    void mouseExit (const ui::Mouse&) override { over = false; repaint(); }
    void mouseUp (const ui::Mouse& m) override
    {
        if (! getLocalBox().contains (m.position)) return;
        setToggleState (! state);   // (a click toggles it)
        if (onClick) onClick();
    }
private:
    bool state = false, over = false;
};


std::string numberText (float v)
{
    std::ostringstream s;
    s.imbue (std::locale::classic());
    s << v;
    return s.str();
}

// A dialog's content and its window, kept alive together; close() hides the window and lets both go soon after
// (never from inside the callback that is running)
struct OpenChain
{
    std::unique_ptr<ChainDialog> content;
    std::unique_ptr<ui::Window> window;   // (declared after the content: goes first)
    std::shared_ptr<OpenChain> self;
    bool closing = false;
    void close()
    {
        if (closing) return;
        closing = true;
        window->setVisible (false);
        ui::callAsync ([keep = self] () mutable { keep.reset(); });
        self.reset();
    }
};

// A pop-up menu or a native one, filled the same way (the Audio Units by maker)
template <typename Menu>
void addItem (Menu& m, const std::string& text, std::function<void()> action, bool enabled = true)
{
    if constexpr (std::is_same_v<Menu, ui::PopupMenu>) m.addItem (text, std::move (action), enabled);
    else m.addAction (text, std::move (action), enabled);
}

template <typename Menu>
Menu fillAudioUnitMenu (std::function<Menu()> make, std::function<void (const std::string&)> onPick)
{
    Menu m = make();
    const auto& cat = audioUnitCatalog();
    std::string maker;
    Menu sub = make();
    bool subHasItems = false;
    auto flush = [&]
    {
        if (! maker.empty() || subHasItems) m.addSubMenu (! maker.empty() ? maker : std::string ("(no maker)"), sub);
        sub = make();
        subHasItems = false;
    };
    for (const auto& p : cat.usable)
    {
        if (p.maker != maker) { flush(); maker = p.maker; }
        const auto name = "AU:" + p.identifier;
        addItem (sub, p.name, [onPick, name] { onPick (name); });
        subHasItems = true;
    }
    flush();
    if (cat.usable.empty()) addItem (m, "No Audio Unit effects found", [] {}, false);
    if (! cat.skipped.empty())
    {
        m.addSeparator();
        std::string text;
        for (const auto& [p, rule] : cat.skipped)
            text << p.maker << " " << p.name << ": " << rule.reason << "\n";
        text << "\nThe skip table is built into Wuv; your own additions go in\n" << userSkipListFile().string();
        addItem (m, "Skipped by the skip table (" + std::to_string ((int) cat.skipped.size()) + ")...", [text]
        {
            dialogs::showMessage ("Audio Units Wuv skips", text);
        });
    }
    addItem (m, "Look for Audio Units again", [] { reloadPluginSkipList(); audioUnitCatalog (true); });
    return m;
}
} // namespace

// ------------------------------------------------------------------------------------------------ one step
class ChainDialog::StepRow : public ui::Component
{
public:
    explicit StepRow (ChainDialog& o) : owner (o)
    {
        for (auto* c : std::initializer_list<ui::Component*> { &onSwitch, &number, &name, &sub, &edit, &remove }) addAndMakeVisible (*c);
        addChildComponent (analyse);
        analyse.setTooltip ("Analyse the selection now: find the room tone and set the High-pass and Parametric EQ after this step");
        analyse.setColours (colours::accent.withAlpha (0.25f));
        analyse.onClick = [this] { owner.analyseStep (index); };
        number.setFont (monoFont (12.0f));
        number.setColour (ui::argb (0xff8d949e));
        name.setFont (uiFont (13.5f, true));
        name.setColour (colours::text);
        sub.setFont (uiFont (11.5f));
        sub.setColour (ui::argb (0xff8d949e));
        remove.setButtonText ("\xc3\x97");
        remove.setColours (colours::transparent, std::nullopt, ui::argb (0xff8d949e));
        onSwitch.onClick = [this] { owner.chain->setOn (index, onSwitch.getToggleState()); owner.edited(); repaint(); };
        edit.onClick = [this] { owner.editStep (index); };
        // (removing the step removes a row - maybe this one - so it happens after the click)
        remove.onClick = [this]
        {
            auto& o = owner;
            const int i = index;
            ui::callAsync (ui::ifAlive (o.lifetime, [&o, i] { o.chain->remove (i); o.edited(); o.refreshRows(); }));
        };
    }
    void setStep (int i, const EffectChain::Step& s)
    {
        index = i;
        on = s.on;
        number.setText (std::to_string (i + 1));
        name.setText (s.effect->displayName());
        const bool au = isAudioUnitEffect (*s.effect);
        std::string subtitle = ! s.preset.empty() ? s.preset : std::string (au ? "Audio Unit" : "Built-in");
        if (au && ! s.preset.empty()) subtitle = "Audio Unit - " + s.preset;
        if (s.effect->name() == "Normalize")   // its target says more than a preset name
        {
            const int type = (int) s.effect->get (0);
            subtitle = (type == 0 ? "Loudness to " : type == 1 ? "RMS level to " : "Peak level to ")
                       + text::fixed (s.effect->get (1), 1) + (type == 0 ? " LUFS" : type == 1 ? " dB" : " dBFS");
        }
        // what it is set to now (0.16.1, the owner): "Voice: remove rumble (80 Hz) - 139 Hz, 48 dB/oct"
        const auto values = s.effect->summary();
        const bool room = s.effect->name() == "Room Tone Analysis";
        if (room || s.effect->name() == "Normalize") subtitle = values;
        else if (! values.empty()) subtitle += " \xc2\xb7 " + values;
        sub.setText (subtitle);
        sub.setColour (text::startsWith (s.preset, "Tuned by") ? colours::accent
                                                               : au ? ui::argb (0xffffcf80) : ui::argb (0xff8d949e));   // amber, as in the mockup
        setTooltip (room ? s.effect->note() : subtitle);
        analyse.setVisible (room);
        resized();
        onSwitch.setToggleState (s.on);
        name.setAlpha (s.on ? 1.0f : 0.45f);
        repaint();
    }
    void paint (ui::Painter& g) override
    {
        auto r = getLocalBox().reduced (0.5f);
        const bool dragged = owner.dragFrom == index;
        g.setColour (dragged ? ui::argb (0xff22302f) : ui::argb (0xff1f2227));
        g.fillRoundedRect (r, 8.0f);
        g.setColour (dragged ? colours::accent : colours::border);
        g.drawRoundedRect (r, 8.0f, 1.0f);
        g.setColour (ui::argb (0xff5a616b));   // the drag handle: two columns of dots
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 2; ++col)
                g.fillEllipse ({ 12.0f + (float) col * 6.0f, getHeight() / 2.0f - 7.0f + (float) row * 5.5f, 3.0f, 3.0f });
    }
    void resized() override
    {
        auto r = getLocalBox().reduced (10, 0);
        r.removeFromLeft (22);   // handle
        number.setBounds (r.removeFromLeft (22));
        onSwitch.setBounds (r.removeFromLeft (38));
        r.removeFromLeft (8);
        remove.setBounds (r.removeFromRight (28).withSizeKeepingCentre (28, 28));
        r.removeFromRight (6);
        edit.setBounds (r.removeFromRight (62).withSizeKeepingCentre (62, 30));
        r.removeFromRight (8);
        if (analyse.isVisible())
        {
            analyse.setBounds (r.removeFromRight (76).withSizeKeepingCentre (76, 30));
            r.removeFromRight (8);
        }
        auto textArea = r.withSizeKeepingCentre (r.getWidth(), 36);
        name.setBounds (textArea.removeFromTop (19));
        sub.setBounds (textArea);
    }
    void mouseDown (const ui::Mouse& e) override { if (e.x() < 34) owner.startDrag (index); }
    // (the rows stay where they are while their steps move, so this row's place + the mouse = where in the window)
    void mouseDrag (const ui::Mouse& e) override { if (owner.dragFrom >= 0) owner.dragTo (index, getY() + e.y()); }
    void mouseUp (const ui::Mouse&) override { owner.dragFrom = -1; owner.refreshRows(); }
    void mouseMove (const ui::Mouse& e) override
    {
        setMouseCursor (e.x() < 34 ? eacp::Graphics::MouseCursor::PointingHand : eacp::Graphics::MouseCursor::Default);
    }

private:
    ChainDialog& owner;
    int index = 0;
    bool on = true;
    Switch onSwitch;
    ui::Label number, name, sub;
    ui::TextButton edit { "Edit" }, remove, analyse { "Analyse" };
};

// ------------------------------------------------------------------------------------------------ the window
ChainDialog::ChainDialog (std::shared_ptr<EffectChain> c, AudioDocument& d, Player& p, UserPresets& up, bool tailDefault)
    : chain (std::move (c)), doc (d), player (p), userPresets (up)
{
    for (auto* l : { &chainLabel, &flow, &empty })
    {
        l->setFont (uiFont (12.5f));
        l->setColour (colours::muted);
    }
    flowTitle.setFont (uiFont (11.0f));
    flowTitle.setColour (ui::argb (0xff8d949e));
    flow.setColour (ui::argb (0xffb9bec6));
    flow.setJustification (ui::Align::topLeft);
    flow.setWrapping (true);
    empty.setJustification (ui::Align::centred);
    empty.setText ("No steps yet: pick a chain above, or add effects");
    chainBox.onChange = [this] { chainChosen(); };
    saveChain.onClick = [this] { askChainName(); };
    deleteChain.onClick = [this]
    {
        const int i = chainBox.getSelectedId() - 2000;
        if (i < 0 || i >= (int) shownUser.size()) return;
        userPresets.removeChain (shownUser[(size_t) i].name);
        fillChains();
    };
    addStep.onClick = [this] { showAddMenu(); };
    addStep.setColours (colours::transparent, std::nullopt, colours::muted);
    preview.setClickingTogglesState (true);
    bypassAll.setClickingTogglesState (true);
    preview.setTooltip ("Play the selection in a loop through the whole chain (Space)");
    bypassAll.setTooltip ("Hear the selection without the chain, to compare");
    preview.onClick = [this] { if (preview.getToggleState()) startPreview(); else stopPreview(); };
    bypassAll.onClick = [this] { chain->bypassAll = bypassAll.getToggleState(); };
    cancel.onClick = [this] { if (onClose) onClose (false); };
    apply.onClick = [this] { if (onClose) onClose (true); };

    preview.setColours (std::nullopt, ui::argb (0xff3a2f1c), std::nullopt, ui::argb (0xffffcf80));
    tail.setToggleState (tailDefault);
    for (auto* comp : std::initializer_list<ui::Component*> { &chainLabel, &chainBox, &saveChain, &deleteChain, &addStep, &flowTitle,
                                                              &flow, &preview, &bypassAll, &cancel, &apply })
        addAndMakeVisible (*comp);
    addChildComponent (tail);
    addChildComponent (empty);
    chain->bypassAll = false;
    fillChains (chain->chainName);
    refreshRows();
    settingsHash = currentHash();
    startTimer (300);
}

ChainDialog::~ChainDialog()
{
    stopPreview();
    chain->bypassAll = false;
}

void ChainDialog::show (std::shared_ptr<EffectChain> c, AudioDocument& d, Player& p, UserPresets& up, bool tailDefault,
                        std::function<void (Effect&)> prepareStep, std::function<void (std::shared_ptr<EffectChain>, bool)> onApply)
{
    auto open = std::make_shared<OpenChain>();
    open->content = std::make_unique<ChainDialog> (c, d, p, up, tailDefault);
    auto* dialog = open->content.get();
    dialog->prepareStep = std::move (prepareStep);
    ui::WindowSpec spec;
    spec.title = "Effect Chain - " + d.title();
    spec.width = dialog->getWidth();
    spec.height = dialog->getHeight();
    spec.modal = true;
    spec.background = colours::window;
    open->window = std::make_unique<ui::Window> (*dialog, spec);
    open->self = open;
    auto* o = open.get();
    dialog->onClose = [o, dialog, c, onApply] (bool applyIt)
    {
        if (o->closing) return;
        const bool withTail = dialog->tailWanted();
        dialog->stopPreview();
        if (applyIt && onApply) onApply (c, withTail);
        o->close();   // (the window and the dialog go right after this)
    };
    // the steps change the window's height
    dialog->onSizeChanged = [o, dialog] { o->window->setContentSize (dialog->getWidth(), dialog->getHeight()); };
    o->window->onClose = [dialog] { if (dialog->onClose) dialog->onClose (false); };
    o->window->onUnhandledKey = [dialog] (const ui::Key& k)
    {
        if (k.key != ui::Key::escape) return false;   // Escape = Cancel
        if (dialog->onClose) dialog->onClose (false);
        return true;
    };
    o->window->centre();
    o->window->setVisible (true);
}

// ------------------------------------------------------------------------------------------------ chains menu
void ChainDialog::fillChains (const std::string& select)
{
    chainBox.clear();
    std::string group;
    const auto& factory = factoryChains();
    for (size_t i = 0; i < factory.size(); ++i)
    {
        if (factory[i].group != group) { group = factory[i].group; chainBox.addSectionHeading (group); }
        chainBox.addItem (factory[i].name, 1000 + (int) i);
    }
    shownUser = userPresets.chains();
    if (! shownUser.empty())
    {
        chainBox.addSectionHeading ("Yours");
        for (size_t i = 0; i < shownUser.size(); ++i) chainBox.addItem (shownUser[i].name, 2000 + (int) i);
    }
    chainBox.setTextWhenNothingSelected (! chain->chainName.empty() ? chain->chainName + " (edited)" : std::string ("Pick a chain..."));
    chainBox.setSelectedId (0, false);
    for (int i = 0; i < chainBox.getNumItems(); ++i)
        if (! select.empty() && chainBox.getItemText (i) == select) chainBox.setSelectedId (chainBox.getItemId (i), false);
    deleteChain.setEnabled (chainBox.getSelectedId() >= 2000);
}

void ChainDialog::chainChosen()
{
    const int id = chainBox.getSelectedId();
    const ChainPreset* c = nullptr;
    if (id >= 2000 && id - 2000 < (int) shownUser.size()) c = &shownUser[(size_t) (id - 2000)];
    else if (id >= 1000 && id - 1000 < (int) factoryChains().size()) c = &factoryChains()[(size_t) (id - 1000)];
    if (c == nullptr) return;
    buildChain (*chain, *c, &userPresets);
    if (prepareStep) for (const auto& s : chain->steps()) prepareStep (*s.effect);
    deleteChain.setEnabled (id >= 2000);
    refreshRows();
    settingsHash = {};   // the preview re-measures (Normalize)
}

bool ChainDialog::chooseChain (const std::string& name)
{
    for (int i = 0; i < chainBox.getNumItems(); ++i)
        if (chainBox.getItemText (i) == name)
        {
            chainBox.setSelectedId (chainBox.getItemId (i), true);
            return true;
        }
    return false;
}

void ChainDialog::askChainName()
{
    EffectDialog::askName ("Save Chain", "A name for this chain (its steps and all their settings). Using a "
                           "name you already have replaces that chain.",
                           chainBox.getSelectedId() >= 2000 ? chainBox.getText() : std::string(),
                           [this, alive = lifetime.handle()] (std::string name)
                           {
                               if (alive.expired()) return;
                               userPresets.saveChain (chainToPreset (*chain, name));
                               chain->chainName = name;
                               fillChains (name);
                           });
}

// ------------------------------------------------------------------------------------------------ steps
void ChainDialog::refreshRows()
{
    const auto steps = chain->steps();
    while (rows.size() > steps.size()) rows.pop_back();
    while (rows.size() < steps.size())
    {
        rows.push_back (std::make_unique<StepRow> (*this));
        addAndMakeVisible (*rows.back());
    }
    for (size_t i = 0; i < steps.size(); ++i) rows[i]->setStep ((int) i, steps[i]);
    empty.setVisible (steps.empty());
    std::string f = "Selection";
    for (size_t i = 0; i < steps.size(); ++i) if (steps[i].on) f += " \xe2\x86\x92 " + std::to_string ((int) i + 1);
    f += " \xe2\x86\x92 output. ";
    f += "Drag the dots to reorder. Steps with a delay (Noise Reduction, "
         "Click Removal, Pitch Shift) are heard a little late in the preview; Apply lines everything up.";
    flow.setText (f);
    tail.setVisible (chain->tailSeconds() > 0.0);
    setSize ((float) width, (float) preferredHeight());
    resized();
    repaint();
}

void ChainDialog::edited()
{
    chainBox.setSelectedId (0, false);
    chainBox.setTextWhenNothingSelected (! chain->chainName.empty() ? chain->chainName + " (edited)" : std::string ("Your chain"));
    deleteChain.setEnabled (false);
    refreshRows();
}

void ChainDialog::editStep (int index)
{
    const auto steps = chain->steps();
    if (index < 0 || index >= (int) steps.size()) return;
    EffectDialog::showForChainStep (steps[(size_t) index].effect, doc, player, &userPresets,
                                    [this, alive = lifetime.handle(), index] (bool kept, std::string preset)
    {
        if (alive.expired() || ! kept) return;
        chain->forgetTuning (index);   // set by hand now: its own values
        chain->setPresetLabel (index, ! preset.empty() ? preset : std::string ("Your settings"));
        edited();
    });
}

void ChainDialog::analyseStep (int index)
{
    const auto r = doc.rangeOrAll();
    if (r.length() <= 0) return;
    chain->tuneFromRoomTone (index, copyRange (doc.audio(), r.start, r.length()), doc.sampleRate());
    edited();   // (a preview hears the new values at once: the steps are the ones playing)
    settingsHash = currentHash();
    const auto steps = chain->steps();
    if (index >= 0 && index < (int) steps.size())
        postNote ("Room Tone Analysis (Analyse)", roomReportOf (*steps[(size_t) index].effect).text());
}

void ChainDialog::showAddMenu()
{
    ui::PopupMenu m;
    std::string group;
    ui::PopupMenu sub;
    auto add = [this, alive = lifetime.handle()] (const std::string& name)
    {
        if (alive.expired()) return;
        auto fx = std::shared_ptr<Effect> (createEffect (name));
        if (fx == nullptr) return;
        if (prepareStep) prepareStep (*fx);
        chain->add (fx);
        edited();
        editStep ((int) chain->steps().size() - 1);   // straight to its settings
    };
    auto flush = [&] { if (! group.empty()) m.addSubMenu (group, sub); sub = {}; };
    for (const auto& e : builtInEffects())
    {
        if (e.group != group) { flush(); group = e.group; }
        const auto name = e.name;
        sub.addItem (name, [add, name] { add (name); });
    }
    flush();
    m.addSeparator();
    m.addItem ("Normalize (to LUFS, RMS or peak)", [add] { add ("Normalize"); });
    m.addItem ("Room Tone Analysis (tunes the High-pass and EQ after it)", [add] { add ("Room Tone Analysis"); });
    m.addItem ("Breath Reduction (room tone over breaths and mouth noises)", [add] { add ("Breath Reduction"); });
    m.addItem ("Voice Tone (less boom and boxiness: set by Room Tone Analysis)", [add] { add (voiceToneName); });
    m.addItem ("Voice Presence (more presence and air: set by Room Tone Analysis)", [add] { add (voicePresenceName); });
    m.addSeparator();
    m.addSubMenu ("Audio Units", audioUnitMenu ([add] (const std::string& name) { add (name); }));
    m.showUnder (addStep);
}

ui::PopupMenu ChainDialog::audioUnitMenu (std::function<void (const std::string&)> onPick)
{
    return fillAudioUnitMenu<ui::PopupMenu> ([] { return ui::PopupMenu(); }, std::move (onPick));
}

ui::Menu ChainDialog::audioUnitMenu (ui::Commands& commands, std::function<void (const std::string&)> onPick)
{
    return fillAudioUnitMenu<ui::Menu> ([&commands] { return ui::Menu (commands); }, std::move (onPick));
}

void ChainDialog::startDrag (int index)
{
    dragFrom = index;
    repaint();
    for (auto& r : rows) r->repaint();
}

void ChainDialog::dragTo (int, float y)
{
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto b = rows[i]->getBox();
        if (y >= b.getY() && y < b.getBottom() && (int) i != dragFrom)
        {
            chain->move (dragFrom, (int) i);
            dragFrom = (int) i;
            edited();
            return;
        }
    }
}

// ------------------------------------------------------------------------------------------------ preview
// 0.25.2 (the owner): Preview first runs every Room Tone Analysis step exactly as its Analyse button does - the whole
// selection, the steps after it set, the report in Notes - then measures for the Normalize step, then plays
void ChainDialog::prepareForPreview()
{
    const auto r = doc.rangeOrAll();
    if (r.length() <= 0) return;
    const auto steps = chain->steps();
    for (int i = 0; i < (int) steps.size(); ++i)
        if (steps[(size_t) i].on && steps[(size_t) i].effect->name() == "Room Tone Analysis")
        {
            chain->tuneFromRoomTone (i, copyRange (doc.audio(), r.start, r.length()), doc.sampleRate());
            postNote ("Room Tone Analysis (Preview)", roomReportOf (*steps[(size_t) i].effect).text());
        }
    if (chain->needsEstimate())   // the Normalize step's gain, on (up to) the first 30 s, with the tuned steps
        chain->estimateForPreview (copyRange (doc.audio(), r.start, std::min<int64> (r.length(), (int64) (30.0 * doc.sampleRate()))), doc.sampleRate(), false);
    refreshRows();   // the tuned steps show their new values (in green)
    settingsHash = currentHash();
}

void ChainDialog::startPreview()
{
    const auto r = doc.rangeOrAll();
    prepareForPreview();
    player.setDocument (&doc);
    player.setPreviewBypass (false);
    player.setPreviewEffect (chain);
    player.play (r.start, r.end, true);
    previewing = true;
}

void ChainDialog::stopPreview()
{
    preview.setToggleState (false);
    if (! previewing) return;
    previewing = false;
    player.stop();
    player.setPreviewEffect (nullptr);
}

std::string ChainDialog::currentHash() const
{
    std::string h;
    for (const auto& s : chain->steps())
    {
        h += s.effect->name() + (s.on ? "+" : "-");
        for (size_t i = 0; i < s.effect->params().size(); ++i) h += numberText (s.effect->get ((int) i)) + ",";
    }
    return h;
}

void ChainDialog::timerCallback()
{
    if (previewing && ! player.isPlaying()) stopPreview();   // stopped elsewhere
    // while previewing, a Normalize step re-measures when anything before it changes
    const auto h = currentHash();
    if (h != settingsHash)
    {
        settingsHash = h;
        if (previewing && chain->needsEstimate())
        {
            const auto r = doc.rangeOrAll();
            chain->estimateForPreview (copyRange (doc.audio(), r.start, std::min<int64> (r.length(), (int64) (30.0 * doc.sampleRate()))), doc.sampleRate(), false);
        }
    }
}

// ------------------------------------------------------------------------------------------------ layout
int ChainDialog::preferredHeight() const
{
    const int n = std::max (1, (int) rows.size());
    return headerHeight + n * (rowHeight + rowGap) + addHeight + 12 + flowHeight + (tail.isVisible() ? tailHeight : 0) + footerHeight;
}

void ChainDialog::paint (ui::Painter& g)
{
    ui::paintChassis (g, getLocalBox(), footerHeight - 1.0f);   // 1.1.0: the owner's window frame
    // the dashed outline of "+ Add effect"
    g.setColour (ui::argb (0xff3d424b));
    ui::PathBuilder outline;
    outline.addRoundedRect (addStep.getBox().reduced (0.5f), 8.0f);
    g.strokeDashed (outline, 1.0f, 5.0f, 4.0f);
}

void ChainDialog::resized()
{
    auto r = getLocalBox().reduced (16, 0);
    {
        auto line = r.removeFromTop (headerHeight).withTrimmedTop (12).withTrimmedBottom (10);
        chainLabel.setBounds (line.removeFromLeft (52));
        deleteChain.setBounds (line.removeFromRight (70));
        line.removeFromRight (8);
        saveChain.setBounds (line.removeFromRight (108));
        line.removeFromRight (10);
        chainBox.setBounds (line);
    }
    if (rows.empty()) empty.setBounds (r.removeFromTop (rowHeight + rowGap));
    for (auto& row : rows)
    {
        row->setBounds (r.removeFromTop (rowHeight));
        r.removeFromTop (rowGap);
    }
    addStep.setBounds (r.removeFromTop (addHeight));
    r.removeFromTop (12);
    auto f = r.removeFromTop (flowHeight);
    flowTitle.setBounds (f.removeFromTop (20));
    flow.setBounds (f.reduced (0, 2));
    if (tail.isVisible()) tail.setBounds (r.removeFromTop (tailHeight));
    auto footer = getLocalBox().removeFromBottom (footerHeight).reduced (16, 13);
    preview.setBounds (footer.removeFromLeft (96));
    footer.removeFromLeft (8);
    bypassAll.setBounds (footer.removeFromLeft (96));
    apply.setBounds (footer.removeFromRight (110));
    footer.removeFromRight (8);
    cancel.setBounds (footer.removeFromRight (84));
    repaint();   // (the dashed outline follows "+ Add effect")
}
} // namespace wuv
