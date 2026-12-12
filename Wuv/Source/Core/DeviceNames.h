#pragma once
// 0.30.0 (the owner): device names not worth offering - macOS sometimes lists a device it can't name ("Unknown",
// "<unknown>", "Unknown Device") or one with no name at all.
#include "Text.h"

namespace wuv
{
inline bool isHiddenDeviceName (std::string_view name)
{
    const auto n = text::trim (name);
    return n.empty() || text::containsIgnoringCase (n, "unknown") || text::containsIgnoringCase (n, "unnamed");
}
} // namespace wuv
