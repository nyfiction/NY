cmake_minimum_required(VERSION 3.22)
# Windows (1.3.3): Microsoft's C++ runtime built into Wuv.exe (/MT), not taken from MSVCP140.dll / VCRUNTIME140.dll, which a
# PC may lack (then Wuv wouldn't start). Every library must use the same one: CMP0091 makes the fetched ones with an older
# CMake minimum follow it too. (eacp's hot reload wants the DLL runtime; Wuv doesn't use it.)
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# macOS: Apple Silicon only. Must be set before project() so CMake picks it up.
# Windows (1.0.28): x64 or Arm64, whichever the compiler targets (clang-cl or MSVC; the GitHub build uses clang-cl).
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
project(Wuv VERSION 1.3.3 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The project lives in Google Drive; the build directory must NOT: nothing temporary goes into Drive (Tools/paths.sh).
if(CMAKE_BINARY_DIR MATCHES "/Library/CloudStorage/" OR CMAKE_BINARY_DIR MATCHES "/Google Drive/")
    message(FATAL_ERROR "Refusing to build inside Google Drive (${CMAKE_BINARY_DIR}). Use Tools/build.sh: it builds "
                        "into ~/Library/Caches/NY Builds/Wuv.")
endif()

# (JUCE was removed in 0.45.0: the app, the tests and WuvLab use none of it.)

# LAME (DEV/Libs/lame: the upstream MP3 encoder library, LGPL): Export as MP3. Found relative to this folder.
set(LAME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/lame")
if(NOT EXISTS "${LAME_DIR}/include/lame.h")
    message(FATAL_ERROR "LAME not found at ${LAME_DIR} (expected in DEV/Libs, next to this project)")
endif()
add_subdirectory("${LAME_DIR}" "${CMAKE_BINARY_DIR}/lame")

# libFLAC (DEV/Libs/flac: FLAC 1.5.0, upstream, unchanged; Xiph's BSD licence - its notice goes with the app, see
# Resources/Licences.txt; 0.42.0): reading and writing FLAC. Only the C library is built (no programs, C++ wrapper,
# Ogg, tests or docs).
set(FLAC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/flac")
if(NOT EXISTS "${FLAC_DIR}/include/FLAC/stream_decoder.h")
    message(FATAL_ERROR "libFLAC not found at ${FLAC_DIR} (expected in DEV/Libs, next to this project)")
endif()
foreach(opt BUILD_CXXLIBS BUILD_PROGRAMS BUILD_EXAMPLES BUILD_TESTING BUILD_DOCS INSTALL_MANPAGES INSTALL_PKGCONFIG_MODULES
            INSTALL_CMAKE_CONFIG_MODULE WITH_OGG ENABLE_MULTITHREADING BUILD_SHARED_LIBS)
    set(${opt} OFF CACHE BOOL "Wuv: libFLAC only" FORCE)
endforeach()
add_subdirectory("${FLAC_DIR}" "${CMAKE_BINARY_DIR}/flac" EXCLUDE_FROM_ALL)
set_target_properties(FLAC PROPERTIES SYSTEM ON)

# Signalsmith Stretch + Linear (DEV/Libs/signalsmith: upstream, MIT, header-only): pitch shift and time stretch.
set(SIGNALSMITH_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/signalsmith")
if(NOT EXISTS "${SIGNALSMITH_DIR}/stretch/signalsmith-stretch.h")
    message(FATAL_ERROR "Signalsmith Stretch not found at ${SIGNALSMITH_DIR} (expected in DEV/Libs, next to this project)")
endif()
add_subdirectory("${SIGNALSMITH_DIR}" "${CMAKE_BINARY_DIR}/signalsmith")


# makeasound (DEV/Libs/makeasound, Eyal Amir, MIT; 0.35.0 pilot, the owner): plays the sound (Source/Audio/
# OutputDevice). Only its device library is built (no plug-ins, hosting, tests).
# Its own dependencies (miniaudio, eacp, Miro ...) are fetched at configure time into the build cache, not Drive.
# A local clone in ../Libs/makeasound wins; without one (a fresh checkout, the GitHub build machines) the pinned
# commit below is fetched. Keep MAKEASOUND_COMMIT = the local clone's commit when updating it.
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
    elseif(APPLE AND EXISTS "$ENV{HOME}/Library/Caches")
        set(CPM_SOURCE_CACHE "$ENV{HOME}/Library/Caches/NY Builds/makeasound/cpm")
    else()
        set(CPM_SOURCE_CACHE "${CMAKE_BINARY_DIR}/cpm")
    endif()
endif()
foreach(opt BUILD_ALL BUILD_APPS BUILD_TESTS BUILD_VALIDATOR BUILD_STRESSOR BUILD_VST3_VALIDATOR
            BUILD_EXAMPLES BUILD_MSAMPLER BUILD_OGG_VORBIS INSTALL_PLUGINS BUILD_AAX BUILD_CLAP)
    set(MAKEASOUND_${opt} OFF CACHE BOOL "Wuv: makeasound devices and hosting only" FORCE)
endforeach()
# devices (playback, recording) and, since 0.44.0, hosting (Audio Units; needs the plug-in core). Hosting compiles the
# VST3 SDK it vendors (MIT) too, though Wuv offers Audio Units only (the owner, 2026-12-07: no VST3).
foreach(opt BUILD_DEVICES BUILD_PLUGIN BUILD_HOSTING)
    set(MAKEASOUND_${opt} ON CACHE BOOL "Wuv: makeasound devices and hosting only" FORCE)
endforeach()
add_subdirectory("${MAKEASOUND_DIR}" "${CMAKE_BINARY_DIR}/makeasound" EXCLUDE_FROM_ALL)

# AudioInputsMS (DEV/Libs/AudioInputsMS; 0.36.0): recording and Auto Detect on makeasound - the makeasound version of
# AudioInputs (the JUCE version, retired 2026-12-13).
set(AUDIOINPUTSMS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/AudioInputsMS")
if(NOT EXISTS "${AUDIOINPUTSMS_DIR}/include/AudioInputsMS/AudioInputs.h")
    message(FATAL_ERROR "AudioInputsMS not found at ${AUDIOINPUTSMS_DIR} (expected in DEV/Libs, next to this project)")
endif()
add_subdirectory("${AUDIOINPUTSMS_DIR}" "${CMAKE_BINARY_DIR}/AudioInputsMS")

# EffectsCore (DEV/Libs/EffectsCore; 0.37.0): the effects, as a library of their own (other apps' effects will join
# it). Uses the signalsmith-stretch target added above.
set(EFFECTSCORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/EffectsCore")
if(NOT EXISTS "${EFFECTSCORE_DIR}/include/EffectsCore/EffectsCore.h")
    message(FATAL_ERROR "EffectsCore not found at ${EFFECTSCORE_DIR} (expected in DEV/Libs, next to this project)")
endif()
add_subdirectory("${EFFECTSCORE_DIR}" "${CMAKE_BINARY_DIR}/EffectsCore")

# GuideButton (DEV/Libs/GuideButton; 1.3.1): opens the guide, for the "?" in the top bar
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/GuideButton" "${CMAKE_BINARY_DIR}/GuideButton")
# Their headers count as system headers: Wuv's strict warnings apply to Wuv's own code only.
set_target_properties(signalsmith-stretch signalsmith-linear PROPERTIES SYSTEM ON)

# Wuv's core: the document, edits and undo, processing, loudness, peaks, file reading and writing. No UI code, so the
# tests use it too.
set(WUV_CORE_SOURCES
    Source/Core/AudioDocument.cpp
    Source/Core/Markers.cpp
    Source/Core/Ranges.cpp
    Source/Core/EditOps.cpp
    Source/Core/Process.cpp
    Source/Core/Loudness.cpp
    Source/Core/Analysis.cpp
    Source/Core/RoomTone.cpp
    Source/Core/LevelWatch.cpp
    Source/Core/PeakCache.cpp
    Source/Core/FileIO.cpp
    Source/Core/SavePresets.cpp
    Source/Core/Breaths.cpp Source/Core/EdgeClicks.cpp Source/Core/TwoMics.cpp
    Source/Core/AudioFiles.cpp
    Source/Core/FlacFiles.cpp
    Source/Core/SystemDecode.cpp
    Source/Core/Encoders.cpp
    Source/Core/TimeFormat.cpp
    Source/Core/Effects.cpp
    Source/Core/PitchTime.cpp
    Source/Core/Presets.cpp
    Source/Core/Xml.cpp
    Source/Core/Settings.cpp
    Source/Core/Chain.cpp
    Source/Core/PluginSkipList.cpp
    Source/Core/AudioUnits.cpp
    Source/Core/Generate.cpp
    Source/Core/Batch.cpp
    Source/Core/DevPaths.cpp
    Source/Core/Platform.cpp
    Source/Core/MediaFoundation.cpp)     # (Windows only: empty elsewhere)

# Built-in data: the Audio Unit skip table (Resources/AudioUnitSkipList.txt), read with BinaryData::...
# The built-in Audio Unit skip table, compiled in (0.45.0: a generated source, BinaryData.h / .cpp as before)
set(WUV_DATA_DIR "${CMAKE_BINARY_DIR}/WuvData")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AudioUnitSkipList.txt" WUV_SKIP_HEX HEX)
string(LENGTH "${WUV_SKIP_HEX}" WUV_SKIP_HEX_LEN)
math(EXPR WUV_SKIP_SIZE "${WUV_SKIP_HEX_LEN} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," WUV_SKIP_BYTES "${WUV_SKIP_HEX}")
file(WRITE "${WUV_DATA_DIR}/BinaryData.h.new" "#pragma once\n// Generated by CMakeLists.txt from Resources/AudioUnitSkipList.txt\nnamespace BinaryData\n{\nextern const char* const AudioUnitSkipList_txt;\nconst int AudioUnitSkipList_txtSize = ${WUV_SKIP_SIZE};\n}\n")
file(WRITE "${WUV_DATA_DIR}/BinaryData.cpp.new" "#include \"BinaryData.h\"\nnamespace\n{\nconst unsigned char skipList[] = { ${WUV_SKIP_BYTES} 0 };\n}\nconst char* const BinaryData::AudioUnitSkipList_txt = (const char*) skipList;\n")
configure_file("${WUV_DATA_DIR}/BinaryData.h.new" "${WUV_DATA_DIR}/BinaryData.h" COPYONLY)
configure_file("${WUV_DATA_DIR}/BinaryData.cpp.new" "${WUV_DATA_DIR}/BinaryData.cpp" COPYONLY)
add_library(WuvData STATIC "${WUV_DATA_DIR}/BinaryData.cpp")
target_include_directories(WuvData PUBLIC "${WUV_DATA_DIR}")

set(WUV_DEFINITIONS WUV_VERSION="${PROJECT_VERSION}")
if(APPLE)
    set(WUV_SYSTEM_LIBRARIES "-framework AudioToolbox" "-framework CoreAudio" "-framework CoreAudioKit"
                             "-framework CoreFoundation" "-framework AppKit")
else()   # Windows: Media Foundation (MP3 / AAC), the shell (dialogs, Recycle Bin, folders), COM
    set(WUV_SYSTEM_LIBRARIES mfplat mfreadwrite mfuuid ole32 shell32 user32)
endif()
if(MSVC)   # (clang-cl too) - UTF-8 sources and strings, no min / max macros, the standard maths constants
    set(WUV_OPTIMISE /O2 /utf-8)
    list(APPEND WUV_DEFINITIONS NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
else()
    set(WUV_OPTIMISE -O2)
endif()

# The app (0.45.0: a plain macOS bundle; the window is Wuv's UI kit on eacp). It lands where the scripts
# expect it: <build>/Wuv_artefacts/Release/Wuv.app
if(APPLE)
set(WUV_ICNS "${CMAKE_BINARY_DIR}/AppIcon.icns")
add_custom_command(OUTPUT "${WUV_ICNS}"
    COMMAND /bin/rm -rf "${CMAKE_BINARY_DIR}/AppIcon.iconset"
    COMMAND /bin/mkdir -p "${CMAKE_BINARY_DIR}/AppIcon.iconset"
    COMMAND /usr/bin/sips -z 512 512 "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" --out "${CMAKE_BINARY_DIR}/AppIcon.iconset/icon_512x512.png" > /dev/null
    COMMAND /bin/cp "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" "${CMAKE_BINARY_DIR}/AppIcon.iconset/icon_512x512@2x.png"
    COMMAND /usr/bin/sips -z 256 256 "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" --out "${CMAKE_BINARY_DIR}/AppIcon.iconset/icon_256x256.png" > /dev/null
    COMMAND /usr/bin/sips -z 128 128 "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" --out "${CMAKE_BINARY_DIR}/AppIcon.iconset/icon_128x128.png" > /dev/null
    COMMAND /usr/bin/sips -z 32 32 "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" --out "${CMAKE_BINARY_DIR}/AppIcon.iconset/icon_32x32.png" > /dev/null
    COMMAND /usr/bin/sips -z 16 16 "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" --out "${CMAKE_BINARY_DIR}/AppIcon.iconset/icon_16x16.png" > /dev/null
    COMMAND /usr/bin/iconutil -c icns "${CMAKE_BINARY_DIR}/AppIcon.iconset" -o "${WUV_ICNS}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png"
    COMMENT "App icon (Resources/AppIcon.png -> AppIcon.icns)")
set(WUV_APP_EXTRAS "${WUV_ICNS}")
else()
# Windows: the icon (Resources/AppIcon.ico, made by Tools/make_icon.py) and the manifest (UTF-8 file names, DPI) in
# Resources/Wuv.rc
set(WUV_APP_EXTRAS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Wuv.rc")
endif()
add_executable(Wuv MACOSX_BUNDLE WIN32
    Source/Main.cpp
    Source/Audio/Player.cpp
    Source/Audio/OutputDevice.cpp
    Source/UI/Icons.cpp
    Source/UI/MainComponent.cpp
    Source/UI/DocTabs.cpp
    Source/UI/DocView.cpp
    Source/UI/WaveView.cpp
    Source/UI/Overview.cpp
    Source/UI/Meters.cpp
    Source/UI/TransportBar.cpp
    Source/UI/TransportPanel.cpp
    Source/UI/Notes.cpp
    Source/UI/SaveFolder.cpp
    Source/UI/Toolbar.cpp
    Source/UI/Dialogs.cpp
    Source/UI/EffectDialog.cpp
    Source/UI/PluginView.cpp
    Source/UI/ChainDialog.cpp
    Source/UI/MarkerListDialog.cpp
    Source/UI/Spectrogram.cpp
    Source/UI/AnalysisWindows.cpp
    Source/UI/RecordWindow.cpp
    Source/UI/BatchWindow.cpp
    Source/UI/AboutCard.cpp
    Source/UI/ProgressWindow.cpp
    ${WUV_APP_EXTRAS}
    ${WUV_CORE_SOURCES})
if(APPLE)
    set_source_files_properties("${WUV_ICNS}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()
set_target_properties(Wuv PROPERTIES
    OUTPUT_NAME "Wuv"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Info.plist.in"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Wuv_artefacts/Release"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/Wuv_artefacts/Release")
target_compile_features(Wuv PRIVATE cxx_std_20)
target_compile_options(Wuv PRIVATE ${WUV_OPTIMISE})
target_compile_definitions(Wuv PRIVATE ${WUV_DEFINITIONS})
if(MSVC)
    target_link_options(Wuv PRIVATE /MANIFEST:NO /ENTRY:mainCRTStartup)   # (Wuv.rc carries the manifest; a window app with main())
endif()
if(APPLE)
    # The libraries' licence notices, inside the app (Contents/Resources/Licences.txt; 0.42.0)
    add_custom_command(TARGET Wuv POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Licences.txt" "$<TARGET_BUNDLE_CONTENT_DIR:Wuv>/Resources/Licences.txt")
    # The About card's icon (0.46.0): the app icon at 256 px, Contents/Resources/AboutIcon.png
    add_custom_command(TARGET Wuv POST_BUILD COMMAND /usr/bin/sips -z 256 256
        "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" --out "$<TARGET_BUNDLE_CONTENT_DIR:Wuv>/Resources/AboutIcon.png" > /dev/null)
    # The worn metal behind the controls (1.3.0; UI/Kit/Metal)
    foreach(picture metal-plate.jpg metal-frame.jpg)
        add_custom_command(TARGET Wuv POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/Resources/${picture}" "$<TARGET_BUNDLE_CONTENT_DIR:Wuv>/Resources/${picture}")
    endforeach()
else()
    # Windows: next to Wuv.exe (the installer copies the folder as it is)
    add_custom_command(TARGET Wuv POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Licences.txt" "$<TARGET_FILE_DIR:Wuv>/Licences.txt"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AboutIcon.png" "$<TARGET_FILE_DIR:Wuv>/AboutIcon.png"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Resources/metal-plate.jpg" "$<TARGET_FILE_DIR:Wuv>/metal-plate.jpg"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Resources/metal-frame.jpg" "$<TARGET_FILE_DIR:Wuv>/metal-frame.jpg")
endif()
target_include_directories(Wuv PRIVATE Source)
target_link_libraries(Wuv
    PRIVATE
        WuvKit
        GuideButton
        lame::mp3lame
        FLAC::FLAC
        signalsmith-stretch
        EffectsCore::EffectsCore
        WuvData
        MakeASoundHosting          # Audio Units (0.44.0)
        MakeASoundHostedEditor     # their own windows
        AudioInputsMS::AudioInputs
        MakeASound::Devices
        ${WUV_SYSTEM_LIBRARIES})

# The developer tools (not shipped): plain command-line programs on the core. They land where the scripts expect them:
# <build>/WuvTests_artefacts/Release/WuvTests and <build>/WuvLab_artefacts/Release/WuvLab
set(WUV_TOOL_LIBRARIES
    lame::mp3lame
    FLAC::FLAC
    signalsmith-stretch
    EffectsCore::EffectsCore
    WuvData
    MakeASoundHosting          # Audio Units (0.44.0)
    MakeASoundHostedEditor     # their own windows
    ${WUV_SYSTEM_LIBRARIES})

# Unit tests: the core, without a window. The reference files captured from earlier versions are in Tests/fixtures.
add_executable(WuvTests Tests/WuvTests.cpp ${WUV_CORE_SOURCES})
target_compile_definitions(WuvTests PRIVATE ${WUV_DEFINITIONS} WUV_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/Tests/fixtures")
target_link_libraries(WuvTests PRIVATE ${WUV_TOOL_LIBRARIES} AudioInputsMS::AudioInputs)

# WuvLab: measures files and tries effects on them, for tuning (Tools/WuvLab.cpp).
add_executable(WuvLab Tools/WuvLab.cpp ${WUV_CORE_SOURCES})
target_compile_definitions(WuvLab PRIVATE ${WUV_DEFINITIONS})
target_link_libraries(WuvLab PRIVATE ${WUV_TOOL_LIBRARIES})

foreach(tool WuvTests WuvLab)
    set_target_properties(${tool} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/${tool}_artefacts/Release"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/${tool}_artefacts/Release")
    target_compile_features(${tool} PRIVATE cxx_std_20)
    target_compile_options(${tool} PRIVATE ${WUV_OPTIMISE})
    target_include_directories(${tool} PRIVATE Source)
endforeach()

enable_testing()
add_test(NAME WuvTests COMMAND WuvTests)

# Wuv's UI kit (0.45.0): the window's building blocks on eacp's component UI (Source/UI/Kit)
file(GLOB WUV_KIT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Source/UI/Kit/*.cpp")   # (FileDialogs-Windows.cpp: Windows only inside)
if(APPLE)
    list(APPEND WUV_KIT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/Source/UI/Kit/FileDialogs.mm")
endif()
add_library(WuvKit STATIC ${WUV_KIT_SOURCES})
target_include_directories(WuvKit PUBLIC Source)
target_link_libraries(WuvKit PUBLIC eacp-ui eacp-svg)
if(APPLE)
    target_link_libraries(WuvKit PUBLIC "-framework AppKit" "-framework UniformTypeIdentifiers")
else()
    target_link_libraries(WuvKit PUBLIC ole32 shell32 user32)
endif()
target_compile_options(WuvKit PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc> $<$<COMPILE_LANGUAGE:CXX>:${WUV_OPTIMISE}>)
target_compile_definitions(WuvKit PRIVATE ${WUV_DEFINITIONS})
target_compile_features(WuvKit PUBLIC cxx_std_20)

# WuvUiProbe (not shipped): eacp's component UI drawn headless into a PNG
add_executable(WuvUiProbe Tools/UiProbe.cpp)
target_link_libraries(WuvUiProbe PRIVATE WuvKit)
