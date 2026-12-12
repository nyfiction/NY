#include "SaveFolder.h"
#include "Kit/FileDialogs.h"

namespace wuv
{
namespace fs = std::filesystem;

fs::path temporaryRecordingsFolder (const Settings& settings) { return settings.getFile().parent_path() / "Recordings"; }

bool isTemporaryRecording (const fs::path& f, const Settings& settings)
{
    if (f.empty()) return false;
    const auto folder = fs::weakly_canonical (temporaryRecordingsFolder (settings));
    const auto parent = fs::weakly_canonical (f).parent_path();
    return parent == folder;
}

fs::path chosenSaveFolder (const Settings& settings)
{
    const fs::path p = settings.getValue ("saveFolder");
    std::error_code ec;
    return ! p.empty() && p.is_absolute() && fs::is_directory (p, ec) ? p : fs::path();
}

fs::path uniqueFileIn (const fs::path& folder, const std::string& name, const std::string& ext)
{
    std::error_code ec;
    auto f = folder / (name + ext);
    for (int n = 2; fs::exists (f, ec); ++n) f = folder / (name + " " + std::to_string (n) + ext);
    return f;
}

int trashLeftoverRecordings (const Settings& settings)
{
    int n = 0;
    std::error_code ec;
    for (fs::directory_iterator it (temporaryRecordingsFolder (settings), ec), end; ! ec && it != end; it.increment (ec))
        if (it->path().extension() == ".wav" && ui::moveToTrash (it->path())) ++n;
    return n;
}
} // namespace wuv
