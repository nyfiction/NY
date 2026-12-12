#pragma once
// Batch Process (M8): a list of files, the same steps for each (an effect chain, then Normalize), saved in one format
// to one folder. One file at a time on the message thread (a chain may hold Audio Units), the window staying alive
// between files; each file's result in the list.
#include "Kit/Widgets.h"
#include "Core/Batch.h"
#include "Core/Settings.h"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace wuv
{
class BatchWindow : public ui::Component, private ui::Timer
{
public:
    BatchWindow (Settings&, UserPresets&);
    ~BatchWindow() override;
    std::function<void()> onClose;
    void addFiles (const std::vector<std::filesystem::path>&);
    void start();
    bool isRunning() const { return running; }
    void paint (ui::Painter&) override;
    void resized() override;

private:
    Settings& settings;
    UserPresets& userPresets;
    struct Item { std::filesystem::path file; std::string state; bool ok = false; };
    std::vector<Item> items;
    class FileList;                  // the files and their results (several can be selected)
    std::unique_ptr<FileList> list;
    ui::ComboBox chain, normalize, format;
    ui::Label chainLabel { "Effects" }, normalizeLabel { "Then" }, formatLabel { "Save as" }, folderLine, suffixLabel { "Name ends with" }, summary;
    ui::TextField suffix;
    ui::TextButton add { "Add Files..." }, remove { "Remove" }, clear { "Clear" }, changeFolder { "Change..." }, go { "Start" }, close { "Close" };
    std::filesystem::path folder;
    std::vector<ChainPreset> chains;
    bool running = false;
    size_t next = 0;
    ui::Watch watch;   // (a file chooser answering after the window closed)

    void timerCallback() override;
    BatchSettings settingsFromUi() const;
    void refresh();
};
} // namespace wuv
