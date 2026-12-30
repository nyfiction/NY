#include "BassKitRow.h"
#include "Dialogs.h"
#include "../BassKits.h"
#include "../KitStore.h"

namespace jung::window
{
std::string withoutEdited (std::string s)
{
    if (const auto p = s.find (" (edited)"); p != std::string::npos) s = s.substr (0, p);
    return s;
}

BassKitRow::BassKitRow (Context& c) : context (c)
{
    styleButton (save);
    styleButton (remove);
    box.setTextWhenNothingSelected ("(custom)");
    box.setTooltip (c.engine.bassOnly ? "Bass kits: the bass's sound and settings, Jung's and your own. Choose the same one again to undo your changes"
                                      : "Bass kits: the bass's sound and settings, for any drum kit. \"Kit's own bass\" goes back to the drum kit's.");
    box.onChange = [this]
    {
        if (const int i = box.getSelectedId() - 1; i >= 0 && i < (int) itemIds.size())
        {
            context.engine.applyBassKit (itemIds[(size_t) i]);
            refresh();
            if (onChanged) onChanged();
        }
    };
    save.setTooltip (c.engine.bassOnly ? "Save the bass as it is now as a bass kit of your own (Jung has it too)" : "Save the bass as it is now as a user bass kit, for any drum kit");
    save.onClick = [this] { askName(); };
    remove.setTooltip ("Move this user bass kit to the Trash (its sample stays; songs keep their own bass)");
    remove.onClick = [this]
    {
        const auto bid = context.engine.getBassKitId();
        std::string name = bid;
        for (const auto& k : listUserBassKits())
            if (k.id == bid)
                name = k.name;
        context.dialogs->ask ("Delete user bass kit",
                     "Move the bass kit \"" + name + "\" to the Trash? The bass stays as it is, and its sample stays in User Samples.",
                     { { "Move to Trash", 1 }, { "Cancel", 0 } },
                     [this, bid] (int result)
                     {
                         if (result == 1)
                             context.engine.deleteBassKit (bid);
                         refresh();
                     });
    };
}

void BassKitRow::rebuild()
{
    auto& e = context.engine;
    listRevision = e.userBassKitRevision.load();
    listKitPointer = e.getKitBassKitId() + "|" + e.getKitId();
    box.clear();
    itemIds.clear();
    if (! e.bassOnly)   // (JungBass has no drum kit whose own bass it could be)
    {
        std::string own = "Kit's own bass";
        if (const auto* fb = findFactoryBassKit (e.getKitBassKitId()))
            own += "  (" + std::string (fb->name) + ")";
        itemIds.push_back ({});
        box.addItem (own, 1);
    }
    auto add = [this] (const FactoryBassKit& b)
    {
        itemIds.push_back (b.id);
        box.addItem (b.name, (int) itemIds.size());
    };
    if (e.bassOnly)
    {
        std::string category;
        for (const auto* b : bassKitsByCategory())
        {
            if (category != bassCategory (*b))
            {
                if (! category.empty())
                    box.addSeparator();
                box.addSectionHeading (category = bassCategory (*b));
            }
            add (*b);
        }
    }
    else
    {
        box.addSectionHeading ("Factory bass kits");
        for (const auto& b : factoryBassKits())
            add (b);
    }
    const auto user = listUserBassKits();
    if (! user.empty())
    {
        box.addSeparator();
        box.addSectionHeading (e.bassOnly ? "Your own" : "User bass kits");
        for (const auto& b : user)
        {
            itemIds.push_back (b.id);
            box.addItem (b.name, (int) itemIds.size());
        }
    }
}

void BassKitRow::refresh()
{
    auto& e = context.engine;
    if (listRevision != e.userBassKitRevision.load() || listKitPointer != e.getKitBassKitId() + "|" + e.getKitId())
        rebuild();
    const auto bid = e.getBassKitId();
    int item = 0;
    if (! bid.empty())
        if (const auto it = std::find (itemIds.begin(), itemIds.end(), bid); it != itemIds.end())
            item = (int) (it - itemIds.begin()) + 1;
    if (bid.empty() && ! e.bassOnly && isUserKitId (e.getKitId()))
        item = 1;   // a user kit's own saved bass
    if (item > 0 && e.isBassKitEdited())
    {
        const auto text = box.getItemText (item - 1) + " (edited)";
        if (box.getText() != text)
            box.setText (text);
    }
    else if (box.getSelectedId() != item || box.getText() != (item > 0 ? box.getItemText (item - 1) : std::string()))
        box.setSelectedId (item);
    remove.setEnabled (isUserBassKitId (bid) && item > 0);
}

void BassKitRow::askName()
{
    auto suggestion = withoutEdited (box.getText());
    if (const auto p = suggestion.find ("  ("); p != std::string::npos)
        suggestion = suggestion.substr (0, p);
    if (suggestion.empty() || suggestion == "(custom)" || suggestion == "Kit's own bass")
        suggestion = "My Bass";
    context.dialogs->askText ("Save bass kit", "A name for the bass as it is now:", suggestion, "Save",
                     [this] (int result, std::string name)
                     {
                         if (result != 1)
                             return;
                         std::string error;
                         if (context.engine.saveBassKitAs (name, error).empty())
                             context.dialogs->message ("Jung", "Could not save the bass kit: " + error, true);
                         refresh();
                     });
}
} // namespace jung::window
