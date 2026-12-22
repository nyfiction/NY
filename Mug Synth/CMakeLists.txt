cmake_minimum_required(VERSION 3.22)
# Windows (1.6.7): Microsoft's C++ runtime built into the plug-in (/MT), not taken from MSVCP140.dll / VCRUNTIME140.dll,
# which a PC may lack (then the music app silently skips the plug-in). Every library must use the same one: CMP0091 makes
# the fetched ones with an older CMake minimum follow it too.
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# macOS: Apple Silicon only. Must be set before project() so CMake picks it up.
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

project(MugSynth VERSION 1.6.7 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)   # makeasound's Mac code (1.2.0)
endif()

# The plug-in formats (1.4.8): the Audio Unit on macOS, VST3 on Windows (x64 and Arm64, built on GitHub's Windows
# machines). MUG_VST3=ON adds a VST3 to the macOS build too (only to check the VST3 code here; not shipped).
option(MUG_VST3 "macOS: also build the VST3 (a check, not shipped)" OFF)
if(APPLE)
    set(MUG_FORMATS AU)
    if(MUG_VST3)
        list(APPEND MUG_FORMATS VST3)
    endif()
else()
    set(MUG_FORMATS VST3)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# PerKeyPressure (Libs/PerKeyPressure): NY's header-only per-key aftertouch library (poly aftertouch + MPE), shared with
