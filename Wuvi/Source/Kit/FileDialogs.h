#pragma once
// macOS's own Open / Save / Choose Folder panels (0.45.0), answered later on the message thread.
// Every list of paths is empty when the person cancelled.
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace wuvi::ui
{
using PathsChosen = std::function<void (std::vector<std::filesystem::path>)>;
struct OpenSpec
{
    std::string title;
    std::filesystem::path startIn;
    std::vector<std::string> extensions;   // "wav", "mp3" ... (none: any file)
    bool multiple = false;
    bool folders = false;                  // choose folders instead of files
};
void chooseToOpen (const OpenSpec&, PathsChosen);
struct SaveSpec
{
    std::string title;
    std::filesystem::path startIn;
    std::string suggestedName;
    std::vector<std::string> extensions;
};
void chooseToSave (const SaveSpec&, PathsChosen);   // asks before replacing a file (macOS does)
bool moveToTrash (const std::filesystem::path&);   // false if it couldn't
// Files Finder asks the app to open (double-click, drop on the Dock icon, Open With): calls `handler` with them
void onOpenDocuments (PathsChosen handler);
// Whether a chooser is open (the snapshot mode never opens one)
bool chooserOpen();
} // namespace wuvi::ui
