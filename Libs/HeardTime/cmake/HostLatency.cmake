# heardtime_accept_host_latency(): the Audio Unit takes the host's PresentationLatency (kAudioUnitProperty_PresentationLatency:
# how long until the sound it gets is heard) and hands it to the plug-in, when the plug-in is a ny::HostLatencyTarget.
# makeasound (f9af0a8) refuses the property. This builds its AU adapter from a patched copy in the build folder; the
# checkout itself is never changed. Call it after add_subdirectory(makeasound). It stops with an error when makeasound's
# text is no longer the one it knows: look whether a newer makeasound takes the property itself, then drop this.
function(heardtime_accept_host_latency)
    if(NOT APPLE OR NOT TARGET MakeASoundAU)
        return()
    endif()
    get_target_property(dir MakeASoundAU SOURCE_DIR)
    get_target_property(sources MakeASoundAU SOURCES)
    file(READ "${dir}/Adapter.cpp" text)

    set(include_at "#include \"Adapter.h\"\n")
    set(info_at "                                  bool& outWritable)\n{\n    if (scope == kAudioUnitScope_Global)\n")
    set(set_at "                              UInt32 inDataSize)\n{\n    if (scope == kAudioUnitScope_Global\n        && id == kAudioUnitProperty_MIDIOutputCallback\n")
    foreach(at include_at info_at set_at)
        string(FIND "${text}" "${${at}}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "HeardTime: makeasound's AU/Adapter.cpp changed (${at}); see Libs/HeardTime/cmake/HostLatency.cmake")
        endif()
    endforeach()

    string(REPLACE "${include_at}" "${include_at}#include \"HeardTime/HostLatency.h\"\n" text "${text}")
    string(REPLACE "${info_at}" "                                  bool& outWritable)
{
    if (id == kAudioUnitProperty_PresentationLatency && scope == kAudioUnitScope_Output
        && dynamic_cast<ny::HostLatencyTarget*>(&plugin()) != nullptr)
    {
        outDataSize = sizeof(Float64);
        outWritable = true;
        return noErr;
    }

    if (scope == kAudioUnitScope_Global)
" text "${text}")
    string(REPLACE "${set_at}" "                              UInt32 inDataSize)
{
    if (id == kAudioUnitProperty_PresentationLatency && scope == kAudioUnitScope_Output)
        if (auto* target = dynamic_cast<ny::HostLatencyTarget*>(&plugin()))
        {
            if (inData == nullptr || inDataSize < sizeof(Float64))
                return kAudioUnitErr_InvalidPropertyValue;

            if (element == 0)
                target->hostLatency(*static_cast<const Float64*>(inData));

            return noErr;
        }

    if (scope == kAudioUnitScope_Global
        && id == kAudioUnitProperty_MIDIOutputCallback
" text "${text}")

    set(patched "${CMAKE_BINARY_DIR}/HeardTime-patched/Adapter.cpp")
    file(CONFIGURE OUTPUT "${patched}" CONTENT "${text}" @ONLY)   # (written only when it changed)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${dir}/Adapter.cpp")
    list(REMOVE_ITEM sources Adapter.cpp "${dir}/Adapter.cpp")
    set_target_properties(MakeASoundAU PROPERTIES SOURCES "${sources};${patched}")
    target_include_directories(MakeASoundAU PRIVATE "${dir}" "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../include")
endfunction()
