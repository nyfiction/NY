#!/bin/bash
# Makes Jung-<version>-Windows.zip on GitHub's Windows machines (.github/workflows/jung.yml, 1.3.0): one Inno Setup
# installer for the VST3 plug-in (x64 and Arm64 builds merged into one bundle) and the factory sample library (made by
# the macOS job, which has the sample sources), a READ ME FIRST, the licences and the Getting Started guide (made by the
# macOS job too). Mug Synth's Windows installer is the model. 1.7.3: it also carries Microsoft's own Visual C++ runtime
# installer and runs it when the PC needs it (as DeepFuzz 0.10.3); and "<output folder>/scan/Jung <version> Setup (scan
# copy).exe": the installer with only the plug-in, small enough for a virus scanner's upload; never published.
#
#   Jung/Tools/make_windows_installer.sh <x64 Jung.vst3> <arm64 Jung.vst3> <samples folder> <guide pdf> <output folder> [<toolset version> ...]
#   (the toolset versions: the VCToolsVersion each build used)
#
# Microsoft's installer is vc_redist.x64.exe from this machine's Visual Studio (VCToolsRedistDir, from the MSVC environment),
# used as it is: it must be signed by Microsoft (checked) and at least as new as every toolset the plug-in was built with.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
X64="$1"; ARM="$2"; SAMPLES="$3"; GUIDE="$4"; OUT="$5"; shift 5; TOOLSETS=("$@")
for d in "$X64" "$ARM"; do   # (1.11.0: JungBass.vst3 beside each)
    for p in Jung JungBass; do
        compgen -G "$(dirname "$d")/$p.vst3/Contents/*-win/$p.vst3" >/dev/null || { echo "error: no Windows build of $p beside $d" >&2; exit 1; }
    done
done
VERSION="$(sed -n 's/^project(Jung VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[[ -n "$VERSION" ]] || { echo "error: no version in CMakeLists.txt" >&2; exit 1; }
[[ -f "$SAMPLES/library.json" ]] || { echo "error: no factory library at $SAMPLES" >&2; exit 1; }
SAMPLES="$(cd "$SAMPLES" && pwd)"   # (absolute: Inno Setup reads a relative path from the .iss file's folder)
[[ -s "$GUIDE" ]] || { echo "error: no guide at $GUIDE" >&2; exit 1; }
GUIDE="$(cd "$(dirname "$GUIDE")" && pwd)/$(basename "$GUIDE")"   # (1.7.1: absolute: Inno Setup reads relative paths from its script's folder)
ISCC="/c/Program Files (x86)/Inno Setup 6/ISCC.exe"
[[ -x "$ISCC" ]] || { choco install innosetup -y --no-progress >/dev/null; }
[[ -x "$ISCC" ]] || { echo "error: Inno Setup isn't installed" >&2; exit 1; }

WORK="$(mktemp -d)"
BUNDLE="$WORK/bundle/Jung.vst3"
BASS_BUNDLE="$WORK/bundle/JungBass.vst3"
FOLDER="$WORK/Jung $VERSION"
mkdir -p "$BUNDLE" "$BASS_BUNDLE" "$FOLDER" "$OUT"
OUT="$(cd "$OUT" && pwd)"   # (absolute: the zip is made from inside the work folder)

# One bundle, both architectures: Contents/x86_64-win and Contents/arm64-win side by side (the VST3 bundle format).
for p in Jung JungBass; do
    B="$WORK/bundle/$p.vst3"
    cp -R "$(dirname "$X64")/$p.vst3/." "$B/"
    cp -R "$(dirname "$ARM")/$p.vst3/Contents/." "$B/Contents/"
    ls "$B/Contents"
    for a in x86_64-win arm64; do
        compgen -G "$B/Contents/$a*/$p.vst3" >/dev/null || { echo "error: the merged $p bundle lacks $a" >&2; exit 1; }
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
SAMPLE_COUNT="$(find "$SAMPLES" -name '*.wav' | wc -l | tr -d ' ')"
# 1.7.0: the downloads' library is exactly what their ten presets play (the Mac build checks every file against its allowlist)
[[ "$SAMPLE_COUNT" -eq 69 ]] || { echo "error: $SAMPLE_COUNT samples in $SAMPLES, expected the downloads' 69" >&2; exit 1; }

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
MSYS_NO_PATHCONV=1 "$ISCC" /Q "/DVersion=$VERSION" "/DBundleDir=$(cygpath -w "$BUNDLE")" "/DBassBundleDir=$(cygpath -w "$BASS_BUNDLE")" \
    "/DSamplesDir=$(cygpath -w "$SAMPLES")" "/DGuideFile=$(cygpath -w "$GUIDE")" "/DLicenceFile=$(cygpath -w "$WORK/Licenses.txt")" \
    "/DRedist=$REDIST_W" "/DRedistVersion=$REDIST_VERSION" \
    "/DOutDir=$(cygpath -w "$FOLDER")" "$(cygpath -w "$ROOT/Tools/jung.iss")"
