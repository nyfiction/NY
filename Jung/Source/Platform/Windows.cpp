// Jung's platform code on Windows (1.3.0, the VST3): the steady clock, the MIDI inputs Jung opens itself for the two
// keyboards (WinMM), and the Recycle Bin. The Mac's are MidiInputs.mm and Trash.mm.
//
// WinMM opens a MIDI input for one program at a time on most Windows systems: while the music app holds a keyboard,
// Jung can't open it, and that input is skipped (KBD 2 then can't tell the keyboards apart by device).
#if defined (_WIN32)
#include "MidiInputs.h"
#include "../Text.h"
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <shellapi.h>

namespace jung
{
namespace platform
{
double millisecondsNow()
{
    static const double msPerTick = []
    {
        LARGE_INTEGER f {};
        QueryPerformanceFrequency (&f);
        return 1000.0 / (double) f.QuadPart;
    }();
    LARGE_INTEGER t {};
    QueryPerformanceCounter (&t);
    return (double) t.QuadPart * msPerTick;
}

bool moveToTrash (const std::filesystem::path& p)
{
    std::error_code ec;
    std::wstring from = std::filesystem::absolute (p, ec).wstring();
    if (ec)
        return false;
    from.push_back (L'\0');   // a list of names ends with two zeros
    SHFILEOPSTRUCTW op {};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    return SHFileOperationW (&op) == 0 && ! op.fAnyOperationsAborted;
}
} // namespace platform

namespace
{
    std::string inputName (UINT index)
    {
        MIDIINCAPSW caps {};
        if (midiInGetDevCapsW (index, &caps, sizeof (caps)) != MMSYSERR_NOERROR)
            return {};
        return platform::utf8 (std::filesystem::path (std::wstring (caps.szPname)));
    }
}

struct MidiInputWatcher::Impl
{
    struct Input
    {
        Impl* owner = nullptr;
        std::string name;
        HMIDIIN handle = nullptr;
    };

    NoteFn onNote;
    std::vector<std::unique_ptr<Input>> inputs;

    static void CALLBACK received (HMIDIIN, UINT message, DWORD_PTR instance, DWORD_PTR param1, DWORD_PTR)
    {
        if (message != MIM_DATA)
            return;
        const auto* input = reinterpret_cast<const Input*> (instance);
        const auto status = (uint8_t) (param1 & 0xff), note = (uint8_t) ((param1 >> 8) & 0x7f), velocity = (uint8_t) ((param1 >> 16) & 0x7f);
        if ((status & 0xf0) == 0x90 && velocity != 0)
            input->owner->onNote (input->name, note, (status & 15) + 1, platform::millisecondsNow());
    }
};

MidiInputWatcher::MidiInputWatcher (NoteFn onNote)
    : impl (std::make_unique<Impl>())
{
    impl->onNote = std::move (onNote);
    const UINT n = midiInGetNumDevs();
    for (UINT i = 0; i < n; ++i)
    {
        auto input = std::make_unique<Impl::Input>();
        input->owner = impl.get();
        input->name = inputName (i);
        if (midiInOpen (&input->handle, i, (DWORD_PTR) &Impl::received, (DWORD_PTR) input.get(), CALLBACK_FUNCTION) != MMSYSERR_NOERROR)
            continue;   // held by the music app (or gone)
        midiInStart (input->handle);
        impl->inputs.push_back (std::move (input));
    }
    opened = (int) n;   // the inputs there were (a new one plugged in later reopens the watcher)
}

MidiInputWatcher::~MidiInputWatcher()
{
    for (auto& input : impl->inputs)
    {
        midiInStop (input->handle);
        midiInReset (input->handle);
        midiInClose (input->handle);
    }
}

int MidiInputWatcher::deviceCount()
{
    return (int) midiInGetNumDevs();
}

std::vector<std::string> MidiInputWatcher::deviceNames()
{
    std::vector<std::string> out;
    const UINT n = midiInGetNumDevs();
    for (UINT i = 0; i < n; ++i)
        out.push_back (inputName (i));
    return out;
}
} // namespace jung
#endif
