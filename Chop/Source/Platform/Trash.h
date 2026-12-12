// Moving a file or folder to the Trash (Finder's: it can be put back), for Chop's plain C++ code (1.2.0).
#pragma once
#include <filesystem>

namespace sc
{
bool moveToTrash (const std::filesystem::path&);
}
