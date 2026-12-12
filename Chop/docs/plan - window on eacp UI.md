# Plan: Chop's window on eacp's component UI (2.1.0)

The owner's brief (2026-12-10): Chop's window still draws with CoreGraphics / CoreText. It reaches the drawing
context through eacp's private `MacOSContext` layout. Several widgets are hand-made in AppKit. Move all of it to
eacp's GPU component tier (`eacp::UI`) wherever eacp can do the job.

## Today (measured)

| | lines |
|---|---|
| Window code, `Source/Gui` (21 files) | 6,288 |
| of it Objective-C++ (`Canvas.mm` 386, `Widgets.mm` 618, `About.mm` 197) | 1,201 |
| `Source/Shell/App.mm` (the Standalone: menus, Open With, snapshot modes; Objective-C++) | 647 |

What the drawing code uses from `Canvas`, by count:
- **Text:** `text` 83 times, `wrapped` 6.
- **Boxes:** `fillRound` 45, `outlineRound` 21, `fill` 23.
- **Shapes:**
  - `Shape` (paths) 15: the pitch curve, knob arcs, ticks, the envelope curve;
  - `stroke` 9;
  - `fillEllipse` 9;
  - `dashedLine` / `strokeDashed` 4;
  - `clip` 2;
  - `alpha` 1.
