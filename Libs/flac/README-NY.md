# FLAC 1.5.0 (upstream, unchanged)

The FLAC codec's reference library, **libFLAC**, for reading and writing FLAC files in Wuv (and its web version) once
they leave JUCE. Downloaded 2026-12-09 with the owner's OK ("if libFLAC is free to use, then download it"):
`flac-1.5.0.tar.xz` from the official release, https://github.com/xiph/flac/releases/tag/1.5.0, SHA-256
`f2c1c76592a82ffff8413ba3c4a1299b6c7ab06c734dee03fd88630485c2b920` (checked against the release's own list).
Everything here is that archive, unchanged: change nothing; to update, replace the whole folder from a new release.

**Licence**: libFLAC is under Xiph.Org's BSD licence (`COPYING.Xiph`): free to use and ship in any product. Its one
condition for a binary: **reproduce the copyright notice and the licence text in the documentation or other materials
distributed with it** (Wuv's credits / About and its installer). Only FLAC's command-line programs are GPL; Wuv
builds none of them.

**How Wuv builds it**: `add_subdirectory` of this folder with only the library on - BUILD_CXXLIBS, BUILD_PROGRAMS,
BUILD_EXAMPLES, BUILD_TESTING, BUILD_DOCS, INSTALL_MANPAGES, WITH_OGG and ENABLE_MULTITHREADING OFF - target `FLAC`.
