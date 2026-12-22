# Wuv in the browser: the engine. Wuv's own Core (Wuv/Source/Core, shared with the Mac and Windows app), EffectsCore,
# libFLAC, LAME and Signalsmith Stretch (all in Libs/ of this repository), compiled to WebAssembly with Emscripten.
# Build with Wuv/Web/build.sh (README.md). Output: wuv.js + wuv.wasm.
cmake_minimum_required(VERSION 3.22)
project(WuvEngine LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT EMSCRIPTEN)
    message(FATAL_ERROR "Build with emcmake (Wuv/Web/build.sh)")
endif()
if(CMAKE_BINARY_DIR MATCHES "/Library/CloudStorage/|/Google Drive/")
    message(FATAL_ERROR "The build folder must not be in a synced cloud folder: ${CMAKE_BINARY_DIR}")
endif()

get_filename_component(DEV "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(WUV "${DEV}/Wuv")
set(CORE "${WUV}/Source/Core")

# Threads everywhere: the engine runs long jobs on a worker thread and plays in an audio worklet, all on shared memory
set(THREAD_FLAGS -pthread)
add_compile_options(${THREAD_FLAGS} -O2)

add_subdirectory("${DEV}/Libs/lame" "${CMAKE_BINARY_DIR}/lame")
target_compile_options(mp3lame PRIVATE ${THREAD_FLAGS})

# libFLAC (DEV/Libs/flac, 1.5.0, BSD; Mac 0.42.0): WAV / AIFF are Wuv's own code, FLAC goes through libFLAC - the
# C library only
foreach(opt BUILD_CXXLIBS BUILD_PROGRAMS BUILD_EXAMPLES BUILD_TESTING BUILD_DOCS INSTALL_MANPAGES INSTALL_PKGCONFIG_MODULES
            INSTALL_CMAKE_CONFIG_MODULE WITH_OGG ENABLE_MULTITHREADING BUILD_SHARED_LIBS WITH_STACK_PROTECTOR WITH_FORTIFY_SOURCE)
    set(${opt} OFF CACHE BOOL "Wuv web: libFLAC only" FORCE)
endforeach()
add_subdirectory("${DEV}/Libs/flac" "${CMAKE_BINARY_DIR}/flac" EXCLUDE_FROM_ALL)
target_compile_options(FLAC PRIVATE ${THREAD_FLAGS} -w)

# --- Wuv's Core (the portable files) + the web's own pieces ---
add_executable(wuv
    "${CORE}/AudioDocument.cpp"
    "${CORE}/Analysis.cpp"
    "${CORE}/Batch.cpp"
    "${CORE}/Chain.cpp"
    "${CORE}/EditOps.cpp"
    "${CORE}/Effects.cpp"
    "${CORE}/FileIO.cpp"
    "${CORE}/SavePresets.cpp"
    "${CORE}/Breaths.cpp"
    "${CORE}/EdgeClicks.cpp"
    "${CORE}/TwoMics.cpp"
    "${CORE}/AudioFiles.cpp"
    "${CORE}/FlacFiles.cpp"
    "${CORE}/SystemDecode.cpp"
    "${CORE}/Generate.cpp"
    "${CORE}/LevelWatch.cpp"
    "${CORE}/Loudness.cpp"
    "${CORE}/Markers.cpp"
    "${CORE}/PeakCache.cpp"
    "${CORE}/PitchTime.cpp"
    "${CORE}/Presets.cpp"
    "${CORE}/Xml.cpp"
    "${CORE}/Platform.cpp"          # (Mac 1.0.28: folders / openFile for macOS and Windows; plain std here)
    "${CORE}/Process.cpp"
    "${CORE}/Ranges.cpp"
    # EffectsCore (DEV/Libs/EffectsCore, Mac 0.37.0 on): the effects, no JUCE
    "${DEV}/Libs/EffectsCore/src/Dsp.cpp"
    "${DEV}/Libs/EffectsCore/src/Effect.cpp"
    "${DEV}/Libs/EffectsCore/src/BuiltIns.cpp"
    "${DEV}/Libs/EffectsCore/src/AppEffects.cpp"
    "${DEV}/Libs/EffectsCore/src/ChannelStrip.cpp"   # (1.7.0: BuiltIns.cpp creates the Channel Strip effects through it)
    "${DEV}/Libs/EffectsCore/src/Analysis.cpp"       # (1.8.0)
    "${DEV}/Libs/EffectsCore/src/ResonanceEq.cpp"    # (Eeq's: BuiltIns.cpp creates it)
    "${DEV}/Libs/EffectsCore/src/DeepBass.cpp" "${DEV}/Libs/EffectsCore/src/BassFuzz.cpp" "${DEV}/Libs/EffectsCore/src/PopGuard.cpp"   # (other apps': the library refers to them)
    "${DEV}/Libs/EffectsCore/src/Restoration.cpp"
    "${DEV}/Libs/EffectsCore/src/PitchTime.cpp"
    "${CORE}/RoomTone.cpp"
    "${CORE}/TimeFormat.cpp"
    src/Json.cpp
    src/WebEncoders.cpp
    src/WebAudioUnits.cpp
    src/WebPlayer.cpp
    src/Engine.cpp)
target_include_directories(wuv PRIVATE
    "${CORE}" "${WUV}/Source" src
    "${DEV}/Libs/EffectsCore/include"
    "${DEV}/Libs/signalsmith/stretch/include"
    "${DEV}/Libs/signalsmith/linear/include"
    "${DEV}/Libs/signalsmith/stretch"
    "${DEV}/Libs/signalsmith/linear"
    "${DEV}/Libs/lame/include")
target_link_libraries(wuv PRIVATE mp3lame FLAC::FLAC)
target_compile_definitions(wuv PRIVATE NDEBUG=1)
target_link_options(wuv PRIVATE
    ${THREAD_FLAGS}
    -lembind
    -sAUDIO_WORKLET=1
    -sWASM_WORKERS=1
    -sMODULARIZE=1
    -sEXPORT_ES6=1
    -sEXPORT_NAME=createWuvEngine
    -sENVIRONMENT=web,worker
    -sALLOW_MEMORY_GROWTH=1
    -sINITIAL_MEMORY=256MB
    -sMAXIMUM_MEMORY=4GB
    -sSTACK_SIZE=1MB
    -sDEFAULT_PTHREAD_STACK_SIZE=2MB
    -sPTHREAD_POOL_SIZE=4
    -sFORCE_FILESYSTEM=1
    -sWASMFS=1
    -sEXPORTED_RUNTIME_METHODS=FS,HEAPF32,HEAPU8,wasmMemory
    -O2)
