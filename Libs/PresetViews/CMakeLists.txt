# PresetViews (DEV/Libs/PresetViews, 1.0.0, 2026-12-18): an NY plug-in's preset selector on eacp (a bar with < > and the
# preset's name, a browser with tabs, groupings and the user's presets, save and delete prompts). Made for Mug Synth from
# Ox's selector, so Ox / OxLite (and other NY apps) can share it. Needs eacp's UI (target eacp-ui); no JUCE.
#     add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/PresetViews" "${CMAKE_BINARY_DIR}/PresetViews")
#     target_link_libraries(MyPlugin PRIVATE PresetViews)
cmake_minimum_required(VERSION 3.22)
project(PresetViews VERSION 1.0.0 LANGUAGES CXX)

if(NOT TARGET eacp-ui)
    message(FATAL_ERROR "PresetViews needs eacp's UI (target eacp-ui): add makeasound (or eacp) first")
endif()

add_library(PresetViews STATIC src/PresetViews.cpp)
target_include_directories(PresetViews PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(PresetViews PUBLIC cxx_std_20)
target_link_libraries(PresetViews PUBLIC eacp-ui)
