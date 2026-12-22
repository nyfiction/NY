// The preset key editor (0.27.0; 1.1.0 on eacp): which preset each key C3..B3 loads while SWITCHING is on.
// The keys are fixed; each key's menu picks a preset or "(none)". A preset can be on one key only:
// choosing one that another key has swaps the two keys' presets.
// 0.79.1: while KBD 2 is on, the panel shows and edits the preset keyboard's list instead (from C2, one key per preset).
//
// It is shown over the whole window (a dimmed backdrop and a small box in the middle), not as a
// separate window: plugin windows inside Logic handle child windows badly. Done, Escape, Return or a click
// on the backdrop closes it.

#pragma once

#include "Controls.h"

#include <array>
#include <memory>

namespace jung::window
{
class PresetKeysPanel final : public kit::Component
{
public:
    explicit PresetKeysPanel (Context&);

    void paint (Painter&) override;
    void resized() override;
    void mouseDown (const kit::Mouse&) override;
    bool keyPressed (const kit::Key&) override;

    void open();
    void close();
    void refresh();   // the menus follow the engine's table

    // For tests.
    kit::ComboBox& getKeyBox (int key) { return *boxes[(size_t) key]; }
    bool showsPresetKeyboard() const { return second; }   // 0.79.1
    static std::string keyName (int key);   // "C3" .. "B3" (Logic's naming)

private:
    Context& context;
    std::array<std::unique_ptr<kit::ComboBox>, JungEngine::maxPresetKeyboardKeys> boxes;
    bool second = false;
    int rows() const;
    int rowHeight() const;
    std::string rowKeyName (int k) const;
    kit::TextButton defaultButton { "Default order" }, doneButton { "Done" };
    Box box() const;
};
} // namespace jung::window
