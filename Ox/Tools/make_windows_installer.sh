#!/bin/bash
# Makes Ox-<version>-Windows.zip on GitHub's Windows machines (.github/workflows/ox.yml): ONE Inno Setup installer for
# both VST3 plug-ins, Ox and OxLite (each bundle: the x64 and Arm64 builds merged), a READ ME FIRST, the licences and
# both Getting Started guides (made by the macOS job). (Modelled on Mug Synth's Tools/make_windows_installer.sh.)
# The installer also carries Microsoft's own Visual C++ runtime installer (0.17.4, as DeepFuzz 0.10.3).
# Also "<output folder>/scan/Ox and OxLite <version> Setup (scan copy).exe": the installer without the guides and Microsoft's
# installer, small enough for a virus scanner's upload; never published.
#
#   Ox/Tools/make_windows_installer.sh <x64 VST3 folder> <arm64 VST3 folder> <guides folder> <output folder> [<toolset version> ...]
#   (each VST3 folder: the build's VST3/, holding Ox.vst3 and OxLite.vst3; the toolset versions: the VCToolsVersion each build used)
#
# Microsoft's installer is vc_redist.x64.exe from this machine's Visual Studio (VCToolsRedistDir, from the MSVC environment),
# used as it is: it must be signed by Microsoft (checked) and at least as new as every toolset the plug-ins were built with.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
X64="$1"; ARM="$2"; GUIDES="$3"; OUT="$4"; shift 4; TOOLSETS=("$@")
for d in "$X64" "$ARM"; do
    for n in Ox OxLite; do
        compgen -G "$d/$n.vst3/Contents/*-win/$n.vst3" >/dev/null || { echo "error: no Windows $n.vst3 build in $d" >&2; exit 1; }
    done
done
VERSION="$(sed -n 's/^project(Ox VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
GUIDE="Ox - Getting Started.pdf"; LITE_GUIDE="OxLite - Getting Started.pdf"
for g in "$GUIDE" "$LITE_GUIDE"; do [[ -s "$GUIDES/$g" ]] || { echo "error: no guide $GUIDES/$g" >&2; exit 1; }; done
ISCC="/c/Program Files (x86)/Inno Setup 6/ISCC.exe"
[[ -x "$ISCC" ]] || { choco install innosetup -y --no-progress >/dev/null; }
[[ -x "$ISCC" ]] || { echo "error: Inno Setup isn't installed" >&2; exit 1; }

WORK="$(mktemp -d)"
FOLDER="$WORK/Ox $VERSION"
mkdir -p "$FOLDER" "$OUT"
OUT="$(cd "$OUT" && pwd)"   # (absolute: the zip is made from inside the work folder)

# One bundle per plug-in, both architectures: Contents/x86_64-win and Contents/arm64-win side by side (the VST3 format)
for n in Ox OxLite; do
    B="$WORK/bundles/$n.vst3"
    mkdir -p "$B"
    cp -R "$X64/$n.vst3/." "$B/"
    cp -R "$ARM/$n.vst3/Contents/." "$B/Contents/"
    for a in x86_64-win arm64; do
        compgen -G "$B/Contents/$a*/$n.vst3" >/dev/null || { echo "error: the merged $n bundle lacks $a" >&2; exit 1; }
    done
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
cp "$GUIDES/$GUIDE" "$GUIDES/$LITE_GUIDE" "$WORK/guide/"
MSYS_NO_PATHCONV=1 "$ISCC" /Q "/DVersion=$VERSION" "/DGuideDir=$(cygpath -w "$WORK/guide")" "/DOxDir=$(cygpath -w "$WORK/bundles/Ox.vst3")" \
    "/DOxLiteDir=$(cygpath -w "$WORK/bundles/OxLite.vst3")" "/DLicenceFile=$(cygpath -w "$WORK/Licenses.txt")" \
    "/DOutDir=$(cygpath -w "$FOLDER")" "/DRedist=$REDIST_W" "/DRedistVersion=$REDIST_VERSION" "$(cygpath -w "$ROOT/Tools/ox.iss")"
