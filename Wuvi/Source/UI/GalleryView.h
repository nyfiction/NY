#pragma once
// Every active shot at once, a card each: its picture, name, size, REC while recording; a click opens the shot.
#include "App.h"

namespace wuvi
{
class GalleryView : public ui::Component
{
public:
    explicit GalleryView (App&);
    void paint (ui::Painter&) override;
    void mouseDown (const ui::Mouse&) override;
    // The cards' picture boxes (for the previews' size)
    int pictureSide() const;
private:
    struct Card { std::string id; ui::Box box, picture; };
    std::vector<Card> cards() const;
    App& app;
};
} // namespace wuvi
