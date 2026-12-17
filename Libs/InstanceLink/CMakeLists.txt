# InstanceLink (DEV/Libs/InstanceLink): an in-process bus that the instances of a plug-in use to hear one another
# (made 2026-12-16 for Ox's auto polarity: each Ox on a drum mic sends its input, one of them listens to all).
# Plain C++20, in-process (every platform). No dependencies, no JUCE.
#     add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/InstanceLink" "${CMAKE_BINARY_DIR}/InstanceLink")
#     target_link_libraries(MyPlugin PRIVATE InstanceLink)
# Tests (two threads sharing a bus): built when this folder is the top-level project:
#     cmake -S Libs/InstanceLink -B <build outside Drive> && cmake --build <build> && <build>/InstanceLinkTests

cmake_minimum_required(VERSION 3.22)
project(InstanceLink VERSION 1.0.0 LANGUAGES CXX)

add_library(InstanceLink STATIC src/Bus.cpp)
target_include_directories(InstanceLink PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(InstanceLink PUBLIC cxx_std_20)
set_target_properties(InstanceLink PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(PROJECT_IS_TOP_LEVEL)
    add_executable(InstanceLinkTests tests/InstanceLinkTests.cpp)
    target_link_libraries(InstanceLinkTests PRIVATE InstanceLink)
endif()
