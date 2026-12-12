#pragma once
// The row of buttons under the tabs (each runs a command): file, edit, zoom, marker; Snap, Normalize; Fade In / Out
// (each drawing its curve, with a tiny menu in its corner to choose it); Effects; the effect chain selector with
// Apply (one press per recording, e.g. a podcast chain) and the chain editor. 0.20.0 (the owner): the view switch moved to
// the bottom bar. 0.45.0: on Wuv's UI kit; the buttons run their commands through ui::Commands.
// 1.0.21 (the owner): the file and edit buttons (Open ... Crop) live in the top bar - `fileButtons()`, a group this
// toolbar owns and keeps up to date, placed there by MainComponent - and the toolbar is always one row: the window's
// minimum width (MainComponent::minimumWidth) leaves room for it. (0.20.0-1.0.20 a narrow window gave it two rows.)
#include "Icons.h"
#include "Commands.h"
#include "Kit/Widgets.h"
#include "Kit/Menus.h"
#include "Core/Process.h"
#include "Core/Presets.h"

namespace wuv
{
class Toolbar : public ui::Component
{
public:
    explicit Toolbar (ui::Commands&);
    ~Toolbar() override;
    void resized() override;
    void paint (ui::Painter&) override;
    void refresh();   // enabled / toggled states from the commands
    static constexpr int rowHeight = 42;
    int heightFor (float) const { return rowHeight; }
    float minimumWidth() const;            // the one row with the chain box at its narrowest and room for Breath
    ui::Component& fileButtons();          // Open ... Crop, for the top bar
    float fileButtonsWidth() const;

    // set by MainComponent
    std::function<FadeCurve (bool fadeIn)> curveOf;
    std::function<void (bool fadeIn, ui::Component& anchor)> showCurveMenu;
    std::function<std::vector<ChainPreset>()> listChains;   // the ready chains, then the user's
    std::function<void (const std::string& name)> onChainChosen, onEditChain;
    void setChainSelection (const std::string& name);
    std::string chainSelection() const { return chosenChain; }
    // (1.0.13, the owner) Breath Reduction on / off for the chosen chain: the button between the selector and Apply,
    // shown only when that chain has a Breath Reduction step
    std::function<bool (const std::string& chain)> chainHasBreath;
    std::function<void (bool on)> onBreathToggled;
    void setBreathOn (bool on);
    bool breathOn() const { return breathActive; }
    bool breathButtonShown() const { return breathShown; }

    class FadeButton;
    class ChainBox;
    class FileGroup;
private:
    ui::Commands& commands;
    struct Item { std::unique_ptr<ui::Component> button; int id; int gapBefore; bool top = false; };
    std::vector<Item> items;
    struct Tip { ui::Component* button; int id; std::string before, after, keys; };   // tooltips naming a shortcut
    std::vector<Tip> tips;
    std::unique_ptr<ChainBox> chainBox;
    std::unique_ptr<ui::TextButton> applyChain;
    std::unique_ptr<IconButton> breathButton;
    bool breathActive = false, breathShown = false;
    void updateBreathButton();
    std::unique_ptr<IconButton> editChain;
    std::vector<std::string> chainNames;
    std::string chosenChain;
    void fillChains();
    std::unique_ptr<FileGroup> fileGroup;
    void add (std::unique_ptr<ui::Component>, int id, int gapBefore = 0, bool top = false);
};
} // namespace wuv
