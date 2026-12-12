# Chop for the web: the trial (2026-12-10)

The owner: "a web version of Chop, in a similar fashion to the web version of Wuv. It should include all of Chop's
features, but the recording panel should fit a browser environment, like Wuv's does, and without auto-detect." It will
live at **www.nyfiction.com/chopsampler**. This trial decides the route. Trial files (not part of the project) are in
`~/Library/Caches/NY Builds/ChopWebTrial`.

## 1. Chop's engine in WebAssembly: works, unchanged

A small program (`engine/trial.cpp` there) drives Chop's real engine end to end: the generated test recording (18.8 s,
14 notes), the analysis, General's labels, the takes built on the engine's worker (the loop search on every core),
three MIDI keys with poly aftertouch, Drive + Chorus + Delay + Reverb + the user's Brickwall limiter, 4 s rendered.
Built from the same sources natively and with Emscripten 7.0.4 (`-pthread`: the worker and the loop search are Web
Workers on shared memory):

| | Mac (native) | WebAssembly in node 26 | WebAssembly in the browser |
|---|---|---|---|
| analysis | 0.12 s | 0.20 s | 0.71 s (the pane was hidden: throttled) |
| takes ready | 0.06 s | 0.12 s | 0.83 s (hidden) |
| 4 s of playing, effects on | 9.2 % of real time | 8.8 % | 44 % (hidden) |

