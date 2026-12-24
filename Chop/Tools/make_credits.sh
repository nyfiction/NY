#!/bin/bash
# Writes "Credits and Licenses.txt" (2.0.1): docs/credits.txt (who made Chop, what it is built with), then the licence
# of every outside library built into it, taken from the source folders this build used (its CMakeCache).
# Usage: Tools/make_credits.sh <out.txt> [windows|web]   (make_installer.sh puts it in the zip; "windows" (2.20.0): the
# Windows installer's, with Steinberg's VST 3 SDK in place of Apple's AudioUnitSDK; "web": the browser version's, from
# the web build (Tools/build_web.sh puts it beside the page))
set -euo pipefail
source "$(cd "$(dirname "$0")" && pwd)/paths.sh"
OUT="${1:?usage: make_credits.sh <out.txt> [windows]}"
FOR="${2:-mac}"
CACHE="$BUILD/CMakeCache.txt"
[[ "$FOR" != web ]] || CACHE="${CHOP_WEB_BUILD_DIR:-$HOME/Library/Caches/NY Builds/ChopWeb}/build/CMakeCache.txt"
[[ -f "$CACHE" ]] || { echo "make_credits: no build (run Tools/build.sh, or Tools/build_web.sh for web)" >&2; exit 1; }
dir_of () { grep -E "^($1):(STATIC|INTERNAL)=" "$CACHE" | head -1 | cut -d= -f2-; }
LIBS="$(cd "$ROOT/../Libs" && pwd)"

# name | source folder | licence file in it
ENTRIES=(
    "MakeASound (Eyal Amir)|$(dir_of MakeASound_SOURCE_DIR)|LICENSE"
    "eacp (Eyal Amir)|$(dir_of 'eacp_SOURCE_DIR|CPM_PACKAGE_eacp_SOURCE_DIR')|LICENSE"
    "EA Data Structures (Eyal Amir)|$(dir_of DataStructures_SOURCE_DIR)|LICENSE"
    "esimd (Eyal Amir)|$(dir_of ESIMD_SOURCE_DIR)|LICENSE"
    "miro (Eyal Amir)|$(dir_of Miro_SOURCE_DIR)|LICENSE.txt"
    "resembed (Eyal Amir)|$(dir_of ResEmbed_SOURCE_DIR)|LICENSE.txt"
    "miniaudio (David Reid)|$(dir_of CPM_PACKAGE_miniaudio_SOURCE_DIR)|LICENSE"
    "Signalsmith Stretch (Signalsmith Audio)|$LIBS/signalsmith/stretch|LICENSE.txt"
    "Signalsmith Linear (Signalsmith Audio)|$LIBS/signalsmith/linear|LICENSE.txt"
    "miniz (part of eacp)|$(dir_of eacp_SOURCE_DIR)/ThirdParty/miniz|LICENSE"
    "fmt (part of eacp)|$(dir_of eacp_SOURCE_DIR)/ThirdParty/fmt|LICENSE"
)
EACP="$(dir_of 'eacp_SOURCE_DIR|CPM_PACKAGE_eacp_SOURCE_DIR')"
if [[ "$FOR" == web ]]; then
    # the browser version: no MakeASound, miniaudio or plug-in SDK; eacp's fonts and image code, and Emscripten's runtime
    EMCC="$(command -v emcc || echo /opt/homebrew/bin/emcc)"
    EMBIN="$(cd "$(dirname "$(readlink -f "$EMCC")")" && pwd)"
    EM="$EMBIN"; [[ -d "$EM/system/lib" ]] || EM="$EMBIN/../libexec"   # (Homebrew: its tree in libexec)
    EM="$(cd "$EM" && pwd)"
    ENTRIES=(
        "eacp (Eyal Amir)|$EACP|LICENSE"
        "EA Data Structures (Eyal Amir)|$(dir_of DataStructures_SOURCE_DIR)|LICENSE"
        "esimd (Eyal Amir)|$(dir_of ESIMD_SOURCE_DIR)|LICENSE"
        "miro (Eyal Amir)|$(dir_of Miro_SOURCE_DIR)|LICENSE.txt"
        "resembed (Eyal Amir)|$(dir_of ResEmbed_SOURCE_DIR)|LICENSE.txt"
        "Signalsmith Stretch (Signalsmith Audio)|$LIBS/signalsmith/stretch|LICENSE.txt"
        "Signalsmith Linear (Signalsmith Audio)|$LIBS/signalsmith/linear|LICENSE.txt"
        "miniz (part of eacp)|$EACP/ThirdParty/miniz|LICENSE"
        "fmt (part of eacp)|$EACP/ThirdParty/fmt|LICENSE"
        "stb (Sean Barrett; used by eacp)|$(dir_of CPM_PACKAGE_stb_SOURCE_DIR)|LICENSE"
        "DejaVu fonts (part of eacp)|$EACP/ThirdParty/DejaVu|LICENSE"
        "Emscripten (its runtime)|$EM|LICENSE"
        "libc++ (LLVM, with Emscripten)|$EM/system/lib/libcxx|LICENSE.TXT"
        "libc++abi (LLVM, with Emscripten)|$EM/system/lib/libcxxabi|LICENSE.TXT"
        "compiler-rt (LLVM, with Emscripten)|$EM/system/lib/compiler-rt|LICENSE.TXT"
        "musl libc (with Emscripten)|$EM/system/lib/libc/musl|COPYRIGHT"
        "coi-serviceworker (Guido Zuidhof): the page's coi.js is based on it|-|mit:Copyright (c) 2021 Guido Zuidhof"
    )
