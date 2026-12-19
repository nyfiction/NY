#include "StreamEncoder.h"
#import <AudioToolbox/AudioToolbox.h>
#import <CoreMedia/CoreMedia.h>
#import <Foundation/Foundation.h>
#import <VideoToolbox/VideoToolbox.h>
#include <algorithm>
#include <cmath>

namespace wuvi
{
// ------------------------------------------------------------------------------------------ video
struct StreamVideoEncoder::Session
{
    VTCompressionSessionRef vt = nullptr;
    std::function<void (std::uint32_t, FlvBody, bool)> out;
    bool configSent = false;
};

namespace
{
std::uint32_t toMs (double s) { return (std::uint32_t) std::max (0.0, std::round (s * 1000.0)); }

void videoDone (void* ref, void*, OSStatus status, VTEncodeInfoFlags, CMSampleBufferRef sample)
{
    auto* s = (StreamVideoEncoder::Session*) ref;
    if (status != noErr || sample == nullptr || ! CMSampleBufferDataIsReady (sample)) return;
    bool key = true;
    if (CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray (sample, false); attachments != nullptr && CFArrayGetCount (attachments) > 0)
    {
        auto d = (CFDictionaryRef) CFArrayGetValueAtIndex (attachments, 0);
        CFBooleanRef notSync = nullptr;
        if (CFDictionaryGetValueIfPresent (d, kCMSampleAttachmentKey_NotSync, (const void**) &notSync) && notSync != nullptr)
            key = ! CFBooleanGetValue (notSync);
    }
    const double t = CMTimeGetSeconds (CMSampleBufferGetPresentationTimeStamp (sample));
    if (key && ! s->configSent)
    {
        // the AVC decoder configuration record, from the stream's SPS and PPS
        CMFormatDescriptionRef fmt = CMSampleBufferGetFormatDescription (sample);
        const uint8_t *sps = nullptr, *pps = nullptr;
        size_t spsLen = 0, ppsLen = 0, count = 0;
        int nalLen = 0;
        if (CMVideoFormatDescriptionGetH264ParameterSetAtIndex (fmt, 0, &sps, &spsLen, &count, &nalLen) != noErr
            || CMVideoFormatDescriptionGetH264ParameterSetAtIndex (fmt, 1, &pps, &ppsLen, nullptr, nullptr) != noErr || spsLen < 4)
            return;
        FlvBody b { 0x17, 0x00, 0, 0, 0, 1, sps[1], sps[2], sps[3], 0xFF, 0xE1 };
        b.push_back ((uint8_t) (spsLen >> 8)); b.push_back ((uint8_t) spsLen);
        b.insert (b.end(), sps, sps + spsLen);
        b.push_back (1);
        b.push_back ((uint8_t) (ppsLen >> 8)); b.push_back ((uint8_t) ppsLen);
        b.insert (b.end(), pps, pps + ppsLen);
        s->out (toMs (t), std::move (b), true);
        s->configSent = true;
    }
    if (! s->configSent) return;
    CMBlockBufferRef block = CMSampleBufferGetDataBuffer (sample);
    size_t len = CMBlockBufferGetDataLength (block);
    FlvBody b { (uint8_t) (key ? 0x17 : 0x27), 0x01, 0, 0, 0 };   // (no reordering: composition time 0)
    const size_t head = b.size();
    b.resize (head + len);
    CMBlockBufferCopyDataBytes (block, 0, len, b.data() + head);   // (AVCC: length-prefixed NAL units, as FLV wants)
    s->out (toMs (t), std::move (b), false);
}
} // namespace

StreamVideoEncoder::StreamVideoEncoder (int width, int height, int fps, int kbps, std::function<void (std::uint32_t, FlvBody, bool)> out)
{
    auto* s = new Session();
    s->out = std::move (out);
    NSDictionary* spec = @{ (id) kVTVideoEncoderSpecification_EnableHardwareAcceleratedVideoEncoder: @YES };
    if (VTCompressionSessionCreate (nullptr, width, height, kCMVideoCodecType_H264, (__bridge CFDictionaryRef) spec, nullptr, nullptr,
                                    videoDone, s, &s->vt) != noErr)
    {
        delete s;
        return;
    }
    auto set = [&] (CFStringRef k, CFTypeRef v) { VTSessionSetProperty (s->vt, k, v); };
    set (kVTCompressionPropertyKey_RealTime, kCFBooleanTrue);
    set (kVTCompressionPropertyKey_ProfileLevel, kVTProfileLevel_H264_High_AutoLevel);
    set (kVTCompressionPropertyKey_AllowFrameReordering, kCFBooleanFalse);
    set (kVTCompressionPropertyKey_MaxKeyFrameIntervalDuration, (__bridge CFTypeRef) @2.0);
    set (kVTCompressionPropertyKey_MaxKeyFrameInterval, (__bridge CFTypeRef) @(fps * 2));
    set (kVTCompressionPropertyKey_ExpectedFrameRate, (__bridge CFTypeRef) @(fps));
    set (kVTCompressionPropertyKey_AverageBitRate, (__bridge CFTypeRef) @(kbps * 1000));
    // never far above the average in any second (the platforms' ingest is strict about it)
    set (kVTCompressionPropertyKey_DataRateLimits, (__bridge CFTypeRef) @[ @(kbps * 1000 / 8 * 3 / 2), @1.0 ]);
    VTCompressionSessionPrepareToEncodeFrames (s->vt);
    session = s;
}

StreamVideoEncoder::~StreamVideoEncoder()
{
    if (session == nullptr) return;
    VTCompressionSessionCompleteFrames (session->vt, kCMTimeInvalid);
    VTCompressionSessionInvalidate (session->vt);
    CFRelease (session->vt);
    delete session;
}

void StreamVideoEncoder::encode (CVPixelBufferRef pb, double seconds, bool forceKey)
{
    if (session == nullptr || pb == nullptr) return;
    NSDictionary* props = forceKey ? @{ (id) kVTEncodeFrameOptionKey_ForceKeyFrame: @YES } : nil;
    VTCompressionSessionEncodeFrame (session->vt, pb, CMTimeMakeWithSeconds (seconds, 90000), kCMTimeInvalid,
                                     (__bridge CFDictionaryRef) props, nullptr, nullptr);
}

void StreamVideoEncoder::flush()
{
    if (session != nullptr) VTCompressionSessionCompleteFrames (session->vt, kCMTimeInvalid);
}

// ------------------------------------------------------------------------------------------ audio
namespace
{
OSStatus feed (AudioConverterRef, UInt32* packets, AudioBufferList* list, AudioStreamPacketDescription**, void* ref)
{
    auto* e = (StreamAudioEncoder*) ref;
    unsigned frames = *packets;
    const bool any = e->give (list, frames);
    *packets = frames;
    return any ? noErr : 1;   // (1: nothing more for now)
}
} // namespace

StreamAudioEncoder::StreamAudioEncoder (int sampleRate, int kbps, std::function<void (std::uint32_t, FlvBody, bool)> o)
    : rate (sampleRate), out (std::move (o))
{
    AudioStreamBasicDescription in {};
    in.mSampleRate = sampleRate;
    in.mFormatID = kAudioFormatLinearPCM;
    in.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    in.mChannelsPerFrame = 2;
    in.mBitsPerChannel = 32;
    in.mFramesPerPacket = 1;
    in.mBytesPerFrame = in.mBytesPerPacket = 8;
    AudioStreamBasicDescription aac {};
    aac.mSampleRate = sampleRate;
    aac.mFormatID = kAudioFormatMPEG4AAC;
    aac.mFormatFlags = kMPEG4Object_AAC_LC;
    aac.mChannelsPerFrame = 2;
    aac.mFramesPerPacket = 1024;
    AudioConverterRef c = nullptr;
    if (AudioConverterNew (&in, &aac, &c) != noErr) return;
    UInt32 bits = (UInt32) kbps * 1000;
    AudioConverterSetProperty (c, kAudioConverterEncodeBitRate, sizeof bits, &bits);
    converter = c;
}

StreamAudioEncoder::~StreamAudioEncoder()
{
    if (converter != nullptr) AudioConverterDispose ((AudioConverterRef) converter);
}

bool StreamAudioEncoder::give (void* l, unsigned& frames)
{
    auto* list = (AudioBufferList*) l;
    if (pending.size() < 2048) { frames = 0; return false; }
    feeding.assign (pending.begin(), pending.begin() + 2048);
    pending.erase (pending.begin(), pending.begin() + 2048);
    frames = 1024;
    list->mNumberBuffers = 1;
    list->mBuffers[0].mNumberChannels = 2;
    list->mBuffers[0].mData = feeding.data();
    list->mBuffers[0].mDataByteSize = (UInt32) (feeding.size() * sizeof (float));
    return true;
}

void StreamAudioEncoder::push (const float* left, const float* right, int n)
{
    if (converter == nullptr) return;
    if (! configSent)
    {
        // AudioSpecificConfig: AAC-LC (2), the rate's index, 2 channels
        static const int rates[] = { 96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000 };
        int index = 3;
        for (int i = 0; i < 12; ++i) if (rates[i] == rate) index = i;
        const std::uint16_t asc = (std::uint16_t) ((2 << 11) | (index << 7) | (2 << 3));
        out (0, FlvBody { 0xAF, 0x00, (std::uint8_t) (asc >> 8), (std::uint8_t) asc }, true);
        configSent = true;
    }
    for (int i = 0; i < n; ++i) { pending.push_back (left[i]); pending.push_back (right[i]); }
    while (pending.size() >= 2048)
    {
        std::uint8_t packet[2048];
        AudioBufferList outList {};
        outList.mNumberBuffers = 1;
        outList.mBuffers[0].mNumberChannels = 2;
        outList.mBuffers[0].mData = packet;
        outList.mBuffers[0].mDataByteSize = sizeof packet;
        UInt32 count = 1;
        AudioStreamPacketDescription desc {};
        const OSStatus st = AudioConverterFillComplexBuffer ((AudioConverterRef) converter, feed, this, &count, &outList, &desc);
        if (count == 0 || outList.mBuffers[0].mDataByteSize == 0) { if (st != noErr && st != 1) break; continue; }
        // its time: its first sample, less the encoder's priming (2112 samples)
        const double t = ((double) packets * 1024 - 2112) / rate;
        ++packets;
        FlvBody b { 0xAF, 0x01 };
        b.insert (b.end(), packet, packet + outList.mBuffers[0].mDataByteSize);
        out (toMs (t), std::move (b), false);
    }
}
} // namespace wuvi
