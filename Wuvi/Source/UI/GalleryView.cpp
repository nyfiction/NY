#include "GalleryView.h"
#include "ShotList.h"
#include <cmath>

namespace wuvi
{
GalleryView::GalleryView (App& a) : app (a) {}

std::vector<GalleryView::Card> GalleryView::cards() const
{
    std::vector<Card> out;
    auto& p = const_cast<App&> (app).project();
    const int n = p.activeCount();
    if (n == 0) return out;
    const int cols = n <= 1 ? 1 : (n <= 4 ? 2 : 3);
    const int rows = (n + cols - 1) / cols;
    const float g = 16;
    const float cw = (getWidth() - g * (cols - 1)) / cols;
    const float ch = std::min ((getHeight() - g * (rows - 1)) / rows, cw * 0.75f + 46);
    int i = 0;
    for (const auto& s : p.shots)
    {
        if (! s.active) continue;
        Card c;
        c.id = s.id;
        c.box = { (i % cols) * (cw + g), (i / cols) * (ch + g), cw, ch };
        c.picture = c.box.reduced (10).withTrimmedBottom (40);
        out.push_back (c);
        ++i;
    }
    return out;
}

int GalleryView::pictureSide() const
{
    const auto c = cards();
    if (c.empty()) return 480;
    return (int) std::max (c[0].picture.w, c[0].picture.h) * 2;   // (Retina pixels)
}

void GalleryView::paint (ui::Painter& g)
{
    const auto list = cards();
    if (list.empty())
    {
        g.setColour (colours::muted);
        g.setFont (uiFont (15));
        g.drawText ("No shot is active: turn one on in the list on the left", getLocalBox(), ui::Align::centred);
        return;
    }
    auto* current = app.currentShot();
    for (const auto& c : list)
    {
        const auto* s = app.project().findShot (c.id);
        if (s == nullptr) continue;
        g.setColour (colours::panel);
        g.fillRoundedRect (c.box, 8);
        g.setColour (current != nullptr && current->id == c.id ? colours::accent : colours::line);
        g.drawRoundedRect (c.box.reduced (0.5f), 8, 1.0f);
        g.setColour (colours::lane);
        g.fillRoundedRect (c.picture, 4);
        drawShotThumbnail (g, app.preview (s->id), *s, c.picture.reduced (2));
        const float y = c.picture.getBottom() + 10;
        g.setColour (colours::text);
        g.setFont (uiFont (13, true));
        g.drawText (s->name, { c.box.x + 12, y, c.box.w - 140, 18 });
        g.setColour (colours::muted);
        g.setFont (uiFont (11));
        g.drawText (sizeText (s->width, s->height) + "  \xC2\xB7  " + std::to_string (s->video.size()) + " video, "
                    + std::to_string (s->audio.size()) + " audio", { c.box.x + 12, y + 17, c.box.w - 100, 14 });
        if (app.recording())
        {
            g.setColour (colours::danger);
            g.setFont (uiFont (10, true));
            g.drawText ("REC", { c.box.getRight() - 120, y + 2, 30, 16 });
        }
        const ui::Box open { c.box.getRight() - 70, y + 2, 58, 26 };
        g.setColour (colours::button);
        g.fillRoundedRect (open, 5);
        g.setColour (colours::border);
        g.drawRoundedRect (open.reduced (0.5f), 5, 1);
        g.setColour (colours::text);
        g.setFont (uiFont (12));
        g.drawText ("Open", open, ui::Align::centred);
    }
}

void GalleryView::mouseDown (const ui::Mouse& m)
{
    for (const auto& c : cards())
        if (c.box.contains (m.position))
        {
            app.selectShot (c.id);
            app.showGallery (false);
            return;
        }
}
} // namespace wuvi
