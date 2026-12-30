// The BASS KIT row: the menu, SAVE BASS and DELETE (0.93.0; a class of its own since 1.11.0: Jung's window and JungBass's use
// it). Its owner adds and places the three and calls refresh now and then.

#pragma once

#include "Controls.h"

namespace jung::window
{
// "Pushy (edited)" -> "Pushy"
std::string withoutEdited (std::string);

class BassKitRow
{
public:
    explicit BassKitRow (Context&);
    kit::ComboBox box;
    kit::TextButton save { "SAVE BASS" }, remove { "DELETE" };
    std::function<void()> onChanged;   // another bass kit was chosen
    void refresh();
    void askName();

private:
    void rebuild();
    Context& context;
    std::vector<std::string> itemIds;   // item id - 1 -> bass kit id ("" = the kit's own)
    int listRevision = -1;
    std::string listKitPointer;
};
} // namespace jung::window
