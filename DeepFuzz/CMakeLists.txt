cmake_minimum_required(VERSION 3.24)
# Windows: Microsoft's C++ runtime built into the plug-in (/MT), not taken from MSVCP140.dll / VCRUNTIME140.dll, which a PC
# may lack (then the music app silently skips the plug-in). Every library must use the same one: CMP0091 makes the fetched
# ones with an older CMake minimum follow it too.
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# DeepFuzz (by NY; Fuz until 0.6.0): a bass guitar into a tight synth-like fuzz bass, played live (2026-12-19).
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
project(DeepFuzz VERSION 0.10.2 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)   # makeasound's Mac code
endif()

# Audio Units on macOS (FUZ_VST3=ON adds the VST3 too: for Stressor here), VST3 on Windows
option(FUZ_VST3 "macOS: also build the VST3 (a check, not shipped)" OFF)
if(APPLE)
    set(FUZ_FORMATS AU)
    if(FUZ_VST3)
        list(APPEND FUZ_FORMATS VST3)
    endif()
else()
    set(FUZ_FORMATS VST3)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(CMAKE_BINARY_DIR MATCHES "/Library/CloudStorage/|/Google Drive/")
    message(FATAL_ERROR "Build DeepFuzz outside Google Drive (Tools/build.sh does: ~/Library/Caches/NY Builds/DeepFuzz)")
endif()
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/EffectsCore" "${CMAKE_BINARY_DIR}/EffectsCore" EXCLUDE_FROM_ALL)
add_library(FuzSound STATIC Source/Presets.cpp)
target_include_directories(FuzSound PUBLIC Source)
target_link_libraries(FuzSound PUBLIC EffectsCore::EffectsCore)
add_executable(FuzLab Tools/FuzLab.cpp)
target_link_libraries(FuzLab PRIVATE FuzSound)
add_executable(FuzLine Tools/FuzLine.cpp)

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
    set(MAKEASOUND_${opt} OFF CACHE BOOL "DeepFuzz: makeasound plug-in part only" FORCE)
endforeach()
set(MAKEASOUND_BUILD_PLUGIN ON CACHE BOOL "DeepFuzz: makeasound plug-in part only" FORCE)
add_subdirectory("${MAKEASOUND_DIR}" "${CMAKE_BINARY_DIR}/makeasound" EXCLUDE_FROM_ALL)

# MeterViews (the meters), PresetViews (the preset bar and browser), HostKeys (keys the panel does not use go to the host),
# HeardTime (the live displays wait until their sound is heard)
foreach(lib MeterViews HostKeys PresetViews HeardTime GuideButton)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/${lib}" "${CMAKE_BINARY_DIR}/${lib}")
endforeach()
heardtime_accept_host_latency()   # (the AU hears from the host how long the song holds this track back)
# the panel's background picture, as a source file (Source/Background.h)
set(FUZ_PICTURE "${CMAKE_CURRENT_SOURCE_DIR}/Resources/deepfuzz-background.jpg")
set(FUZ_BACKGROUND "${CMAKE_BINARY_DIR}/generated/Background.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${FUZ_PICTURE}")
file(READ "${FUZ_PICTURE}" FUZ_HEX HEX)
string(LENGTH "${FUZ_HEX}" FUZ_HEX_LENGTH)
math(EXPR FUZ_BYTES "${FUZ_HEX_LENGTH} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," FUZ_HEX "${FUZ_HEX}")
string(REGEX REPLACE "((0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],))" "\\1\n" FUZ_HEX "${FUZ_HEX}")
file(CONFIGURE OUTPUT "${FUZ_BACKGROUND}" CONTENT "#include \"Background.h\"\nnamespace fuz\n{\nconst int backgroundPictureSize = ${FUZ_BYTES};\nconst std::uint8_t backgroundPicture[] = {\n${FUZ_HEX}\n};\n}\n" @ONLY)
unset(FUZ_HEX)
set(FUZ_SOURCES Source/FuzPlugin.cpp Source/FuzEditor.cpp Source/Help.cpp Source/UserPresets.cpp "${FUZ_BACKGROUND}")

# "NY: DeepFuzz", aufx Fuz1 NYsy, bundle id com.NY.DeepFuzz. Output: <build>/AU/DeepFuzz.component (<build>/VST3/DeepFuzz.vst3)
makeasound_add_plugin(DeepFuzz
    FORMATS ${FUZ_FORMATS}
    OUTPUT_NAME "DeepFuzz"
    AU_BUNDLE_ID com.NY.DeepFuzz
    VST3_BUNDLE_ID com.NY.DeepFuzz.vst3
    COMPANY "NY"
    VERSION "${PROJECT_VERSION}"
    SOURCES ${FUZ_SOURCES})
target_link_libraries(DeepFuzz PUBLIC FuzSound MakeASoundPluginUI MeterViews PresetViews HeardTime)
target_link_libraries(DeepFuzz PRIVATE HostKeys GuideButton)   # (its sources compile here, once: never PUBLIC)
target_compile_definitions(DeepFuzz PUBLIC FUZ_VERSION_STRING="${PROJECT_VERSION}")

# Offline tests (no host). Not shipped.
add_executable(FuzTests Tools/FuzTests.cpp ${FUZ_SOURCES})
target_link_libraries(FuzTests PRIVATE FuzSound MakeASoundPlugin MakeASoundPluginUI MeterViews PresetViews HostKeys HeardTime GuideButton)
target_compile_definitions(FuzTests PRIVATE FUZ_VERSION_STRING="${PROJECT_VERSION}" FUZ_TEST_OUTPUT="${CMAKE_BINARY_DIR}/test-output")
if(WIN32)
    add_executable(FuzLoadTest Tools/FuzLoadTest.cpp)   # (CI: the built VST3 loads as a music app loads it)
endif()
