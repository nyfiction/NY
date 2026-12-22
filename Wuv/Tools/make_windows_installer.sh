#!/bin/bash
# Makes Wuv-<version>-Windows.zip on GitHub's Windows machines (.github/workflows/wuv.yml): one Inno Setup installer
# holding the x64 and Arm64 builds and Microsoft's own Visual C++ runtime installer, a READ ME FIRST, the licences and
# the Getting Started guide (from the macOS job).
# Also "<output folder>/scan/Wuv <version> Setup (scan copy).exe": the installer without the guide and Microsoft's
# installer, small enough for a virus scanner's upload; never published.
#
#   Wuv/Tools/make_windows_installer.sh <x64 folder> <arm64 folder> <guide pdf> <output folder> [<toolset version> ...]
#   (the toolset versions: the VCToolsVersion each build used)
#
# Microsoft's installer is vc_redist.x64.exe from this machine's Visual Studio (VCToolsRedistDir, from the MSVC
# environment), used as it is: it must be signed by Microsoft (checked) and at least as new as every toolset Wuv was
# built with.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
GUIDE="$3"; OUT="$4"
for d in "$1" "$2"; do [[ -f "$d/Wuv.exe" ]] || { echo "error: no Wuv.exe in $d" >&2; exit 1; }; done
X64="$(cygpath -w "$(cd "$1" && pwd)")"; ARM="$(cygpath -w "$(cd "$2" && pwd)")"   # absolute: Inno Setup reads paths from the .iss's folder
shift 4; TOOLSETS=("$@")
VERSION="$(sed -n 's/^project(Wuv VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[[ -s "$GUIDE" ]] || { echo "error: no guide at $GUIDE" >&2; exit 1; }
ISCC="/c/Program Files (x86)/Inno Setup 6/ISCC.exe"
[[ -x "$ISCC" ]] || { choco install innosetup -y --no-progress >/dev/null; }
[[ -x "$ISCC" ]] || { echo "error: Inno Setup isn't installed" >&2; exit 1; }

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

WORK="$(mktemp -d)"
FOLDER="$WORK/Wuv $VERSION"
mkdir -p "$FOLDER" "$OUT"
OUT="$(cd "$OUT" && pwd)"   # (absolute: the zip is made from inside the work folder)

# The licence page Setup asks the user to accept: Microsoft's terms first (its installer runs quietly, without its own
# licence page), then Wuv's libraries. UTF-8 with a byte-order mark, so Setup shows the accents right.
LICENCES="$WORK/Licences.txt"
printf '\xEF\xBB\xBF' > "$LICENCES"
cat >> "$LICENCES" <<'TXT'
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
sed '1s/^\xEF\xBB\xBF//' "$ROOT/Resources/Licences.txt" >> "$LICENCES"
LICENCES_W="$(cygpath -w "$LICENCES")"

# (MSYS_NO_PATHCONV: Git's bash would otherwise turn the "/D..." switches into paths)
mkdir -p "$WORK/guide"
cp "$GUIDE" "$WORK/guide/Wuv - Getting Started.pdf"
MSYS_NO_PATHCONV=1 "$ISCC" /Q "/DVersion=$VERSION" "/DGuideDir=$(cygpath -w "$WORK/guide")" "/DX64Dir=$X64" "/DArm64Dir=$ARM" "/DOutDir=$(cygpath -w "$FOLDER")" \
    "/DLicenceFile=$LICENCES_W" "/DRedist=$REDIST_W" "/DRedistVersion=$REDIST_VERSION" "$(cygpath -w "$ROOT/Tools/wuv.iss")"
[[ -f "$FOLDER/Wuv $VERSION Setup.exe" ]] || { echo "error: Inno Setup made no installer" >&2; exit 1; }
mkdir -p "$OUT/scan"
MSYS_NO_PATHCONV=1 "$ISCC" /Q "/DVersion=$VERSION" /DScanOnly=1 "/DX64Dir=$X64" "/DArm64Dir=$ARM" "/DOutDir=$(cygpath -w "$OUT/scan")" \
    "/DLicenceFile=$LICENCES_W" "$(cygpath -w "$ROOT/Tools/wuv.iss")"
[[ -f "$OUT/scan/Wuv $VERSION Setup (scan copy).exe" ]] || { echo "error: Inno Setup made no scan copy" >&2; exit 1; }
echo "Scan copy: $(wc -c < "$OUT/scan/Wuv $VERSION Setup (scan copy).exe") bytes"
cp "$GUIDE" "$FOLDER/Wuv - Getting Started.pdf"
cp "$LICENCES" "$FOLDER/Licences.txt"
cat > "$FOLDER/READ ME FIRST.txt" <<TXT
Wuv $VERSION (by NY) - an audio file editor
=========================================

Requirements: Windows 10 or 11, 64-bit (Intel / AMD, or Arm). One installer covers both.

INSTALL
-------
1. Double-click "Wuv $VERSION Setup.exe".
2. Windows SmartScreen may say it "protected your PC", because the installer isn't signed with a paid certificate.
   Click "More info", then "Run anyway".
3. Follow the installer. Wuv is then in the Start menu. If this PC doesn't have Microsoft's Visual C++ runtime (or has
   an older one), the installer installs it too, with Microsoft's own installer; Windows may then ask you to restart.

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
