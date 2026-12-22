// Windows only: loads a built Ox.vst3 or OxLite.vst3 the way a music app does and asks its factory what it holds
// (.github/workflows/ox.yml runs it on both, on each build). Exit 0: it loaded, said what it is, and was let go again.
//
//   OxLoadTest <path to Contents\<arch>-win\Ox.vst3 (or OxLite.vst3)>
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace
{
// The few pieces of the VST 3 interface this needs, by their published layout (a factory is a COM-style object).
struct FactoryInfo
{
    char vendor[64], url[256], email[128];
    int flags;
};
struct ClassInfo
{
    char cid[16];
    int cardinality;
    char category[32], name[64];
};
struct Factory
{
    virtual long __stdcall queryInterface(const char*, void**) = 0;
    virtual unsigned long __stdcall addRef() = 0;
    virtual unsigned long __stdcall release() = 0;
    virtual long __stdcall getFactoryInfo(FactoryInfo*) = 0;
    virtual int __stdcall countClasses() = 0;
    virtual long __stdcall getClassInfo(int, ClassInfo*) = 0;
};
} // namespace

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::fprintf(stderr, "usage: OxLoadTest <Ox.vst3 or OxLite.vst3 file>\n");
        return 2;
    }
    auto* module = LoadLibraryExA(argv[1], nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module)
    {
        std::fprintf(stderr, "FAIL: Windows can't load %s (error %lu)\n", argv[1], GetLastError());
        return 1;
    }
    using Init = bool (*)();
    using Get = Factory* (*)();
    auto init = reinterpret_cast<Init>(GetProcAddress(module, "InitDll"));
    auto exit = reinterpret_cast<Init>(GetProcAddress(module, "ExitDll"));
    auto get = reinterpret_cast<Get>(GetProcAddress(module, "GetPluginFactory"));
    if (!get)
    {
        std::fprintf(stderr, "FAIL: no GetPluginFactory in %s\n", argv[1]);
        return 1;
    }
    if (init && !init())
    {
        std::fprintf(stderr, "FAIL: InitDll said no\n");
        return 1;
    }
    auto* factory = get();
    if (!factory)
    {
        std::fprintf(stderr, "FAIL: GetPluginFactory gave nothing\n");
        return 1;
    }
    FactoryInfo info {};
    factory->getFactoryInfo(&info);
    int classes = factory->countClasses();
    bool effect = false;
    for (int i = 0; i < classes; ++i)
    {
        ClassInfo c {};
        if (factory->getClassInfo(i, &c) == 0)
        {
            std::printf("  class %d: %.64s (%.32s)\n", i, c.name, c.category);
            effect = effect || std::strcmp(c.category, "Audio Module Class") == 0;
        }
    }
    factory->release();
    if (exit)
        exit();
    FreeLibrary(module);
    std::printf("%s: vendor %.64s, %d classes\n", effect ? "OK" : "FAIL", info.vendor, classes);
    return effect ? 0 : 1;
}
