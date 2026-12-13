// Moving a file or folder to the Recycle Bin on Windows (2.20.0): the shell's own operation with "allow undo", so it
// can be put back, as the Mac's Trash (Trash.mm).
#include "Trash.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <string>

namespace sc
{
bool moveToTrash (const std::filesystem::path& p)
{
    std::wstring from = std::filesystem::absolute (p).wstring();
    from.push_back (L'\0');   // the list ends with two NULs
    SHFILEOPSTRUCTW op {};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    return ::SHFileOperationW (&op) == 0 && ! op.fAnyOperationsAborted;
}
} // namespace sc
