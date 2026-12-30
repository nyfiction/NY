#include "Skin.h"
#include "SkinFiles.h"
#include <array>
#include <cstdint>
#include <string_view>

namespace jung::window::skin
{
namespace
{
    // Decoded once, when the layout is first shown; shared by every open window. Never freed: the pictures outlive the
    // last window whatever the order things are torn down in.
    const eacp::Graphics::Image& picture (Layout layout)
    {
        static auto& images = *new std::array<eacp::Graphics::Image, 4>;
        static constexpr std::string_view names[] { "drums.jpg", "bass.jpg", "groove.jpg", "jungbass.jpg" };
        auto& image = images[(size_t) layout];
        if (! image.isValid())
            for (const auto& f : skinfiles::all())
                if (f.name == names[(size_t) layout])
                    image = eacp::Graphics::Image::decode (reinterpret_cast<const std::uint8_t*> (f.data), f.size);
        return image;
    }
}

void draw (Painter& g, const Box& window, Layout layout)
{
    g.fillAll (matte.value_or (colours::background));
    if (! matte)
        g.drawImage (picture (layout), window);
}
} // namespace jung::window::skin
