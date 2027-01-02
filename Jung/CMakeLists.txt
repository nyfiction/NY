cmake_minimum_required(VERSION 3.22)

# macOS: Apple Silicon only. Must be set before project() so CMake picks it up.
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

project(Jung VERSION 1.12.0 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)   # makeasound, eacp, Source/Platform (macOS only: they fail on Windows)
endif()

# The plug-in formats (1.3.0): the Audio Unit on macOS, VST3 on Windows (x64 and Arm64, built on GitHub's Windows
# machines). JUNG_VST3=ON adds a VST3 to the macOS build too (only to check the VST3 code here; not shipped).
option(JUNG_VST3 "macOS: also build the VST3 (a check, not shipped)" OFF)
if(APPLE)
    set(JUNG_FORMATS AU)
    if(JUNG_VST3)
        list(APPEND JUNG_FORMATS VST3)
    endif()
else()
    set(JUNG_FORMATS VST3)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Every symbol hidden unless something exports it on purpose (the AU's entry points), so a second plug-in in the same
# process never binds to Jung's copies of shared code (Chop met this). Set before any library, so they all inherit it.
foreach(lang C CXX OBJC OBJCXX)   # (on Windows a DLL exports nothing unless asked anyway)
    set(CMAKE_${lang}_VISIBILITY_PRESET hidden)
endforeach()
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

# Windows (1.3.0): M_PI and friends (SampleCore uses them), no min / max macros from windows.h, no "unsafe" warnings
# for the C library's plain functions.
if(WIN32)
    add_compile_definitions(_USE_MATH_DEFINES NOMINMAX _CRT_SECURE_NO_WARNINGS)
endif()

# The project lives in Google Drive; nothing temporary may go there (the owner's rule, 2026-12-07): the build folder is
# ~/Library/Caches/NY Builds/Jung (Tools/paths.sh, used by Tools/build.sh). A build folder inside Drive is refused.
if(CMAKE_BINARY_DIR MATCHES "/Library/CloudStorage/" OR CMAKE_BINARY_DIR MATCHES "/Google Drive/")
    message(FATAL_ERROR "The build folder ${CMAKE_BINARY_DIR} is inside Google Drive. Use Tools/build.sh (builds to ~/Library/Caches/NY Builds/Jung).")
endif()

# 1.1.0: Jung has no JUCE (the makeasound plan, docs/makeasound-plan.md). The plug-in shell is makeasound's, the window
# eacp's (Source/Window), the tests Jung's own (Tests/Support).

#==============================================================================
# The shared libraries next to the project in DEV/Libs (relative paths: the project may move, with Libs beside it).
# Each has a README.md to read before changing it; one session changes a shared library at a time.

# PerKeyPressure (0.38.0): per-key aftertouch (header only).
set(PERKEY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/PerKeyPressure")
if(NOT EXISTS "${PERKEY_DIR}/include/PerKeyPressure.h")
    message(FATAL_ERROR "PerKeyPressure not found at ${PERKEY_DIR} (expected in DEV/Libs, next to Jung)")
endif()

# SampleCore (0.93.0): recordings -> zones, audio files, JSON. Jung links its plain core (SampleCore::Core) and FLAC.
set(SAMPLECORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/SampleCore")
if(NOT EXISTS "${SAMPLECORE_DIR}/include/SampleCore/SampleCore.h")
    message(FATAL_ERROR "SampleCore not found at ${SAMPLECORE_DIR} (expected in DEV/Libs, next to Jung)")
endif()
add_subdirectory("${SAMPLECORE_DIR}" "${CMAKE_BINARY_DIR}/SampleCore")

# SamplePlay (0.101.0): plays recorded samples (the bass's and the drums' SAMPLE mode).
set(SAMPLEPLAY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/SamplePlay")
if(NOT EXISTS "${SAMPLEPLAY_DIR}/include/SamplePlay/SamplePlay.h")
    message(FATAL_ERROR "SamplePlay not found at ${SAMPLEPLAY_DIR} (expected in DEV/Libs, next to Jung)")
endif()
add_subdirectory("${SAMPLEPLAY_DIR}" "${CMAKE_BINARY_DIR}/SamplePlay")

# ToneCore (0.116.0): the bass's EQ and ladder, measuring a bass's tone and suggesting its EQ. Its own CMake links
# SampleCore's JUCE adapter (which its code doesn't use), so Jung compiles its sources itself with the plain SampleCore;
# a ToneCore change would let Jung add_subdirectory it again (to agree with the ToneDoctor session first).
set(TONECORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/ToneCore")
if(NOT EXISTS "${TONECORE_DIR}/include/ToneCore/ToneCore.h")
    message(FATAL_ERROR "ToneCore not found at ${TONECORE_DIR} (expected in DEV/Libs, next to Jung)")
endif()
set(JUNG_TONECORE_SOURCES "${TONECORE_DIR}/src/Profile.cpp" "${TONECORE_DIR}/src/Targets.cpp"
    "${TONECORE_DIR}/src/Suggest.cpp" "${TONECORE_DIR}/src/Issues.cpp")
set(JUNG_TONECORE_INCLUDES "${TONECORE_DIR}/include")

# makeasound (Eyal Amir, MIT): the plug-in shell (Audio Unit), eacp (the window), hosting (none used now), and miniaudio
# (FLAC for SampleCore::Flac). Its dependencies come from the CPM cache in ~/Library/Caches (never Google Drive). It
# vendors the VST3 SDK (MIT): ship its notice with anything built on it.
# A local clone in ../Libs/makeasound wins; without one (a fresh checkout of the NY repository, the GitHub build
# machines) the pinned commit below is fetched. Keep MAKEASOUND_COMMIT = the local clone's commit when updating it.
set(MAKEASOUND_COMMIT f9af0a89c02e390313862f8cb6ac8a6b2dbd0b08)
set(MAKEASOUND_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/makeasound")
if(NOT EXISTS "${MAKEASOUND_DIR}/Lib/MakeASound/MakeASound.h")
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
        set(CPM_SOURCE_CACHE "$ENV{HOME}/Library/Caches/NY Builds/makeasound/cpm")   # (GitHub's machines set the variable)
    endif()
endif()
foreach(opt BUILD_ALL BUILD_APPS BUILD_TESTS BUILD_VALIDATOR BUILD_STRESSOR BUILD_VST3_VALIDATOR
            BUILD_EXAMPLES BUILD_MSAMPLER BUILD_OGG_VORBIS INSTALL_PLUGINS BUILD_AAX BUILD_CLAP BUILD_HOSTING)
    set(MAKEASOUND_${opt} OFF CACHE BOOL "Jung: makeasound's devices and plug-in parts" FORCE)
endforeach()
if(APPLE AND JUNG_VST3)   # (JungFormatCheck hosts both formats)
    set(MAKEASOUND_BUILD_HOSTING ON CACHE BOOL "Jung: makeasound's hosting, for JungFormatCheck" FORCE)
endif()
foreach(opt BUILD_DEVICES BUILD_PLUGIN)
    set(MAKEASOUND_${opt} ON CACHE BOOL "Jung: makeasound's devices and plug-in parts" FORCE)
endforeach()
add_subdirectory("${MAKEASOUND_DIR}" "${CMAKE_BINARY_DIR}/makeasound" EXCLUDE_FROM_ALL)

# HeardTime (1.5.1; its 1.1.0 since 1.5.2): the window's moving displays wait until their sound is heard. After
# makeasound: the Audio Unit hears from the host how long the song holds this track back (a patched copy of makeasound's
# adapter in the build folder; the checkout is never changed).
set(HEARDTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/HeardTime")
if(NOT EXISTS "${HEARDTIME_DIR}/include/HeardTime/HeardTime.h")
    message(FATAL_ERROR "HeardTime not found at ${HEARDTIME_DIR} (expected in DEV/Libs, next to Jung)")
endif()
add_subdirectory("${HEARDTIME_DIR}" "${CMAKE_BINARY_DIR}/HeardTime")
# GuideButton (1.7.1): opens the Getting Started guide from the window's "?" (an INTERFACE library: compiled with Jung's eacp)
set(GUIDEBUTTON_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/GuideButton")
if(NOT EXISTS "${GUIDEBUTTON_DIR}/include/GuideButton/GuideButton.h")
    message(FATAL_ERROR "GuideButton not found at ${GUIDEBUTTON_DIR} (expected in DEV/Libs, next to Jung)")
endif()
add_subdirectory("${GUIDEBUTTON_DIR}" "${CMAKE_BINARY_DIR}/GuideButton")
heardtime_accept_host_latency()

# zlib (songs' packed parts, the .jung bundles): the Mac's own; on Windows zlib 1.3.1, fetched and built here.
if(APPLE)
    set(JUNG_ZLIB z)
else()
    include(FetchContent)
    FetchContent_Declare(jungzlib URL https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
                         URL_HASH SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23)
    FetchContent_Populate(jungzlib)
    add_library(JungZlib STATIC)
    foreach(f adler32 compress crc32 deflate infback inffast inflate inftrees trees uncompr zutil)
        target_sources(JungZlib PRIVATE "${jungzlib_SOURCE_DIR}/${f}.c")
    endforeach()
    target_include_directories(JungZlib PUBLIC "${jungzlib_SOURCE_DIR}")
    target_compile_definitions(JungZlib PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
    set(JUNG_ZLIB JungZlib)
endif()

#==============================================================================
# The factory Grooves (pattern data), compiled into the program (cmake/EmbedFiles.cmake: groovefiles::all()).
include(cmake/EmbedFiles.cmake)
file(GLOB JUNG_GROOVE_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Grooves/*.json")
# 1.5.4: two presets exist only in the owner's own builds: their Grooves (and the tests that spell them out) are in
# Content/Private, never in git. A checkout of the repository doesn't have the folder, so every release is made without
# them; JUNG_PUBLIC=ON leaves them out here too (Tools/build.sh with JUNG_PUBLIC=1).
option(JUNG_PUBLIC "Build Jung as the downloads have it, without the local presets" OFF)
set(JUNG_PRIVATE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Content/Private")
file(GLOB JUNG_PRIVATE_GROOVES CONFIGURE_DEPENDS "${JUNG_PRIVATE_DIR}/Grooves/*.json")
if(JUNG_PRIVATE_GROOVES AND NOT JUNG_PUBLIC)
    list(APPEND JUNG_GROOVE_FILES ${JUNG_PRIVATE_GROOVES})
    set(JUNG_LOCAL_PRESETS 1)
else()
    set(JUNG_LOCAL_PRESETS 0)
endif()
add_compile_definitions(JUNG_LOCAL_PRESETS=${JUNG_LOCAL_PRESETS})
file(WRITE "${CMAKE_BINARY_DIR}/local-presets.txt" "${JUNG_LOCAL_PRESETS}\n")   # (read by Tools/make_installer.sh and make_guide.sh)
message(STATUS "Jung: local presets ${JUNG_LOCAL_PRESETS}")
jung_embed_files(JungGrooves groovefiles GrooveFiles.h ${JUNG_GROOVE_FILES})
# 1.7.0 (the owner): the downloads' Jung and tools hold only their ten presets' Grooves (Presets.h, publicPresetNames);
# the test program keeps every Grooves file (it tests the whole catalog, and the downloads' as a second run).
set(JUNG_SHIPPED_GROOVES JungGrooves)
if(NOT JUNG_LOCAL_PRESETS)
    set(_shipped ${JUNG_GROOVE_FILES})
    list(FILTER _shipped INCLUDE REGEX "/(1_twostep|2_jungle|3_halftime|4_rollers|6_dubstep|7_riddim|9a_bigapple)\\.json$")
    jung_embed_files(JungGroovesShipped groovefiles GrooveFiles.h ${_shipped})
    set(JUNG_SHIPPED_GROOVES JungGroovesShipped)
endif()

# The window's metal: one baked picture per layout (Source/Window/Skin.h; made by Skin/make_skin.sh).
jung_embed_files(JungSkin skinfiles SkinFiles.h "${CMAKE_CURRENT_SOURCE_DIR}/Skin/drums.jpg"
    "${CMAKE_CURRENT_SOURCE_DIR}/Skin/bass.jpg" "${CMAKE_CURRENT_SOURCE_DIR}/Skin/groove.jpg"
    "${CMAKE_CURRENT_SOURCE_DIR}/Skin/jungbass.jpg")

# The engine and everything it reads and writes (plain C++).
set(JUNG_CORE_SOURCES
    Source/JungEngine.cpp
    Source/JungBass.cpp
    Source/AddOns.cpp
    Source/Sounds.cpp
    Source/Engine/ParamTable.cpp
    Source/StateXml.cpp
    Source/State.cpp
    Source/KitStore.cpp
    Source/Text.cpp
    Source/Zip.cpp
    Source/Bundle.cpp
    Source/ToneCheck.cpp
    Source/Samples/SampleLibrary.cpp
    Source/Samples/Recordings.cpp
    Source/Samples/SampleManager.cpp
    Source/Samples/ZoneEdit.cpp
    Source/Samples/Importer.cpp
    Source/Seq/GrooveParser.cpp
    Source/Seq/VariationState.cpp
    Source/Seq/GrooveModel.cpp
    ${JUNG_TONECORE_SOURCES})
if(APPLE)
    list(APPEND JUNG_CORE_SOURCES Source/Platform/MidiInputs.mm Source/Platform/Trash.mm)
else()
    list(APPEND JUNG_CORE_SOURCES Source/Platform/Windows.cpp)
endif()

# Keys the window does not use go on to the music app (1.3.2): the Mac's route (eacp's key forwarder), a stub elsewhere
if(APPLE)
    set(JUNG_HOSTKEYS_SOURCES Source/MS/HostKeys-macOS.mm)
    set_source_files_properties(Source/MS/HostKeys-macOS.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
else()
    set(JUNG_HOSTKEYS_SOURCES Source/MS/HostKeys-Other.cpp)
endif()

# The window (1.1.0, on eacp): the kit in Window/Kit (copied from the owner's Wuv and adapted), Jung's look, controls and
# panels.
set(JUNG_WINDOW_SOURCES
    Source/Window/Kit/Kit.cpp Source/Window/Kit/Tooltip.cpp Source/Window/Kit/Widgets.cpp Source/Window/Kit/Snapshot.cpp
    Source/Window/Look.cpp Source/Window/Skin.cpp Source/Window/AboutCard.cpp Source/Window/Controls.cpp Source/Window/Dialogs.cpp Source/Window/Strips.cpp
    Source/Window/Panels.cpp Source/Window/Sequencer.cpp Source/Window/NotesPanel.cpp Source/Window/BassKitRow.cpp Source/Window/BassNotesPanel.cpp Source/Window/BassWindow.cpp Source/Window/JungWindow.cpp Source/Window/GrooveEditor.cpp
    Source/Window/SampleViewer.cpp Source/Window/SoundsPanel.cpp Source/Window/ImportPanel.cpp Source/Window/TonePanel.cpp Source/Window/PresetKeysPanel.cpp
    Source/Window/ShowoffOverlay.cpp Source/Window/ShowoffStage.cpp Source/Window/KeyRoute.cpp)
if(APPLE)
    set_source_files_properties(${JUNG_WINDOW_SOURCES} PROPERTIES COMPILE_OPTIONS "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
endif()

set(JUNG_LIBRARIES SampleCore::Core SampleCore::Flac ${JUNG_ZLIB} SamplePlay::SamplePlay HeardTime)
set(JUNG_WINDOW_LIBRARIES JungSkin MakeASoundPluginUI eacp-svg GuideButton)
if(APPLE)
    list(APPEND JUNG_LIBRARIES "-framework Accelerate" "-framework CoreMIDI" "-framework Foundation")
    list(APPEND JUNG_WINDOW_LIBRARIES "-framework AppKit" "-framework UniformTypeIdentifiers")
else()
    list(APPEND JUNG_LIBRARIES winmm shell32 ole32)
endif()

#==============================================================================
# Jung, the Audio Unit: "NY: Jung", aumu Jung NYsy, bundle com.ny.jung (the identities every song names), on makeasound's
# plug-in shell (Source/MS/JungPlugin.*). Output: <build>/AU/Jung.component. Never copied into ~/Library by the build:
# Tools/install_local.sh does that. The VST3 (Windows, 1.3.0): <build>/VST3/Jung.vst3, its class id from the same codes.
makeasound_add_plugin(Jung
    FORMATS ${JUNG_FORMATS}
    NO_AUDIO_INPUT
    OUTPUT_NAME "Jung"
    AU_BUNDLE_ID com.ny.jung
    VST3_BUNDLE_ID com.ny.jung.vst3
    COMPANY "NY"
    VERSION "${PROJECT_VERSION}"
    SOURCES Source/MS/JungPlugin.cpp ${JUNG_HOSTKEYS_SOURCES} ${JUNG_CORE_SOURCES} ${JUNG_WINDOW_SOURCES})
target_compile_definitions(Jung PUBLIC JUNG_VERSION="${PROJECT_VERSION}")
target_include_directories(Jung PUBLIC "${PERKEY_DIR}/include" ${JUNG_TONECORE_INCLUDES})
target_link_libraries(Jung PUBLIC ${JUNG_SHIPPED_GROOVES} ${JUNG_LIBRARIES} ${JUNG_WINDOW_LIBRARIES})

# JungBass (1.11.0): Jung's bass alone, played note by note, with a side chain for DUCK: "NY: JungBass", aumu JnBs NYsy, bundle
# com.ny.jungbass. The same shell, engine, presets and samples; JUNG_BASS_PLUGIN=1 makes it JungBass (Source/MS/JungPlugin.h).
makeasound_add_plugin(JungBass
    FORMATS ${JUNG_FORMATS}
    OUTPUT_NAME "JungBass"
    AU_BUNDLE_ID com.ny.jungbass
    VST3_BUNDLE_ID com.ny.jungbass.vst3
    COMPANY "NY"
    VERSION "${PROJECT_VERSION}"
    SOURCES Source/MS/JungPlugin.cpp ${JUNG_HOSTKEYS_SOURCES} ${JUNG_CORE_SOURCES} ${JUNG_WINDOW_SOURCES})
target_compile_definitions(JungBass PUBLIC JUNG_VERSION="${PROJECT_VERSION}" JUNG_BASS_PLUGIN=1)
target_include_directories(JungBass PUBLIC "${PERKEY_DIR}/include" ${JUNG_TONECORE_INCLUDES})
target_link_libraries(JungBass PUBLIC ${JUNG_SHIPPED_GROOVES} ${JUNG_LIBRARIES} ${JUNG_WINDOW_LIBRARIES})

#==============================================================================
# Not shipped: the tests, the tool, the window drawn without a host.

# JungTests (1.1.0): Jung's own test kit (Tests/Support) and the suites (Tests/Suites); Tests/Fixtures holds results frozen
# from JUCE while the tests still compared with it. JUNG_TEST_SUITE_FILTER (file names without .cpp, "Core;Sequencer"):
# build only those suites.
file(GLOB JUNG_TEST_SUITES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Tests/Suites/*.cpp")
if(JUNG_LOCAL_PRESETS)
    file(GLOB JUNG_PRIVATE_SUITES CONFIGURE_DEPENDS "${JUNG_PRIVATE_DIR}/Tests/*.cpp")
    list(APPEND JUNG_TEST_SUITES ${JUNG_PRIVATE_SUITES})
endif()
if(JUNG_TEST_SUITE_FILTER)
    set(_kept)
    foreach(_f ${JUNG_TEST_SUITES})
        get_filename_component(_n "${_f}" NAME_WE)
        if(_n IN_LIST JUNG_TEST_SUITE_FILTER)
            list(APPEND _kept "${_f}")
        endif()
    endforeach()
    set(JUNG_TEST_SUITES ${_kept})
endif()
add_executable(JungTests Tests/Support/TestMain.cpp Tests/Support/TestKit.cpp Tests/Support/TestHost.cpp Tests/Support/Helpers.cpp
    ${JUNG_TEST_SUITES} Source/Content/FactoryLibrary.cpp Source/Content/OfflineDsp.cpp
    ${JUNG_CORE_SOURCES} ${JUNG_WINDOW_SOURCES})
target_compile_definitions(JungTests PRIVATE JUNG_VERSION="${PROJECT_VERSION}" JUNG_BUILD_FOLDER="${CMAKE_BINARY_DIR}"
    JUNG_IMPORTED_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Content/Imported" JUNG_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(JungTests PRIVATE "${PERKEY_DIR}/include" ${JUNG_TONECORE_INCLUDES})
target_link_libraries(JungTests PRIVATE JungGrooves ${JUNG_LIBRARIES} ${JUNG_WINDOW_LIBRARIES})
set_target_properties(JungTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/JungTests_artefacts/Release")
# Windows gives a program's main thread 1 MB of stack (the Mac 8 MB): the suites hold whole test plug-ins (~400 KB each)
# as locals, up to 1.6 MB in one suite, so the test program asks for 32 MB there. (Jung itself has no frame over 128 KB:
# checked with -Wframe-larger-than, 1.3.0; only the offline factory-library code, in JungTests and JungTool, has 400 KB.)
if(WIN32)
    target_link_options(JungTests PRIVATE "/STACK:33554432")
endif()

# JungTool: the factory sample library, the Jungle OG pack, analysis, imports, the tone check (Tools/JungTool.cpp).
add_executable(JungTool Tools/JungTool.cpp Source/Content/FactoryLibrary.cpp Source/Content/OfflineDsp.cpp ${JUNG_CORE_SOURCES})
target_compile_definitions(JungTool PRIVATE JUNG_VERSION="${PROJECT_VERSION}" JUNG_BUILD_FOLDER="${CMAKE_BINARY_DIR}")
target_include_directories(JungTool PRIVATE "${PERKEY_DIR}/include" ${JUNG_TONECORE_INCLUDES})
target_link_libraries(JungTool PRIVATE ${JUNG_SHIPPED_GROOVES} ${JUNG_LIBRARIES})
set_target_properties(JungTool PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/JungTool_artefacts/Release")
if(WIN32)
    target_link_options(JungTool PRIVATE "/STACK:33554432")   # (the factory library's 400 KB frames, see JungTests)
endif()

# JungShot (1.1.0): draws the window with no host into PNGs (Tools/JungShot.cpp).
add_executable(JungShot Tools/JungShot.cpp ${JUNG_CORE_SOURCES} ${JUNG_WINDOW_SOURCES})
target_compile_definitions(JungShot PRIVATE JUNG_VERSION="${PROJECT_VERSION}" JUNG_BUILD_FOLDER="${CMAKE_BINARY_DIR}")
target_include_directories(JungShot PRIVATE "${PERKEY_DIR}/include" ${JUNG_TONECORE_INCLUDES})
target_link_libraries(JungShot PRIVATE ${JUNG_SHIPPED_GROOVES} ${JUNG_LIBRARIES} ${JUNG_WINDOW_LIBRARIES})
set_target_properties(JungShot PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/JungShot_artefacts/Release")

# JungLoadTest (1.7.3, Windows): loads the built VST3 as a music app does (the workflow runs it on each build).
if(WIN32)
    add_executable(JungLoadTest Tools/JungLoadTest.cpp)
endif()

# JungFormatCheck (1.3.0, macOS with JUNG_VST3=ON): plays the installed Audio Unit and the VST3 the same way and compares
# every sample (Tools/JungFormatCheck.cpp).
if(APPLE AND JUNG_VST3)
    add_executable(JungFormatCheck Tools/JungFormatCheck.cpp)
    target_link_libraries(JungFormatCheck PRIVATE MakeASoundHosting)
    set_target_properties(JungFormatCheck PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/JungFormatCheck_artefacts/Release")
endif()

enable_testing()
add_test(NAME JungTests COMMAND JungTests)