- **Results**: the analysis is the same to 9 decimals, every note. The rendered sound differs from the Mac build only
  because the Mac's compiler fuses multiply-adds (a precision shortcut WebAssembly doesn't take); built without it, the
  Mac's output and the web's agree to -137 dB under the peak (the maths library's last bits). The web plays Chop's
  exact engine.
- **One source fix**: `Source/Presets/ZoneDocument.cpp` used `std::lround` / `log10` / `sqrt` without `<cmath>`
  (Apple's library includes it indirectly). Added; no change on the Mac.
- Not needed on the web: `Platform/Trash.mm` (Finder's Trash) - a stub; makeasound / AudioInputsMS (devices).
- Size: 0.7 MB of wasm for the whole engine (before compression).

## 2. The browser (Chromium, the app's built-in browser; served with the isolation headers Wuv-Web uses)

- shared memory for threads: yes (20 hardware threads); AudioWorklet: yes; WebGPU: yes.
- Web MIDI: the API is there (permission asked; this pane refuses it, Chrome asks the user). Safari has no Web MIDI.
- Audio: 48 kHz, base latency 5.3 ms in this pane (Chrome on a Mac typically 10-25 ms in all).
- Choosing a folder (File System Access): not in this pane; Chrome / Edge have it (Wuv-Web uses it), Safari / Firefox
  get downloads.

## 3. Chop's own window through eacp's web build

- eacp builds for the web here (emcmake, 82 s): wasm32, **single-threaded**, WebGPU, FreeType with DejaVu fonts
  embedded (Apple's system font can't be shipped on a page).
- Its UI runs in the browser: the Gallery's WidgetGallery (knobs, sliders, buttons, tick boxes, a text field, a popup
  menu that opens and highlights) drawn with WebGPU, the look close to the Mac's.
- **Chop's window compiles for the web unchanged**: all 9 files of `Source/Gui` and the engine, against eacp-ui's web
  build - 0 errors, 0 warnings (`gui/` there, an OBJECT library; not linked).
- What stops it from running as it is:
  1. **Threads.** eacp's web build has none (on purpose: its event loop pumps on the page's thread). Chop's engine needs
     its worker (analysis, building the takes, the loop search on every core): a threaded program can't be linked with
     a one-thread eacp (the same atomics / shared-memory clash this trial hit once), and a one-thread engine would
     freeze the page while it analyses and prepares (up to a few seconds on a 5-minute recording).
  2. **Audio and MIDI.** makeasound's web Standalone plays through a ScriptProcessor on the page's thread (can stutter
     when the page is busy) and its MIDI backend is null on the web (no ports).
  3. **Fonts.** DejaVu by default; another face (licensed for the web, e.g. an open-licence one close to Apple's) and
     Canvas's letter-spacing table (measured against CoreText) off on the web.
  4. The Mac-only parts: the AU / Standalone shell (makeasound), Finder (reveal / Trash), the Record panel's devices
     and Auto Detect - replaced by browser ones.

## 4. The latest libraries online (2026-12-10, Eyal Amir away)

github.com/eyalamirmusic/eacp and /makeasound (public, both pushed today). makeasound merged "run the standalone on the
web" today, but its README still says: single-threaded, miniaudio's ScriptProcessor on the page's thread, the null MIDI
backend. eacp's `Docs/Web.md`: "Nothing is compiled with -pthread"; under "Not there yet": "Threads, opt-in. ... the
target has no -pthread mode"; file pickers, alerts, clipboard are stubs (an in-page dialog and `<input type=file>` /
downloads on its roadmap). So nothing upstream gives threads, real audio or MIDI on the web yet.

## 5. Chop's real window, engine and sound in a page - it works (without changing Chop, eacp or makeasound)

`app/` there: Chop's `Source/Gui` + engine + core, linked into one web program with eacp's web build; **everything
compiled with `-pthread`** (eacp itself still runs on the page's thread as it always does - it never starts a thread
on the web - while Chop's engine and window start theirs as Web Workers). The pieces:
- `Main.cpp` (~150 lines): a `gui::Player` + `Engine::Host` on the engine (parameters in atomics), Chop's own
  `WindowHost` in an eacp window (as the Mac app does), the demo Spector Multi.wav preloaded and opened.
- **Sound**: Emscripten's Wasm Audio Worklet - the browser's audio thread runs `Engine::process` directly on the shared
  memory (128-frame blocks); the context resumes on the first click / key.
- **MIDI**: Web MIDI in the page -> raw bytes into a lock-free ring -> the engine's raw-MIDI input (as the Mac shell).
- **One bridge**: eacp's `callAsync` is one-thread on the web (a setTimeout and a plain queue), and Chop's window and
  engine call it from their workers ("worker sent an error ... reading 'canvas'"). The trial wraps it at link time
  (`-Wl,--wrap`): a call from a worker is handed to the page's thread first (`emscripten_async_run_in_main_runtime_thread`).
- Link settings that mattered: `-fwasm-exceptions -sSUPPORT_LONGJMP=wasm` (eacp's exception model), `-sAUDIO_WORKLET
  -sWASM_WORKERS` with `EACP_WEB_SINGLE_FILE=OFF`, the Record panel's AudioInputsMS left unresolved (the web needs its
  own recorder anyway).

**Seen in the app's browser (Chromium)**: the window as on the Mac (top bar, SAMPLES packed by pitch, the RECORDING
strip, close-up, Play rack, Envelope, Volume; DejaVu text); Spector opened (analysed and prepared on worker threads);
clicking a sample selects it; Instrument -> Bass relabels (HARMONIC in the legend, the Envelope greyed); a MIDI note
sent from the page sounds (peak 0.40) and its aftertouch picks the vibrato take ("#5 A#1 vibrato", the key lit, the
shift bar -1). Size: 5.9 MB wasm + 0.2 MB JS (before compression), the demo data apart.

## What a web Chop needs, then (route B without waiting for anyone)

1. **The page shell** (new, web-only, like `Source/Shell/App.mm` for the Mac): the trial's Player, audio worklet and
   Web MIDI, made proper (MIDI input choice, sample-rate changes, the canvas filling the page / resizing).
2. **The main-thread hop**: either a small Chop helper used where the window / engine post to the page (11 places), or
   the trial's link-time wrap; best, eacp's web `callAsync` made safe from any thread (a request for Eyal Amir).
3. **Files**: Open / drop (eacp's web file picker and drop are stubs: the shell feeds `MainView::openFile` from an
   `<input type=file>` / the page's drop), Write (the Cut Notes folder: Chrome / Edge's folder picker, else a zip
   download, as Wuv-Web), presets and review sidecars in the browser's storage (OPFS / IndexedDB), factory presets
   fetched from the site.
4. **The Record panel on the browser's microphone** (getUserMedia into the same panel; no Auto Detect, no device banks).
5. **A web typeface** (DejaVu now; an open-licence face nearer Chop's look) and Canvas's letter-spacing table off on
   the web.
6. **Hosting** at www.nyfiction.com/chopsampler with the cross-origin isolation headers threads need (Wuv-Web's
   `coi.js` service worker does this on the same host).
7. Checks: real Chrome with a MIDI keyboard (the app's pane refuses MIDI), latency, Firefox / Edge; Safari has no Web
   MIDI (an on-screen / computer keyboard there).

## The two routes, after the trial

**A. Wuv-Web's way**: the engine (proved above) in a threaded WebAssembly module behind an AudioWorklet and Web MIDI,
and the window written again as a web page (HTML / canvas / JavaScript, as Wuv-Web's `web/js`). Certain; the cost is a
second window (~6,500 lines of Chop's to mirror) and porting every later window change by hand.

**B. Chop's own window on eacp's web build**: one window for both versions (the trial shows it compiles unchanged and
eacp's widgets run). Needs threads and real audio / MIDI next to eacp's one-thread loop. Two ways:
- **B1 (ask Eyal Amir)**: eacp / makeasound web with threads (pthreads, shared memory), an AudioWorklet output and a Web
  MIDI backend. Then Chop for the web builds like the Mac app with a web shell (a Player on the Engine, the Record panel
  on the browser's microphone).
- **B2 (Chop's side, no library change)**: two WebAssembly modules - the window (eacp, one thread, the page) and the
  engine (threads, behind an AudioWorklet and Web MIDI) - with a proxy `gui::Player` between them (parameters,
  key views, the takes to draw, commands) over shared memory / messages. Bounded but real work; the window's calls into
  the engine (Player.h) are the interface to carry.

**Recommendation (after step 5)**: route B, now without waiting: Chop's own window runs on the web as it is, with a
web shell of Chop's own (audio worklet, Web MIDI, files, recorder) and one main-thread hop. Asking Eyal Amir later for
a thread-safe web `callAsync` (and web file pickers / drop, on his roadmap) would only remove Chop-side workarounds.
Route A (rewriting the window) is no longer needed.

Not tried here: real Chrome's
audio latency and Web MIDI with a keyboard (the app's pane refuses MIDI), Safari / Firefox (Safari has no Web MIDI at
all: keys from the computer keyboard or an on-screen keyboard there).
