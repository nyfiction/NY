# LAME 3.100 (https://lame.sourceforge.io, LGPL 2): the MP3 encoder only (no decoder, no frontend), as a static
# library for Wuv's MP3 export. Source: lame-3.100.tar.gz from SourceForge, sha256
# ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e (2026-12-07). libmp3lame/config.h was made by
# `./configure --disable-frontend --disable-decoder --disable-shared --enable-static` on this Mac (arm64).
# Nothing in libmp3lame/ is changed; change nothing here: it is the upstream source.
cmake_minimum_required(VERSION 3.22)
project(lame VERSION 3.100 LANGUAGES C)
file(GLOB LAME_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/libmp3lame/*.c")
add_library(mp3lame STATIC ${LAME_SOURCES})
target_include_directories(mp3lame PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
                                   PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/libmp3lame")
target_compile_definitions(mp3lame PRIVATE HAVE_CONFIG_H)
target_compile_options(mp3lame PRIVATE -w -O2)
add_library(lame::mp3lame ALIAS mp3lame)
