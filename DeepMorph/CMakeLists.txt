cmake_minimum_required(VERSION 3.24)

# DeepMorph: every cycle of a sound redrawn in another shape, live (2026-12-23). macOS: Apple Silicon only, as the
# other NY plug-ins. Must be set before project().
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

project(DeepMorph VERSION 0.6.1 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)   # makeasound's Mac code
endif()

# Audio Units on macOS (DEEPMORPH_VST3=ON adds the VST3 too: for Stressor here), VST3 on Windows
option(DEEPMORPH_VST3 "macOS: also build the VST3 (a check, not shipped)" OFF)
if(APPLE)
    set(DEEPMORPH_FORMATS AU)
    if(DEEPMORPH_VST3)
        list(APPEND DEEPMORPH_FORMATS VST3)
    endif()
else()
    set(DEEPMORPH_FORMATS VST3)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Nothing temporary in Google Drive (the owner's rule): Tools/build.sh builds in ~/Library/Caches/NY Builds/DeepMorph
if(CMAKE_BINARY_DIR MATCHES "/Library/CloudStorage/|/Google Drive/")
    message(FATAL_ERROR "Build DeepMorph outside Google Drive (Tools/build.sh does: ~/Library/Caches/NY Builds/DeepMorph)")
endif()

# EffectsCore: the sound (CycleShaper.h), the meters' measuring. Changes to it are made there, never here.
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
    set(MAKEASOUND_${opt} OFF CACHE BOOL "DeepMorph: makeasound plug-in part only" FORCE)
endforeach()
set(MAKEASOUND_BUILD_PLUGIN ON CACHE BOOL "DeepMorph: makeasound plug-in part only" FORCE)
add_subdirectory("${MAKEASOUND_DIR}" "${CMAKE_BINARY_DIR}/makeasound" EXCLUDE_FROM_ALL)

# MeterViews (the meters), PresetViews (the preset bar and browser), HostKeys (keys the panel does not use go to the host),
# HeardTime (the live displays wait until their sound is heard), GuideButton (the "?"),
# CreditsCard (a click on NY | DeepMorph: the credits window)
foreach(lib MeterViews HostKeys PresetViews HeardTime GuideButton CreditsCard)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/${lib}" "${CMAKE_BINARY_DIR}/${lib}")
endforeach()
creditscard_use(METAL enamel LICENCES "${CMAKE_CURRENT_SOURCE_DIR}/docs/licenses.txt")
heardtime_accept_host_latency()   # (the Audio Unit hears how far the host holds its tracks back)

add_library(DeepMorphSound STATIC Source/Presets.cpp)
# (CycleShaper is compiled here until EffectsCore lists it itself)
get_target_property(DEEPMORPH_LIBRARY_SOURCES EffectsCore SOURCES)
if(NOT "src/CycleShaper.cpp" IN_LIST DEEPMORPH_LIBRARY_SOURCES)
    target_sources(DeepMorphSound PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/EffectsCore/src/CycleShaper.cpp")
endif()
target_include_directories(DeepMorphSound PUBLIC Source)
target_link_libraries(DeepMorphSound PUBLIC EffectsCore::EffectsCore)
set_target_properties(DeepMorphSound PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The panel's worn metal (Resources/deepmorph-background.jpg, made by the tool Libs/WornMetal from deepmorph-background.json: a
# build only needs the finished picture), compiled into the program
include(cmake/EmbedFile.cmake)
add_library(DeepMorphPictures STATIC)
deepmorph_embed_file(DeepMorphPictures panelBackground "${CMAKE_CURRENT_SOURCE_DIR}/Resources/deepmorph-background.jpg")
set_target_properties(DeepMorphPictures PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The sound's tools: DeepMorphLab renders a file, SoundTests checks the engine alone
foreach(tool DeepMorphLab SoundTests)
    add_executable(${tool} Tools/${tool}.cpp)
    target_link_libraries(${tool} PRIVATE DeepMorphSound)
endforeach()

# Output: <build>/AU/DeepMorph.component (<build>/VST3/DeepMorph.vst3)
set(DEEPMORPH_SOURCES Source/DeepMorphPlugin.cpp Source/DeepMorphEditor.cpp Source/Help.cpp Source/UserPresets.cpp)
makeasound_add_plugin(DeepMorph
    FORMATS ${DEEPMORPH_FORMATS}
    OUTPUT_NAME "DeepMorph"
    AU_BUNDLE_ID com.NY.DeepMorph
    VST3_BUNDLE_ID com.NY.DeepMorph.vst3
    COMPANY "NY"
    VERSION "${PROJECT_VERSION}"
    SOURCES ${DEEPMORPH_SOURCES})
target_link_libraries(DeepMorph PUBLIC DeepMorphSound DeepMorphPictures MakeASoundPluginUI MeterViews PresetViews HeardTime)
target_link_libraries(DeepMorph PRIVATE HostKeys GuideButton CreditsCard)   # (its sources compile here, once: never PUBLIC)
target_compile_definitions(DeepMorph PUBLIC DEEPMORPH_VERSION_STRING="${PROJECT_VERSION}")

# Offline tests of the plug-in and its panel (no host). Not shipped.
add_executable(DeepMorphTests Tools/DeepMorphTests.cpp ${DEEPMORPH_SOURCES})
target_link_libraries(DeepMorphTests PRIVATE DeepMorphSound DeepMorphPictures MakeASoundPlugin MakeASoundPluginUI MeterViews PresetViews HostKeys HeardTime GuideButton CreditsCard)
target_compile_definitions(DeepMorphTests PRIVATE DEEPMORPH_VERSION_STRING="${PROJECT_VERSION}" DEEPMORPH_TEST_OUTPUT="${CMAKE_BINARY_DIR}/test-output")
if(WIN32)
    add_executable(DeepMorphLoadTest Tools/DeepMorphLoadTest.cpp)   # (CI: the built VST3 loads as a music app loads it)
endif()
