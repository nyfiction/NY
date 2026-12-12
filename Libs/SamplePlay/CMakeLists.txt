# SamplePlay: instruments that play recorded samples (plain C++ core; JUCE / SampleCore adapters header-only).
#
# In a project (after add_subdirectory(JUCE) and SampleCore):
#     set(SAMPLEPLAY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/SamplePlay")
#     add_subdirectory("${SAMPLEPLAY_DIR}" "${CMAKE_BINARY_DIR}/SamplePlay")
#     target_link_libraries(MyTarget PRIVATE SamplePlay::SamplePlay)
#
# An INTERFACE library, like SampleCore: its .cpp files compile into each target that links it. The core (src/) uses
# only the C++ standard library; FromSampleCore.h and JuceMidi.h are for projects that use SampleCore / JUCE.
# Alone (its own tests): tests/run_tests.sh.

cmake_minimum_required(VERSION 3.22)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)   # alone, not inside a project
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()

project(SamplePlay VERSION 1.21.0 LANGUAGES C CXX)

if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    if(NOT SAMPLEPLAY_JUCE_DIR OR NOT SAMPLEPLAY_SAMPLECORE_DIR)
        message(FATAL_ERROR "Set SAMPLEPLAY_JUCE_DIR and SAMPLEPLAY_SAMPLECORE_DIR (tests/run_tests.sh finds them)")
    endif()
    add_subdirectory("${SAMPLEPLAY_JUCE_DIR}" JUCE)
    add_subdirectory("${SAMPLEPLAY_SAMPLECORE_DIR}" SampleCore)
endif()

add_library(SamplePlay INTERFACE)
add_library(SamplePlay::SamplePlay ALIAS SamplePlay)
target_sources(SamplePlay INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Loops.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Pick.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/GeneralInstrument.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/BassInstrument.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/DrumInstrument.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/RegionPlayer.cpp")
target_include_directories(SamplePlay INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(SamplePlay INTERFACE cxx_std_20)

if(PROJECT_IS_TOP_LEVEL)
    juce_add_console_app(SamplePlayTests PRODUCT_NAME "SamplePlayTests")
    target_sources(SamplePlayTests PRIVATE tests/SamplePlayTests.cpp)
    target_include_directories(SamplePlayTests PRIVATE "${SAMPLEPLAY_SAMPLECORE_DIR}/tests")
    target_compile_definitions(SamplePlayTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(SamplePlayTests
        PRIVATE
            SamplePlay::SamplePlay
            SampleCore::SampleCore
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    enable_testing()
    add_test(NAME SamplePlayTests COMMAND SamplePlayTests)
endif()
