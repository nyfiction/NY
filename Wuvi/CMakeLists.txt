cmake_minimum_required(VERSION 3.22)

# Wuvi (by NY): a video + audio recorder made of shots. macOS on Apple Silicon first; Windows later (the platform
# parts are behind Source/Engine/Engine.h). macOS 13: ScreenCaptureKit's audio capture (system and one-app audio).
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS version")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
project(Wuvi VERSION 0.7.0 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The project lives in Google Drive; the build directory must NOT (Tools/paths.sh).
if(CMAKE_BINARY_DIR MATCHES "/Library/CloudStorage/" OR CMAKE_BINARY_DIR MATCHES "/Google Drive/")
    message(FATAL_ERROR "Refusing to build inside Google Drive (${CMAKE_BINARY_DIR}). Use Tools/build.sh: it builds "
                        "into ~/Library/Caches/NY Builds/Wuvi.")
endif()

# makeasound (DEV/Libs/makeasound, Eyal Amir, MIT): audio devices, and through it eacp (the UI, cameras).
# A local clone in ../Libs/makeasound wins; without one the pinned commit is fetched (as Wuv does).
set(MAKEASOUND_COMMIT f9af0a89c02e390313862f8cb6ac8a6b2dbd0b08)
set(MAKEASOUND_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/makeasound")
if(NOT EXISTS "${MAKEASOUND_DIR}/Lib/MakeASound/MakeASound.h")
    include(FetchContent)
    if(POLICY CMP0169)
        cmake_policy(SET CMP0169 OLD)
    endif()
    FetchContent_Declare(makeasound GIT_REPOSITORY https://github.com/eyalamirmusic/makeasound.git
                         GIT_TAG ${MAKEASOUND_COMMIT})
    FetchContent_Populate(makeasound)
    set(MAKEASOUND_DIR "${makeasound_SOURCE_DIR}")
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
    set(MAKEASOUND_${opt} OFF CACHE BOOL "Wuvi: makeasound devices and hosting only" FORCE)
endforeach()
# devices and (0.3.0: the mixer's plug-in slots) hosting, for Audio Units, as Wuv does; hosting needs the plug-in core
foreach(opt BUILD_DEVICES BUILD_PLUGIN BUILD_HOSTING)
    set(MAKEASOUND_${opt} ON CACHE BOOL "Wuvi: makeasound devices and hosting only" FORCE)
endforeach()
add_subdirectory("${MAKEASOUND_DIR}" "${CMAKE_BINARY_DIR}/makeasound" EXCLUDE_FROM_ALL)

# AudioInputsMS (DEV/Libs/AudioInputsMS): the input devices' list, channel names, which can be opened
set(AUDIOINPUTSMS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/AudioInputsMS")
if(NOT EXISTS "${AUDIOINPUTSMS_DIR}/include/AudioInputsMS/AudioInputs.h")
    message(FATAL_ERROR "AudioInputsMS not found at ${AUDIOINPUTSMS_DIR} (expected in DEV/Libs, next to this project)")
endif()
add_subdirectory("${AUDIOINPUTSMS_DIR}" "${CMAKE_BINARY_DIR}/AudioInputsMS")

# EffectsCore (DEV/Libs/EffectsCore): the mixer's EQ, compressor and limiter (0.3.0; its channel strip, as Ox uses)
set(EFFECTSCORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/EffectsCore")
if(NOT EXISTS "${EFFECTSCORE_DIR}/include/EffectsCore/EffectsCore.h")
    message(FATAL_ERROR "EffectsCore not found at ${EFFECTSCORE_DIR} (expected in DEV/Libs, next to this project)")
endif()
add_subdirectory("${EFFECTSCORE_DIR}" "${CMAKE_BINARY_DIR}/EffectsCore")

# GuideButton (DEV/Libs/GuideButton; 0.6.4): opens the guide, for the "?" in the top bar
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/GuideButton" "${CMAKE_BINARY_DIR}/GuideButton")

set(WUVI_DEFINITIONS WUVI_VERSION="${PROJECT_VERSION}")
set(WUVI_OPTIMISE -O2)

# The core: shots, sources, layers and their geometry, frame rates, the project file. Plain C++ (no platform), so the
# tests use it and a Windows version shares it.
add_library(WuviCore STATIC
    Source/Core/Model.cpp
    Source/Core/Geometry.cpp
    Source/Core/Arrange.cpp
    Source/Core/Windows.cpp
    Source/Core/Look.cpp
    Source/Core/FrameRates.cpp
    Source/Core/Json.cpp
    Source/Core/ProjectFile.cpp
    Source/Core/Naming.cpp
    Source/Core/Align.cpp
    Source/Core/Streaming.cpp)
target_include_directories(WuviCore PUBLIC Source)
target_compile_features(WuviCore PUBLIC cxx_std_20)
target_compile_options(WuviCore PRIVATE ${WUVI_OPTIMISE} -Wall -Wextra)
target_compile_definitions(WuviCore PUBLIC ${WUVI_DEFINITIONS})

# The engine (macOS): capture (ScreenCaptureKit, cameras through eacp), compositing (Core Image), writing
# (AVAssetWriter, one audio track per source), audio inputs (makeasound).
add_library(WuviEngine STATIC
    Source/Engine/Engine.mm
    Source/Engine/ScreenSources.mm
    Source/Engine/CameraSources.mm
    Source/Engine/TestSources.mm
    Source/Engine/TextSources.mm
    Source/Engine/Compositor.mm
    Source/Engine/ShotWriter.mm
    Source/Engine/AudioSources.cpp
    Source/Engine/Channels.cpp
    Source/Engine/AudioUnits.cpp
    Source/Engine/Rtmp.mm
    Source/Engine/StreamEncoder.mm
    Source/Engine/Keychain.mm)
target_include_directories(WuviEngine PUBLIC Source)
target_link_libraries(WuviEngine
    PUBLIC WuviCore eacp-core eacp-graphics EffectsCore::EffectsCore MakeASoundHosting MakeASoundHostedEditor
    PRIVATE eacp-camera MakeASound::Devices AudioInputsMS::AudioInputs
            "-framework ScreenCaptureKit" "-framework AVFoundation" "-framework CoreMedia" "-framework CoreVideo"
            "-framework CoreImage" "-framework Metal" "-framework AppKit" "-framework CoreAudio" "-framework Accelerate"
            "-framework AudioToolbox" "-framework VideoToolbox" "-framework Network" "-framework Security" "-framework Vision")
target_compile_options(WuviEngine PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc> ${WUVI_OPTIMISE})

# Wuvi's UI kit: a copy of Wuv's (Source/Kit), on eacp's component UI
file(GLOB WUVI_KIT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Source/Kit/*.cpp")
list(APPEND WUVI_KIT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/Source/Kit/FileDialogs.mm")
add_library(WuviKit STATIC ${WUVI_KIT_SOURCES})
target_include_directories(WuviKit PUBLIC Source)
target_link_libraries(WuviKit PUBLIC eacp-ui eacp-svg "-framework AppKit" "-framework UniformTypeIdentifiers")
target_compile_options(WuviKit PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc> $<$<COMPILE_LANGUAGE:CXX>:${WUVI_OPTIMISE}>)
target_compile_features(WuviKit PUBLIC cxx_std_20)

# The app icon (Resources/AppIcon.png -> AppIcon.icns)
set(WUVI_ICNS "${CMAKE_BINARY_DIR}/AppIcon.icns")
add_custom_command(OUTPUT "${WUVI_ICNS}"
    COMMAND /bin/rm -rf "${CMAKE_BINARY_DIR}/AppIcon.iconset"
    COMMAND /bin/mkdir -p "${CMAKE_BINARY_DIR}/AppIcon.iconset"
    COMMAND /bin/cp "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" "${CMAKE_BINARY_DIR}/AppIcon.iconset/icon_512x512@2x.png"
    COMMAND /usr/bin/sips -z 512 512 "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" --out "${CMAKE_BINARY_DIR}/AppIcon.iconset/icon_512x512.png" > /dev/null
    COMMAND /usr/bin/sips -z 256 256 "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" --out "${CMAKE_BINARY_DIR}/AppIcon.iconset/icon_256x256.png" > /dev/null
    COMMAND /usr/bin/sips -z 128 128 "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" --out "${CMAKE_BINARY_DIR}/AppIcon.iconset/icon_128x128.png" > /dev/null
    COMMAND /usr/bin/sips -z 32 32 "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" --out "${CMAKE_BINARY_DIR}/AppIcon.iconset/icon_32x32.png" > /dev/null
    COMMAND /usr/bin/sips -z 16 16 "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png" --out "${CMAKE_BINARY_DIR}/AppIcon.iconset/icon_16x16.png" > /dev/null
    COMMAND /usr/bin/iconutil -c icns "${CMAKE_BINARY_DIR}/AppIcon.iconset" -o "${WUVI_ICNS}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png"
    COMMENT "App icon")

add_executable(Wuvi MACOSX_BUNDLE
    Source/Main.cpp
    Source/UI/MainComponent.cpp
    Source/UI/TopBar.cpp
    Source/UI/ShotList.cpp
    Source/UI/LayoutPanel.cpp
    Source/UI/ShotView.cpp
    Source/UI/LayerDialog.cpp
    Source/UI/SourcesPanel.cpp
    Source/UI/MixerPanel.cpp
    Source/UI/BigMixer.cpp
    Source/UI/StreamDialog.cpp
    Source/UI/ChatPanel.cpp
    Source/UI/ChatWeb.mm
    Source/UI/PluginView.cpp
    Source/UI/GalleryView.cpp
    Source/UI/Dialogs.cpp
    Source/UI/TextPanel.cpp
    Source/UI/ColourPicker.cpp
    Source/UI/LookPanel.cpp
    Source/UI/TextEditor.mm
    Source/UI/MacWindow.mm
    Source/UI/Metal.cpp
    Source/UI/Credits.cpp
    "${WUVI_ICNS}")
set_source_files_properties("${WUVI_ICNS}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
set_target_properties(Wuvi PROPERTIES
    OUTPUT_NAME "Wuvi"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Info.plist.in"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Wuvi_artefacts/Release"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/Wuvi_artefacts/Release")
target_compile_options(Wuvi PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc> ${WUVI_OPTIMISE})
target_link_libraries(Wuvi PRIVATE GuideButton WuviKit WuviEngine WuviCore "-framework Carbon" "-framework WebKit")   # (Carbon: the input sources, for the font list)
# the window's metal (Source/UI/Metal.h), built into the program
res_embed_add(Wuvi NAMESPACE WuviMetal CATEGORY WuviMetal
    FILES Resources/metal/wuvi-metal-plate.jpg Resources/metal/wuvi-metal-frame.jpg)
# the licence texts, shown in the credits (Source/UI/Credits.h)
res_embed_add(Wuvi NAMESPACE WuviTexts CATEGORY WuviTexts FILES Resources/Licences.txt)
add_custom_command(TARGET Wuvi POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Licences.txt" "$<TARGET_BUNDLE_CONTENT_DIR:Wuvi>/Resources/Licences.txt")

# Tests: the core, and the engine with generated sources (a test pattern, test tones): no camera, screen or microphone
add_executable(WuviTests Tests/WuviTests.mm)
set_target_properties(WuviTests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/WuviTests_artefacts/Release"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/WuviTests_artefacts/Release")
target_link_libraries(WuviTests PRIVATE WuviEngine WuviCore "-framework AVFoundation" "-framework CoreMedia" "-framework Foundation" "-framework ImageIO")
target_compile_options(WuviTests PRIVATE -fobjc-arc ${WUVI_OPTIMISE})
