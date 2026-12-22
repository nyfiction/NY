cmake_minimum_required(VERSION 3.24)
# Windows: Microsoft's C++ runtime built into the plug-in (/MT), not taken from MSVCP140.dll / VCRUNTIME140.dll, which a PC
# may lack (then the music app silently skips the plug-in). Every library must use the same one: CMP0091 makes the fetched
# ones with an older CMake minimum follow it too.
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Deep (by NY): a bass shaper, note by note (2026-12-18). macOS: Apple Silicon
# only, as the other NY plug-ins.
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
project(Deep VERSION 0.9.4 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)   # makeasound's Mac code
endif()

# Audio Units on macOS (DEEP_VST3=ON adds the VST3 too: for Stressor here), VST3 on Windows
option(DEEP_VST3 "macOS: also build the VST3 (a check, not shipped)" OFF)
if(APPLE)
    set(DEEP_FORMATS AU)
    if(DEEP_VST3)
        list(APPEND DEEP_FORMATS VST3)
    endif()
else()
    set(DEEP_FORMATS VST3)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(CMAKE_BINARY_DIR MATCHES "/Library/CloudStorage/|/Google Drive/")
    message(FATAL_ERROR "Build Deep outside Google Drive (Tools/build.sh does: ~/Library/Caches/NY Builds/Deep)")
endif()

# EffectsCore: the sound (Deep Bass). Changes to it are made there, never here.
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/EffectsCore" "${CMAKE_BINARY_DIR}/EffectsCore")

# makeasound (Eyal Amir, MIT): the plug-in shell. A local clone in ../Libs/makeasound wins, else the commit Ox pins.
set(MAKEASOUND_COMMIT f9af0a89c02e390313862f8cb6ac8a6b2dbd0b08)
set(MAKEASOUND_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/makeasound")
if(NOT EXISTS "${MAKEASOUND_DIR}/Lib/MakeASound/Plugin/MakeASoundPlugin.h")
    include(FetchContent)
    if(POLICY CMP0169)
        cmake_policy(SET CMP0169 OLD)
    endif()
    FetchContent_Declare(makeasound GIT_REPOSITORY https://github.com/eyalamirmusic/makeasound.git GIT_TAG ${MAKEASOUND_COMMIT})
    FetchContent_Populate(makeasound)
    set(MAKEASOUND_DIR "${makeasound_SOURCE_DIR}")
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
    set(MAKEASOUND_${opt} OFF CACHE BOOL "Deep: makeasound plug-in part only" FORCE)
endforeach()
set(MAKEASOUND_BUILD_PLUGIN ON CACHE BOOL "Deep: makeasound plug-in part only" FORCE)
add_subdirectory("${MAKEASOUND_DIR}" "${CMAKE_BINARY_DIR}/makeasound" EXCLUDE_FROM_ALL)

# MeterViews (the meters), PresetViews (the preset bar and browser), HostKeys (keys the panel does not use go to the host)
# HeardTime (the live displays wait until their sound is heard)
foreach(lib MeterViews HostKeys PresetViews HeardTime GuideButton)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/${lib}" "${CMAKE_BINARY_DIR}/${lib}")
endforeach()

heardtime_accept_host_latency()   # (the Audio Unit hears how far the host holds its tracks back)

add_library(DeepSound STATIC Source/Chain.cpp Source/Presets.cpp)
target_include_directories(DeepSound PUBLIC Source)
target_link_libraries(DeepSound PUBLIC EffectsCore::EffectsCore)

# The panel's worn metal (Resources/deep-background.jpg, made by the tool Libs/WornMetal from deep-background.json: a
# build only needs the finished picture), compiled into the program
include(cmake/EmbedFile.cmake)
add_library(DeepPictures STATIC)
deep_embed_file(DeepPictures panelBackground "${CMAKE_CURRENT_SOURCE_DIR}/Resources/deep-background.jpg")
set_target_properties(DeepPictures PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_executable(DeepLab Tools/DeepLab.cpp)
target_link_libraries(DeepLab PRIVATE DeepSound)

# "NY: Deep", aufx Deep NYsy, bundle id com.NY.Deep. Output: <build>/AU/Deep.component (<build>/VST3/Deep.vst3)
makeasound_add_plugin(Deep
    FORMATS ${DEEP_FORMATS}
    OUTPUT_NAME "Deep"
    AU_BUNDLE_ID com.NY.Deep
    VST3_BUNDLE_ID com.NY.Deep.vst3
    COMPANY "NY"
    VERSION "${PROJECT_VERSION}"
    SOURCES Source/DeepPlugin.cpp Source/DeepEditor.cpp Source/Help.cpp Source/KnobEffect.cpp Source/UserPresets.cpp)
target_link_libraries(Deep PUBLIC DeepSound DeepPictures MakeASoundPluginUI MeterViews PresetViews HeardTime)
target_link_libraries(Deep PRIVATE HostKeys GuideButton)   # (its sources compile here, once: never PUBLIC)
target_compile_definitions(Deep PUBLIC DEEP_VERSION_STRING="${PROJECT_VERSION}")

# Offline tests (no host). Not shipped.
add_executable(DeepTests Tools/DeepTests.cpp Source/DeepPlugin.cpp Source/DeepEditor.cpp Source/Help.cpp Source/KnobEffect.cpp Source/UserPresets.cpp)
target_link_libraries(DeepTests PRIVATE DeepSound DeepPictures MakeASoundPlugin MakeASoundPluginUI MeterViews PresetViews HostKeys HeardTime GuideButton)
target_compile_definitions(DeepTests PRIVATE DEEP_VERSION_STRING="${PROJECT_VERSION}" DEEP_TEST_OUTPUT="${CMAKE_BINARY_DIR}/test-output")
if(WIN32)
    add_executable(DeepLoadTest Tools/DeepLoadTest.cpp)   # (CI: the built VST3 loads as a music app loads it)
endif()
