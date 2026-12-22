#!/bin/bash
# Makes Wuv-<version>-Windows.zip on GitHub's Windows machines (.github/workflows/wuv.yml): one Inno Setup installer
# holding the x64 and Arm64 builds, a READ ME FIRST, the licences and the Getting Started guide (from the macOS job).
#
#   Wuv/Tools/make_windows_installer.sh <x64 folder> <arm64 folder> <guide pdf> <output folder>
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
GUIDE="$3"; OUT="$4"
for d in "$1" "$2"; do [[ -f "$d/Wuv.exe" ]] || { echo "error: no Wuv.exe in $d" >&2; exit 1; }; done
# (a PC without Microsoft's Visual C++ runtime must start it too: the runtime is built in)
python "$ROOT/../.github/check_windows_runtime.py" "$1" "$2"
X64="$(cygpath -w "$(cd "$1" && pwd)")"; ARM="$(cygpath -w "$(cd "$2" && pwd)")"   # absolute: Inno Setup reads paths from the .iss's folder
VERSION="$(sed -n 's/^project(Wuv VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[[ -s "$GUIDE" ]] || { echo "error: no guide at $GUIDE" >&2; exit 1; }
ISCC="/c/Program Files (x86)/Inno Setup 6/ISCC.exe"
[[ -x "$ISCC" ]] || { choco install innosetup -y --no-progress >/dev/null; }
[[ -x "$ISCC" ]] || { echo "error: Inno Setup isn't installed" >&2; exit 1; }

WORK="$(mktemp -d)"
FOLDER="$WORK/Wuv $VERSION"
mkdir -p "$FOLDER" "$OUT"
OUT="$(cd "$OUT" && pwd)"   # (absolute: the zip is made from inside the work folder)
# (MSYS_NO_PATHCONV: Git's bash would otherwise turn the "/D..." switches into paths)
mkdir -p "$WORK/guide"
cp "$GUIDE" "$WORK/guide/Wuv - Getting Started.pdf"
MSYS_NO_PATHCONV=1 "$ISCC" /Q "/DVersion=$VERSION" "/DGuideDir=$(cygpath -w "$WORK/guide")" "/DX64Dir=$X64" "/DArm64Dir=$ARM" "/DOutDir=$(cygpath -w "$FOLDER")" \
    "$(cygpath -w "$ROOT/Tools/wuv.iss")"
[[ -f "$FOLDER/Wuv $VERSION Setup.exe" ]] || { echo "error: Inno Setup made no installer" >&2; exit 1; }
cp "$GUIDE" "$FOLDER/Wuv - Getting Started.pdf"
cp "$ROOT/Resources/Licences.txt" "$FOLDER/Licences.txt"
cat > "$FOLDER/READ ME FIRST.txt" <<TXT
Wuv $VERSION (by NY) - an audio file editor
=========================================

Requirements: Windows 10 or 11, 64-bit (Intel / AMD, or Arm). One installer covers both.

INSTALL
-------
1. Double-click "Wuv $VERSION Setup.exe".
2. Windows SmartScreen may say it "protected your PC", because the installer isn't signed with a paid certificate.
   Click "More info", then "Run anyway".
3. Follow the installer. It needs nothing else installed first. Wuv is then in the Start menu.

The first time you record, allow microphone access if Windows asks (Settings > Privacy & security > Microphone).

Then open "Wuv - Getting Started.pdf" (in this folder): a short illustrated guide to Wuv. It shows the Mac version:
on Windows, use Ctrl where it says Cmd, and Alt where it says Option. Audio Units (plug-ins) are a macOS feature.

UNINSTALL
---------
Settings > Apps > Installed apps > Wuv > Uninstall (Wuv's settings: %APPDATA%\\NY\\Wuv).
TXT
ZIP="$OUT/Wuv-$VERSION-Windows.zip"
rm -f "$ZIP"
(cd "$WORK" && 7z a -tzip -bd "$(cygpath -w "$ZIP")" "Wuv $VERSION" >/dev/null)
LISTING="$(7z l "$(cygpath -w "$ZIP")")"
for f in "Setup.exe" "Wuv - Getting Started.pdf" "Licences.txt" "READ ME FIRST.txt"; do
    grep -q "$f" <<<"$LISTING" || { echo "error: $f is not in the zip" >&2; exit 1; }
done
echo "Installer: $ZIP"
