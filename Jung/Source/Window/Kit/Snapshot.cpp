#include "Snapshot.h"
#include "../../Text.h"

namespace jung::kit
{
// ------------------------------------------------------------------------------------------ snapshots
eacp::Graphics::Image renderImage (Component& c, float scale)
{
    auto* parent = c.getParentComponent();
    const auto bounds = c.getBox();
    if (parent != nullptr) parent->removeChildComponent (c);
    Component placeholder;   // (declared first: it outlives the host, which holds it last)
    eacp::UI::ComponentHost host;
    host.setFontPointSize (13.f);
    host.setFontFamily (eacp::UI::defaultUIFontFamily());
    host.setBackgroundColour (argb (0xff1b1d22));
    host.setRootComponent (c);
    const float k = designScale();
    host.setBounds ({ 0.f, 0.f, std::max (1.f, bounds.w * k), std::max (1.f, bounds.h * k) });
    host.resized();
    host.renderToImage (scale);   // (the first frame lays out paths and text; the second draws them)
    auto image = host.renderToImage (scale);
    host.setRootComponent (placeholder);   // (lets go of c)
    if (parent != nullptr) parent->addAndMakeVisible (c);
    c.setBounds (bounds);
    return image;
}

bool snapshot (Component& c, const std::filesystem::path& png, float scale)
{
    auto image = renderImage (c, scale);
    if (! image.isValid()) return false;
    image.save (eacp::FilePath (jung::platform::utf8 (png)));
    return true;
}
} // namespace jung::kit
