# CreditsCard

The credits window of the NY plug-ins (the owner, 2026-12-24: every app and plug-in has one). A click on NY | Name at
the panel's top left opens it over the panel: name, version, "Created by Nir Yaniv" (the name is a link to
https://niryaniv.com/), what the plug-in is built with, its licence texts (scrolling), and the last line "For more of
Nir's apps and plugins, click [here]" (https://niryaniv.com/apps/). The links open in the default browser. Esc, the x or
a click outside closes it; every other key stays the host's. Closed, it draws nothing. It is 590 x 510 points, less in a
small window (12 points stay free round it).

## Adding it
CMakeLists.txt:

    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/CreditsCard" "${CMAKE_BINARY_DIR}/CreditsCard")
    creditscard_use(METAL steel LICENCES "${CMAKE_CURRENT_SOURCE_DIR}/docs/licenses.txt")   # METAL enamel: the Deep family

and `CreditsCard` in `target_link_libraries (... PRIVATE ...)` of the plug-in and of its test programs, beside GuideButton
(PRIVATE: its source compiles inside each).

The panel (an eacp `ComponentHost`; `root` its root component):

    #include <CreditsCard/CreditsCard.h>

    ny::CreditsMark creditsMark;                      // the clickable place over the drawn NY | Name
    ny::CreditsCard credits { creditsText() };        // a ny::CreditsText: name, version, builtWith, note

    root.addAndMakeVisible (creditsMark);
    creditsMark.setBounds ({ 32, 4, 112, 40 });       // over your lockup
    creditsMark.onClick = [this] { credits.open(); };
    root.addChildComponent (credits);                 // last: in front (not addAndMakeVisible: it starts closed)

    void keyDown (const KeyEvent& key) override { if (! credits.keyDown (key)) hostKeys.handOn (key, editor, *this); }
    void keyUp (const KeyEvent& key) override { if (! credits.keyUp (key)) hostKeys.handOn (key, editor, *this); }

A panel that types text somewhere asks `credits.keyDown` first, too.

- `builtWith` must agree with `docs/licenses.txt` (the card shows that file as well). `note` is for the VST trademark
  line in VST3 builds: see `creditsText()` in `Eeq/Source/EeqEditor.cpp`.
- A `ny::CreditsLook` (second argument) changes colours or the font. The defaults are those of Ox, Eeq and the Deep family.
- The licences file: a line between two lines of dashes is shown as a heading; the rest as it is.

## Tests
`#include <CreditsCard/Testing.h>`: `ny::creditsCardProblems (page, page.credits, { 90, 24 }, "Eeq", EEQ_VERSION_STRING)` clicks
through the panel's real event route (open, links, scrolling, Esc, the x, outside, the space bar) and returns what went
wrong, empty = all right. `{ 90, 24 }`: a point on your mark. The browser isn't opened (`CreditsCard::opener`). Use it as
Eeq does (`EeqEditor::creditsProblems`, `EeqTests.cpp`), compare the panel's picture before and after, and look at a
picture of the open card.

## The metal
`assets/steel.jpg` and `enamel.jpg`: 1200 x 1040 pixels (2 a point). NY's own worn-metal pictures, made by a tool that
isn't in this repository.
