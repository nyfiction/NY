cmake_minimum_required(VERSION 3.22)

# The project lives in Google Drive; the build directory must NOT (the owner's rule: nothing temporary goes into Google
# Drive). Checked before project(), so a wrong folder gets no compiler checks written into it. Tools/build.sh builds
# to ~/Library/Caches/NY Builds/Chop (Tools/paths.sh).
if(CMAKE_BINARY_DIR MATCHES "/Library/CloudStorage/" OR CMAKE_BINARY_DIR MATCHES "/Google Drive/")
    message(FATAL_ERROR "The build folder ${CMAKE_BINARY_DIR} is inside Google Drive. Use Tools/build.sh "
                        "(it builds to ~/Library/Caches/NY Builds/Chop), or pass -B with a folder outside Drive.")
endif()

# Apple Silicon only. Must be set before project() so CMake picks it up.
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

project(Chop VERSION 2.19.1 LANGUAGES C CXX OBJC OBJCXX)   # (OBJC / OBJCXX: makeasound, the window)

set(CMAKE_CXX_STANDARD 20)

# Every symbol hidden unless something exports it on purpose (the AU's entry points), so another plug-in in the same
# process (Jung, Mug Synth in Logic) never binds to Chop's copies of shared code. Set here, before any library.
foreach(lang C CXX OBJC OBJCXX)
    set(CMAKE_${lang}_VISIBILITY_PRESET hidden)
