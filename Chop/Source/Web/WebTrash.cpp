// Chop for the web: no Trash in a browser - a file or folder put "in the Trash" (an earlier Write's files) is removed.
#include "Platform/Trash.h"
#include <system_error>

namespace sc
{
bool moveToTrash (const std::filesystem::path& p)
{
    std::error_code ec;
    std::filesystem::remove_all (p, ec);
    return ! ec;
}
}
