#pragma once
// The tab strip: one tab per open file (an amber dot = unsaved changes, x = close), and + to open more.
#include "Kit/Kit.h"
#include <string>
#include <vector>

namespace wuv
{
class DocTabs : public ui::Component
{
public:
    struct Tab { std::string title, tooltip; bool dirty = false; };
    void setTabs (std::vector<Tab>, int active);
    std::function<void (int)> onSelect, onClose;
    std::function<void()> onAdd;

    void paint (ui::Painter&) override;
    void mouseDown (const ui::Mouse&) override;
    void mouseMove (const ui::Mouse&) override;
    void mouseExit (const ui::Mouse&) override;
private:
    std::vector<Tab> tabs;
    int active = -1, hover = -1;
    struct Geometry { ui::Box tab, close; };
    std::vector<Geometry> layout() const;
    ui::Box addButton() const;
};
} // namespace wuv