endforeach()
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# SampleCore (DEV/Libs/SampleCore, its own git repository): the analysis, kinds and chords, the zone set and the Multi
# zone file. Shared with Jung; found relative to this folder, never by an absolute path. Change it there, not here.
set(SAMPLECORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/SampleCore")
if(NOT EXISTS "${SAMPLECORE_DIR}/include/SampleCore/SampleCore.h")
    message(FATAL_ERROR "SampleCore not found at ${SAMPLECORE_DIR} (expected in DEV/Libs, next to this project)")
endif()
add_subdirectory("${SAMPLECORE_DIR}" "${CMAKE_BINARY_DIR}/SampleCore")

# makeasound (DEV/Libs/makeasound, Eyal Amir, MIT): the plug-in shell (AU + Standalone), devices, MIDI, and eacp (the
# window's views). 2.0.0: Chop is built on it alone. Its own dependencies (miniaudio, eacp ...) are fetched at configure
# time into the CPM cache in ~/Library/Caches (never Google Drive).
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
        set(CPM_SOURCE_CACHE "$ENV{HOME}/Library/Caches/NY Builds/makeasound/cpm")
    endif()
endif()
foreach(opt BUILD_ALL BUILD_APPS BUILD_TESTS BUILD_HOSTING BUILD_VALIDATOR BUILD_STRESSOR BUILD_VST3_VALIDATOR
            BUILD_EXAMPLES BUILD_MSAMPLER BUILD_OGG_VORBIS INSTALL_PLUGINS BUILD_AAX BUILD_CLAP)
    set(MAKEASOUND_${opt} OFF CACHE BOOL "Chop: not needed" FORCE)
endforeach()
set(MAKEASOUND_BUILD_DEVICES ON CACHE BOOL "Chop: devices (recording, the Standalone)" FORCE)
set(MAKEASOUND_BUILD_PLUGIN ON CACHE BOOL "Chop: the plug-in shell" FORCE)
add_subdirectory("${MAKEASOUND_DIR}" "${CMAKE_BINARY_DIR}/makeasound" EXCLUDE_FROM_ALL)

# AudioInputsMS (DEV/Libs/AudioInputsMS, its own git repository; 1.1.0): recording and Auto Detect (InputDetect,
# RecordSetup, InputScanner, Recorder) on makeasound, no JUCE; shared with Wuv. It replaced AudioInputs (the JUCE
# version, 0.56.0-1.0.1). Source/Record/AudioInputs.h keeps Chop's names for them (sc::Recorder, sc::record::...).
set(AUDIOINPUTSMS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/AudioInputsMS")
if(NOT EXISTS "${AUDIOINPUTSMS_DIR}/include/AudioInputsMS/AudioInputs.h")
    message(FATAL_ERROR "AudioInputsMS not found at ${AUDIOINPUTSMS_DIR} (expected in DEV/Libs, next to this project)")
endif()
add_subdirectory("${AUDIOINPUTSMS_DIR}" "${CMAKE_BINARY_DIR}/AudioInputsMS")

# EffectsCore (DEV/Libs/EffectsCore, its own git repository; 1.1.0): the effects panel's Drive, Chorus, Delay and Reverb
# and the output limiters (Chop's own, moved there; plain C++, no JUCE); shared with Wuv. It adds Signalsmith
# (DEV/Libs/signalsmith) for its pitch effects. Source/Play/Effects.* and Limiter.h are Chop's side of it.
set(EFFECTSCORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/EffectsCore")
if(NOT EXISTS "${EFFECTSCORE_DIR}/include/EffectsCore/EffectsCore.h")
    message(FATAL_ERROR "EffectsCore not found at ${EFFECTSCORE_DIR} (expected in DEV/Libs, next to this project)")
endif()
add_subdirectory("${EFFECTSCORE_DIR}" "${CMAKE_BINARY_DIR}/EffectsCore")

# SamplePlay (DEV/Libs/SamplePlay, its own git repository, since 0.14.0): the instruments that play the takes (the
# keyboard's general instrument, the note preview). Shared with Jung later. Change it there, not here.
set(SAMPLEPLAY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/SamplePlay")
if(NOT EXISTS "${SAMPLEPLAY_DIR}/include/SamplePlay/SamplePlay.h")
    message(FATAL_ERROR "SamplePlay not found at ${SAMPLEPLAY_DIR} (expected in DEV/Libs, next to this project)")
endif()
add_subdirectory("${SAMPLEPLAY_DIR}" "${CMAKE_BINARY_DIR}/SamplePlay")

# PerKeyPressure (DEV/Libs/PerKeyPressure, header-only, as Mug Synth and Jung): whose aftertouch it is (poly aftertouch,
# MPE). 0.18.0: the General instrument's Dynamic play. Never copied here.
set(PERKEY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/PerKeyPressure")
if(NOT EXISTS "${PERKEY_DIR}/include/PerKeyPressure.h")
    message(FATAL_ERROR "PerKeyPressure not found at ${PERKEY_DIR} (expected next to the project, in DEV/Libs)")
endif()

# Chop's own core: the Cut Notes writer, the review, the keyboard player. No UI code, so the tests and the
# command-line tool use it too.
set(SC_CORE_SOURCES
    Source/AppFolders.cpp
    Source/Text.cpp
    Source/Platform/Trash.mm
    Source/Export/Writer.cpp
    Source/Review/Review.cpp
    Source/Play/BassKeyboard.cpp
    Source/Play/DrumKeyboard.cpp
    Source/Play/ChordKeyboard.cpp
    Source/Play/Effects.cpp
    Source/Engine/Engine.cpp
    Source/Engine/Timeline.cpp
    Source/Detect/TypeGuess.cpp
    Source/Detect/BestTakes.cpp
    Source/Record/NoteSpectrum.cpp
    Source/Presets/Presets.cpp
    Source/Presets/ZoneDocument.cpp
    Source/Generate/Generate.cpp)

# Unit tests: the core, without a window, plain C++ (1.3.0: Chop's own runner, Tests/Check.h). Not shipped.
add_executable(ChopTests Tests/ChopTests.cpp ${SC_CORE_SOURCES})
target_compile_features(ChopTests PRIVATE cxx_std_20)
target_compile_definitions(ChopTests PRIVATE CHOP_VERSION="${PROJECT_VERSION}")
target_include_directories(ChopTests PRIVATE "${SAMPLECORE_DIR}/tests" "${PERKEY_DIR}/include")   # its generated test recording
target_link_libraries(ChopTests
    PRIVATE
        MakeASound::Core   # (its MIDI events: the plug-in shell's MIDI test)
        SampleCore::Core
        SampleCore::Flac
        "-framework Foundation"
        SamplePlay::SamplePlay
        AudioInputsMS::AudioInputs
        EffectsCore::EffectsCore
        signalsmith-stretch)   # 2.16.0: generated samples (Source/Generate)

# The command-line tool (analyse a recording, probe chords / pitch tracks, write, au-check, virtual keys). Not shipped.
# 1.3.0: plain C++; au-check hosts the AU through AudioToolbox, the test keys are a CoreMIDI source.
add_executable(ChopTool Tools/ChopTool.cpp ${SC_CORE_SOURCES})
target_compile_features(ChopTool PRIVATE cxx_std_20)
target_compile_definitions(ChopTool PRIVATE CHOP_VERSION="${PROJECT_VERSION}")
target_include_directories(ChopTool PRIVATE "${PERKEY_DIR}/include")
target_link_libraries(ChopTool
    PRIVATE
        MakeASound::Core
        SampleCore::Core
        SampleCore::Flac
        "-framework Foundation"
        "-framework AudioToolbox"
        "-framework CoreMIDI"
        "-framework CoreFoundation"
        SamplePlay::SamplePlay
        AudioInputsMS::AudioInputs
        EffectsCore::EffectsCore
        signalsmith-stretch)

# Chop (2.0.0, on makeasound): an AU instrument for Logic ("NY: Chop", aumu Scut NYsy: the same identity, parameter ids
# and order as every Chop since 0.16.0, so songs and automation carry over; a song saved before 2.0.0 is read too) and
# the Standalone app (Source/Shell/App.mm: its menus, Open With, the snapshot modes).
# The window (2.0.0 on eacp; 2.1.0 on eacp's component UI, eacp-ui): Chop's own drawing kit and views (Source/Gui)
set(CHOP_GUI_SOURCES
    Source/Gui/About.cpp
    Source/Gui/Keymap.cpp
    Source/Gui/Canvas.cpp
    Source/Gui/Widgets.cpp
    Source/Gui/Host.cpp
    Source/Gui/Panels.cpp
    Source/Gui/Views.cpp
    Source/Gui/WriteSheet.cpp
    Source/Gui/RecordPanel.cpp
    Source/Gui/MainView.cpp)
makeasound_add_plugin(Chop
    FORMATS AU Standalone
    OUTPUT_NAME "Chop"
    BUNDLE_ID com.ny.chop
    COMPANY NY
    VERSION ${PROJECT_VERSION}
    NO_INSTALL
    SOURCES Source/Shell/ChopPlugin.cpp ${CHOP_GUI_SOURCES} ${SC_CORE_SOURCES}
    STANDALONE_SOURCES Source/Shell/App.mm)
target_compile_definitions(Chop PRIVATE CHOP_VERSION="${PROJECT_VERSION}" CHOP_PLUGIN_NAME="Chop" CHOP_PLUGIN_CODE="Scut")
target_include_directories(Chop PRIVATE "${PERKEY_DIR}/include")
set_source_files_properties(Source/Shell/App.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_compile_definitions(Chop-Standalone PRIVATE CHOP_VERSION="${PROJECT_VERSION}")
target_include_directories(Chop-Standalone PRIVATE "${PERKEY_DIR}/include")
target_link_libraries(Chop-Standalone PRIVATE SampleCore::Core SamplePlay::SamplePlay AudioInputsMS::AudioInputs EffectsCore::EffectsCore)
eacp_set_app_icon(Chop-Standalone IMAGE "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png")
# Finder's "Open With" for recordings
eacp_append_plist_xml(Chop-Standalone "\t<key>CFBundleDocumentTypes</key>\n\t<array>\n\t\t<dict>\n\t\t\t<key>CFBundleTypeExtensions</key>\n\t\t\t<array><string>wav</string><string>aif</string><string>aiff</string><string>flac</string></array>\n\t\t\t<key>CFBundleTypeName</key>\n\t\t\t<string>Audio recording</string>\n\t\t\t<key>CFBundleTypeRole</key>\n\t\t\t<string>Viewer</string>\n\t\t\t<key>LSHandlerRank</key>\n\t\t\t<string>Alternate</string>\n\t\t</dict>\n\t</array>\n")
target_link_libraries(Chop PRIVATE SampleCore::Core SampleCore::Flac SamplePlay::SamplePlay AudioInputsMS::AudioInputs
                                       EffectsCore::EffectsCore signalsmith-stretch eacp-ui "-framework Foundation")   # (2.1.0: eacp-ui, the window)

enable_testing()
add_test(NAME ChopTests COMMAND ChopTests)
