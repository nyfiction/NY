#include "Windows.h"
#include <cstdlib>

namespace wuvi::windows
{
std::string shownName (const std::string& appName, const std::string& title, int width, int height)
{
    auto name = title.empty() ? appName + ": untitled window " + std::to_string (width) + " \xC3\x97 " + std::to_string (height)
                              : appName + ": " + title;
    if (name.size() > 70) name = name.substr (0, 67) + "...";
    return name;
}

const Info* current (const VideoSource& v, const std::vector<Info>& list)
{
    for (const auto& w : list)
        if (w.id == v.device)
            // (a source from before 0.6.2 knows its app only by its shown name)
            return (v.windowApp.empty() ? v.deviceName.rfind (w.appName + ": ", 0) == 0 : v.windowApp == w.app) ? &w : nullptr;
    return nullptr;
}

bool remember (VideoSource& v, const Info& w)
{
    if (v.windowApp == w.app && v.windowTitle == w.title && v.windowW == w.width && v.windowH == w.height) return false;
    v.windowApp = w.app;
    v.windowTitle = w.title;
    v.windowW = w.width;
    v.windowH = w.height;
    return true;
}

const Info* find (const VideoSource& v, const std::vector<Info>& list, const std::set<std::string>& beside, bool* several)
{
    if (several != nullptr) *several = false;
    // the only one that fits, or none
    bool tie = false;
    auto only = [&] (auto fits) -> const Info*
    {
        const Info* found = nullptr;
        for (const auto& w : list)
        {
            if (! w.onScreen || beside.count (w.id) > 0 || ! fits (w)) continue;
            if (found != nullptr) { tie = true; return nullptr; }
            found = &w;
        }
        return found;
    };
    auto done = [&] (const Info* w) { if (w == nullptr && tie && several != nullptr) *several = true; return w; };
    if (v.windowApp.empty())
        return done (only ([&] (const Info& w) { return shownName (w.appName, w.title, w.width, w.height) == v.deviceName; }));
    auto sameSize = [&] (const Info& w) { return std::abs (w.width - v.windowW) <= 2 && std::abs (w.height - v.windowH) <= 2; };
    if (! v.windowTitle.empty())
    {
        auto sameTitle = [&] (const Info& w) { return w.app == v.windowApp && w.title == v.windowTitle; };
        if (const auto* w = only (sameTitle)) return w;
        if (tie) { tie = false; return done (only ([&] (const Info& w) { return sameTitle (w) && sameSize (w); })); }
    }
    return done (only ([&] (const Info& w) { return w.app == v.windowApp && w.title.empty() == v.windowTitle.empty() && sameSize (w); }));
}
} // namespace wuvi::windows
