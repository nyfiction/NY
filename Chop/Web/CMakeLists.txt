# Chop for the web (2.10.0): Chop's own window (Source/Gui) and engine, with the page's shell (Source/Web), built with
# Emscripten. Configure with emcmake (Tools/build_web.sh does all of it): never in Google Drive.
cmake_minimum_required(VERSION 3.22)
if(CMAKE_BINARY_DIR MATCHES "/Library/CloudStorage/|/Google Drive/")
    message(FATAL_ERROR "Build Chop for the web outside Google Drive (Tools/build_web.sh)")
endif()
project(ChopWeb LANGUAGES C CXX)
if(NOT EMSCRIPTEN)
    message(FATAL_ERROR "Chop for the web is built with Emscripten (Tools/build_web.sh)")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Everything with -pthread: eacp still runs on the page's thread (it starts none on the web); Chop's engine and window
# start theirs as Web Workers, which needs shared memory (atomics) in every object.
add_compile_options(-pthread)

set(CHOP "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(LIBS "${CHOP}/../Libs")
file(READ "${CHOP}/CMakeLists.txt" _chop)
string(REGEX MATCH "project\\(Chop VERSION ([0-9.]+)" _ "${_chop}")
set(CHOP_VERSION "${CMAKE_MATCH_1}")

# eacp as makeasound has it (its finder, the same CPM cache in ~/Library/Caches)
if(NOT CPM_SOURCE_CACHE)
    set(CPM_SOURCE_CACHE "$ENV{HOME}/Library/Caches/NY Builds/makeasound/cpm")
endif()
set(EACP_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(EACP_ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE)
set(EACP_BUILD_WEBVIEW OFF CACHE BOOL "" FORCE)
set(EACP_WEB_SINGLE_FILE OFF CACHE BOOL "audio worklets need the .wasm apart" FORCE)
list(APPEND CMAKE_MODULE_PATH "${LIBS}/makeasound/CMake")
include(Findeacp)

add_subdirectory("${LIBS}/SampleCore" SampleCore EXCLUDE_FROM_ALL)
add_subdirectory("${LIBS}/EffectsCore" EffectsCore EXCLUDE_FROM_ALL)
add_subdirectory("${LIBS}/SamplePlay" SamplePlay EXCLUDE_FROM_ALL)
add_subdirectory("${LIBS}/GuideButton" GuideButton)

file(GLOB GUI "${CHOP}/Source/Gui/*.cpp")
add_executable(ChopWeb
    ${CHOP}/Source/Web/WebMain.cpp ${CHOP}/Source/Web/WebRecorder.cpp ${CHOP}/Source/Web/WebTrash.cpp ${GUI}
    ${CHOP}/Source/AppFolders.cpp ${CHOP}/Source/Text.cpp ${CHOP}/Source/Export/Writer.cpp ${CHOP}/Source/Review/Review.cpp
    ${CHOP}/Source/Play/BassKeyboard.cpp ${CHOP}/Source/Play/DrumKeyboard.cpp ${CHOP}/Source/Play/ChordKeyboard.cpp
    ${CHOP}/Source/Play/Effects.cpp ${CHOP}/Source/Engine/Engine.cpp ${CHOP}/Source/Engine/Timeline.cpp
    ${CHOP}/Source/Detect/TypeGuess.cpp ${CHOP}/Source/Detect/BestTakes.cpp ${CHOP}/Source/Record/NoteSpectrum.cpp ${CHOP}/Source/Presets/Presets.cpp ${CHOP}/Source/Presets/ZoneDocument.cpp ${CHOP}/Source/Generate/Generate.cpp
    ${LIBS}/AudioInputsMS/src/RecordSetup.cpp ${LIBS}/AudioInputsMS/src/InputDetect.cpp)
target_compile_definitions(ChopWeb PRIVATE CHOP_VERSION="${CHOP_VERSION}")
target_include_directories(ChopWeb PRIVATE "${CHOP}/Source" "${LIBS}/PerKeyPressure/include" "${LIBS}/AudioInputsMS/include" "${LIBS}/HeardTime/include")
target_link_libraries(ChopWeb PRIVATE eacp-ui SampleCore::Core SamplePlay::SamplePlay EffectsCore::EffectsCore GuideButton signalsmith-stretch)
res_embed_add(ChopWeb FILES "${CHOP}/Resources/Metal/plate.jpg" "${CHOP}/Resources/Metal/frame.jpg"
    NAMESPACE ChopMetal CATEGORY Metal)   # (2.21.0: Source/Gui/Metal.cpp)
eacp_web_executable(ChopWeb)
target_link_options(ChopWeb PRIVATE
    -pthread -sPTHREAD_POOL_SIZE=navigator.hardwareConcurrency -sAUDIO_WORKLET=1 -sWASM_WORKERS=1
    -fwasm-exceptions -sSUPPORT_LONGJMP=wasm -lidbfs.js
    "-sEXPORTED_FUNCTIONS=_main,_chopMidi,_chopOpen,_chopChosen,_chopDevicesChanged,_chopSaved"
    "-sEXPORTED_RUNTIME_METHODS=FS,IDBFS,ccall,stringToNewUTF8,UTF8ToString,addRunDependency,removeRunDependency"
    "--preload-file=${CHOP_FACTORY_DIR}@/Library/Application Support/NY/Chop/Factory Presets")
