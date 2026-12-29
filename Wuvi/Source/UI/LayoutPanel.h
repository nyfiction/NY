#pragma once
// The Layout section (the owner, 2026-12-29, from a mockup): in the left column, between the shots and the shot's
// pictures. Every layout this shot can have (Core/Arrange options), drawn small with the shot's own cameras and
// screens (Engine::takeSourcePicture: every few seconds, as the looks). A click lays the shot out so; a click on the
// chosen one swaps its cameras, then its screens, when there are several (two small arrows on it say so). Moved by
// hand: none is chosen, and the next click puts the pictures back without a swap.
#include "App.h"
#include "Core/Arrange.h"
#include <map>

namespace wuvi
{
class LayoutPanel : public ui::Component
{
public:
    explicit LayoutPanel (App&);
    void resized() override;
    // After any change to the shot: which layouts there are, what each shows, which is chosen
    void refresh();
    // Takes the engine's new small pictures
    void takePictures();
    // Another project (its ids are the same ones: "v1" ...): the pictures are let go of
    void forget() { pictures.clear(); sequences.clear(); }
    // The height it wants for the shot shown (its layouts take one row or two)
    float wantedHeight() const;
    // A click on a layout
    void press (const std::string& id);
    // The Fit / Fill switch
    void setFill (bool);
    void paint (ui::Painter&) override;
    void mouseUp (const ui::Mouse&) override;
    void mouseMove (const ui::Mouse&) override;
    void mouseExit (const ui::Mouse&) override;

private:
    struct Item { std::string id, name; std::vector<VideoSource> video; arrange::Swap swap; };
    ui::Box cell (int) const;      // the small picture's place, its name under it
    int columns() const;
    float cellHeight() const;
    bool tall() const { return shotH > shotW; }
    App& app;
    ui::TextButton fit { "Fit" }, fill { "Fill" };
    std::vector<Item> items;
    std::string chosen;
    int shotW = 1920, shotH = 1080, hover = -1;
    std::map<std::string, SourcePicture> pictures;
    std::map<std::string, std::uint64_t> sequences;
};
} // namespace wuvi
