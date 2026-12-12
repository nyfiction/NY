#include "MarkerListDialog.h"
#include "Kit/Window.h"
#include "Dialogs.h"
#include "Theme.h"

namespace wuv
{
namespace
{
enum Column { number = 0, name, start, end, length };
constexpr int width = 660, height = 480, footer = 96;
constexpr float rowHeight = 26, headerHeight = 28;
struct ColumnSpec { const char* title; float width; };
// the columns' widths, stretched to fill the table (no sideways scrolling)
constexpr ColumnSpec columns[] = { { "#", 44 }, { "Name", 230 }, { "Start", 118 }, { "End", 118 }, { "Length", 118 } };
} // namespace

// ------------------------------------------------------------------------------------------------ the table
class MarkerListDialog::Table : public ui::Component
{
public:
    explicit Table (MarkerListDialog& o) : owner (o) { setWantsKeyboardFocus (true); }

    int selected = -1;

    int numRows() const { return (int) owner.doc.markers().size(); }
    void select (int row)
    {
        row = row >= 0 && row < numRows() ? row : -1;
        if (row == selected) return;
        selected = row;
        scrollToShow (row);
        repaint();
        owner.selectedRowChanged();
    }
    void updateContent()   // the markers changed: the selection and the scroll stay inside them
    {
        if (selected >= numRows()) selected = -1;
        scroll = std::clamp (scroll, 0.0f, maxScroll());
        repaint();
    }
    void paint (ui::Painter& g) override
    {
        const auto inner = getLocalBox().reduced (1);
        g.setColour (colours::lane);
        g.fillRect (inner);
        // the header
        const auto head = inner.withHeight (headerHeight);
        g.setColour (colours::panel);
        g.fillRect (head);
        g.setFont (uiFont (12.5f, true));
        for (int c = 0; c < 5; ++c)
        {
            const auto cell = columnBox (c, head);
            g.setColour (colours::muted);
            g.drawText (columns[c].title, cell.withTrimmedLeft (4), ui::Align::left);
            g.setColour (colours::border);
            if (c < 4) g.drawVerticalLine (cell.getRight() - 1, cell.getY(), cell.getBottom());
        }
        g.setColour (colours::border);
        g.drawHorizontalLine (head.getBottom() - 1, head.getX(), head.getRight());
        // the rows
        const auto area = rowArea();
        g.save();
        g.clipTo (area);
        const auto& markers = owner.doc.markers();
        const double rate = owner.doc.sampleRate();
        auto time = [&] (std::int64_t s) { return owner.unit == TimeUnit::samples ? std::to_string (s) : formatTime (s, rate); };
        const int first = std::max (0, (int) (scroll / rowHeight));
        for (int row = first; row < (int) markers.size(); ++row)
        {
            const ui::Box r { area.getX(), area.getY() + (float) row * rowHeight - scroll, area.getWidth(), rowHeight };
            if (r.getY() >= area.getBottom()) break;
            const bool isSelected = row == selected;
            g.setColour (isSelected ? colours::buttonOn : (row % 2 == 0 ? colours::lane : colours::field));
            g.fillRect (r);
            const auto& m = markers[(size_t) row];
            for (int column = 0; column < 5; ++column)
            {
                const auto cell = columnBox (column, r);
                std::string text;
                switch (column)
                {
                    case number: text = std::to_string (row + 1); break;
                    case name:   text = m.name; break;
                    case start:  text = time (m.position); break;
                    case end:    text = m.isRegion() ? time (m.end()) : std::string(); break;
                    case length: text = m.isRegion() ? time (m.length) : std::string ("marker"); break;
                    default: break;
                }
                if (column == number)
                {
                    g.setColour (colours::marker);
                    g.fillRoundedRect ({ cell.getX() + 6.0f, cell.getCentreY() - 8.0f, cell.getWidth() - 12.0f, 16.0f }, 3.0f);
                    g.setColour (ui::argb (0xff14101c));
                    g.setFont (uiFont (11.0f, true));
                    g.drawText (text, cell, ui::Align::centred);
                    continue;
                }
                g.setColour (column == length && ! m.isRegion() ? colours::muted : colours::text);
                g.setFont (column == name ? uiFont (13.0f) : monoFont (12.0f));
                g.drawText (text, cell.withTrimmedLeft (8).withTrimmedRight (4), column == name ? ui::Align::left : ui::Align::right);
            }
        }
        if (markers.empty())
        {
            g.setColour (colours::muted);
            g.setFont (uiFont (13.0f));
            g.drawWrapped ("No markers yet: press M to add one at the cursor (or while playing), R for a region from the selection.",
                           area.reduced (20).withTrimmedTop (30), ui::Align::centredTop);
        }
        g.restore();
        // a thin scroll bar when the list is longer than its space
        if (maxScroll() > 0)
        {
            const float visible = area.getHeight() / ((float) numRows() * rowHeight);
            const float h = std::max (20.0f, area.getHeight() * visible);
            const float y = area.getY() + (area.getHeight() - h) * (scroll / maxScroll());
            g.setColour (ui::withMultipliedAlpha (colours::muted, 0.5f));
            g.fillRoundedRect ({ area.getRight() - 6.0f, y, 4.0f, h }, 2.0f);
        }
        g.setColour (colours::border);
        g.drawRect (getLocalBox(), 1.0f);
    }
    void mouseDown (const ui::Mouse& e) override
    {
        grabKeyboardFocus();
        const int row = rowAt (e.position);
        if (row >= 0) select (row);
    }
    void mouseDoubleClick (const ui::Mouse& e) override
    {
        const int row = rowAt (e.position);
        if (row >= 0) owner.goToRow (row);
    }
    bool wantsWheel() const override { return true; }
    void mouseWheelMove (const ui::Mouse& e) override
    {
        scroll = std::clamp (scroll - e.wheelY * (e.preciseWheel ? 1.0f : 2.6f), 0.0f, maxScroll());
        repaint();
    }
    bool keyPressed (const ui::Key& k) override
    {
        if (k.is (ui::Key::up)) { select (std::max (0, selected - 1)); return true; }
        if (k.is (ui::Key::down)) { select (std::min (numRows() - 1, selected + 1)); return true; }
        if (k.is (ui::Key::returnKey) && selected >= 0) { owner.goToRow (selected); return true; }
        return false;
    }

private:
    MarkerListDialog& owner;
    float scroll = 0;
    ui::Box rowArea() const { return getLocalBox().reduced (1).withTrimmedTop (headerHeight); }
    float maxScroll() const { return std::max (0.0f, (float) numRows() * rowHeight - rowArea().getHeight()); }
    int rowAt (ui::Point p) const
    {
        const auto area = rowArea();
        if (! area.contains (p)) return -1;
        const int row = (int) ((p.y - area.getY() + scroll) / rowHeight);
        return row < numRows() ? row : -1;
    }
    ui::Box columnBox (int column, const ui::Box& r) const
    {
        float total = 0;
        for (const auto& c : columns) total += c.width;
        const float k = r.getWidth() / total;
        float x = r.getX();
        for (int c = 0; c < column; ++c) x += std::round (columns[c].width * k);
        const float w = column == 4 ? r.getRight() - x : std::round (columns[column].width * k);
        return { x, r.getY(), w, r.getHeight() };
    }
    void scrollToShow (int row)
    {
        if (row < 0) return;
        const float top = (float) row * rowHeight, visible = rowArea().getHeight();
        if (top < scroll) scroll = top;
        else if (top + rowHeight > scroll + visible) scroll = top + rowHeight - visible;
        scroll = std::clamp (scroll, 0.0f, maxScroll());
    }
};

// ------------------------------------------------------------------------------------------------ the window
MarkerListDialog::MarkerListDialog (AudioDocument& d, TimeUnit u) : doc (d), unit (u)
{
    table = std::make_unique<Table> (*this);
    summary.setFont (uiFont (12.5f));
    summary.setColour (colours::muted);
    for (auto* c : std::initializer_list<ui::Component*> { table.get(), &summary, &goTo, &rename, &remove, &addMarker, &addRegion, &exportRegions, &close })
        addAndMakeVisible (*c);
    goTo.onClick = [this] { goToRow (table->selected); };
    rename.onClick = [this]
    {
        const auto* m = selectedMarker();
        if (m == nullptr) return;
        const int id = m->id;
        dialogs::askText (m->isRegion() ? "Rename Region" : "Rename Marker", {}, "Name", m->name,
                          [this, alive = lifetime.handle(), id] (std::string text)
        {
            if (alive.expired()) return;
            auto list = doc.markers();
            for (auto& x : list) if (x.id == id) x.name = text;
            doc.setMarkers ("Rename Marker", std::move (list));
        });
    };
    remove.onClick = [this]
    {
        const auto* m = selectedMarker();
        if (m == nullptr) return;
        const int id = m->id;
        auto list = doc.markers();
        list.erase (std::remove_if (list.begin(), list.end(), [id] (const Marker& x) { return x.id == id; }), list.end());
        doc.setMarkers ("Delete Marker", std::move (list));
    };
    addMarker.onClick = [this]
    {
        auto list = doc.markers();
        list.push_back ({ nextMarkerId (list), doc.selection.start, 0, defaultMarkerName (list, false) });
        doc.setMarkers ("Add Marker", std::move (list));
    };
    addRegion.onClick = [this]
    {
        if (! doc.selection.hasRange()) return;
        auto list = doc.markers();
        list.push_back ({ nextMarkerId (list), doc.selection.start, doc.selection.length(), defaultMarkerName (list, true) });
        doc.setMarkers ("Add Region", std::move (list));
    };
    exportRegions.onClick = [this] { if (onExportRegions) onExportRegions(); };
    close.onClick = [this] { if (onClose) onClose(); };
    // the document changed: refresh soon, on the message thread (several notices at once = one refresh)
    watchId = doc.watch ([this, alive = lifetime.handle()]
    {
        if (alive.expired() || refreshPending) return;
        refreshPending = true;
        ui::callAsync (ui::ifAlive (lifetime, [this] { refreshPending = false; refresh(); }));
    });
    refresh();
    setSize (width, height);
}

MarkerListDialog::~MarkerListDialog() { doc.unwatch (watchId); }

void MarkerListDialog::show (AudioDocument& d, TimeUnit u, std::function<void()> onExport)
{
    // the dialog and its window, kept alive together until it closes
    struct Open
    {
        std::unique_ptr<MarkerListDialog> content;
        std::unique_ptr<ui::Window> window;   // (declared after the content: goes first)
        std::shared_ptr<Open> self;
        bool closing = false;
    };
    auto open = std::make_shared<Open>();
    open->content = std::make_unique<MarkerListDialog> (d, u);
    auto* dialog = open->content.get();
    dialog->onExportRegions = std::move (onExport);
    ui::WindowSpec spec;
    spec.title = "Markers and Regions - " + d.title();
    spec.width = (float) width;
    spec.height = (float) height;
    spec.modal = true;
    spec.background = colours::window;
    open->window = std::make_unique<ui::Window> (*dialog, spec);
    open->self = open;
    auto* o = open.get();
    dialog->onClose = [o]
    {
        if (o->closing) return;
        o->closing = true;
        o->window->setVisible (false);
        ui::callAsync ([keep = o->self] () mutable { keep.reset(); });   // (not from inside this callback)
        o->self.reset();
    };
    o->window->onClose = [dialog] { if (dialog->onClose) dialog->onClose(); };
    o->window->onUnhandledKey = [dialog] (const ui::Key& k)
    {
        if (k.key != ui::Key::escape) return false;   // Escape closes it
        if (dialog->onClose) dialog->onClose();
        return true;
    };
    o->window->centre();
    o->window->setVisible (true);
}

void MarkerListDialog::refresh()
{
    table->updateContent();
    int markers = 0, regions = 0;
    for (const auto& m : doc.markers()) (m.isRegion() ? regions : markers)++;
    summary.setText (std::to_string (markers) + (markers == 1 ? " marker, " : " markers, ") + std::to_string (regions)
                     + (regions == 1 ? " region. " : " regions. ") + "Markers and regions are saved in WAV files (AIFF: markers).");
    selectedRowChanged();
    addRegion.setEnabled (doc.selection.hasRange());
    exportRegions.setEnabled (regions > 0);
    repaint();
}

const Marker* MarkerListDialog::selectedMarker() const
{
    const int row = table->selected;
    return row >= 0 && row < (int) doc.markers().size() ? &doc.markers()[(size_t) row] : nullptr;
}

void MarkerListDialog::selectedRowChanged()
{
    const bool has = selectedMarker() != nullptr;
    goTo.setEnabled (has);
    rename.setEnabled (has);
    remove.setEnabled (has);
}

void MarkerListDialog::goToRow (int row)
{
    if (row < 0 || row >= (int) doc.markers().size()) return;
    const auto m = doc.markers()[(size_t) row];
    doc.setSelection (m.isRegion() ? Selection { m.position, m.end(), -1 } : Selection { m.position, m.position, -1 });
}

void MarkerListDialog::paint (ui::Painter& g)
{
    g.fillAll (colours::window);
    g.setColour (colours::line);
    g.drawHorizontalLine (getHeight() - footer, 0.0f, getWidth());
    g.setColour (colours::panel);
    g.fillRect (getLocalBox().removeFromBottom (footer - 1));
    // (with no markers yet, the table itself says how to add them)
}

void MarkerListDialog::resized()
{
    auto r = getLocalBox().reduced (16, 0);
    r.removeFromTop (14);
    auto bottom = getLocalBox().removeFromBottom (footer).reduced (16, 12);
    table->setBounds (r.removeFromTop (getHeight() - footer - 14 - 40));
    summary.setBounds (r.removeFromTop (34));
    auto row1 = bottom.removeFromTop (30);
    goTo.setBounds (row1.removeFromLeft (80));
    row1.removeFromLeft (8);
    rename.setBounds (row1.removeFromLeft (96));
    row1.removeFromLeft (8);
    remove.setBounds (row1.removeFromLeft (80));
    exportRegions.setBounds (row1.removeFromRight (140));
    bottom.removeFromTop (12);
    auto row2 = bottom.removeFromTop (30);
    addMarker.setBounds (row2.removeFromLeft (110));
    row2.removeFromLeft (8);
    addRegion.setBounds (row2.removeFromLeft (170));
    close.setBounds (row2.removeFromRight (90));
}
} // namespace wuv
