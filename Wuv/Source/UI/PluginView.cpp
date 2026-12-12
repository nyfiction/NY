#include "PluginView.h"
#include "Kit/Widgets.h"
#include "Theme.h"
#include "Core/Text.h"
#include <MakeASound/Hosting/HostedPlugin.h>
#include <MakeASound/Plugin/Core/Editor.h>
#include <eacp/Graphics/View/View.h>

namespace wuv
{
namespace mas = MakeASound;

// ------------------------------------------------------------------------------------------ the plug-in's own window
// The plug-in's native view can't be drawn into the GPU-drawn components, so it goes into the window's native view
// (the component host) as a subview, at this component's place there. A light timer keeps it in step: the window
// appearing, the layout moving this component, the component being hidden (the view is taken away then).
struct PluginView::Own : public mas::EditorHost, private ui::Timer
{
    PluginView& owner;
    mas::OwningPointer<mas::Editor> editor;
    const eacp::UI::ComponentHost* attachedTo = nullptr;   // (only compared, never used: it may be gone)

    Own (PluginView& o, mas::OwningPointer<mas::Editor> e) : owner (o), editor (std::move (e))
    {
        editor->setHost (this);
        const auto size = editor->constraints().constrain (editor->initialSize());
        owner.setSize ((float) size.width, (float) size.height);
        editor->onAttached();
        startTimerHz (20);
    }
    ~Own() override
    {
        stopTimer();
        editor->onRemoved();
        detach();
        editor->setHost (nullptr);
    }
    bool attached() const { return attachedTo != nullptr; }
    // Puts the plug-in's view over this component in its window (or takes it away when there is no window to show
    // it in: a snapshot, a hidden component)
    void place()
    {
        auto* host = owner.isShowing() && owner.getWindow() != nullptr ? owner.getHost() : nullptr;
        if (host == nullptr) { detach(); return; }
        auto& view = editor->view();
        if (attachedTo != host)
        {
            detach();
            host->addSubview (view);
            attachedTo = host;
        }
        const auto at = owner.localPointToRoot ({ 0.0f, 0.0f });
        view.setBounds ({ at.x, at.y, owner.getWidth(), owner.getHeight() });
    }
    void detach()
    {
        if (attachedTo == nullptr) return;
        editor->view().removeFromParent();
        attachedTo = nullptr;
    }
    void timerCallback() override { place(); }
    bool resizeEditor (mas::EditorSize size) override   // the plug-in changed its size (its own zoom, a tab...)
    {
        owner.setSize ((float) size.width, (float) size.height);
        place();
        return true;
    }
    bool drawsResizeHandle() const override { return false; }
};

// ------------------------------------------------------------------------------------------ a list of its parameters
struct PluginView::Generic : public ui::Component, private ui::Timer
{
    struct Row
    {
        ui::Label name, value;
        ui::Slider slider;
        int index = 0;
        bool dragging = false;
    };
    mas::Hosting::HostedPlugin& plugin;
    std::vector<std::unique_ptr<Row>> rows;
    static constexpr int rowHeight = 28, width = 520;

    explicit Generic (mas::Hosting::HostedPlugin& p) : plugin (p)
    {
        setInterceptsMouseClicks (false);
        const auto& list = plugin.parameters();
        for (int i = 0; i < (int) list.size(); ++i)
        {
            auto row = std::make_unique<Row>();
            row->index = i;
            row->name.setText (list[(size_t) i].name());
            row->name.setFont (uiFont (13.0f));
            row->value.setFont (uiFont (12.5f));
            row->value.setJustification (ui::Align::right);
            row->slider.setTextBoxWidth (0);   // (the value is the label on the right)
            row->slider.setRange (0.0, 1.0, list[(size_t) i].numSteps() > 0 ? 1.0 / list[(size_t) i].numSteps() : 0.0);
            row->slider.onValueChange = [this, i, r = row.get()]
            {
                plugin.parameters()[(size_t) i].setNormalized ((float) r->slider.getValue());
                showValue (*r);
            };
            row->slider.onDragStart = [r = row.get()] { r->dragging = true; };
            row->slider.onDragEnd = [r = row.get()] { r->dragging = false; };
            addAndMakeVisible (row->name);
            addAndMakeVisible (row->slider);
            addAndMakeVisible (row->value);
            rows.push_back (std::move (row));
        }
        refresh();
        setSize ((float) width, (float) std::max (rowHeight, (int) rows.size() * rowHeight));
        startTimerHz (10);   // the plug-in may move its values itself (its own presets)
    }
    void showValue (Row& r)
    {
        auto& p = plugin.parameters()[(size_t) r.index];
        r.value.setText (p.valueToText (p.getValue()) + (p.label().empty() ? "" : " " + p.label()));
    }
    void refresh()
    {
        for (auto& r : rows)
        {
            if (! r->dragging)
                r->slider.setValue (plugin.parameters()[(size_t) r->index].getNormalized(), false);
            showValue (*r);
        }
    }
    void timerCallback() override
    {
        for (int i = 0; i < (int) rows.size(); ++i) plugin.refreshParameterValue (i);
        refresh();
    }
    void resized() override
    {
        float y = 0;
        for (auto& r : rows)
        {
            r->name.setBounds (0, y, 180, rowHeight);
            r->slider.setBounds (184, y, getWidth() - 184 - 110, rowHeight);
            r->value.setBounds (getWidth() - 106, y, 106, rowHeight);
            y += rowHeight;
        }
    }
};

// ------------------------------------------------------------------------------------------
PluginView::PluginView (mas::Hosting::HostedPlugin& plugin)
{
    setInterceptsMouseClicks (false);
    if (plugin.hasEditor())
        if (auto e = plugin.createEditor()) own = std::make_unique<Own> (*this, std::move (e));
    if (own == nullptr)
    {
        generic = std::make_unique<Generic> (plugin);
        viewport = std::make_unique<eacp::UI::Viewport>();   // a long list scrolls (at most ~14 rows shown)
        viewport->setContent (*generic);
        viewport->setScrollbarsShown (false, true);
        addAndMakeVisible (*viewport);
        setSize ((float) Generic::width + viewport->getScrollbarStyle().thickness,
                 std::min (generic->getHeight(), (float) (14 * Generic::rowHeight)));
    }
}

PluginView::~PluginView()
{
    own.reset();
    viewport.reset();   // (before the list it scrolls)
}

bool PluginView::showsOwnWindow() const { return own != nullptr; }

std::string PluginView::describe() const
{
    if (own != nullptr)
        return "its own window, " + std::to_string ((int) getWidth()) + " x " + std::to_string ((int) getHeight())
               + (own->attached() ? " (view attached)" : getWindow() != nullptr ? " (view not attached: hidden)"
                                                                                : " (view not attached: no window)");
    return "a list of " + std::to_string (generic != nullptr ? (int) generic->rows.size() : 0) + " settings";
}

void PluginView::resized()
{
    if (own != nullptr) own->place();
    else if (viewport != nullptr) viewport->setBounds (getLocalBox());
}
} // namespace wuv
