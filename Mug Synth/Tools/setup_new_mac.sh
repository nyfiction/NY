#!/bin/bash
# One-time setup of a Mac for building Mug Synth (Apple Silicon). Safe to re-run.
# Run from anywhere:  bash "<project>/Tools/setup_new_mac.sh"
set -u
PROJ="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

echo "== 1. Xcode command line tools (clang, SDK, /usr/bin/git, make) =="
if ! xcode-select -p >/dev/null 2>&1; then
  xcode-select --install
  echo "Finish the installer dialog, then re-run this script."; exit 1
fi
xcode-select -p; /usr/bin/git --version; xcrun -f clang

echo "== 2. Homebrew =="
if ! command -v brew >/dev/null 2>&1 && [ ! -x /opt/homebrew/bin/brew ]; then
  /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
fi
eval "$(/opt/homebrew/bin/brew shellenv)"
grep -q 'brew shellenv' ~/.zprofile 2>/dev/null || echo 'eval "$(/opt/homebrew/bin/brew shellenv)"' >> ~/.zprofile

echo "== 3. CMake (the project expects /Applications/CMake.app) =="
[ -d /Applications/CMake.app ] || brew install --cask cmake
CMAKE=/Applications/CMake.app/Contents/bin/cmake
$CMAKE --version | head -1

echo "== 4. Claude Code =="
command -v claude >/dev/null 2>&1 || curl -fsSL https://claude.ai/install.sh | bash

echo "== 5. Check the shared libraries finished syncing from Drive (DEV/Libs) =="
for lib in makeasound/Lib/MakeASound/Plugin/MakeASoundPlugin.h EffectsCore/include/EffectsCore/Filters.h PerKeyPressure/include/PerKeyPressure.h; do
  if [ ! -f "$PROJ/../Libs/$lib" ]; then
    echo "DEV/Libs/$lib is missing or still syncing. In Drive, set DEV/Libs to 'Available offline', wait, re-run."; exit 1
  fi
done

echo "== 6. Build (Release, into ~/Library/Caches/NY Builds/Mug Synth, as in CLAUDE.md) =="
bash "$PROJ/Tools/build.sh"
