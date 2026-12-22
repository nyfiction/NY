# GuideButton (DEV/Libs/GuideButton, 1.0.0, 2026-12-22): the tiny "?" in every NY app's window that opens its Getting
# Started guide.
#     add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/GuideButton" "${CMAKE_BINARY_DIR}/GuideButton")
#     target_link_libraries(MyPlugin PRIVATE GuideButton)
# An INTERFACE library: its source compiles inside the app, with the app's eacp.
cmake_minimum_required(VERSION 3.24)
project(GuideButton VERSION 1.0.0 LANGUAGES CXX)

add_library(GuideButton INTERFACE)
target_include_directories(GuideButton INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_sources(GuideButton INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src/GuideButton.cpp")
