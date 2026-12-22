cmake_minimum_required(VERSION 3.24)
# Windows: Microsoft's C++ runtime built into the plug-in (/MT), not taken from MSVCP140.dll / VCRUNTIME140.dll, which a PC
# may lack (then the music app silently skips the plug-in). Every library must use the same one: CMP0091 makes the fetched
# ones with an older CMake minimum follow it too.
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Eeq (by NY): a resonance EQ plug-in - EQ sweeping done for you (2026-12-16). macOS: Apple Silicon only, as the other
# NY plug-ins. Must be set before project().
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

project(Eeq VERSION 0.9.4 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)   # makeasound's Mac code
endif()

# Audio Units on macOS (EEQ_VST3=ON adds the VST3 too: for Stressor here), VST3 on Windows
option(EEQ_VST3 "macOS: also build the VST3 (a check, not shipped)" OFF)
if(APPLE)
    set(EEQ_FORMATS AU)
    if(EEQ_VST3)
        list(APPEND EEQ_FORMATS VST3)
    endif()
else()
    set(EEQ_FORMATS VST3)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Nothing temporary in Google Drive (the owner's rule): Tools/build.sh builds in ~/Library/Caches/NY Builds/Eeq
if(CMAKE_BINARY_DIR MATCHES "/Library/CloudStorage/|/Google Drive/")
    message(FATAL_ERROR "Build Eeq outside Google Drive (Tools/build.sh does: ~/Library/Caches/NY Builds/Eeq)")
endif()

# EffectsCore: the sound (Resonance EQ 1.11.0, Channel EQ's filters). Changes to it are made there, never here.
set(EFFECTSCORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/EffectsCore")
if(NOT EXISTS "${EFFECTSCORE_DIR}/include/EffectsCore/ResonanceEq.h")
    message(FATAL_ERROR "EffectsCore 1.11.0 or later not found at ${EFFECTSCORE_DIR}")
endif()
add_subdirectory("${EFFECTSCORE_DIR}" "${CMAKE_BINARY_DIR}/EffectsCore")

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
    set(MAKEASOUND_${opt} OFF CACHE BOOL "Eeq: makeasound plug-in part only" FORCE)
endforeach()
set(MAKEASOUND_BUILD_PLUGIN ON CACHE BOOL "Eeq: makeasound plug-in part only" FORCE)
add_subdirectory("${MAKEASOUND_DIR}" "${CMAKE_BINARY_DIR}/makeasound" EXCLUDE_FROM_ALL)

# MeterViews (the EQ graph), ResonanceScan (what Learn hears), HostKeys (keys the panel does not use go to the host),
# InstanceLink (0.4.0: the bus LEARN ALL meets the other Eeqs on, as Ox's auto polarity), HeardTime (0.9.1: the panel's
# live displays wait until their sound is heard), GuideButton (0.9.3: the "?" that opens the guide)
foreach(lib MeterViews ResonanceScan HostKeys InstanceLink HeardTime GuideButton)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/${lib}/CMakeLists.txt")
        message(FATAL_ERROR "${lib} not found at Libs/${lib}")
    endif()
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/${lib}" "${CMAKE_BINARY_DIR}/${lib}")
endforeach()
heardtime_accept_host_latency()   # (the AU hears from the host how long the song holds this track back)

add_library(EeqLearn STATIC Source/Learn.cpp Source/LearnAll.cpp)
target_include_directories(EeqLearn PUBLIC Source)
target_link_libraries(EeqLearn PUBLIC EffectsCore::EffectsCore ResonanceScan InstanceLink HeardTime)

# The panel's background picture, built in (0.9.0; how it is made: Assets/README.md)
include(cmake/EmbedFile.cmake)
eeq_embed_file(EeqPanelPicture PanelPicture "${CMAKE_CURRENT_SOURCE_DIR}/Assets/panel-background.jpg")

# "NY: Eeq", aufx Eeqx NYsy, bundle id com.NY.Eeq. Output: <build>/AU/Eeq.component (<build>/VST3/Eeq.vst3)
makeasound_add_plugin(Eeq
    FORMATS ${EEQ_FORMATS}
    OUTPUT_NAME "Eeq"
    AU_BUNDLE_ID com.NY.Eeq
    VST3_BUNDLE_ID com.NY.Eeq.vst3
    COMPANY "NY"
    VERSION "${PROJECT_VERSION}"
    SOURCES Source/EeqPlugin.cpp Source/EeqEditor.cpp)
target_link_libraries(Eeq PUBLIC EeqLearn MakeASoundPluginUI MeterViews)
target_link_libraries(Eeq PRIVATE HostKeys GuideButton EeqPanelPicture)   # (its sources compile here, once: never PUBLIC)
target_compile_definitions(Eeq PUBLIC EEQ_VERSION_STRING="${PROJECT_VERSION}")

# Offline tests (no host) and EeqLab (Learn and render a file, for AudioCompare). Not shipped.
foreach(tool EeqTests EeqLab)
    add_executable(${tool} Tools/${tool}.cpp Source/EeqPlugin.cpp Source/EeqEditor.cpp)
    target_link_libraries(${tool} PRIVATE EeqLearn MakeASoundPlugin MakeASoundPluginUI MeterViews HostKeys GuideButton EeqPanelPicture)
    target_compile_definitions(${tool} PRIVATE EEQ_VERSION_STRING="${PROJECT_VERSION}" EEQ_TEST_OUTPUT="${CMAKE_BINARY_DIR}/test-output")
endforeach()
if(WIN32)
    add_executable(EeqLoadTest Tools/EeqLoadTest.cpp)   # (CI: the built VST3 loads as a music app loads it)
endif()
