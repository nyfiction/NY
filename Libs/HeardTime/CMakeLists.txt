# HeardTime (DEV/Libs/HeardTime, 1.2.0, 2026-12-20): a panel's live displays held back until their sound is heard.
#     add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/HeardTime" "${CMAKE_BINARY_DIR}/HeardTime")
#     target_link_libraries(MyPlugin PRIVATE HeardTime)
#     heardtime_accept_host_latency()      # after makeasound was added: the host's own figure reaches the plug-in
cmake_minimum_required(VERSION 3.22)
project(HeardTime VERSION 1.2.0 LANGUAGES CXX)

add_library(HeardTime STATIC src/HeardTime.cpp)
target_include_directories(HeardTime PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(HeardTime PUBLIC cxx_std_17)
set_target_properties(HeardTime PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(APPLE)
    target_link_libraries(HeardTime PUBLIC "-framework CoreAudio" "-framework CoreFoundation")
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/HostLatency.cmake")

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    add_executable(HeardTimeTests tests/HeardTimeTests.cpp)
    target_link_libraries(HeardTimeTests PRIVATE HeardTime)
endif()
