#pragma once
// The window of a built-in effect: its settings (sliders / choices), the response curve for EQs and filters, and
// Preview (the selection loops through the effect while you change it), Bypass, "let the tail ring", Reset, Apply.
#include "Kit/Widgets.h"
#include "Core/Effects.h"
#include "Audio/Player.h"
#include "Core/AudioDocument.h"
#include "Core/Presets.h"

namespace wuv
{
class EffectDialog : public ui::Component, private ui::Timer
{
public:
    // userPresets may be null (no Save / Delete then)
    EffectDialog (std::shared_ptr<Effect>, AudioDocument&, Player&, bool tailDefault, UserPresets* userPresets);
    ~EffectDialog() override;
    // Opens it as a modal window; onApply gets the effect (with its settings) and the tail choice
    static void show (std::shared_ptr<Effect>, AudioDocument&, Player&, bool tailDefault, UserPresets*,
                      std::function<void (std::shared_ptr<Effect>, bool tail)> onApply);
    // A step of an effect chain: no Preview / Bypass / tail of its own (the chain's preview keeps playing and hears the
    // changes); Done keeps them, Cancel puts the settings back. onDone gets the preset name it ends on ("" = custom).
    static void showForChainStep (std::shared_ptr<Effect>, AudioDocument&, Player&, UserPresets*,
                                  std::function<void (bool kept, std::string preset)> onDone);
    // A small modal window asking for a name (Save Preset, Save Chain): a message, a name field, Save / Cancel
    // (Return / Escape). onSave gets the trimmed name, never empty.
    static void askName (const std::string& title, const std::string& message, const std::string& initial,
                         std::function<void (std::string)> onSave);
    void setChainStepMode();
    std::string currentPresetName() const;
    // For --snapshot: picks the preset with this name, as if chosen in the menu
    bool choosePreset (const std::string& name);
    void paint (ui::Painter&) override;
    void resized() override;
    std::function<void (bool apply)> onClose;
    bool tailWanted() const { return tail.getToggleState(); }
    std::string pluginViewSummary() const;   // (--snapshot) what an Audio Unit's part of the window holds

private:
    std::shared_ptr<Effect> effect;
    AudioDocument& doc;
    Player& player;
    struct Row { ui::Label label; std::unique_ptr<ui::Slider> slider; std::unique_ptr<ui::ComboBox> box; };
    std::vector<std::unique_ptr<Row>> rows;
    // 1.1.0 (the owner): the settings as knobs, in columns grouped by what they do (knobLayout in the .cpp); a choice
    // stays a menu, above them
    std::vector<std::vector<int>> knobColumns;
    std::vector<std::vector<std::vector<int>>> knobLines() const;   // the columns, wrapped to the window's width
    float knobsHeight() const;
    ui::TextButton preview { "Preview" }, bypass { "Bypass" }, reset { "Reset" }, cancel { "Cancel" }, apply { "Apply" };
    ui::TextButton markThem { "Mark Them" };   // (Breath Reduction, 1.0.9: regions where it would act)
    void markBreaths();
    ui::ToggleButton tail { "Let the tail ring past the selection" };
    ui::Label info, note, presetLabel { "Preset" };
    // Presets: factory ones have ids 1000+, the user's 2000+; 1 = default settings
    UserPresets* userPresets = nullptr;
    ui::ComboBox presetBox;
    ui::TextButton savePreset { "Save..." }, deletePreset { "Delete" };
    std::vector<Preset> shownUser;
    void fillPresets (const std::string& select = {});
    void presetChosen();
    void askPresetName();
    void updateSize();
    // An Audio Unit's own window (or a plain list of its parameters if it has none); declared last, so it goes
    // before the effect (and the plug-in) it shows
    std::unique_ptr<ui::Component> editor;   // (a PluginView, 0.44.0)
    bool hasCurve = false, ownsPreview = false;
    ui::Box curveArea;
    ui::Watch lifetime;   // (for answers that may come after the window is gone)
    void timerCallback() override;
    void syncFromEffect();
    void startPreview();
    void stopPreview();
};
} // namespace wuv
