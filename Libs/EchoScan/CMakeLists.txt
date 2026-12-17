# EchoScan (DEV/Libs/EchoScan): finds the delay effects in a finished stereo mix: each side's time, the echoes' levels,
# feedback, ping-pong and note values at a tempo (made 2026-12-17). Pure analysis in plain C++20: no threads or files,
# no JUCE; its FFT is Signalsmith Linear's (DEV/Libs/signalsmith/linear, MIT; on Apple the Accelerate framework).
#     add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/EchoScan" "${CMAKE_BINARY_DIR}/EchoScan")
#     target_link_libraries(MyApp PRIVATE EchoScan)
# Tests (synthetic mixes) and the command-line tool `echoscan`: built when this folder is the top-level project.

cmake_minimum_required(VERSION 3.24)
project(EchoScan VERSION 1.0.0 LANGUAGES CXX)

if(NOT TARGET signalsmith-linear)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../signalsmith/linear/CMakeLists.txt")
        message(FATAL_ERROR "EchoScan needs Signalsmith Linear at Libs/signalsmith/linear")
    endif()
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../signalsmith/linear" "${CMAKE_CURRENT_BINARY_DIR}/signalsmith-linear")
endif()
add_library(EchoScan STATIC src/EchoScan.cpp)
target_include_directories(EchoScan PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(EchoScan PUBLIC cxx_std_20)
set_target_properties(EchoScan PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(EchoScan PRIVATE signalsmith-linear)

if(PROJECT_IS_TOP_LEVEL)
    add_executable(EchoScanTests tests/EchoScanTests.cpp)
    target_link_libraries(EchoScanTests PRIVATE EchoScan)
    # (target name differs from the library's in more than case: macOS folders ignore case)
    add_executable(echoscan-cli tools/echoscan.cpp)
    set_target_properties(echoscan-cli PROPERTIES OUTPUT_NAME echoscan)
    target_link_libraries(echoscan-cli PRIVATE EchoScan)
endif()
