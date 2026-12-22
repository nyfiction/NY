cmake_minimum_required(VERSION 3.22)

# Windows (0.17.4): Microsoft's C++ runtime built into the plug-ins (/MT), not taken from MSVCP140.dll / VCRUNTIME140.dll,
# which a PC may lack (then the music app silently skips the plug-in). Every library must use the same one: CMP0091 makes
# the fetched ones with an older CMake minimum follow it too.
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# macOS: Apple Silicon only (as the other NY plug-ins). Must be set before project() so CMake picks it up.
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

project(Ox VERSION 0.17.4 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)   # makeasound's Mac code (the OBJC languages fail on Windows)
endif()

# The plug-in formats (0.11.0): Audio Units on macOS, VST3 on Windows (x64 and Arm64, built on GitHub's Windows
# machines). OX_VST3=ON adds the VST3s to the macOS build too (only to check the VST3 code here; not shipped).
option(OX_VST3 "macOS: also build the VST3s (a check, not shipped)" OFF)
if(APPLE)
    set(OX_FORMATS AU)
    if(OX_VST3)
        list(APPEND OX_FORMATS VST3)
    endif()
else()
    set(OX_FORMATS VST3)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Nothing temporary in Google Drive (the owner's rule): build outside it (Tools/build.sh uses
# ~/Library/Caches/NY Builds/Ox).
if(CMAKE_BINARY_DIR MATCHES "/Library/CloudStorage/|/Google Drive/")
    message(FATAL_ERROR "Build Ox outside Google Drive (Tools/build.sh does: ~/Library/Caches/NY Builds/Ox)")
endif()

# EffectsCore (DEV/Libs/EffectsCore): every sound Ox makes comes from it (the Channel Strip effects, 1.7.0). Changes
# to it are made in the library, never here.
set(EFFECTSCORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/EffectsCore")
if(NOT EXISTS "${EFFECTSCORE_DIR}/include/EffectsCore/ChannelStrip.h")
    message(FATAL_ERROR "EffectsCore 1.7.0 or later not found at ${EFFECTSCORE_DIR} (expected in Libs, next to this project)")
endif()
add_subdirectory("${EFFECTSCORE_DIR}" "${CMAKE_BINARY_DIR}/EffectsCore")

# makeasound (Eyal Amir, MIT, https://github.com/eyalamirmusic/makeasound): the plug-in shell and the Audio Unit.
# Only its plug-in part is built; it installs nothing (install with Tools/install_local.sh). A local clone in
# ../Libs/makeasound wins; without one (a fresh checkout, the GitHub build machines) the pinned commit below is
# fetched. Keep MAKEASOUND_COMMIT = the local clone's commit when updating it. Its own dependencies come from a CPM
# cache outside the project.
set(MAKEASOUND_COMMIT f9af0a89c02e390313862f8cb6ac8a6b2dbd0b08)
set(MAKEASOUND_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/makeasound")
if(NOT EXISTS "${MAKEASOUND_DIR}/Lib/MakeASound/Plugin/MakeASoundPlugin.h")
    include(FetchContent)
    if(POLICY CMP0169)
        cmake_policy(SET CMP0169 OLD)   # FetchContent_Populate only: added below with EXCLUDE_FROM_ALL
    endif()
    FetchContent_Declare(makeasound GIT_REPOSITORY https://github.com/eyalamirmusic/makeasound.git
                         GIT_TAG ${MAKEASOUND_COMMIT})
    FetchContent_Populate(makeasound)
    set(MAKEASOUND_DIR "${makeasound_SOURCE_DIR}")
    message(STATUS "makeasound: fetched ${MAKEASOUND_COMMIT}")
endif()
if(NOT CPM_SOURCE_CACHE)
    if(DEFINED ENV{CPM_SOURCE_CACHE})
        set(CPM_SOURCE_CACHE "$ENV{CPM_SOURCE_CACHE}")
    elseif(WIN32)
        set(CPM_SOURCE_CACHE "${CMAKE_BINARY_DIR}/cpm")
    else()
        set(CPM_SOURCE_CACHE "$ENV{HOME}/Library/Caches/NY Builds/makeasound/cpm")
    endif()
endif()
foreach(opt BUILD_ALL BUILD_APPS BUILD_TESTS BUILD_DEVICES BUILD_HOSTING BUILD_VALIDATOR BUILD_STRESSOR BUILD_VST3_VALIDATOR
            BUILD_EXAMPLES BUILD_MSAMPLER BUILD_OGG_VORBIS INSTALL_PLUGINS BUILD_AAX BUILD_CLAP)
    set(MAKEASOUND_${opt} OFF CACHE BOOL "Ox: makeasound plug-in part only" FORCE)
endforeach()
set(MAKEASOUND_BUILD_PLUGIN ON CACHE BOOL "Ox: makeasound plug-in part only" FORCE)
add_subdirectory("${MAKEASOUND_DIR}" "${CMAKE_BINARY_DIR}/makeasound" EXCLUDE_FROM_ALL)

# Since makeasound f9af0a8 (2026-12-12) Ox builds makeasound's own AU files: Eyal fixed both issues Ox had worked
# around with copies of its own (a mono sidechain refused; values shown as 0-1 in Logic). Tools/check_au_buses.sh
# (run by validate.sh) keeps checking both.

# MeterViews (DEV/Libs/MeterViews): the panel's live displays (EQ graph, compressor curve, meters), on eacp
set(METERVIEWS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/MeterViews")
if(NOT EXISTS "${METERVIEWS_DIR}/include/MeterViews/EqGraph.h")
    message(FATAL_ERROR "MeterViews not found at ${METERVIEWS_DIR} (expected in Libs, next to this project)")
endif()
add_subdirectory("${METERVIEWS_DIR}" "${CMAKE_BINARY_DIR}/MeterViews")

# HeardTime (DEV/Libs/HeardTime, 0.16.3): the panel's live displays wait until their sound is heard
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/HeardTime/CMakeLists.txt")
    message(FATAL_ERROR "HeardTime not found at Libs/HeardTime (expected in Libs, next to this project)")
endif()
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/HeardTime" "${CMAKE_BINARY_DIR}/HeardTime")
heardtime_accept_host_latency()   # (the AU hears from the host how long the song holds this track back)

# Auto polarity (0.15.0): InstanceLink (DEV/Libs/InstanceLink: the shared-memory bus Ox and OxLite instances meet
# on) and PolarityScan (DEV/Libs/PolarityScan: which tracks to invert); Source/AutoPolarity ties them to the plug-in
foreach(lib InstanceLink PolarityScan GuideButton)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/${lib}/CMakeLists.txt")
        message(FATAL_ERROR "${lib} not found at Libs/${lib} (expected in Libs, next to this project)")
    endif()
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/${lib}" "${CMAKE_BINARY_DIR}/${lib}")
endforeach()

# The sound (no framework): the strip, its parameters' table, auto polarity's engine
add_library(OxStrip STATIC Source/Strip.cpp Source/Quick.cpp Source/Presets.cpp Source/UserPresets.cpp Source/AutoPolarity.cpp)
target_include_directories(OxStrip PUBLIC Source)
target_link_libraries(OxStrip PUBLIC EffectsCore::EffectsCore InstanceLink PolarityScan HeardTime)

# The panel's sources (2026-12-14: HostKeys hands keys the panel does not use, the space bar, on to the music app;
# its macOS half is Objective-C++)
set(OX_EDITOR_SOURCES Source/OxEditor.cpp)
if(APPLE)
    enable_language(OBJCXX)
    list(APPEND OX_EDITOR_SOURCES Source/HostKeys-macOS.mm)
else()
    list(APPEND OX_EDITOR_SOURCES Source/HostKeys-Other.cpp)
endif()

# The Audio Unit: "NY: Ox", aufx Oxst NYsy, bundle id com.NY.Ox. Output: <build>/AU/Ox.component. The VST3 (Windows,
# 0.11.0): <build>/VST3/Ox.vst3 (target Ox-VST3), its class id from the same codes.
makeasound_add_plugin(Ox
    FORMATS ${OX_FORMATS}
    OUTPUT_NAME "Ox"
    AU_BUNDLE_ID com.NY.Ox
    VST3_BUNDLE_ID com.NY.Ox.vst3
    COMPANY "NY"
    VERSION "${PROJECT_VERSION}"
    SOURCES Source/OxPlugin.cpp ${OX_EDITOR_SOURCES})
target_link_libraries(Ox PUBLIC OxStrip MakeASoundPluginUI MeterViews)
target_link_libraries(Ox PRIVATE GuideButton)   # (0.17.3: the "?"; its source compiles here, once: never PUBLIC)
target_compile_definitions(Ox PUBLIC OX_VERSION_STRING="${PROJECT_VERSION}")

# OxLite (0.9.0): Ox's sound and parameters with only Quick's panel and live displays. "NY: OxLite", aufx OxLt NYsy,
# bundle id com.NY.OxLite. Output: <build>/AU/OxLite.component. The same sources, OX_LITE picks its identity.
makeasound_add_plugin(OxLite
    FORMATS ${OX_FORMATS}
    OUTPUT_NAME "OxLite"
    AU_BUNDLE_ID com.NY.OxLite
    VST3_BUNDLE_ID com.NY.OxLite.vst3
    COMPANY "NY"
    VERSION "${PROJECT_VERSION}"
    SOURCES Source/OxPlugin.cpp ${OX_EDITOR_SOURCES})
target_link_libraries(OxLite PUBLIC OxStrip MakeASoundPluginUI MeterViews)
target_link_libraries(OxLite PRIVATE GuideButton)
target_compile_definitions(OxLite PUBLIC OX_VERSION_STRING="${PROJECT_VERSION}" OX_LITE=1)

# Offline tests (no host): the strip, and the plug-in as a host drives it. Not shipped.
add_executable(OxTests Tools/OxTests.cpp Source/OxPlugin.cpp ${OX_EDITOR_SOURCES})
target_link_libraries(OxTests PRIVATE OxStrip MakeASoundPlugin MakeASoundPluginUI MeterViews GuideButton)
target_compile_definitions(OxTests PRIVATE OX_VERSION_STRING="${PROJECT_VERSION}"
                                         OX_TEST_OUTPUT="${CMAKE_BINARY_DIR}/test-output")

# The panels' metal (0.16.0): the background pictures, built in (read with ResEmbed, makeasound's own library)
set(OX_METAL "${CMAKE_CURRENT_SOURCE_DIR}/Resources/metal")
res_embed_add(Ox FILES "${OX_METAL}/ox-background.jpg" NAMESPACE OxMetal CATEGORY Metal)
res_embed_add(OxLite FILES "${OX_METAL}/oxlite-background.jpg" NAMESPACE OxMetal CATEGORY Metal)
res_embed_add(OxTests FILES "${OX_METAL}/ox-background.jpg" "${OX_METAL}/oxlite-background.jpg" NAMESPACE OxMetal CATEGORY Metal)

# OxLab: a workbench for tuning Quick's modes and the presets on recordings (render through Ox; metrics). Not shipped.
add_executable(OxLab Tools/OxLab.cpp Source/OxPlugin.cpp ${OX_EDITOR_SOURCES})
target_link_libraries(OxLab PRIVATE OxStrip MakeASoundPlugin MakeASoundPluginUI MeterViews GuideButton)
target_compile_definitions(OxLab PRIVATE OX_VERSION_STRING="${PROJECT_VERSION}")

if(WIN32)
    add_executable(OxLoadTest Tools/OxLoadTest.cpp)   # (CI: each built VST3 loads as a music app loads it)
endif()
