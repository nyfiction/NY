#!/bin/bash
# Makes MugSynth-<version>-Windows.zip on GitHub's Windows machines (.github/workflows/mug.yml): one Inno Setup installer
# for the VST3 plug-in (x64 and Arm64 builds merged into one bundle), a READ ME FIRST, the licences and the Getting
# Started guide (made by the macOS job).
#
#   "Mug Synth/Tools/make_windows_installer.sh" <x64 Mug Synth.vst3> <arm64 Mug Synth.vst3> <guide pdf> <output folder>
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
X64="$1"; ARM="$2"; GUIDE="$3"; OUT="$4"
for d in "$X64" "$ARM"; do
    compgen -G "$d/Contents/*-win/Mug Synth.vst3" >/dev/null || { echo "error: no Windows VST3 build in $d" >&2; exit 1; }
done
VERSION="$(sed -n 's/^project(MugSynth VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[[ -s "$GUIDE" ]] || { echo "error: no guide at $GUIDE" >&2; exit 1; }
ISCC="/c/Program Files (x86)/Inno Setup 6/ISCC.exe"
[[ -x "$ISCC" ]] || { choco install innosetup -y --no-progress >/dev/null; }
[[ -x "$ISCC" ]] || { echo "error: Inno Setup isn't installed" >&2; exit 1; }

WORK="$(mktemp -d)"
BUNDLE="$WORK/bundle/Mug Synth.vst3"
FOLDER="$WORK/Mug Synth $VERSION"
mkdir -p "$BUNDLE" "$FOLDER" "$OUT"
OUT="$(cd "$OUT" && pwd)"   # (absolute: the zip is made from inside the work folder)

# One bundle, both architectures: Contents/x86_64-win and Contents/arm64-win side by side (the VST3 bundle format).
cp -R "$X64/." "$BUNDLE/"
cp -R "$ARM/Contents/." "$BUNDLE/Contents/"
ls "$BUNDLE/Contents"
for a in x86_64-win arm64; do
    compgen -G "$BUNDLE/Contents/$a*/Mug Synth.vst3" >/dev/null || { echo "error: the merged bundle lacks $a" >&2; exit 1; }
done
# (a PC without Microsoft's Visual C++ runtime must load it too: the runtime is built in)
python "$ROOT/../.github/check_windows_runtime.py" "$BUNDLE"

cp "$ROOT/docs/licenses.txt" "$WORK/Licenses.txt"
# (MSYS_NO_PATHCONV: Git's bash would otherwise turn the "/D..." switches into paths)
mkdir -p "$WORK/guide"
cp "$GUIDE" "$WORK/guide/Mug Synth - Getting Started.pdf"
MSYS_NO_PATHCONV=1 "$ISCC" /Q "/DVersion=$VERSION" "/DGuideDir=$(cygpath -w "$WORK/guide")" "/DBundleDir=$(cygpath -w "$BUNDLE")" \
    "/DLicenceFile=$(cygpath -w "$WORK/Licenses.txt")" "/DOutDir=$(cygpath -w "$FOLDER")" \
    "$(cygpath -w "$ROOT/Tools/mug.iss")"
[[ -f "$FOLDER/Mug Synth $VERSION Setup.exe" ]] || { echo "error: Inno Setup made no installer" >&2; exit 1; }
cp "$GUIDE" "$FOLDER/Mug Synth - Getting Started.pdf"
cp "$WORK/Licenses.txt" "$FOLDER/Licenses.txt"
cat > "$FOLDER/READ ME FIRST.txt" <<TXT
Mug Synth $VERSION (by NY) - a stereo, dual-chain analog-style synthesizer
=======================================================================

A VST3 instrument plug-in for Windows. Requirements: Windows 10 or 11, 64-bit (Intel / AMD, or Arm), and a music
app that loads VST3 instruments. One installer covers both kinds of PC.

INSTALL
-------
1. Double-click "Mug Synth $VERSION Setup.exe".
2. Windows SmartScreen may say it "protected your PC", because the installer isn't signed with a paid certificate.
   Click "More info", then "Run anyway".
3. Follow the installer. It needs nothing else installed first.

WHERE IT GOES
-------------
The plug-in:  C:\\Program Files\\Common Files\\VST3\\Mug Synth.vst3
   That is the folder every VST3 music app looks in. Mug Synth is listed there and in your music app under NY.
The guide:    C:\\Program Files\\NY Plug-ins\\Mug Synth - Getting Started.pdf
   That folder holds only the guide (the small "?" in the Mug Synth window opens it). The plug-in is not in it.

FINDING IT IN YOUR MUSIC APP
----------------------------
Mug Synth is an instrument: load it on an instrument (MIDI) track, not as an audio effect.
If your music app was open, close it and open it again. If Mug Synth isn't listed, have the app scan its plug-ins again:
- Ableton Live: Preferences > Plug-ins: turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan".
  Mug Synth then appears under Plug-ins > NY; drag it onto a MIDI track.
- Other apps: in their plug-in settings, make sure the folder above is scanned, then rescan.

Then open "Mug Synth - Getting Started.pdf" (in this folder too): a short illustrated guide to the presets and controls.
Your own presets (SAVE AS) are kept in %APPDATA%\\NY\\Mug Synth\\User Presets.

UNINSTALL
---------
Settings > Apps > Installed apps > Mug Synth (VST3 plug-in) > Uninstall. Your User presets stay; delete that folder
too if you want them gone.

CREDITS
-------
Mug Synth was created by Nir Yaniv. It is built with MakeASound, the audio plug-in library by Eyal Amir, and his
libraries eacp, Miro, EADataStructures, ESIMD and ResEmbed (MIT licence); Steinberg's VST 3 SDK (MIT licence); and
NY's own EffectsCore and PerKeyPressure. Their licences are in Licenses.txt. VST is a trademark of Steinberg Media
Technologies GmbH.
TXT
ZIP="$OUT/MugSynth-$VERSION-Windows.zip"
rm -f "$ZIP"
(cd "$WORK" && 7z a -tzip -bd "$(cygpath -w "$ZIP")" "Mug Synth $VERSION" >/dev/null)
LISTING="$(7z l "$(cygpath -w "$ZIP")")"
for f in "Setup.exe" "Mug Synth - Getting Started.pdf" "Licenses.txt" "READ ME FIRST.txt"; do
    grep -q "$f" <<<"$LISTING" || { echo "error: $f is not in the zip" >&2; exit 1; }
done
echo "Installer: $ZIP"
