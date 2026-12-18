# ResonanceScan (DEV/Libs/ResonanceScan): finds a sound's narrow resonances (ringing, whistling, boxiness, mud) and
# proposes a narrow cut for each - EQ sweeping done by analysis (made 2026-12-16 for Eeq). Pure analysis in plain
# C++20: no threads or files, no JUCE. Its FFT is Signalsmith Linear's (DEV/Libs/signalsmith/linear, MIT).
#     add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/ResonanceScan" "${CMAKE_BINARY_DIR}/ResonanceScan")
#     target_link_libraries(MyPlugin PRIVATE ResonanceScan)
# Tests (synthetic sounds): built when this folder is the top-level project.

cmake_minimum_required(VERSION 3.24)
project(ResonanceScan VERSION 1.9.0 LANGUAGES CXX)

if(NOT TARGET signalsmith-linear)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../signalsmith/linear/CMakeLists.txt")
        message(FATAL_ERROR "ResonanceScan needs Signalsmith Linear at Libs/signalsmith/linear")
    endif()
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../signalsmith/linear" "${CMAKE_CURRENT_BINARY_DIR}/signalsmith-linear")
endif()
add_library(ResonanceScan STATIC src/Scan.cpp)
target_include_directories(ResonanceScan PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(ResonanceScan PUBLIC cxx_std_20)
set_target_properties(ResonanceScan PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(ResonanceScan PRIVATE signalsmith-linear)

if(PROJECT_IS_TOP_LEVEL)
    add_executable(ResonanceScanTests tests/ResonanceScanTests.cpp)
    target_link_libraries(ResonanceScanTests PRIVATE ResonanceScan)
endif()
