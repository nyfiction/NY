# CreditsCard (DEV/Libs/CreditsCard, 1.0.0, 2026-12-24): the credits window of the NY plug-ins (a click on NY | Name).
#     add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/CreditsCard" "${CMAKE_BINARY_DIR}/CreditsCard")
#     creditscard_use(METAL steel LICENCES "${CMAKE_CURRENT_SOURCE_DIR}/docs/licenses.txt")   # or METAL enamel (Deep family)
#     target_link_libraries(MyPlugin PRIVATE CreditsCard)
# An INTERFACE library: its source compiles inside the app, with the app's eacp. The metal and the licence texts are
# built in (a small static library, CreditsCardFiles).
cmake_minimum_required(VERSION 3.24)
project(CreditsCard VERSION 1.0.0 LANGUAGES CXX)

add_library(CreditsCard INTERFACE)
target_include_directories(CreditsCard INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_sources(CreditsCard INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src/CreditsCard.cpp")

set(CREDITSCARD_DIR "${CMAKE_CURRENT_SOURCE_DIR}" CACHE INTERNAL "")
function(creditscard_use)
    cmake_parse_arguments(ARG "" "METAL;LICENCES" "" ${ARGN})
    set(metal "${CREDITSCARD_DIR}/assets/${ARG_METAL}.jpg")
    if(NOT EXISTS "${metal}")
        message(FATAL_ERROR "creditscard_use: METAL must be steel or enamel, not '${ARG_METAL}'")
    endif()
    if(NOT EXISTS "${ARG_LICENCES}")
        message(FATAL_ERROR "creditscard_use: no licences file at '${ARG_LICENCES}'")
    endif()
    set(out "${CMAKE_CURRENT_BINARY_DIR}/CreditsCardFiles.cpp")
    set(script "${CREDITSCARD_DIR}/cmake/EmbedBytes.cmake")
    add_custom_command(OUTPUT "${out}"
        COMMAND "${CMAKE_COMMAND}" "-DMETAL=${metal}" "-DLICENCES=${ARG_LICENCES}" "-DOUT=${out}" -P "${script}"
        DEPENDS "${metal}" "${ARG_LICENCES}" "${script}"
        COMMENT "Embedding the credits window's metal and licence texts"
        VERBATIM)
    add_library(CreditsCardFiles STATIC "${out}")
    set_target_properties(CreditsCardFiles PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_link_libraries(CreditsCard INTERFACE CreditsCardFiles)
endfunction()
