# Signalsmith Stretch (pitch shift / time stretch) and Signalsmith Linear (its FFT / maths helpers), both MIT,
# by Signalsmith Audio (https://signalsmith-audio.co.uk/code/stretch/). Header-only. Downloaded 2026-12-07 with the
# owner's OK, for Wuv's Pitch and Time:
#   stretch/  github.com/Signalsmith-Audio/signalsmith-stretch  commit 88061fd4eda56a2353c5d65c74aa3f4ccf76f9da
#   linear/   github.com/Signalsmith-Audio/linear  tag 0.6.6     commit 7bb1c8f36794d6980080ce817c91f8da8fe56a66
# Only the library files were copied (no tests, web or command-line tools). Change nothing in stretch/ or linear/:
# they are the upstream source. Linear is added first, so Stretch's own CMakeLists doesn't download it again.
# On Apple, Linear uses the Accelerate framework for its FFTs.
cmake_minimum_required(VERSION 3.24)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/linear" signalsmith-linear)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/stretch" signalsmith-stretch)