- **The Mac's own pieces:**
  - tooltips (`setTip`) 27;
  - pop-up menus (`popUp`, an NSMenu) 4 places;
  - the text field 1 (the Write sheet's preset name);
  - questions (`ask`, NSAlert) 3;
  - Finder 3.

## The plan

**1. Base classes (most of the work, little visible change to the panels' code)**
- `Widget` becomes an `eacp::UI::Component` instead of a `Graphics::View`. Its `place`, `show`, `add`,
  `setActive`, `setFade`, `setTip`, `area` and `draw (Canvas&)` keep their names, so Panels / Views / MainView /
  WriteSheet / RecordPanel / About change little. The mouse and key events are eacp::UI's. `show (false)` becomes
  `setVisible (false)`. eacp leaves hidden components out of both drawing and snapshots, so 2.0.0's "take it out of
  its parent" trick goes.
- **`Canvas` is rebuilt on `eacp::UI::Graphics`.** Same public API, C++ only (`Canvas.cpp`). Nothing reaches
  CoreGraphics, CoreText or eacp's private layout any more, and `canvasSelfCheck` is deleted.
  - Boxes: `fill` / `fillRound` / `outline` / `outlineRound` call eacp directly.
  - Shapes: `Shape` wraps `GPUWidgets::Path`, including arcs, ellipses and per-corner rounded boxes. Filled and
    stroked shapes go through a small set of `PathShape`s each component reuses, slot by slot (as in Wuv's kit).
    Dashes come from `dashPath`.
  - Clipping and gradients: eacp's own, with the colour call always ending a gradient.
  - `alpha`: multiplied into every colour while it is set.
  - Text: eacp's `drawText` / `measureText`. Type sizes are converted by `fontMetrics()` instead of the measured
    `/ 1.19`. Chop's own code stays for the ellipsis and the wrapping.
  - "Squeeze" (text narrowed to 80 % before it's cut) has no eacp equivalent. Squeezed text will be drawn at a
    smaller size instead, down to 80 %.
- **The window:** the AU editor's view and the app's window become one `ComponentHost` (a GPU view) with MainView as
  its root component, as Mug Synth does. File drops go through eacp's `FileDropTarget`, and the keys through the
  host's focus.

**2. The Mac's own pieces**
- **Pop-up menus → `eacp::UI::PopupMenu`.** It's styled from Chop's colours: panel, amber tick, light text (2.0.0's
  black-text bug can't come back). It's drawn inside the window, so in Logic too. Section headers serve the PRESET
  menu's categories.
  - eacp only opens a menu below, above or to the right of the box. To put the marked item over the box, like a Mac
    pop-up, I'd offset the rectangle I give it by that item's row. If that doesn't line up, it opens below the box.
  - Inside Logic a menu can't reach outside the plug-in window, so long menus scroll.
- **The Write sheet's name field → `eacp::UI::TextEditor`** (caret, selection, copy / cut / paste, Return /
  Escape), with Chop's frame drawn around it. That deletes Chop's own key-by-key field.
- **Questions:** Chop calls `eacp::Apps::showAlert` everywhere, and registers (`setAlertPresenter`) a card drawn in
  Chop's look inside the window, like the Write sheet. They look the same in the app and in Logic. The callers
  (which instrument?, writing failed, written / Show in Finder) become callbacks instead of waiting.
- **Finder:** `eacp::Files::revealInFileManager` / `openWithSystem`.
- **Tooltips:** eacp::UI has none. A small tooltip drawn by Chop in its own look, shown after a pause over a
  widget, as Jung and Wuv do (their pattern, Chop's code).
- **The About icon:** drawn with eacp paths. The `--icon` PNG writer renders it through the host
  (`renderToImage`), so CoreGraphics leaves `About.mm` too.

**3. Stays Chop's own, and why**
- **The app's menu bar** (already eacp's `Graphics::Menu`) and **Open With** (eacp has no "open these files" call:
  the runtime method on NSApp's delegate stays). These are the only Objective-C++ left, in `App.mm`.
- **Text ellipsis, wrapping and narrowing:** eacp draws a line or measures one, nothing more.
- **The look itself:** buttons, segmented buttons, knobs, sliders, the list, the waveform. These are already Chop's
  drawing, so they move as drawing, not to eacp's stock widgets, so the look stays the same.

**4. Proving the look didn't change**
- Before touching anything, every snapshot mode is captured from today's build:
  - the empty window;
  - Nir Voice with keys held and effects on;
  - Spector in Bass;
  - the Envelope;
  - the Write sheet, About and the "which instrument?" question;
  - the Record panel;
  - progress, Clear, and Chords.
- After the change, each is compared pixel by pixel. Every difference beyond anti-aliasing on curves and text is
  fixed or explained.
- The text will differ slightly: eacp's glyph renderer versus CoreText.
- The guide's pictures and the release screenshot are made again and checked by eye.
- The preset-menu check is moved to eacp's menu.

**5. Checking it works**
- **The app, live:**
  - menus, the name field, the questions, tooltips;
  - the Record panel with Auto Detect;
  - dropping a file;
  - About.
- **Logic:** I'll try to drive it with computer use (the window's size, knobs, menus, typing into the Write sheet,
  the Record panel). Whatever I can't reach there, I'll say so.
- **Tests:** ChopTests, auval, au-check (sound unchanged: the window never touches it).

**6. Then:** version 2.1.0, release notes, guide, build, install, commit. Not published unless asked.

## Expected size

| | today | after (estimate) |
|---|---|---|
| Window code, `Source/Gui` | 6,288 | ~6,150 |
| Objective-C++ in `Source/Gui` | 1,201 | **0** |
| `App.mm` | 647 | ~600 (still Objective-C++: menus, Open With) |

Removed:
- CoreGraphics / CoreText drawing, ~300 lines;
- the NSMenu pop-up and its runtime class, ~80;
- the hand-written text field, ~110;
- NSAlert / Finder, ~40;
- the hide-by-removing trick.

Added:
- the slot-reused path shapes and font conversion, ~80;
- the tooltip, ~90;
- the question card, ~110;
- the host, ~60.

## Shared code

No change is needed in EffectsCore, AudioInputsMS, SamplePlay, SampleCore or makeasound / eacp.

## For makeasound's author (gaps found while planning; the final report adds what the work finds)

- `Graphics::Context` (native views) has no clipping, gradients, line caps / joins / dashes, arcs, alpha or text
  measuring. That is why Chop reached for CoreGraphics.
- `PopupMenu` can't open with a given item over the box (a Mac pop-up button's placement).
- No horizontal narrowing of text, no ellipsis or wrapping in `drawText`.
- No opacity for an ordinary component (only `GPUComponent`).
- No tooltips in `eacp::UI`.
- No "open these files" callback for an app (Finder's Open With, drops on the Dock icon).

## Result (2.1.0, done)

| | before | after |
|---|---|---|
| Window code, `Source/Gui` | 6,288 | 6,471 |
| Objective-C++ in `Source/Gui` | 1,201 | 0 |
| `App.mm` | 647 | 692 (`--text-metrics`, `--hover`, the panel-in-its-own-host PNG helper) |

The window code grew rather than shrank. These replaced pieces of the Mac that cost nothing before:
- the question card (+71);
- the tooltips and the host (+148);
- MainView's question callbacks and alert presenter (+65);
- the letter-spacing table.

The plan followed, except:
- Menus open below their box (the owner: functional is enough).
- Text kept CoreText's point sizes, since eacp's metrics would draw it 2 % bigger. It gained a letter-spacing table, because eacp's single cut of the system font is ~5 % narrower than CoreText's "Text" cut at UI sizes.

## New feedback for makeasound's author (found while converting)

- **A `PathShape` created inside `paint()` isn't drawn on that paint.** Only shapes the component had when the walk
  began are rasterized. Chop's widgets ask for one more paint when they made new shapes, and snapshots render twice.
  Suggestion: rasterize shapes created during the walk too (as set-during-paint ones are), or document it.
- **A `ComponentHost` outside a window is never told its size.** `setBounds` doesn't call `resized()`, so the root
  isn't laid out and `renderToImage` draws an empty background. Chop calls `resized()` itself in snapshot mode.
- **The system font's width differs from CoreText's at UI sizes.**
  - eacp's text in `.AppleSystemUIFont` is ~5 % narrower than CoreText's at 10-17 points, and ~3 % wider above 26:
    CoreText switches to the "Text" optical size and its tracking table, and eacp draws one cut.
  - Its ascent + descent per point is 1.165 against CoreText's 1.19.
  - Apps designed with CoreText (or JUCE, which uses it) need a correction table.
  - Suggestion: follow the system font's optical size / tracking, or offer it as a font option.
- **`PopupMenu`:**
  - no placement with a given item over the anchor (a Mac pop-up button's);
  - `addSubMenu` has no ticked flag (Chop marks the category holding the current preset);
  - no per-item text colour.
- **Alert presenter:** `setAlertPresenter` worked well; it routed every question into an in-window card with no change
  to the callers. A presenter that can't show (no window open) has no public way to fall back to the native alert;
  Chop calls `Apps::Detail::showNativeAlert`.
- **Still missing (already in the feedback document):** text cut with "…" or narrowed / wrapped; group alpha for
  ordinary components; tooltips; an "open these files" callback for apps.
