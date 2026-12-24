# Mug Synth for the web: Mug's own plug-in (Source/MS/MugSynthMS) and panel (MugEditorMS) with the page's shell
# (Source/Web/WebMain.cpp), built with Emscripten. Modelled on Chop's web build (DEV/Chop/Web). Configure with emcmake
# (Tools/build_web.sh does all of it): never in Google Drive.
cmake_minimum_required(VERSION 3.22)
if(CMAKE_BINARY_DIR MATCHES "/Library/CloudStorage/|/Google Drive/")
    message(FATAL_ERROR "Build Mug for the web outside Google Drive (Tools/build_web.sh)")
endif()
project(MugWeb LANGUAGES C CXX)
if(NOT EMSCRIPTEN)
    message(FATAL_ERROR "Mug for the web is built with Emscripten (Tools/build_web.sh)")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Everything with -pthread: the sound runs in a Wasm Audio Worklet on shared memory, which every object must allow.
# eacp itself still runs on the page's thread (it starts no threads on the web).
add_compile_options(-pthread)

set(MUG "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(LIBS "${MUG}/../Libs")
file(READ "${MUG}/CMakeLists.txt" _mug)
string(REGEX MATCH "project\\(MugSynth VERSION ([0-9.]+)" _ "${_mug}")
set(MUG_VERSION "${CMAKE_MATCH_1}")

# makeasound's plug-in part, as the Mac build has it (the same CPM cache in ~/Library/Caches)
if(NOT CPM_SOURCE_CACHE)
    set(CPM_SOURCE_CACHE "$ENV{HOME}/Library/Caches/NY Builds/makeasound/cpm")
endif()
set(EACP_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(EACP_ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE)
set(EACP_BUILD_WEBVIEW OFF CACHE BOOL "" FORCE)
set(EACP_WEB_SINGLE_FILE OFF CACHE BOOL "audio worklets need the .wasm apart" FORCE)
foreach(opt BUILD_ALL BUILD_APPS BUILD_TESTS BUILD_DEVICES BUILD_HOSTING BUILD_VALIDATOR BUILD_STRESSOR BUILD_VST3_VALIDATOR
            BUILD_EXAMPLES BUILD_MSAMPLER BUILD_OGG_VORBIS INSTALL_PLUGINS BUILD_AAX BUILD_CLAP)
    set(MAKEASOUND_${opt} OFF CACHE BOOL "Mug for the web: makeasound plug-in part only" FORCE)
endforeach()
set(MAKEASOUND_BUILD_PLUGIN ON CACHE BOOL "Mug for the web: makeasound plug-in part only" FORCE)
add_subdirectory("${LIBS}/makeasound" makeasound EXCLUDE_FROM_ALL)
add_subdirectory("${LIBS}/PresetViews" PresetViews EXCLUDE_FROM_ALL)   # 1.4.14: the preset browser
add_subdirectory("${LIBS}/GuideButton" GuideButton)
add_subdirectory("${LIBS}/HeardTime" HeardTime EXCLUDE_FROM_ALL)       # 1.5.1 (the browser's small blocks: no wait)

add_executable(MugWeb ${MUG}/Source/Web/WebMain.cpp ${MUG}/Source/MS/MugSynthMS.cpp ${MUG}/Source/MS/MugEditorMS.cpp
    ${MUG}/Source/MS/HostKeys-Other.cpp)
target_compile_definitions(MugWeb PRIVATE MUG_VERSION_STRING="${MUG_VERSION}")
target_include_directories(MugWeb PRIVATE "${MUG}/Source" "${LIBS}/PerKeyPressure/include" "${LIBS}/EffectsCore/include")
target_link_libraries(MugWeb PRIVATE MakeASoundPlugin MakeASoundPluginUI PresetViews HeardTime GuideButton)
res_embed_add(MugWeb FILES "${MUG}/Resources/panel.jpg" NAMESPACE MugResources CATEGORY MugSynth)   # the panel's metal (1.5.0)
eacp_web_executable(MugWeb)
target_link_options(MugWeb PRIVATE
    # shared memory reserved up to 256 MB, not the default 2 GB: real iPads refused the 2 GB reservation (the engine never
    # started there; it uses 16 MB). 512 until 1.8.0; less for the phones
    -sMAXIMUM_MEMORY=256MB
    -pthread -sPTHREAD_POOL_SIZE=2 -sAUDIO_WORKLET=1 -sWASM_WORKERS=1
    -fwasm-exceptions -sSUPPORT_LONGJMP=wasm -lidbfs.js
    "-sEXPORTED_FUNCTIONS=_main,_mugMidi,_mugAllNotesOff,_mugPresetName,_mugStepPreset,_mugShowPanel,_mugChoosePreset,_mugTouchInfo,_mugTouchValues,_mugTouchLive,_mugParamText,_mugSetParam,_mugWheelNotes,_mugChooseProgram,_mugUserPresets,_mugLoadUser,_mugSaveUser,_mugDeleteUser"
    "-sEXPORTED_RUNTIME_METHODS=wasmMemory,FS,IDBFS,ccall,stringToNewUTF8,UTF8ToString,addRunDependency,removeRunDependency")
