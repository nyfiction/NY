// 1.4.0: the window's metal (Source/Window/Skin.h): the three pictures are there, and their plates lie where the window
// puts its strips and sections (when something moves, Skin/panels.py and the pictures must follow).

#include "../Support/Helpers.h"
#include "../Support/TestKit.h"
#include "../../Source/Window/JungWindow.h"
#include "../../Source/Window/Kit/Snapshot.h"
#include "SkinFiles.h"

using namespace jungtest;

namespace
{
struct SkinSuite final : Suite
{
    SkinSuite() : Suite ("The window's metal", "R24") {}

    // The mean brightness of a small place in a picture whose pixels are k per design unit.
    static float brightness (const eacp::Graphics::Image& image, float k, float x, float y, float w, float h)
    {
        double sum = 0.0;
        int n = 0;
        for (int py = (int) (y * k); py < (int) ((y + h) * k); ++py)
            for (int px = (int) (x * k); px < (int) ((x + w) * k); ++px, ++n)
            {
                const auto c = image.at (px, py);
                sum += (c.r + c.g + c.b) / 3.0;
            }
        return (float) (sum / std::max (1, n));
    }

    void run() override
    {
        jung::kit::setDesignScale (1.0f);
        section ("The pictures");
        check (skinfiles::all().size() == 4, "one per layout");
        for (const auto& f : skinfiles::all())
        {
            const auto image = eacp::Graphics::Image::decode (reinterpret_cast<const std::uint8_t*> (f.data), f.size);
            check (image.isValid() && image.width() == 2240 && image.height() == (f.name == "jungbass.jpg" ? 924 : 1274), std::string (f.name) + " at the size shown");
        }

        TestJung p;
        jung::window::Edits edits;
        jung::window::JungWindow w (p.engine, edits);
        w.setBounds (jung::kit::Box { 0, 0, jung::window::JungWindow::width, jung::window::JungWindow::height });

        // A plate is brighter than the dark gap beside it, at each place where the window leaves both free.
        auto plateBesideGap = [&] (const eacp::Graphics::Image& image, float plateRight, float y, const std::string& what)
        {
            const float plate = brightness (image, 1.0f, plateRight - 6.0f, y, 3.0f, 10.0f);
            const float gap = brightness (image, 1.0f, plateRight + 2.0f, y, 4.0f, 10.0f);
            check (plate > gap * 1.3f, what + ": plate " + std::to_string (plate) + ", gap " + std::to_string (gap));
        };
        auto strips = [&] (const eacp::Graphics::Image& image, int chosen)
        {
            for (int v = 0; v < 8; ++v)
                if (v != chosen)
                    plateBesideGap (image, 24.0f + (float) v * 137.0f + 129.0f, 235.0f, "strip " + std::to_string (v + 1));
        };
        section ("A drum voice");
        w.selectVoice (0);
        w.refreshNow();
        auto image = jung::kit::renderImage (w, 1.0f);
        strips (image, 0);
        for (float right : { 404.0f, 558.0f, 770.0f })
            plateBesideGap (image, right, 460.0f, "section ending at " + std::to_string ((int) right));
        for (float right : { 332.0f, 556.0f, 936.0f })
            plateBesideGap (image, right, 556.0f, "sequencer section ending at " + std::to_string ((int) right));
        section ("The bass");
        w.selectVoice (jung::numVoices);
        w.refreshNow();
        image = jung::kit::renderImage (w, 1.0f);
        strips (image, -1);
        for (float right : { 224.0f, 378.0f, 578.0f, 732.0f, 824.0f, 1032.0f })
            plateBesideGap (image, right, 460.0f, "section ending at " + std::to_string ((int) right));
        section ("The Groove editor");
        w.selectVoice (0);
        w.showGrooveEditor (true);
        w.refreshNow();
        image = jung::kit::renderImage (w, 1.0f);
        strips (image, 0);
        check (brightness (image, 1.0f, 600, 272, 200, 8) > 1.3f * brightness (image, 1.0f, 600, 259, 200, 3), "its plate");
        w.showGrooveEditor (false);
    }
};

SkinSuite skinSuite;
} // namespace
