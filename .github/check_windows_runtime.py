#!/usr/bin/env python3
"""Fails when a Windows build needs Microsoft's Visual C++ runtime files (MSVCP140.dll, VCRUNTIME140.dll, ...).

Not every PC has them, and a plug-in that lacks one is silently skipped by the music app. The apps build the runtime in
instead (CMAKE_MSVC_RUNTIME_LIBRARY = MultiThreaded). Run it on what is shipped:

    python .github/check_windows_runtime.py <file or folder> ...

It looks at every Windows program file (.exe, .dll, .vst3 ...) in the folders, whatever its name ends with.
"""
import os
import re
import struct
import sys

RUNTIME = re.compile(r"^(msvcp|vcruntime|msvcr|concrt|vcomp|vccorlib)\d+.*\.dll$|^ucrtbased\.dll$", re.I)


def needed(path):
    """The DLL names a program file asks Windows for (loaded at once or on demand); None: not a program file."""
    with open(path, "rb") as f:
        b = f.read()
    if b[:2] != b"MZ" or len(b) < 0x40:
        return None
    pe = struct.unpack_from("<I", b, 0x3C)[0]
    if b[pe:pe + 4] != b"PE\0\0":
        return None
    count, optsize = struct.unpack_from("<H", b, pe + 6)[0], struct.unpack_from("<H", b, pe + 20)[0]
    opt = pe + 24
    dirs = opt + (112 if struct.unpack_from("<H", b, opt)[0] == 0x20B else 96)
    sections = [struct.unpack_from("<4I", b, opt + optsize + 40 * i + 8) for i in range(count)]

    def at(rva):
        for vsize, va, rsize, raw in sections:
            if va <= rva < va + max(vsize, rsize):
                return rva - va + raw
        raise ValueError(f"{path}: a broken address")

    names = []
    for index, size, field in ((1, 20, 12), (13, 32, 4)):       # the import and the delay-import tables
        rva = struct.unpack_from("<I", b, dirs + 8 * index)[0]
        if not rva:
            continue
        p = at(rva)
        while name := struct.unpack_from("<I", b, p + field)[0]:
            s = at(name)
            names.append(b[s:b.index(b"\0", s)].decode("ascii", "replace"))
            p += size
    return names


def main(args):
    files = []
    for a in args:
        if os.path.isdir(a):
            files += [os.path.join(d, n) for d, _, ns in os.walk(a) for n in ns]
        elif os.path.isfile(a):
            files.append(a)
        else:
            sys.exit(f"error: {a} is not there")
    checked = bad = 0
    for path in sorted(files):
        names = needed(path)
        if names is None:
            continue
        checked += 1
        missing = sorted({n for n in names if RUNTIME.match(n)})
        bad += bool(missing)
        print(f"{'NEEDS ' + ', '.join(missing) if missing else 'ok'}: {path}")
    if not checked:
        sys.exit("error: no Windows program file found to check")
    if bad:
        sys.exit(f"error: {bad} of {checked} need runtime files that a PC may not have")
    print(f"OK: {checked} checked, none needs Microsoft's runtime files")


if __name__ == "__main__":
    main(sys.argv[1:] or sys.exit(__doc__))
