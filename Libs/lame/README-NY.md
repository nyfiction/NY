# lame (in DEV/Libs)

The LAME 3.100 MP3 encoder's library source, unchanged, with a small CMakeLists.txt so Wuv (DEV/Wuv) can build it
into the app for "Export as MP3". Only `include/lame.h` and `libmp3lame/` are kept (no command-line tool, no
decoder: MP3 files are read by macOS itself). License: LGPL 2 (COPYING). Downloaded 2026-12-07 from
https://downloads.sourceforge.net/project/lame/lame/3.100/lame-3.100.tar.gz (sha256 in CMakeLists.txt).
