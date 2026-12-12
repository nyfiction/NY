#include "DevPaths.h"
#include "Text.h"
#include <cstdlib>
#include <iostream>
#include "Platform.h"

namespace wuv
{
namespace fs = std::filesystem;

namespace
{
fs::path executablePath() { return platform::executablePath(); }
fs::path home() { return platform::homeFolder(); }
} // namespace

fs::path devOutputFolder()
{
    if (const char* env = std::getenv ("WUV_BUILD_DIR"); env != nullptr && fs::path (env).is_absolute())
        return fs::path (env);
    // <build>/Wuv_artefacts/Release/Wuv.app/Contents/MacOS/Wuv, <build>/WuvTests_artefacts/Release/WuvTests ...
    for (auto f = executablePath(); ! f.empty() && f != f.parent_path(); f = f.parent_path())
        if (text::endsWith (f.filename().string(), "_artefacts")) return f.parent_path();
    std::error_code ec;
    return fs::temp_directory_path (ec) / "Wuv";
}

bool isInGoogleDrive (const fs::path& f)
{
    const auto p = f.string();
    return text::contains (p, "/Library/CloudStorage/") || text::contains (p, "/Google Drive/") || text::contains (p, "/My Drive/")
        || text::containsIgnoringCase (p, "\\My Drive\\");   // (Windows: G:\My Drive\...)
}

bool temporaryOutputAllowed (const fs::path& f, const std::string& what)
{
    if (! isInGoogleDrive (f)) return true;
    std::cerr << "error: refusing to write " << what << " into Google Drive: " << f.string() << "\n"
              << "       (temporary output belongs in the build folder, ~/Library/Caches/NY Builds/Wuv - see Tools/paths.sh)"
              << std::endl;
    return false;
}

fs::path devOutputFile (const std::string& path, const std::string& subfolder)
{
    if (fs::path (path).is_absolute()) return fs::path (path);
    if (text::startsWith (path, "~/")) return home() / path.substr (2);
    return devOutputFolder() / subfolder / path;
}
} // namespace wuv
