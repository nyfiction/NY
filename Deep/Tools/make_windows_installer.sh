#!/bin/bash
# Makes Deep-<version>-Windows.zip on GitHub's Windows machines (.github/workflows/deep.yml): an Inno Setup installer for
# the VST3 plug-in (its bundle: the x64 and Arm64 builds merged), a READ ME FIRST, the licences and the Getting Started
# guide (made on the Mac). (Modelled on Ox's Tools/make_windows_installer.sh.)
#
#   Deep/Tools/make_windows_installer.sh <x64 VST3 folder> <arm64 VST3 folder> <guide folder> <output folder>
#   (each VST3 folder: the build's VST3/, holding Deep.vst3)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
X64="$1"; ARM="$2"; GUIDES="$3"; OUT="$4"
for d in "$X64" "$ARM"; do
    compgen -G "$d/Deep.vst3/Contents/*-win/Deep.vst3" >/dev/null || { echo "error: no Windows Deep.vst3 build in $d" >&2; exit 1; }
done
VERSION="$(sed -n 's/^project(Deep VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
GUIDE="Deep - Getting Started.pdf"
[[ -s "$GUIDES/$GUIDE" ]] || { echo "error: no guide $GUIDES/$GUIDE" >&2; exit 1; }
ISCC="/c/Program Files (x86)/Inno Setup 6/ISCC.exe"
[[ -x "$ISCC" ]] || { choco install innosetup -y --no-progress >/dev/null; }
[[ -x "$ISCC" ]] || { echo "error: Inno Setup isn't installed" >&2; exit 1; }

WORK="$(mktemp -d)"
FOLDER="$WORK/Deep $VERSION"
mkdir -p "$FOLDER" "$OUT"
OUT="$(cd "$OUT" && pwd)"   # (absolute: the zip is made from inside the work folder)

# One bundle, both architectures: Contents/x86_64-win and Contents/arm64-win side by side (the VST3 format)
B="$WORK/bundles/Deep.vst3"
mkdir -p "$B"
cp -R "$X64/Deep.vst3/." "$B/"
cp -R "$ARM/Deep.vst3/Contents/." "$B/Contents/"
for a in x86_64-win arm64; do
    compgen -G "$B/Contents/$a*/Deep.vst3" >/dev/null || { echo "error: the merged bundle lacks $a" >&2; exit 1; }
done
# (a PC without Microsoft's Visual C++ runtime must load it too: the runtime is built in)
python "$ROOT/../.github/check_windows_runtime.py" "$B"

cp "$ROOT/docs/licenses.txt" "$WORK/Licenses.txt"
# (MSYS_NO_PATHCONV: Git's bash would otherwise turn the "/D..." switches into paths)
mkdir -p "$WORK/guide"
cp "$GUIDES/$GUIDE" "$WORK/guide/Deep - Getting Started.pdf"
MSYS_NO_PATHCONV=1 "$ISCC" /Q "/DVersion=$VERSION" "/DGuideDir=$(cygpath -w "$WORK/guide")" "/DDeepDir=$(cygpath -w "$B")" \
    "/DLicenceFile=$(cygpath -w "$WORK/Licenses.txt")" "/DOutDir=$(cygpath -w "$FOLDER")" "$(cygpath -w "$ROOT/Tools/deep.iss")"
SETUP="Deep $VERSION Setup.exe"
[[ -f "$FOLDER/$SETUP" ]] || { echo "error: Inno Setup made no installer" >&2; exit 1; }
cp "$GUIDES/$GUIDE" "$FOLDER/"
cp "$WORK/Licenses.txt" "$FOLDER/Licenses.txt"
cat > "$FOLDER/READ ME FIRST.txt" <<TXT
Deep $VERSION - a bass shaper (VST3 effect) by NY
===============================================

Deep follows every note of a bass line and gives it what it lacks: fuller lows, smoother mids, even loudness. For bass
guitar and other bass parts, sung ones included.

Requirements: Windows 10 or 11, 64-bit (Intel / AMD, or Arm), and a music app that loads VST3 effects. One installer
covers both kinds of PC.

INSTALL
-------
1. Double-click "$SETUP".
2. Windows SmartScreen may say it "protected your PC", because the installer isn't signed with a paid certificate.
   Click "More info", then "Run anyway".
3. Follow the installer. It needs nothing else installed first.

WHERE IT GOES
-------------
The plug-in:  C:\\Program Files\\Common Files\\VST3\\Deep.vst3
   That is the folder every VST3 music app looks in. Deep is listed there and in your music app under NY.
The guide:    C:\\Program Files\\NY Plug-ins\\$GUIDE
   That folder holds only the guide (the small "?" in the Deep window opens it). The plug-in is not in it.

FINDING IT IN YOUR MUSIC APP
----------------------------
If your music app was open, close it and open it again, then insert Deep as an effect on the bass track.
For bass guitar, choose a preset under GUITAR.
If it isn't listed, have the app scan its plug-ins again:
- Ableton Live: Preferences > Plug-ins: turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan".
- Other apps: in their plug-in settings, make sure the folder above is scanned, then rescan.

Then open the guide (in this folder too):
    "$GUIDE"  - the controls, the presets, MATCH
(The guide shows the Mac version; the Windows plug-in is the same.)

UNINSTALL
---------
Settings > Apps > Installed apps > Deep (VST3 plug-in) > Uninstall.

CREDITS
-------
Deep was created by Nir Yaniv. It is built with MakeASound, the audio plug-in library by Eyal Amir, and his libraries
eacp, Miro, EADataStructures, ESIMD and ResEmbed (MIT licence); Steinberg's VST 3 SDK (MIT licence); and NY's own
EffectsCore, MeterViews and PresetViews. Their licences are in Licenses.txt. VST is a trademark of
Steinberg Media Technologies GmbH.
TXT
ZIP="$OUT/Deep-$VERSION-Windows.zip"
rm -f "$ZIP"
(cd "$WORK" && 7z a -tzip -bd "$(cygpath -w "$ZIP")" "Deep $VERSION" >/dev/null)
LISTING="$(7z l "$(cygpath -w "$ZIP")")"
for f in "Setup.exe" "$GUIDE" "Licenses.txt" "READ ME FIRST.txt"; do
    grep -q "$f" <<<"$LISTING" || { echo "error: $f is not in the zip" >&2; exit 1; }
done
echo "Installer: $ZIP"
