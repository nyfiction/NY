# Wuv in the browser: the engine

Wuv's browser version runs a sound engine compiled to WebAssembly (`wuv.js` + `wuv.wasm`). This folder holds that
engine's own code and build files. It compiles, from this repository:

- `Wuv/Source/Core`: Wuv's own core, the same code as the Mac and Windows app
- `Libs/EffectsCore`: the effects
- `Libs/lame`: LAME 3.100, for MP3 export (GNU LGPL 2)
- `Libs/flac`: libFLAC 1.5.0 (BSD)
- `Libs/signalsmith`: Signalsmith Stretch and Linear (MIT)

The page itself (its HTML, scripts and styles) loads these two files; it is not part of this folder.

## Building

You need Emscripten (made with 7.0.4; https://emscripten.org) and CMake 3.22 or later, with `emcc`, `emcmake` and
`cmake` on PATH.

    git clone https://github.com/nyfiction/NY.git
    cd NY
    Wuv/Web/build.sh

The result is `build/wuv-web/engine/wuv.js` and `build/wuv-web/engine/wuv.wasm`. To build elsewhere, set
`WUVWEB_BUILD_DIR` (the engine goes into its `engine` folder).

## Matching the version online

The browser version's About box names the commit of this repository it was built from ("commit abc1234"). Build
from that commit: `git checkout abc1234`, then `Wuv/Web/build.sh`. (Only commits from December 2026 on hold this
folder.)

## Using a changed LAME

1. Put your LAME source (changed, or another version) into `Libs/lame`, in place of the one there. It is built with
   `Libs/lame/CMakeLists.txt` (the target `mp3lame`): keep that file, or bring your own with the same target.
2. Run `Wuv/Web/build.sh` again.
3. Get the browser version's own files (its page, scripts and styles) by saving them from https://nyfiction.com/wuv/:
   they are served as readable source. Replace `wuv.js` and `wuv.wasm` there with the new ones (in `js/`, next to `engine.js`),
   and serve the page from your own computer or server. The page needs the COOP / COEP headers for its threads; its
   `sw.js` adds them.