elif [[ "$FOR" == windows ]]; then
    ENTRIES+=("VST 3 SDK (Steinberg)|$(dir_of MakeASound_SOURCE_DIR)/ThirdParty/VST3_SDK|LICENSE.txt")
else
    ENTRIES+=("AudioUnitSDK (Apple)|$(dir_of CPM_PACKAGE_AudioUnitSDK_SOURCE_DIR)|LICENSE.txt")
fi

mit () {   # the MIT licence, after its copyright line
    cat << EOF
MIT License

$1

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
EOF
}

{
    echo "Chop $(sed -n 's/^project(Chop VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
    echo "=========="
    echo
    if [[ "$FOR" == web ]]; then
        sed -e '/^- MakeASound by Eyal Amir/d' -e '/^- miniaudio by/d' -e "/^- Apple's AudioUnitSDK/d" \
            -e 's/, which MakeASound and eacp build on\./, which eacp builds on./' \
            -e 's/AudioInputsMS (recording and Auto Detect) and PerKeyPressure (per-key aftertouch)\./AudioInputsMS (recording), PerKeyPressure (per-key aftertouch), HeardTime (displays in time with the sound) and GuideButton (the "?" button)./' \
            "$ROOT/docs/credits.txt"
        echo "- stb by Sean Barrett and the DejaVu fonts, inside eacp."
        echo "- Emscripten, which runs Chop in the browser, with LLVM's libc++ and compiler-rt and musl libc."
        echo "- coi-serviceworker by Guido Zuidhof, which the page's coi.js is based on."
    elif [[ "$FOR" == windows ]]; then
        sed -e 's/the Audio Unit and the app, audio devices and MIDI/the VST3 plug-in, audio devices and MIDI/' \
            -e "s/^- Apple's AudioUnitSDK\./- Steinberg's VST 3 SDK. VST is a trademark of Steinberg Media Technologies GmbH./" \
            "$ROOT/docs/credits.txt"
    else
        cat "$ROOT/docs/credits.txt"
    fi
    echo
    echo "The licences of the libraries built into Chop follow."
    for e in "${ENTRIES[@]}"; do
        IFS='|' read -r name dir file <<< "$e"
        echo
        echo
        echo "--- $name ---"
        echo
        if [[ "$file" == mit:* ]]; then   # (a licence not shipped as a file here: the MIT text with its copyright line)
            mit "${file#mit:}"
            continue
        fi
        [[ -n "$dir" && -f "$dir/$file" ]] || { echo "make_credits: no licence for $name ($dir/$file)" >&2; exit 1; }
        cat "$dir/$file"
    done
} > "$OUT"
echo "make_credits: $OUT"