mkdir -p "$OUT/scan"
MSYS_NO_PATHCONV=1 "$ISCC" /Q "/DVersion=$VERSION" /DScanOnly=1 "/DBundleDir=$(cygpath -w "$BUNDLE")" "/DBassBundleDir=$(cygpath -w "$BASS_BUNDLE")" \
    "/DLicenceFile=$(cygpath -w "$WORK/Licenses.txt")" "/DOutDir=$(cygpath -w "$OUT/scan")" "$(cygpath -w "$ROOT/Tools/jung.iss")"
SCAN="$OUT/scan/Jung $VERSION Setup (scan copy).exe"
[[ -f "$SCAN" ]] || { echo "error: Inno Setup made no scan copy" >&2; exit 1; }
echo "Scan copy: $(wc -c < "$SCAN") bytes"
[[ -f "$FOLDER/Jung $VERSION Setup.exe" ]] || { echo "error: Inno Setup made no installer" >&2; exit 1; }
cp "$GUIDE" "$FOLDER/Jung - Getting Started.pdf"
cp "$WORK/Licenses.txt" "$FOLDER/Licenses.txt"
cat > "$FOLDER/READ ME FIRST.txt" <<TXT
Jung $VERSION - drum machine for jungle & drum'n'bass (VST3) by NY
===================================================================

A VST3 instrument plug-in for Windows. Requirements: Windows 10 or 11, 64-bit (Intel / AMD, or Arm), and a music
app that loads VST3 instruments. One installer covers both kinds of PC.


INSTALL
-------
1. Double-click "Jung $VERSION Setup.exe".
2. Windows SmartScreen may say it "protected your PC", because the installer isn't signed with a paid certificate.
   Click "More info", then "Run anyway".
3. Follow the installer. If this PC doesn't have Microsoft's Visual C++ runtime (or has an older one), the installer
   installs it too, with Microsoft's own installer; Windows may then ask you to restart.


WHERE IT GOES
-------------
The plug-ins: C:\\Program Files\\Common Files\\VST3\\Jung.vst3 and JungBass.vst3 (Jung's bass alone, played note by note)
   That is the folder every VST3 music app looks in. Jung is an instrument: your music app lists it with its
   instruments, under NY.
The sounds:   C:\\ProgramData\\NY\\Jung\\Samples (Jung's factory kits)
The guide:    C:\\Program Files\\NY Plug-ins\\Jung - Getting Started.pdf
   That folder holds only the guide (the small "?" in Jung's window opens it). The plug-in is not in it.


FINDING IT IN YOUR MUSIC APP
----------------------------
If your music app was open, close it and open it again, then load Jung as an instrument on an instrument (MIDI)
track. If it isn't listed, have the app scan its plug-ins again:
- Ableton Live: Preferences > Plug-ins: turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan".
  Jung then appears in the browser under Plug-ins (VST3, NY).
- Other apps: in their plug-in settings, make sure the folder above is scanned, then rescan.


USE
---
Open "Jung - Getting Started.pdf" (in this folder): how to play patterns from the keyboard, bend them with
aftertouch and the wheels, change kits and edit Grooves. (The guide shows the Mac version; on Windows the
shortcuts use Ctrl where the guide says Cmd.)

Multi-output: Jung has 9 stereo outputs (Main and Out 2 to Out 9). Set OUTPUTS (top of Jung's window) to Multi,
then activate the extra outputs in your music app to give each drum and the bass its own mixer channel.

Per-key pressure (MPE or poly aftertouch) works when the music app passes each key's channel or poly pressure to
the plug-in.

Your own kits, Grooves and samples are kept in %APPDATA%\\NY\\Jung.


UNINSTALL
---------
Settings > Apps > Installed apps > Jung (VST3 plug-in) > Uninstall. It removes the plug-in and the factory sounds;
your own kits, Grooves and samples stay in %APPDATA%\\NY\\Jung (delete that folder too if you want them gone).


CREDITS
-------
Jung was created by Nir Yaniv. It is built with MakeASound, the audio plug-in library by Eyal Amir, and his
libraries eacp, Miro, EADataStructures, ESIMD and ResEmbed (MIT licence); Steinberg's VST 3 SDK (MIT licence);
{fmt}, miniaudio and zlib; and NY's own SampleCore, SamplePlay, ToneCore and PerKeyPressure. Their licences are in
Licenses.txt. VST is a trademark of Steinberg Media Technologies GmbH.
TXT
ZIP="$OUT/Jung-$VERSION-Windows.zip"
rm -f "$ZIP"
(cd "$WORK" && 7z a -tzip -bd "$(cygpath -w "$ZIP")" "Jung $VERSION" >/dev/null)
LISTING="$(7z l "$(cygpath -w "$ZIP")")"
for f in "Setup.exe" "Jung - Getting Started.pdf" "Licenses.txt" "READ ME FIRST.txt"; do
    grep -q "$f" <<<"$LISTING" || { echo "error: $f is not in the zip" >&2; exit 1; }
done
echo "Installer: $ZIP ($SAMPLE_COUNT samples)"
