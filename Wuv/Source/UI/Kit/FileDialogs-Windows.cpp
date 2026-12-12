// FileDialogs.h on Windows (1.0.28): the system's Open / Choose Folder dialog (IFileOpenDialog), eacp's Save dialog,
// the Recycle Bin, and the files Wuv was started with (a double-click on a file, Open With) as "open documents".
#if defined (_WIN32)
#include "FileDialogs.h"
#include "Kit.h"
#include <eacp/Core/App/App.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <cstdlib>

using Microsoft::WRL::ComPtr;

namespace wuv::ui
{
namespace
{
int openCount = 0;
std::wstring wide (const std::string& s)
{
    if (s.empty()) return {};
    const int n = MultiByteToWideChar (CP_UTF8, 0, s.data(), (int) s.size(), nullptr, 0);
    std::wstring w ((size_t) n, L'\0');
    MultiByteToWideChar (CP_UTF8, 0, s.data(), (int) s.size(), w.data(), n);
    return w;
}
} // namespace

bool chooserOpen() { return openCount > 0; }

void onOpenDocuments (PathsChosen handler)
{
    std::vector<std::filesystem::path> files;
    int count = 0;
    if (LPWSTR* args = CommandLineToArgvW (GetCommandLineW(), &count))
    {
        for (int i = 1; i < count; ++i)
            if (args[i][0] != L'-') files.push_back (std::filesystem::path (args[i]));
        LocalFree (args);
    }
    if (files.empty() || ! handler) return;
    callAsync ([handler, files] { handler (files); });
}

bool moveToTrash (const std::filesystem::path& p)
{
    std::wstring from = std::filesystem::absolute (p).wstring();
    from.push_back (L'\0');   // a list ends with two zeros
    SHFILEOPSTRUCTW op {};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    return SHFileOperationW (&op) == 0 && ! op.fAnyOperationsAborted;
}

void chooseToOpen (const OpenSpec& spec, PathsChosen done)
{
    std::vector<std::filesystem::path> chosen;
    const HRESULT com = CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ComPtr<IFileOpenDialog> dialog;
    if (SUCCEEDED (CoCreateInstance (CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS (&dialog))))
    {
        FILEOPENDIALOGOPTIONS options = 0;
        dialog->GetOptions (&options);
        options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
        if (spec.multiple) options |= FOS_ALLOWMULTISELECT;
        if (spec.folders) options |= FOS_PICKFOLDERS;
        dialog->SetOptions (options);
        if (! spec.title.empty()) dialog->SetTitle (wide (spec.title).c_str());
        std::wstring pattern, label;
        if (! spec.extensions.empty() && ! spec.folders)
        {
            for (const auto& e : spec.extensions) pattern += (pattern.empty() ? L"*." : L";*.") + wide (e);
            label = L"Audio files";
            const COMDLG_FILTERSPEC filters[] = { { label.c_str(), pattern.c_str() }, { L"All files", L"*.*" } };
            dialog->SetFileTypes (2, filters);
        }
        if (! spec.startIn.empty())
        {
            ComPtr<IShellItem> folder;
            if (SUCCEEDED (SHCreateItemFromParsingName (spec.startIn.wstring().c_str(), nullptr, IID_PPV_ARGS (&folder))))
                dialog->SetFolder (folder.Get());
        }
        ++openCount;
        const HRESULT shown = dialog->Show (GetActiveWindow());
        --openCount;
        ComPtr<IShellItemArray> items;
        if (SUCCEEDED (shown) && SUCCEEDED (dialog->GetResults (&items)))
        {
            DWORD count = 0;
            items->GetCount (&count);
            for (DWORD i = 0; i < count; ++i)
            {
                ComPtr<IShellItem> item;
                PWSTR path = nullptr;
                if (SUCCEEDED (items->GetItemAt (i, &item)) && SUCCEEDED (item->GetDisplayName (SIGDN_FILESYSPATH, &path)))
                {
                    chosen.push_back (std::filesystem::path (path));
                    CoTaskMemFree (path);
                }
            }
        }
    }
    if (SUCCEEDED (com)) CoUninitialize();
    callAsync ([done = std::move (done), chosen] { done (chosen); });
}

void chooseToSave (const SaveSpec& spec, PathsChosen done)
{
    eacp::Apps::FileSaveOptions o;
    o.title = spec.title;
    o.suggestedName = spec.suggestedName;
    o.initialDirectory = spec.startIn.string();
    for (const auto& e : spec.extensions) o.allowedExtensions.push_back (e);
    ++openCount;
    eacp::Apps::chooseSaveFileAsync (o, [done = std::move (done)] (const std::optional<std::string>& chosen)
    {
        --openCount;
        std::vector<std::filesystem::path> paths;
        if (chosen) paths.push_back (std::filesystem::path (*chosen));
        done (std::move (paths));
    });
}
} // namespace wuv::ui
#endif
