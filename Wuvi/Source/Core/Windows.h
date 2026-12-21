#pragma once
// Finding a window source's window again (the owner, 2026-12-21). macOS gives a window a new number each time it's
// opened, so a source remembers what it looked like: its app, its title and its size (many plug-in windows have no
// title at all). Looked for only while its own window isn't there.
#include "Model.h"
#include <set>

namespace wuvi::windows
{
struct Info
{
    std::string id;         // macOS's number for it, as a source's `device`
    std::string app;        // its app's bundle id
    std::string appName;
    std::string title;      // empty: none
    int width = 0, height = 0;   // points
    int pid = 0;
    bool onScreen = false;
};

// As shown in the menus: "Some App: untitled window 1014 × 764"
std::string shownName (const std::string& appName, const std::string& title, int width, int height);
// The window the source has now (its number, still belonging to the same app); null: closed
const Info* current (const VideoSource&, const std::vector<Info>&);
// What it looks like now, kept in the source; true if anything changed
bool remember (VideoSource&, const Info&);
// The open window that is this source's, opened again: the same app and title (of several, the one of the same size);
// else the same app and size. `beside`: windows known to be others (they were open next to it). Two that fit equally:
// none (never a guess: it could be the wrong window in a recording), and `several` says so.
const Info* find (const VideoSource&, const std::vector<Info>&, const std::set<std::string>& beside, bool* several = nullptr);
} // namespace wuvi::windows
