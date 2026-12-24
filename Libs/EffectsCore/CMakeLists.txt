# EffectsCore (DEV/Libs/EffectsCore): audio effects with live preview, no JUCE - plain C++20 (namespace fx).
# Made 2026-12-09 from Wuv's built-in effects (the owner: the effects as a library of their own; effects from the
# owner's other apps and plug-ins will be added to it). Used by Wuv from 0.37.0.
#
#   EffectsCore::EffectsCore   the effects (dynamics, EQ and filters, time and modulation, distortion, pitch,
#                              restoration), the registry, offline rendering, the DSP pieces (biquads, FFT)
#
# Needs Signalsmith Stretch (DEV/Libs/signalsmith, MIT) for Pitch Shift: its target `signalsmith-stretch` is used if
# the app already added it, else it is added from DEV/Libs/signalsmith here.
#
# In a project:
#     add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/EffectsCore" "${CMAKE_BINARY_DIR}/EffectsCore")
#     target_link_libraries(MyApp PRIVATE EffectsCore::EffectsCore)

cmake_minimum_required(VERSION 3.22)
project(EffectsCore VERSION 1.21.0 LANGUAGES C CXX)

if(NOT TARGET signalsmith-stretch)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../signalsmith" "${CMAKE_BINARY_DIR}/EffectsCore-signalsmith")
endif()

add_library(EffectsCore STATIC src/Dsp.cpp src/Effect.cpp src/BuiltIns.cpp src/AppEffects.cpp src/ChannelStrip.cpp src/ResonanceEq.cpp src/PopGuard.cpp src/DeepBass.cpp src/BassFuzz.cpp src/CycleShaper.cpp src/Analysis.cpp src/Restoration.cpp src/PitchTime.cpp)
add_library(EffectsCore::EffectsCore ALIAS EffectsCore)
target_include_directories(EffectsCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(EffectsCore PUBLIC cxx_std_20)
target_link_libraries(EffectsCore PRIVATE signalsmith-stretch)

# The library's own tests (built only when asked for)
add_executable(EffectsCoreTests EXCLUDE_FROM_ALL tests/EffectsCoreTests.cpp)
target_link_libraries(EffectsCoreTests PRIVATE EffectsCore)
