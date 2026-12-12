#pragma once
// Markers and Regions (M5): every marker and region of the file in a table (number, name, start, end, length).
// Double-click a row (or Go To) to put the cursor there / select the region; Rename, Delete; add a marker at the
// cursor or a region from the selection; Export Regions. Follows the document as it changes (undo included).
#include "Kit/Widgets.h"
#include "Core/AudioDocument.h"
#include "Core/TimeFormat.h"

namespace wuv
{
class MarkerListDialog : public ui::Component
{
public:
    MarkerListDialog (AudioDocument&, TimeUnit);
    ~MarkerListDialog() override;
    static void show (AudioDocument&, TimeUnit, std::function<void()> onExportRegions);
    std::function<void()> onExportRegions, onClose;

    void paint (ui::Painter&) override;
    void resized() override;

private:
    class Table;   // the list itself (a header, rows, one selected)
    AudioDocument& doc;
    TimeUnit unit;
    std::unique_ptr<Table> table;
    ui::Label summary;
    ui::TextButton goTo { "Go To" }, rename { "Rename..." }, remove { "Delete" }, addMarker { "Add Marker" },
                   addRegion { "Region from Selection" }, exportRegions { "Export Regions..." }, close { "Close" };

    void selectedRowChanged();
    int watchId = 0;
    bool refreshPending = false;
    ui::Watch lifetime;   // (the document's notices and answers arrive later, maybe after the window is gone)
    void refresh();
    const Marker* selectedMarker() const;
    void goToRow (int row);
    friend class Table;
};
} // namespace wuv
