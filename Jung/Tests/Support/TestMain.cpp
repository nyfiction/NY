// JungTests (1.1.0, plain C++): runs every suite (Tests/*.cpp), or only $JUNG_TEST_CATEGORY's.
//   JungTests [output folder]   (default <build>/test-output; never inside Google Drive)
// Exit code 0 = every check passed.

#include "TestKit.h"
#include "Helpers.h"
#include "../../Source/BuildPaths.h"
#include "../../Source/AddOns.h"
#include "../../Source/Catalog.h"
#include "../../Source/Text.h"
#include <cstdio>
#include <cstdlib>

int main (int argc, char** argv)
{
    namespace fs = std::filesystem;
    // 1.7.0: the suites test the whole catalog; JUNG_TEST_CATALOG=public tests the downloads' (the Catalog suite)
    jung::catalog::publicOnly() = jung::platform::env ("JUNG_TEST_CATALOG") == "public";
    // 1.7.1: add-on packs are read only in the AddOns run (JUNG_TEST_ADDONS=1; its suite writes the packs first)
    jung::addons::allowed() = jung::platform::env ("JUNG_TEST_ADDONS") == "1";
    fs::path out = argc > 1 ? fs::path (argv[1]) : jung::buildpaths::buildFolder() / "test-output";
    if (jung::buildpaths::inCloudDrive (out))
    {
        std::fprintf (stderr, "refused: the test output %s is inside Google Drive\n", out.string().c_str());
        return 2;
    }
    std::error_code ec;
    fs::create_directories (out, ec);
    jungtest::outputFolder() = out;
    for (const char* env : { "JUNG_BASS_GOLDEN", "JUNG_DRUM_GOLDEN" })
        if (const auto dir = jung::platform::env (env); ! dir.empty() && jung::buildpaths::inCloudDrive (dir))
        {
            std::fprintf (stderr, "refused: the golden renders (%s) are inside Google Drive\n", env);
            return 2;
        }

    // Every engine in the tests uses this generated library, not the installed one; user files go to temp folders.
    jungtest::createTestLibrary();
    setenv ("JUNG_SAMPLE_DIR", jungtest::testLibrary().c_str(), 1);
    for (auto [env, name] : { std::pair { "JUNG_USER_GROOVE_DIR", "JungTestUserGrooves" }, std::pair { "JUNG_USER_KIT_DIR", "JungTestUserKits" },
                              std::pair { "JUNG_USER_SAMPLE_DIR", "JungTestUserSamples" } })
    {
        const auto folder = jungtest::tempRoot() / name;
        fs::remove_all (folder, ec);
        setenv (env, folder.c_str(), 1);
    }
    return jungtest::Suite::runAll (jung::platform::env ("JUNG_TEST_CATEGORY")) == 0 ? 0 : 1;
}
