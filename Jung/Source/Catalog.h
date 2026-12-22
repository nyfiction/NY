// 1.7.0 (the owner): the downloads have only the presets in Presets.h's publicPresetNames(), with their kits, their Grooves
// and the samples those play (Content/FactoryLibrary: libraryAllows). Every build of Jung and JungTool made for the
// downloads (JUNG_LOCAL_PRESETS 0) uses only that catalog; the owner's own builds use everything. The test program runs
// its suites on the whole catalog, and once more on the downloads' catalog (JUNG_TEST_CATALOG=public, the Catalog suite),
// so the switch is read when the lists are first built and never changes after.

#pragma once

namespace jung::catalog
{
inline bool& publicOnly()
{
    static bool only = ! JUNG_LOCAL_PRESETS;
    return only;
}
} // namespace jung::catalog
