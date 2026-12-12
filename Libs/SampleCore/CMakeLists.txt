# SampleCore: turning a recording into zones. Plain C++20 since 2.0.0; three targets to pick from:
#
#   SampleCore::Core        the library alone: no JUCE, no other dependency (std::filesystem paths, std::string,
#                           its own JSON and WAV / AIFF reading and writing). Chop (on makeasound) uses this.
#   SampleCore::SampleCore  Core plus the file functions with JUCE types as they were before 2.0.0 (SampleCore/Juce.h:
#                           JUCE's own readers and writers). Needs JUCE added first. Jung and ToneDoctor use this,
#                           unchanged.
#   SampleCore::Flac        FLAC files for Core's loadAudio, through miniaudio's decoder: link it beside Core in a
#                           program that has a `miniaudio` target (makeasound adds one).
#
# In a project:
#     set(SAMPLECORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/SampleCore")
#     add_subdirectory("${SAMPLECORE_DIR}" "${CMAKE_BINARY_DIR}/SampleCore")
#     target_link_libraries(MyTarget PRIVATE SampleCore::Core SampleCore::Flac)   # or SampleCore::SampleCore
#
# They are INTERFACE libraries: their .cpp files are compiled into each target that links them, with that target's
# settings (as JUCE's own modules are).
#
# Alone (its own tests, which compare the plain files with JUCE's): tests/run_tests.sh.

cmake_minimum_required(VERSION 3.22)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)   # alone, not inside a project
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()

project(SampleCore VERSION 2.5.0 LANGUAGES C CXX)

if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    if(NOT SAMPLECORE_JUCE_DIR)
        message(FATAL_ERROR "Set SAMPLECORE_JUCE_DIR to a JUCE 9.0.6 folder (tests/run_tests.sh finds one)")
    endif()
    add_subdirectory("${SAMPLECORE_JUCE_DIR}" JUCE)
endif()

add_library(SampleCoreCore INTERFACE)
add_library(SampleCore::Core ALIAS SampleCoreCore)
target_sources(SampleCoreCore INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/NoteName.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Audio.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Pitch.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Analyser.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Chords.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Json.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Files.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Zones.cpp")
target_include_directories(SampleCoreCore INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(SampleCoreCore INTERFACE cxx_std_20)

add_library(SampleCoreFlac INTERFACE)
add_library(SampleCore::Flac ALIAS SampleCoreFlac)
target_sources(SampleCoreFlac INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src/Flac.cpp")
target_link_libraries(SampleCoreFlac INTERFACE SampleCoreCore miniaudio)   # (miniaudio: the program's own)

if(TARGET juce::juce_audio_formats)
    add_library(SampleCore INTERFACE)
    add_library(SampleCore::SampleCore ALIAS SampleCore)
    target_sources(SampleCore INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src/Juce.cpp")
    target_compile_definitions(SampleCore INTERFACE SAMPLECORE_WITH_JUCE=1)
    target_link_libraries(SampleCore INTERFACE SampleCoreCore juce::juce_core juce::juce_audio_basics juce::juce_audio_formats)
endif()

if(PROJECT_IS_TOP_LEVEL)
    juce_add_console_app(SampleCoreTests PRODUCT_NAME "SampleCoreTests")
    target_sources(SampleCoreTests PRIVATE tests/SampleCoreTests.cpp)
    target_include_directories(SampleCoreTests PRIVATE tests)
    target_compile_definitions(SampleCoreTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    # FLAC for the plain reader (compared with JUCE's): miniaudio's single header, from the folder run_tests.sh finds
    if(SAMPLECORE_MINIAUDIO_DIR)
        add_library(miniaudio STATIC tests/MiniaudioImpl.c)
        target_include_directories(miniaudio SYSTEM PUBLIC "${SAMPLECORE_MINIAUDIO_DIR}")
        target_link_libraries(miniaudio PRIVATE "-framework CoreAudio" "-framework CoreFoundation" "-framework AudioToolbox")
        target_link_libraries(SampleCoreTests PRIVATE SampleCore::Flac)
        target_compile_definitions(SampleCoreTests PRIVATE SAMPLECORE_TEST_FLAC=1)
    endif()
    # Core alone must build with no JUCE at all
    add_executable(SampleCoreNoJuce tests/NoJuce.cpp)
    target_link_libraries(SampleCoreNoJuce PRIVATE SampleCore::Core)
    target_link_libraries(SampleCoreTests
        PRIVATE
            SampleCore::SampleCore
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    enable_testing()
    add_test(NAME SampleCoreTests COMMAND SampleCoreTests)
endif()
