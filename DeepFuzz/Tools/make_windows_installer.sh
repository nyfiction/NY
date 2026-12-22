#!/bin/bash
# Makes DeepFuzz-<version>-Windows.zip on GitHub's Windows machines (.github/workflows/deepfuzz.yml): an Inno Setup installer for
# the VST3 plug-in (its bundle: the x64 and Arm64 builds merged) that also carries Microsoft's own Visual C++ runtime installer,
# a READ ME FIRST, the licences and the Getting Started guide (made on the Mac). (Modelled on Ox's Tools/make_windows_installer.sh.)
# Also "<output folder>/scan/DeepFuzz <version> Setup (scan copy).exe": the installer without the guide and Microsoft's installer,
# small enough for a virus scanner's upload; never published.
#
#   DeepFuzz/Tools/make_windows_installer.sh <x64 VST3 folder> <arm64 VST3 folder> <guide folder> <output folder> [<toolset version> ...]
#   (each VST3 folder: the build's VST3/, holding DeepFuzz.vst3; the toolset versions: the VCToolsVersion each build used)
#
# Microsoft's installer is vc_redist.x64.exe from this machine's Visual Studio (VCToolsRedistDir, from the MSVC environment),
# used as it is: it must be signed by Microsoft (checked) and at least as new as every toolset the plug-in was built with.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
X64="$1"; ARM="$2"; GUIDES="$3"; OUT="$4"; shift 4; TOOLSETS=("$@")
for d in "$X64" "$ARM"; do
    compgen -G "$d/DeepFuzz.vst3/Contents/*-win/DeepFuzz.vst3" >/dev/null || { echo "error: no Windows DeepFuzz.vst3 build in $d" >&2; exit 1; }
done
VERSION="$(sed -n 's/^project(DeepFuzz VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
GUIDE="DeepFuzz - Getting Started.pdf"
[[ -s "$GUIDES/$GUIDE" ]] || { echo "error: no guide $GUIDES/$GUIDE" >&2; exit 1; }
ISCC="/c/Program Files (x86)/Inno Setup 6/ISCC.exe"
[[ -x "$ISCC" ]] || { choco install innosetup -y --no-progress >/dev/null; }
[[ -x "$ISCC" ]] || { echo "error: Inno Setup isn't installed" >&2; exit 1; }

WORK="$(mktemp -d)"
FOLDER="$WORK/DeepFuzz $VERSION"
mkdir -p "$FOLDER" "$OUT"
OUT="$(cd "$OUT" && pwd)"   # (absolute: the zip is made from inside the work folder)

# One bundle, both architectures: Contents/x86_64-win and Contents/arm64-win side by side (the VST3 format)
B="$WORK/bundles/DeepFuzz.vst3"
mkdir -p "$B"
cp -R "$X64/DeepFuzz.vst3/." "$B/"
cp -R "$ARM/DeepFuzz.vst3/Contents/." "$B/Contents/"
for a in x86_64-win arm64; do
    compgen -G "$B/Contents/$a*/DeepFuzz.vst3" >/dev/null || { echo "error: the merged bundle lacks $a" >&2; exit 1; }
done

# Microsoft's runtime installer: this machine's Visual Studio's own, signed by Microsoft, never changed
[[ -n "${VCToolsRedistDir:-}" ]] || { echo "error: no VCToolsRedistDir (run in the MSVC environment)" >&2; exit 1; }
REDIST="$(cygpath -u "$VCToolsRedistDir")/vc_redist.x64.exe"
[[ -s "$REDIST" ]] || { echo "error: no $REDIST" >&2; ls "$(cygpath -u "$VCToolsRedistDir")" >&2 || true; exit 1; }
REDIST_W="$(cygpath -w "$REDIST")"
powershell -NoProfile -Command "\$s = Get-AuthenticodeSignature -LiteralPath '$REDIST_W'; Write-Output ('signature: ' + \$s.Status + ', ' + \$s.SignerCertificate.Subject); if (\$s.Status -ne 'Valid' -or \$s.SignerCertificate.Subject -notmatch 'O=Microsoft Corporation') { exit 1 }" \
    || { echo "error: $REDIST is not validly signed by Microsoft" >&2; exit 1; }
REDIST_VERSION="$(powershell -NoProfile -Command "(Get-Item -LiteralPath '$REDIST_W').VersionInfo.ProductVersion" | tr -d '\r' | grep -oE '^[0-9]+\.[0-9]+\.[0-9]+')"
[[ -n "$REDIST_VERSION" ]] || { echo "error: no version in $REDIST" >&2; exit 1; }
echo "Microsoft's runtime installer: $REDIST, version $REDIST_VERSION, $(wc -c < "$REDIST") bytes"
for t in "${TOOLSETS[@]}"; do   # (the runtime must be at least as new as the compiler's: compare major.minor)
    IFS=. read -r rm rn _ <<<"$REDIST_VERSION"; IFS=. read -r tm tn _ <<<"$t"
    (( rm > tm || (rm == tm && rn >= tn) )) || { echo "error: runtime $REDIST_VERSION is older than toolset $t" >&2; exit 1; }
    echo "toolset $t: runtime $REDIST_VERSION is new enough"
done

