#!/bin/bash
# Makes Chop-<version>-Windows.zip on GitHub's Windows machines (.github/workflows/chop.yml), as Mug Synth's: one Inno
# Setup installer (Tools/chop.iss) for the VST3 plug-in (x64 and Arm64 builds merged into one bundle) and the factory
# presets, a READ ME FIRST, the credits and licences and the Getting Started guide (the last three, and the factory
# presets, made by the macOS job: ChopTool runs there).
#
#   Chop/Tools/make_windows_installer.sh <x64 Chop.vst3> <arm64 Chop.vst3> <shared folder> <output folder>
#   (shared folder: "Factory Presets/", "Chop - Getting Started.pdf", "Credits and Licenses.txt")
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
X64="$1"; ARM="$2"; SHARED="$3"; OUT="$4"
for d in "$X64" "$ARM"; do
    compgen -G "$d/Contents/*-win/Chop.vst3" >/dev/null || { echo "error: no Windows VST3 build in $d" >&2; exit 1; }
done
VERSION="$(sed -n 's/^project(Chop VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
GUIDE="$SHARED/Chop - Getting Started.pdf"
CREDITS="$SHARED/Credits and Licenses.txt"
PRESETS="$SHARED/Factory Presets"
[[ -s "$GUIDE" ]] || { echo "error: no guide at $GUIDE" >&2; exit 1; }
[[ -s "$CREDITS" ]] || { echo "error: no credits at $CREDITS" >&2; exit 1; }
compgen -G "$PRESETS/*/preset.json" >/dev/null || { echo "error: no factory presets in $PRESETS" >&2; exit 1; }
ISCC="/c/Program Files (x86)/Inno Setup 6/ISCC.exe"
[[ -x "$ISCC" ]] || { choco install innosetup -y --no-progress >/dev/null; }
[[ -x "$ISCC" ]] || { echo "error: Inno Setup isn't installed" >&2; exit 1; }

WORK="$(mktemp -d)"
BUNDLE="$WORK/bundle/Chop.vst3"
FOLDER="$WORK/Chop $VERSION"
mkdir -p "$BUNDLE" "$FOLDER" "$OUT"
OUT="$(cd "$OUT" && pwd)"   # (absolute: the zip is made from inside the work folder)

# One bundle, both architectures: Contents/x86_64-win and Contents/arm64-win side by side (the VST3 bundle format).
cp -R "$X64/." "$BUNDLE/"
cp -R "$ARM/Contents/." "$BUNDLE/Contents/"
ls "$BUNDLE/Contents"
for a in x86_64-win arm64; do
    compgen -G "$BUNDLE/Contents/$a*/Chop.vst3" >/dev/null || { echo "error: the merged bundle lacks $a" >&2; exit 1; }
done
# (2.21.6: a PC without Microsoft's Visual C++ runtime must load it too: the runtime is built in)
python "$ROOT/../.github/check_windows_runtime.py" "$BUNDLE"

# (MSYS_NO_PATHCONV: Git's bash would otherwise turn the "/D..." switches into paths)
mkdir -p "$WORK/guide"
cp "$GUIDE" "$WORK/guide/Chop - Getting Started.pdf"
MSYS_NO_PATHCONV=1 "$ISCC" /Q "/DVersion=$VERSION" "/DGuideDir=$(cygpath -w "$WORK/guide")" "/DBundleDir=$(cygpath -w "$BUNDLE")" \
    "/DPresetsDir=$(cygpath -w "$(cd "$PRESETS" && pwd)")" \
    "/DLicenceFile=$(cygpath -w "$(cd "$(dirname "$CREDITS")" && pwd)/$(basename "$CREDITS")")" \
    "/DOutDir=$(cygpath -w "$FOLDER")" "$(cygpath -w "$ROOT/Tools/chop.iss")"
[[ -f "$FOLDER/Chop $VERSION Setup.exe" ]] || { echo "error: Inno Setup made no installer" >&2; exit 1; }
cp "$GUIDE" "$FOLDER/Chop - Getting Started.pdf"
cp "$CREDITS" "$FOLDER/Credits and Licenses.txt"
cat > "$FOLDER/READ ME FIRST.txt" <<TXT
Chop $VERSION (by NY) - turns recordings into playable samples
============================================================

A VST3 instrument plug-in for Windows. Requirements: Windows 10 or 11, 64-bit (Intel / AMD, or Arm), and a music
app that loads VST3 instruments. One installer covers both kinds of PC.

INSTALL
-------
1. Double-click "Chop $VERSION Setup.exe".
2. Windows SmartScreen may say it "protected your PC", because the installer isn't signed with a paid certificate.
   Click "More info", then "Run anyway".
3. Follow the installer. It needs nothing else installed first.

WHERE IT GOES
-------------
The plug-in:       C:\\Program Files\\Common Files\\VST3\\Chop.vst3
   That is the folder every VST3 music app looks in. Chop is listed there and in your music app under NY.
The presets:       C:\\ProgramData\\NY\\Chop\\Factory Presets
The guide:         C:\\Program Files\\NY Plug-ins\\Chop - Getting Started.pdf
   That folder holds only the guide (the small "?" in the Chop window opens it). The plug-in is not in it.

FINDING IT IN YOUR MUSIC APP
----------------------------
Chop is an instrument: load it on an instrument (MIDI) track, not as an effect. If your music app was open, close it
and open it again. If Chop isn't listed, have the app scan its plug-ins again:
- Ableton Live: Preferences > Plug-ins: turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan".
  Chop is then under Plug-ins > VST3 > NY.
- Other apps: in their plug-in settings, make sure the folder above is scanned, then rescan.

Then open "Chop - Getting Started.pdf" (in this folder): a short illustrated guide. It shows the Mac version; on
Windows Chop runs inside your music app (there is no separate Chop app yet), and its folders are:
  your presets and settings   %APPDATA%\\NY\\Chop
  written samples             Downloads (or the folder you choose when writing)

UNINSTALL
---------
Settings > Apps > Installed apps > Chop (VST3 plug-in) > Uninstall. Your presets in %APPDATA%\\NY\\Chop stay; delete
that folder too if you want them gone.

CREDITS
-------
Chop was created by Nir Yaniv. It is built with MakeASound, the audio plug-in library by Eyal Amir, and his
libraries eacp, EA Data Structures, esimd, miro and resembed (MIT licence); Steinberg's VST 3 SDK (MIT licence);
miniaudio by David Reid; Signalsmith Stretch; and NY's own SampleCore, SamplePlay, EffectsCore, AudioInputsMS and
PerKeyPressure. Their licences are in "Credits and Licenses.txt". VST is a trademark of Steinberg Media Technologies
GmbH.
TXT
ZIP="$OUT/Chop-$VERSION-Windows.zip"
rm -f "$ZIP"
(cd "$WORK" && 7z a -tzip -bd "$(cygpath -w "$ZIP")" "Chop $VERSION" >/dev/null)
LISTING="$(7z l "$(cygpath -w "$ZIP")")"
for f in "Setup.exe" "Chop - Getting Started.pdf" "Credits and Licenses.txt" "READ ME FIRST.txt"; do
    grep -q "$f" <<<"$LISTING" || { echo "error: $f is not in the zip" >&2; exit 1; }
done
echo "Installer: $ZIP"
