#pragma once
// (Taken from Wuv, 2026-12-15, for the big mixer's plug-in slots.) An Audio Unit in a window of its own (hosted through makeasound): the plug-in's own window when it has
// one - its native view, placed over this component - else a plain list of its parameters (name, slider, value).
// It resizes itself when the plug-in asks; the effect window follows (it listens to this component's size).
// 0.45.0: the window's components are drawn on the GPU inside one native view (the window's component host), so
// the plug-in's native view is added to that view as a subview, kept over this component's place in the window,
// and taken away when this component is hidden or goes.
#include "Kit/Kit.h"
#include <memory>
#include <string>

namespace MakeASound::Hosting { class HostedPlugin; }
namespace eacp::UI { class Viewport; }

namespace wuvi
{
class PluginView : public ui::Component
{
public:
    explicit PluginView (MakeASound::Hosting::HostedPlugin&);
    ~PluginView() override;
    bool showsOwnWindow() const;
    // For --snapshot (which can't draw native views): "its own window, 600 x 400 (view attached)",
    // "its own window, 600 x 400 (view not attached: no window)" or "a list of 12 settings"
    std::string describe() const;
    void resized() override;

private:
    struct Own;       // the plug-in's own window
    struct Generic;   // the list of parameters
    std::unique_ptr<Own> own;
    std::unique_ptr<Generic> generic;
    std::unique_ptr<eacp::UI::Viewport> viewport;   // (declared after the list it scrolls: goes first)
};
} // namespace wuvi