# (Microsoft's terms first: Setup's licence page, which the user must accept, is where they agree to them, Microsoft's
# installer being run quietly; then the libraries' licences)
cat > "$WORK/Licenses.txt" <<'TXT'
------------------------------------------------------------------------------
Microsoft Visual C++ Redistributable (Windows only)
------------------------------------------------------------------------------
The Windows installer includes Microsoft's own installer for the Microsoft Visual C++ Redistributable
(vc_redist.x64.exe), unchanged and signed by Microsoft. If the PC needs it, Setup runs it without showing
Microsoft's own licence page.
The Redistributable is Microsoft's software. It is not covered by the other licences in this file. Microsoft
licenses it to you under its own terms, "Microsoft Visual C++ V14 Redistributable and Runtime":
https://aka.ms/VisualStudioLicenses
By accepting this text in Setup you agree to those terms too. Among other things, you may not reverse engineer
the Redistributable, remove Microsoft's notices from it, or pass it on by itself, apart from this installer. It
comes "as is", without any warranty from Microsoft or from NY. If you don't agree, cancel Setup.
Copyright (c) Microsoft Corporation. All rights reserved.

TXT
cat "$ROOT/docs/licenses.txt" >> "$WORK/Licenses.txt"
# (MSYS_NO_PATHCONV: Git's bash would otherwise turn the "/D..." switches into paths)
mkdir -p "$WORK/guide"
cp "$GUIDES/$GUIDE" "$WORK/guide/DeepFuzz - Getting Started.pdf"
MSYS_NO_PATHCONV=1 "$ISCC" /Q "/DVersion=$VERSION" "/DGuideDir=$(cygpath -w "$WORK/guide")" "/DBundleDir=$(cygpath -w "$B")" \
    "/DLicenceFile=$(cygpath -w "$WORK/Licenses.txt")" "/DOutDir=$(cygpath -w "$FOLDER")" \
    "/DRedist=$REDIST_W" "/DRedistVersion=$REDIST_VERSION" "$(cygpath -w "$ROOT/Tools/deepfuzz.iss")"
mkdir -p "$OUT/scan"
MSYS_NO_PATHCONV=1 "$ISCC" /Q "/DVersion=$VERSION" /DScanOnly=1 "/DBundleDir=$(cygpath -w "$B")" \
    "/DLicenceFile=$(cygpath -w "$WORK/Licenses.txt")" "/DOutDir=$(cygpath -w "$OUT/scan")" "$(cygpath -w "$ROOT/Tools/deepfuzz.iss")"
[[ -f "$OUT/scan/DeepFuzz $VERSION Setup (scan copy).exe" ]] || { echo "error: Inno Setup made no scan copy" >&2; exit 1; }
SETUP="DeepFuzz $VERSION Setup.exe"
[[ -f "$FOLDER/$SETUP" ]] || { echo "error: Inno Setup made no installer" >&2; exit 1; }
cp "$GUIDES/$GUIDE" "$FOLDER/"
cp "$WORK/Licenses.txt" "$FOLDER/Licenses.txt"
cat > "$FOLDER/READ ME FIRST.txt" <<TXT
DeepFuzz $VERSION - a live synth fuzz for bass (VST3 effect) by NY
=============================================================

DeepFuzz turns a bass guitar into a tight, synth-like fuzz bass as you play: your clean low end, a synth that follows
your notes, and a fuzz, mixed as you like. It adds no delay.

Requirements: Windows 10 or 11, 64-bit (Intel / AMD, or Arm), and a music app that loads VST3 effects. One installer
covers both kinds of PC.

INSTALL
-------
1. Double-click "$SETUP".
2. Windows SmartScreen may say it "protected your PC", because the installer isn't signed with a paid certificate.
   Click "More info", then "Run anyway".
3. Follow the installer. If this PC doesn't have Microsoft's Visual C++ runtime (or has an older one), the installer
   installs it too, with Microsoft's own installer; Windows may then ask you to restart.

WHERE IT GOES
-------------
The plug-in:  C:\\Program Files\\Common Files\\VST3\\DeepFuzz.vst3
   That is the folder every VST3 music app looks in. DeepFuzz is listed there and in your music app under NY.
The guide:    C:\\Program Files\\NY Plug-ins\\$GUIDE
   That folder holds only the guide (the small "?" in the DeepFuzz window opens it). The plug-in is not in it.

FINDING IT IN YOUR MUSIC APP
----------------------------
If your music app was open, close it and open it again, then insert DeepFuzz as an effect on the bass track.
If it isn't listed, have the app scan its plug-ins again:
- Ableton Live: Preferences > Plug-ins: turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan".
- Other apps: in their plug-in settings, make sure the folder above is scanned, then rescan.

Then open the guide (in this folder too):
    "$GUIDE"  - the controls, the presets, MATCH
(The guide shows the Mac version; the Windows plug-in is the same.)

UNINSTALL
---------
Settings > Apps > Installed apps > DeepFuzz (VST3 plug-in) > Uninstall.

CREDITS
-------
DeepFuzz was created by Nir Yaniv. It is built with MakeASound, the audio plug-in library by Eyal Amir, and his libraries
eacp, Miro, EADataStructures, ESIMD and ResEmbed (MIT licence); Steinberg's VST 3 SDK (MIT licence); and NY's own
EffectsCore, MeterViews and PresetViews. Their licences are in Licenses.txt. VST is a trademark of
Steinberg Media Technologies GmbH.
TXT
ZIP="$OUT/DeepFuzz-$VERSION-Windows.zip"
rm -f "$ZIP"
(cd "$WORK" && 7z a -tzip -bd "$(cygpath -w "$ZIP")" "DeepFuzz $VERSION" >/dev/null)
LISTING="$(7z l "$(cygpath -w "$ZIP")")"
for f in "Setup.exe" "$GUIDE" "Licenses.txt" "READ ME FIRST.txt"; do
    grep -q "$f" <<<"$LISTING" || { echo "error: $f is not in the zip" >&2; exit 1; }
done
echo "Installer: $ZIP"
