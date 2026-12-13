# MeterViews (DEV/Libs/MeterViews): live displays for audio on eacp, made 2026-12-11 for Ox (the owner: analysis in
# EffectsCore, drawing in a library of its own, so Mug Synth, Wuv and others can share them).
#
#   MeterViews   EqGraph (EQ curves with before / after spectrum and draggable band handles), DynamicsGraph (a
#                compressor's or gate's static curve with the live level, and gain-reduction history), LevelMeter,
#                GainReductionMeter. Colours from a Theme.
#
# Needs eacp's UI (target eacp-ui), which an app has through makeasound; nothing from makeasound itself. No JUCE.
#     add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/MeterViews" "${CMAKE_BINARY_DIR}/MeterViews")
#     target_link_libraries(MyApp PRIVATE MeterViews)

cmake_minimum_required(VERSION 3.22)
project(MeterViews VERSION 1.4.0 LANGUAGES CXX)

if(NOT TARGET eacp-ui)
    message(FATAL_ERROR "MeterViews needs eacp's UI (target eacp-ui): add makeasound (or eacp) first")
endif()

add_library(MeterViews STATIC src/EqGraph.cpp src/DynamicsGraph.cpp src/Meters.cpp src/Scale.cpp src/SmallViews.cpp)
target_include_directories(MeterViews PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(MeterViews PUBLIC cxx_std_20)
target_link_libraries(MeterViews PUBLIC eacp-ui)