# other NY instruments. Referenced relative to this project (Libs next to Mug Synth), never copied in.
set(PERKEY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/PerKeyPressure")
if(NOT EXISTS "${PERKEY_DIR}/include/PerKeyPressure.h")
    message(FATAL_ERROR "PerKeyPressure not found at ${PERKEY_DIR} (expected in Libs, next to this project)")
endif()

# EffectsCore (Libs/EffectsCore, shared with Wuv; 1.1.1): Mug's filters and random sources come from its header-only
# Filters.h (fx::filters) and its stereo effects from StereoBlocks.h. Only the include folder is used: nothing of the
# library is built here. Changes to it are made in the library, one session at a time.
set(EFFECTSCORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/EffectsCore")
if(NOT EXISTS "${EFFECTSCORE_DIR}/include/EffectsCore/Filters.h")
    message(FATAL_ERROR "EffectsCore not found at ${EFFECTSCORE_DIR} (expected in Libs, next to this project)")
endif()

# ---------------------------------------------------------------------------------------------------------------
# makeasound (Eyal Amir, MIT, https://github.com/eyalamirmusic/makeasound): the plug-in shell, the Audio Unit and the
# panel (eacp). Since 1.4.0 Mug Synth is built on it alone. Only makeasound's plug-in part is built (no devices, apps,
# hosting or tests), and the build installs nothing (MAKEASOUND_INSTALL_PLUGINS off: install by hand).
# A local clone in ../Libs/makeasound wins; without one (a fresh checkout, the GitHub build machines) the pinned
# commit below is fetched. Keep MAKEASOUND_COMMIT = the local clone's commit when updating it.
# Its own dependencies (eacp, Miro, the AudioUnitSDK ...) are fetched into a CPM cache outside the project.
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
    else()
        set(CPM_SOURCE_CACHE "$ENV{HOME}/Library/Caches/NY Builds/makeasound/cpm")
    endif()
endif()
foreach(opt BUILD_ALL BUILD_APPS BUILD_TESTS BUILD_DEVICES BUILD_HOSTING BUILD_VALIDATOR BUILD_STRESSOR BUILD_VST3_VALIDATOR
            BUILD_EXAMPLES BUILD_MSAMPLER BUILD_OGG_VORBIS INSTALL_PLUGINS BUILD_AAX BUILD_CLAP)
    set(MAKEASOUND_${opt} OFF CACHE BOOL "Mug Synth: makeasound plug-in part only" FORCE)
endforeach()
set(MAKEASOUND_BUILD_PLUGIN ON CACHE BOOL "Mug Synth: makeasound plug-in part only" FORCE)
add_subdirectory("${MAKEASOUND_DIR}" "${CMAKE_BINARY_DIR}/makeasound" EXCLUDE_FROM_ALL)

# PresetViews (DEV/Libs/PresetViews, 1.4.14): the preset bar and browser (Ox's selector, shared), on makeasound's eacp
set(PRESETVIEWS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/PresetViews")
if(NOT EXISTS "${PRESETVIEWS_DIR}/include/PresetViews/PresetViews.h")
    message(FATAL_ERROR "PresetViews not found at ${PRESETVIEWS_DIR} (expected in Libs, next to this project)")
endif()
add_subdirectory("${PRESETVIEWS_DIR}" "${CMAKE_BINARY_DIR}/PresetViews" EXCLUDE_FROM_ALL)

# HeardTime (DEV/Libs/HeardTime, 1.5.1): the panel's live displays wait until their sound is heard
set(HEARDTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/HeardTime")
if(NOT EXISTS "${HEARDTIME_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "HeardTime not found at ${HEARDTIME_DIR} (expected in Libs, next to this project)")
endif()
add_subdirectory("${HEARDTIME_DIR}" "${CMAKE_BINARY_DIR}/HeardTime" EXCLUDE_FROM_ALL)
heardtime_accept_host_latency()   # the AU hears from the host how long the song holds this track back (slower tracks)

# GuideButton (DEV/Libs/GuideButton, 1.6.5): the "?" that opens the guide (its source compiles inside each program)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/GuideButton" "${CMAKE_BINARY_DIR}/GuideButton")

# The Audio Unit: "NY: Mug Synth", aumu Mug1 NYsy, bundle id com.NY.MugSynth (all as since 0.1.0, so songs and hosts
# find it). Output: <build>/AU/Mug Synth.component. The VST3 (Windows, 1.4.8): <build>/VST3/Mug Synth.vst3, its class
# id from the same codes (IdScheme::JUCE).
# Keys the panel does not use (the space bar) go on to the music app (2026-12-14, the owner): on macOS through eacp's
# EmbedderKeyForwarder (Objective-C++), elsewhere a stub (makeasound's forwardUnhandledKey covers Windows).
if(APPLE)
    set(MUG_HOST_KEYS Source/MS/HostKeys-macOS.mm)
else()
    set(MUG_HOST_KEYS Source/MS/HostKeys-Other.cpp)
endif()

makeasound_add_plugin(MugSynth
    FORMATS ${MUG_FORMATS}
    NO_AUDIO_INPUT
    OUTPUT_NAME "Mug Synth"
    AU_BUNDLE_ID com.NY.MugSynth
    VST3_BUNDLE_ID com.NY.MugSynth.vst3
    COMPANY "NY"
    VERSION "${PROJECT_VERSION}"
    SOURCES Source/MS/MugSynthMS.cpp Source/MS/MugEditorMS.cpp ${MUG_HOST_KEYS})
target_link_libraries(MugSynth PUBLIC MakeASoundPluginUI PresetViews HeardTime)   # Mug's own panel on eacp
target_link_libraries(MugSynth PRIVATE GuideButton)
target_include_directories(MugSynth PUBLIC "${PERKEY_DIR}/include" "${EFFECTSCORE_DIR}/include")
target_compile_definitions(MugSynth PUBLIC MUG_VERSION_STRING="${PROJECT_VERSION}")

# Offline test tool: checks, renders and screenshots without a host. Not shipped.
# Output: <build>/MugSynthTool_artefacts/Release/MugSynthTool.
add_executable(MugSynthTool Tools/MugSynthTool.cpp Source/MS/MugSynthMS.cpp Source/MS/MugEditorMS.cpp ${MUG_HOST_KEYS})
target_include_directories(MugSynthTool PRIVATE "${PERKEY_DIR}/include" "${EFFECTSCORE_DIR}/include")
target_link_libraries(MugSynthTool PRIVATE MakeASoundPlugin MakeASoundPluginUI PresetViews HeardTime GuideButton)
target_compile_definitions(MugSynthTool PRIVATE MUG_VERSION_STRING="${PROJECT_VERSION}")
set_target_properties(MugSynthTool PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/MugSynthTool_artefacts/Release")
if(WIN32)
    add_executable(MugLoadTest Tools/MugLoadTest.cpp)   # (CI: the built VST3 loads as a music app loads it)
endif()

# The panel's background picture (1.5.0: Tarnished Steel; see Resources/panel.json), built into each program
foreach(target MugSynth MugSynthTool)
    res_embed_add(${target} FILES "${CMAKE_CURRENT_SOURCE_DIR}/Resources/panel.jpg" NAMESPACE MugResources CATEGORY MugSynth)
endforeach()
