# NirPic

A small Mac app by NY for preparing pictures in batches. It resizes JPEG, PNG and HEIC pictures by a percentage and
saves the results as new JPEG files, leaving the originals untouched. It also rotates, crops (with an Auto button that
finds a window or frame inside the picture), renames or renumbers a whole list, saves full-size JPEG copies, and turns
PSD drawings into a PNG, plus an AI file when they hold vector layers. Downloads:
https://github.com/nyfiction/nirpic-releases

Swift and SwiftUI with Apple's own frameworks only (AppKit, ImageIO, CoreGraphics, Vision for the screenshot check); no
outside libraries. macOS 13 or later, Apple Silicon.

## Layout

- `Source/App.swift`: the app, its menus and `AppModel` (the list, selection, resize, rename and undo, crop, Save as JPEG).
- `Source/ContentView.swift`: the window: rename row, thumbnail list, large preview, resize row.
- `Source/Resizer.swift`: decoding, cropping, rotating, scaling and writing JPEGs (ImageIO).
- `Source/CropWindow.swift`: the crop window and its frame maths; `Source/FrameFinder.swift`: the Auto button.
- `Source/PSDFile.swift`, `Source/SVGArt.swift`, `Source/PSDImporter.swift`: reading PSDs (from the published file
  format), vector layers stored as SVG, and making the PNG and AI files.
- `Source/Distributor.swift`: Distribute (moves a drawing's PNG, AI and small JPEG into year folders) and Settings.
- `Source/CreditsWindow.swift`: the credits, opened by a click on the name in the title bar or from the app menu.
- `Source/Snapshot.swift`: a demo-only picture of the window for the download page.
- `Resources/Info.plist`; `Tools/`: `build.sh`, `install_local.sh`, `make_installer.sh`, `publish_release.sh`,
  `snapshot.sh`, `check_screenshot.swift`, `make_icon.swift`, release notes, the download page's README.

## Building

On a Mac with Apple Silicon and the Xcode command-line tools: `Tools/build.sh` builds `NirPic.app` into
`~/Library/Caches/NY Builds/NirPic` (no Xcode project; set `IR_BUILD_DIR` for another folder) and copies it into
`/Applications` (`IR_APPS_DIR` for another folder). `Tools/make_installer.sh` makes the `.pkg`; it signs only on a Mac
that holds the certificates (`.github/apple_sign.sh`).

MIT licence, as the rest of this repository.
