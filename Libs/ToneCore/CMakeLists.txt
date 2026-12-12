# ToneCore: measuring an instrument's tone and suggesting its EQ (made for bass). JUCE + SampleCore.
#
# In a project (after add_subdirectory(JUCE) and SampleCore):
#     set(TONECORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Libs/ToneCore")
#     add_subdirectory("${TONECORE_DIR}" "${CMAKE_BINARY_DIR}/ToneCore")
#     target_link_libraries(MyTarget PRIVATE ToneCore::ToneCore)
#
# An INTERFACE library, like SampleCore: its .cpp files are compiled into each target that links it. Eq.h alone needs
# nothing (no JUCE): an audio engine may include just that header.
#
# Alone (its own tests): tests/run_tests.sh.

cmake_minimum_required(VERSION 3.22)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()

project(ToneCore VERSION 1.0.0 LANGUAGES C CXX)

if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    if(NOT TONECORE_JUCE_DIR)
        message(FATAL_ERROR "Set TONECORE_JUCE_DIR to a JUCE 9.0.6 folder (tests/run_tests.sh finds one)")
    endif()
    add_subdirectory("${TONECORE_JUCE_DIR}" JUCE)
    set(SAMPLECORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../SampleCore")
    add_subdirectory("${SAMPLECORE_DIR}" "${CMAKE_BINARY_DIR}/SampleCore")
endif()

if(NOT TARGET SampleCore::SampleCore)
    message(FATAL_ERROR "ToneCore needs SampleCore: add_subdirectory(SampleCore) before ToneCore")
endif()

add_library(ToneCore INTERFACE)
add_library(ToneCore::ToneCore ALIAS ToneCore)
target_sources(ToneCore INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Profile.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Targets.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Suggest.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Issues.cpp")
target_include_directories(ToneCore INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(ToneCore INTERFACE SampleCore::SampleCore)
target_compile_features(ToneCore INTERFACE cxx_std_20)

if(PROJECT_IS_TOP_LEVEL)
    juce_add_console_app(ToneCoreTests PRODUCT_NAME "ToneCoreTests")
    target_sources(ToneCoreTests PRIVATE tests/ToneCoreTests.cpp)
    target_include_directories(ToneCoreTests PRIVATE tests "${SAMPLECORE_DIR}/tests")
    target_compile_definitions(ToneCoreTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ToneCoreTests
        PRIVATE
            ToneCore::ToneCore
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    enable_testing()
    add_test(NAME ToneCoreTests COMMAND ToneCoreTests)
endif()
