# GuideButton

A tiny "?" in the corner of every NY app's window: it opens the app's Getting Started guide (PDF).

- `ny::GuideButton guide { "Eeq", "eeq-releases" };` in the window: add it as a child and give it about 18 x 18 points.
  `ink` and `ring` are its colours, `font` its letter.
- The guide is `<app> - Getting Started.pdf`, looked for in this order (`ny::guideFile`):
  1. inside the program that is running, when it is an app of ours (`Contents/Resources`: Wuv, Wuvi);
  2. where the installers put the plug-ins' guides: macOS `/Applications/NY Plug-ins`, Windows
     `C:\Program Files\NY Plug-ins`.
  When it is in neither, the button opens the app's download page, which has it.
- An app with widgets of its own (Wuv, Wuvi) draws the button itself and calls `ny::openGuide ("Wuv", "wuv-releases")`.
- Tests: `ny::GuideButton::opener` replaces the opening (gets the file or the address).

The installers put the guides there: `.github/ny_docs.sh` (macOS), each app's `.iss` (Windows).