mkdir -p "$OUT/scan"
MSYS_NO_PATHCONV=1 "$ISCC" /Q "/DVersion=$VERSION" /DScanOnly=1 "/DOxDir=$(cygpath -w "$WORK/bundles/Ox.vst3")" \
    "/DOxLiteDir=$(cygpath -w "$WORK/bundles/OxLite.vst3")" "/DLicenceFile=$(cygpath -w "$WORK/Licenses.txt")" \
    "/DOutDir=$(cygpath -w "$OUT/scan")" "$(cygpath -w "$ROOT/Tools/ox.iss")"
[[ -f "$OUT/scan/Ox and OxLite $VERSION Setup (scan copy).exe" ]] || { echo "error: Inno Setup made no scan copy" >&2; exit 1; }
SETUP="Ox and OxLite $VERSION Setup.exe"
[[ -f "$FOLDER/$SETUP" ]] || { echo "error: Inno Setup made no installer" >&2; exit 1; }
cp "$GUIDES/$GUIDE" "$GUIDES/$LITE_GUIDE" "$FOLDER/"
cp "$WORK/Licenses.txt" "$FOLDER/Licenses.txt"
cat > "$FOLDER/READ ME FIRST.txt" <<TXT
Ox and OxLite $VERSION - channel strips (VST3 effects) by NY
============================================================

Ox: the full channel strip. OxLite: Ox's sound behind three faders.
One installer puts in both (or just one: see step 3).

Requirements: Windows 10 or 11, 64-bit (Intel / AMD, or Arm), and a music app that loads VST3 effects. One installer
covers both kinds of PC.

INSTALL
-------
1. Double-click "$SETUP".
2. Windows SmartScreen may say it "protected your PC", because the installer isn't signed with a paid certificate.
   Click "More info", then "Run anyway".
3. Follow the installer. It installs both Ox and OxLite; to install only one, choose "Choose" on the Select
   Components page and untick the other. If this PC doesn't have Microsoft's Visual C++ runtime (or has an older
   one), the installer installs it too, with Microsoft's own installer; Windows may then ask you to restart.

WHERE THEY GO
-------------
The plug-ins: C:\\Program Files\\Common Files\\VST3\\Ox.vst3 and OxLite.vst3
   That is the folder every VST3 music app looks in. Ox and OxLite are listed there and in your music app under NY.
The guides:   C:\\Program Files\\NY Plug-ins
   That folder holds only the guides (the small "?" in each plug-in's window opens its guide). The plug-ins are not in it.

FINDING THEM IN YOUR MUSIC APP
------------------------------
If your music app was open, close it and open it again, then insert Ox or OxLite as an effect on a track or bus.
If they aren't listed, have the app scan its plug-ins again:
- Ableton Live: Preferences > Plug-ins: turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan".
- Other apps: in their plug-in settings, make sure the folder above is scanned, then rescan.

Then open the guides (in this folder too):
    "$GUIDE"     - the presets, QUICK mode and every section of Ox's panel
    "$LITE_GUIDE" - OxLite's source buttons, faders, meters, displays and presets
(The guides show the Mac version; the Windows plug-ins are the same, and their presets are kept in
%APPDATA%\\NY\\Ox\\Presets.)

UNINSTALL
---------
Settings > Apps > Installed apps > Ox and OxLite (VST3 plug-ins) > Uninstall. Your presets stay; delete that folder
too if you want them gone.

CREDITS
-------
Ox and OxLite were created by Nir Yaniv. They are built with MakeASound, the audio plug-in library by Eyal Amir, and
his libraries eacp, Miro, EADataStructures, ESIMD and ResEmbed (MIT licence); Steinberg's VST 3 SDK (MIT licence);
and NY's own EffectsCore and MeterViews. Their licences are in Licenses.txt. VST is a trademark of Steinberg Media
Technologies GmbH.
TXT
ZIP="$OUT/Ox-$VERSION-Windows.zip"
rm -f "$ZIP"
(cd "$WORK" && 7z a -tzip -bd "$(cygpath -w "$ZIP")" "Ox $VERSION" >/dev/null)
LISTING="$(7z l "$(cygpath -w "$ZIP")")"
for f in "Setup.exe" "$GUIDE" "$LITE_GUIDE" "Licenses.txt" "READ ME FIRST.txt"; do
    grep -q "$f" <<<"$LISTING" || { echo "error: $f is not in the zip" >&2; exit 1; }
done
echo "Installer: $ZIP"
