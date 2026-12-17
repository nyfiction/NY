# HostKeys (DEV/Libs/HostKeys, 1.0.0, 2026-12-16): keys an NY plug-in's panel does not use go on to the music app (its
# transport on the space bar, its shortcuts). The owner's rule for every NY plug-in: a panel never blocks the host's
# keys. Until now each plug-in kept its own copy (Ox, Chop, Mug Synth, Jung); new ones use this.
#     add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/HostKeys" "${CMAKE_BINARY_DIR}/HostKeys")
#     target_link_libraries(MyPlugin PRIVATE HostKeys)
# An INTERFACE library: its sources compile inside the plug-in, with the plug-in's eacp (it needs eacp's graphics
# headers, which only a plug-in target has). Its macOS half is Objective-C++.
cmake_minimum_required(VERSION 3.24)
project(HostKeys VERSION 1.0.0 LANGUAGES CXX)

add_library(HostKeys INTERFACE)
target_include_directories(HostKeys INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
if(APPLE)
    enable_language(OBJCXX)
    target_sources(HostKeys INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src/HostKeys-macOS.mm")
else()
    target_sources(HostKeys INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src/HostKeys-Other.cpp")
endif()
