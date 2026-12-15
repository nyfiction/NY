# AudioInputsMS: choosing and recording audio inputs on macOS (and Windows since 1.2.0), on makeasound - no JUCE. A remake of AudioInputs
# (the JUCE version, retired 2026-12-13: no app used it any more) for apps moving to makeasound (Wuv 0.36.0 on, 2026-12-09: the
# owner, "for everything that uses shared libraries, create versions of those libraries that fit the new scheme").
# Same behaviour and rules; plain C++ types (std::string, std::filesystem) instead of JUCE's.
#
#   AudioInputsMS::Core         no audio devices (tests can use it): InputDetect, RecordSetup
#   AudioInputsMS::AudioInputs  + the devices: Recorder, InputScanner (makeasound + Core Audio)
#
# In a project (after makeasound is added, its Devices and Files libraries built):
#     add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/AudioInputsMS" "${CMAKE_BINARY_DIR}/AudioInputsMS")
#     target_link_libraries(MyApp PRIVATE AudioInputsMS::AudioInputs)
# Namespace: audioinputs (inline namespace ms, so its symbols never clash with the JUCE library's).

cmake_minimum_required(VERSION 3.22)
project(AudioInputsMS VERSION 1.2.0 LANGUAGES C CXX)

if(NOT TARGET MakeASound::Devices OR NOT TARGET MakeASound::Files)
    message(FATAL_ERROR "AudioInputsMS needs makeasound (its Devices and Files libraries): add it before AudioInputsMS")
endif()

add_library(AudioInputsMSCore STATIC src/InputDetect.cpp src/RecordSetup.cpp)
add_library(AudioInputsMS::Core ALIAS AudioInputsMSCore)
target_include_directories(AudioInputsMSCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(AudioInputsMSCore PUBLIC cxx_std_20)

# Core Audio on macOS; elsewhere (Windows, 1.2.0) makeasound's device list answers the same questions.
if(APPLE)
    add_library(AudioInputsMS STATIC src/Recorder.cpp src/InputScanner.cpp src/CoreAudioInfo.cpp)
    target_link_libraries(AudioInputsMS PRIVATE "-framework CoreAudio" "-framework CoreFoundation")
else()
    add_library(AudioInputsMS STATIC src/Recorder.cpp src/InputScanner.cpp src/CoreAudioInfo-Other.cpp)
endif()
add_library(AudioInputsMS::AudioInputs ALIAS AudioInputsMS)
target_link_libraries(AudioInputsMS PUBLIC AudioInputsMSCore PRIVATE MakeASound::Devices MakeASound::Files)

# The library's own tests (not built by the apps unless they ask for the target)
add_executable(AudioInputsMSTests EXCLUDE_FROM_ALL tests/AudioInputsMSTests.cpp)
target_link_libraries(AudioInputsMSTests PRIVATE AudioInputsMS)
