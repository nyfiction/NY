# The panel's background

`panel-background.jpg` (2080 x 1280, 2 pixels a point) is everything behind the controls: the frame, the plates and their
title strips. CMake builds it into the plug-in (`cmake/EmbedFile.cmake`); `Source/EeqEditor.cpp` draws it first.

It is generated for exactly this layout from `panel.json` (the plates in points) by NY's background tool, which is not in
this repository; building Eeq does not need it. **If a section of the panel moves or changes size, the picture must be made
again** (EeqTests checks only its size). The tool takes two pictures of the panel with a plain black and a plain white
background (the "mattes") to keep the wear away from knobs and letters: draw them with LEARN's list full.
