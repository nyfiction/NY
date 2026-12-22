#include <GuideButton/GuideButton.h>

#include <eacp/Core/Core.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#if defined(__APPLE__)
 #include <CoreFoundation/CoreFoundation.h>
#endif

namespace ny
{
namespace
{
std::filesystem::path ownResources()   // of the running program (a plug-in's is the music app's: nothing of ours there)
{
#if defined(__APPLE__)
    char path[4096];
    if (CFBundleRef bundle = CFBundleGetMainBundle())
        if (CFURLRef url = CFBundleCopyResourcesDirectoryURL (bundle))
        {
            const bool ok = CFURLGetFileSystemRepresentation (url, true, (UInt8*) path, sizeof (path));
            CFRelease (url);
            if (ok) return path;
        }
#endif
    return {};
}
std::filesystem::path sharedFolder()   // where the installers put the guides
{
#if defined(_WIN32)
    const char* files = std::getenv ("ProgramW6432");   // (the 64-bit folder)
    return std::filesystem::path (files != nullptr ? files : "C:\\Program Files") / "NY Plug-ins";
#else
    return "/Applications/NY Plug-ins";
#endif
}
} // namespace

std::string guideFile (const std::string& app)
{
    const std::string name = app + " - Getting Started.pdf";
    for (const auto& folder : { ownResources(), sharedFolder() })
    {
        std::error_code error;
        if (! folder.empty() && std::filesystem::is_regular_file (folder / name, error)) return (folder / name).string();
    }
    return {};
}

std::function<void (const std::string&)> GuideButton::opener;

GuideButton::GuideButton (std::string appName, std::string releasesRepo)
    : app (std::move (appName)), releases (std::move (releasesRepo))
{
    setInterceptsMouseClicks (true);
}

void GuideButton::open() const { openGuide (app, releases); }

void openGuide (const std::string& app, const std::string& releases)
{
    const std::string file = guideFile (app), page = "https://github.com/nyfiction/" + releases + "/releases/latest";
    if (GuideButton::opener) { GuideButton::opener (file.empty() ? page : file); return; }
    if (file.empty() || ! eacp::Files::openWithSystem (eacp::FilePath (file))) eacp::Apps::openExternalURL (page);
}

void GuideButton::paint (eacp::UI::Graphics& g)
{
    const auto b = getLocalBounds();
    const float d = std::min (b.w, b.h) - 2.0f;
    const eacp::UI::Rect circle { b.x + (b.w - d) / 2, b.y + (b.h - d) / 2, d, d };
    g.setColour (over ? ink : ring);
    g.drawRoundedRect (circle, d / 2, 1.2f);
    g.setColour (ink);
    if (font) g.setFont (font (d * 0.68f));
    g.drawText ("?", circle, eacp::UI::Justification::Centred);
}

void GuideButton::mouseUp (const eacp::UI::MouseEvent& e)
{
    if (getLocalBounds().contains (e.position)) open();
}
} // namespace ny
