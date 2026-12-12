#pragma once
// The Effect Chain window (as in the mockup): pick a chain (the recipes, or your own), see its steps in order, switch
// each on or off, drag to reorder, Edit a step's settings, add or remove steps; Preview plays the selection in a loop
// through the whole chain, Bypass all compares; Apply Chain is one undo step.
#include "Kit/Widgets.h"
#include "Kit/Menus.h"
#include "Core/Chain.h"
#include "Audio/Player.h"
#include "Core/AudioDocument.h"

namespace wuv
{
class ChainDialog : public ui::Component, private ui::Timer
{
public:
    ChainDialog (std::shared_ptr<EffectChain>, AudioDocument&, Player&, UserPresets&, bool tailDefault);
    ~ChainDialog() override;
    // Opens it as a window; onApply gets the chain and the tail choice. prepareStep is called for every step added
    // (Noise Reduction gets its noise profile there).
    static void show (std::shared_ptr<EffectChain>, AudioDocument&, Player&, UserPresets&, bool tailDefault,
                      std::function<void (Effect&)> prepareStep,
                      std::function<void (std::shared_ptr<EffectChain>, bool tail)> onApply);
    std::function<void (Effect&)> prepareStep;
    std::function<void (bool apply)> onClose;
    bool tailWanted() const { return tail.getToggleState(); }
    bool chooseChain (const std::string& name);   // for --snapshot, as if picked in the menu
    void refreshForSnapshot() { refreshRows(); }
    void prepareForPreview();   // what Preview does before it plays (also for --snapshot --preview)
    // The installed Audio Units (minus the skip table's), one submenu per maker; onPick gets the effect name
    // ("AU:" + identifier). Shared with the Effects menu: a pop-up menu (the chain's "+ Add effect"), or the same
    // as a native menu (the menu bar's Effects menu).
    static ui::PopupMenu audioUnitMenu (std::function<void (const std::string&)> onPick);
    static ui::Menu audioUnitMenu (ui::Commands&, std::function<void (const std::string&)> onPick);

    void paint (ui::Painter&) override;
    void resized() override;

private:
    class StepRow;
    std::shared_ptr<EffectChain> chain;
    AudioDocument& doc;
    Player& player;
    UserPresets& userPresets;
    ui::Label chainLabel { "Chain" }, flowTitle { "SIGNAL FLOW" }, flow, empty;
    ui::ComboBox chainBox;
    ui::TextButton saveChain { "Save Chain..." }, deleteChain { "Delete" }, addStep { "+ Add effect" };
    ui::TextButton preview { "Preview" }, bypassAll { "Bypass all" }, cancel { "Cancel" }, apply { "Apply Chain" };
    ui::ToggleButton tail { "Let tails (echo, reverb) ring past the selection" };
    std::vector<std::unique_ptr<StepRow>> rows;
    std::vector<ChainPreset> shownUser;
    int dragFrom = -1;
    std::string settingsHash;
    bool previewing = false;
    ui::Watch lifetime;   // (for answers and calls that may come after the window is gone)

    void fillChains (const std::string& select = {});
    void chainChosen();
    void refreshRows();
    void showAddMenu();
    void editStep (int index);
    void analyseStep (int index);   // Room Tone Analysis' Analyse button (0.16.1)
    void askChainName();
    void startPreview();
    void stopPreview();
    void edited();   // the steps changed: name becomes "(edited)", the layout and the preview follow
    void startDrag (int index);
    void dragTo (int index, float y);   // y: in this component
    void timerCallback() override;
    std::string currentHash() const;
    int preferredHeight() const;
    friend class StepRow;
};
} // namespace wuv
