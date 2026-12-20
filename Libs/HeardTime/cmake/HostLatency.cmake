# heardtime_accept_host_latency(): (VST3 since 1.2.0: see _heardtime_vst3 below) the Audio Unit takes the host's PresentationLatency (kAudioUnitProperty_PresentationLatency:
# how long until the sound it gets is heard) and hands it to the plug-in, when the plug-in is a ny::HostLatencyTarget.
# makeasound (f9af0a8) refuses the property. This builds its AU adapter from a patched copy in the build folder; the
# checkout itself is never changed. Call it after add_subdirectory(makeasound). It stops with an error when makeasound's
# text is no longer the one it knows: look whether a newer makeasound takes the property itself, then drop this.
function(heardtime_accept_host_latency)
    _heardtime_vst3()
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

# (1.2.0) VST3: the processor also answers IAudioPresentationLatency, through a small object of its own (a "tear-off":
# makeasound's Adapter class is left as it is). A host that never asks for it (the interface is optional) sees no
# change. Only when the plug-in is a ny::HostLatencyTarget.
function(_heardtime_vst3)
    if(NOT TARGET MakeASoundVST3)
        return()
    endif()
    get_target_property(dir MakeASoundVST3 SOURCE_DIR)
    get_target_property(sources MakeASoundVST3 SOURCES)
    file(READ "${dir}/Adapter.cpp" text)
    set(include_at "#include \"Adapter.h\"\n")
    set(query_at "tresult PLUGIN_API Adapter::queryInterface(const Steinberg::TUID _iid, void** obj)\n{\n")
    foreach(at include_at query_at)
        string(FIND "${text}" "${${at}}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "HeardTime: makeasound's VST3/Adapter.cpp changed (${at}); see Libs/HeardTime/cmake/HostLatency.cmake")
        endif()
    endforeach()
    string(REPLACE "${include_at}" "${include_at}#include \"HeardTime/HostLatency.h\"
#include <atomic>

namespace
{
// IAudioPresentationLatency for a plug-in that is a ny::HostLatencyTarget. Holds the processor while it lives; asked
// for anything else, it answers as the processor (FUnknown included: one identity).
class HeardPresentationLatency final : public Steinberg::Vst::IAudioPresentationLatency
{
public:
    HeardPresentationLatency (Steinberg::FUnknown* processor, ny::HostLatencyTarget& t) : owner (processor), target (t) { owner->addRef(); }
    ~HeardPresentationLatency() { owner->release(); }
    Steinberg::tresult PLUGIN_API queryInterface (const Steinberg::TUID iid, void** obj) override
    {
        if (Steinberg::FUnknownPrivate::iidEqual (iid, Steinberg::Vst::IAudioPresentationLatency::iid))
        {
            addRef();
            *obj = static_cast<Steinberg::Vst::IAudioPresentationLatency*> (this);
            return Steinberg::kResultOk;
        }
        return owner->queryInterface (iid, obj);
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return ++refs; }
    Steinberg::uint32 PLUGIN_API release() override
    {
        const auto left = --refs;
        if (left == 0) delete this;
        return left;
    }
    Steinberg::tresult PLUGIN_API setAudioPresentationLatencySamples (Steinberg::Vst::BusDirection dir, Steinberg::int32 bus,
                                                                     Steinberg::uint32 samples) override
    {
        if (dir == Steinberg::Vst::kOutput && bus == 0) target.hostLatencySamples ((double) samples);
        return Steinberg::kResultOk;
    }
private:
    Steinberg::FUnknown* owner;
    ny::HostLatencyTarget& target;
    std::atomic<Steinberg::uint32> refs { 1 };
};
} // namespace
" text "${text}")
    string(REPLACE "${query_at}" "${query_at}    if (obj != nullptr && Steinberg::FUnknownPrivate::iidEqual (_iid, Steinberg::Vst::IAudioPresentationLatency::iid))
        if (auto* target = dynamic_cast<ny::HostLatencyTarget*> (&plugin()))
        {
            *obj = static_cast<Steinberg::Vst::IAudioPresentationLatency*> (
                new HeardPresentationLatency (static_cast<Steinberg::Vst::IAudioProcessor*> (this), *target));
            return Steinberg::kResultOk;
        }

" text "${text}")
    set(patched "${CMAKE_BINARY_DIR}/HeardTime-patched/VST3/Adapter.cpp")
    file(CONFIGURE OUTPUT "${patched}" CONTENT "${text}" @ONLY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${dir}/Adapter.cpp")
    list(REMOVE_ITEM sources Adapter.cpp "${dir}/Adapter.cpp")
    set_target_properties(MakeASoundVST3 PROPERTIES SOURCES "${sources};${patched}")
    target_include_directories(MakeASoundVST3 PRIVATE "${dir}" "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../include")
endfunction()
