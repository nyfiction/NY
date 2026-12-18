# PolarityScan (DEV/Libs/PolarityScan): which tracks of a multi-mic recording to invert so they add up in the low end
# (made 2026-12-16 for Ox's auto polarity). Pure analysis in plain C++20: no threads or files, no JUCE. 1.3.0: its FFT
# is Signalsmith Linear's (DEV/Libs/signalsmith/linear, MIT; on Apple the Accelerate framework).
#     add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/PolarityScan" "${CMAKE_BINARY_DIR}/PolarityScan")
#     target_link_libraries(MyPlugin PRIVATE PolarityScan)
# Tests (synthetic kits): built when this folder is the top-level project.

cmake_minimum_required(VERSION 3.24)
project(PolarityScan VERSION 1.5.0 LANGUAGES CXX)

if(NOT TARGET signalsmith-linear)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../signalsmith/linear/CMakeLists.txt")
        message(FATAL_ERROR "PolarityScan needs Signalsmith Linear at Libs/signalsmith/linear")
    endif()
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../signalsmith/linear" "${CMAKE_CURRENT_BINARY_DIR}/signalsmith-linear")
endif()
add_library(PolarityScan STATIC src/Scan.cpp)
target_include_directories(PolarityScan PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(PolarityScan PUBLIC cxx_std_20)
set_target_properties(PolarityScan PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(PolarityScan PRIVATE signalsmith-linear)

if(PROJECT_IS_TOP_LEVEL)
    add_executable(PolarityScanTests tests/PolarityScanTests.cpp)
    target_link_libraries(PolarityScanTests PRIVATE PolarityScan)
endif()
