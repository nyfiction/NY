#include "ShotWriter.h"
#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

namespace wuvi
{
struct ShotWriter::Impl
{
    AVAssetWriter* writer = nil;
    AVAssetWriterInput* video = nil;
    AVAssetWriterInputPixelBufferAdaptor* adaptor = nil;
    std::vector<AVAssetWriterInput*> audio;
    std::vector<TrackSpec> tracks;
    std::vector<CMAudioFormatDescriptionRef> formats;
    std::mutex lock;          // the writer is fed from the render thread and the audio drain
    std::atomic<int> dropped { 0 };
    std::string problem;
    bool started = false;
    int fps = 30;
    std::vector<float> interleaved;

    ~Impl()
    {
        for (auto f : formats) if (f != nullptr) CFRelease (f);
    }
};

ShotWriter::ShotWriter() : impl (std::make_unique<Impl>()) {}
ShotWriter::~ShotWriter() = default;

bool ShotWriter::open (const std::filesystem::path& file, int width, int height, int fps, const GeneralSettings& settings,
                       const std::vector<TrackSpec>& tracks, std::string& error)
{
    auto& m = *impl;
    m.fps = std::max (1, fps);
    m.tracks = tracks;
    std::error_code ec;
    std::filesystem::remove (file, ec);
    NSURL* url = [NSURL fileURLWithPath: [NSString stringWithUTF8String: file.c_str()]];
    NSError* err = nil;
    m.writer = [[AVAssetWriter alloc] initWithURL: url
                                         fileType: settings.container == Container::mp4 ? AVFileTypeMPEG4 : AVFileTypeQuickTimeMovie
                                            error: &err];
    if (m.writer == nil) { error = err.localizedDescription.UTF8String ?: "Can't create the file"; return false; }

    // ---- the picture ----
    const auto codec = effectiveVideo (settings);
    NSString* codecType = codec == VideoCodec::hevc ? AVVideoCodecTypeHEVC
                        : codec == VideoCodec::prores422 ? AVVideoCodecTypeAppleProRes422 : AVVideoCodecTypeH264;
    NSMutableDictionary* videoSettings = [@{ AVVideoCodecKey: codecType, AVVideoWidthKey: @(width), AVVideoHeightKey: @(height) } mutableCopy];
    if (codec != VideoCodec::prores422)
    {
        // a bit rate for good screen text: about 0.1 bit per pixel per frame for H.264 (HEVC: 70 %), or the setting
        double bps = settings.videoMbps > 0 ? settings.videoMbps * 1e6 : (double) width * height * m.fps * 0.1;
        if (settings.videoMbps <= 0 && codec == VideoCodec::hevc) bps *= 0.7;
        NSMutableDictionary* compression = [@{ AVVideoAverageBitRateKey: @((long long) bps),
                                               AVVideoExpectedSourceFrameRateKey: @(m.fps),
                                               AVVideoMaxKeyFrameIntervalKey: @(m.fps * 2),
                                               AVVideoAllowFrameReorderingKey: @NO } mutableCopy];
        if (codec == VideoCodec::h264) compression[AVVideoProfileLevelKey] = AVVideoProfileLevelH264HighAutoLevel;
        videoSettings[AVVideoCompressionPropertiesKey] = compression;
    }
    videoSettings[AVVideoColorPropertiesKey] = @{ AVVideoColorPrimariesKey: AVVideoColorPrimaries_ITU_R_709_2,
                                                  AVVideoTransferFunctionKey: AVVideoTransferFunction_ITU_R_709_2,
                                                  AVVideoYCbCrMatrixKey: AVVideoYCbCrMatrix_ITU_R_709_2 };
    m.video = [AVAssetWriterInput assetWriterInputWithMediaType: AVMediaTypeVideo outputSettings: videoSettings];
    m.video.expectsMediaDataInRealTime = YES;
    if (! [m.writer canAddInput: m.video]) { error = "This format can't take that video codec"; return false; }
    [m.writer addInput: m.video];
    NSDictionary* bufferAttrs = @{ (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
                                   (id) kCVPixelBufferWidthKey: @(width), (id) kCVPixelBufferHeightKey: @(height),
                                   (id) kCVPixelBufferIOSurfacePropertiesKey: @{},
                                   (id) kCVPixelBufferMetalCompatibilityKey: @YES };
    m.adaptor = [AVAssetWriterInputPixelBufferAdaptor assetWriterInputPixelBufferAdaptorWithAssetWriterInput: m.video
                                                                                 sourcePixelBufferAttributes: bufferAttrs];

    // ---- one audio track per source ----
    const auto audioCodec = effectiveAudio (settings);
    for (const auto& t : tracks)
    {
        AudioChannelLayout layout {};
        // (mono in an uncompressed track: AVFoundation writes no label, its way of saying mono, and it plays on both sides
        // at full level. Don't label it "centre" instead: that is written, but played 3 dB down)
        layout.mChannelLayoutTag = t.channels == 2 ? kAudioChannelLayoutTag_Stereo : kAudioChannelLayoutTag_Mono;
        NSData* layoutData = [NSData dataWithBytes: &layout length: sizeof layout];
        NSDictionary* audioSettings;
        if (audioCodec == AudioCodec::pcm24)
            audioSettings = @{ AVFormatIDKey: @(kAudioFormatLinearPCM), AVSampleRateKey: @(t.sampleRate),
                               AVNumberOfChannelsKey: @(t.channels), AVChannelLayoutKey: layoutData,
                               AVLinearPCMBitDepthKey: @24, AVLinearPCMIsFloatKey: @NO,
                               AVLinearPCMIsBigEndianKey: @NO, AVLinearPCMIsNonInterleaved: @NO };
        else
            audioSettings = @{ AVFormatIDKey: @(kAudioFormatMPEG4AAC), AVSampleRateKey: @(t.sampleRate <= 44100 ? 44100 : 48000),
                               AVNumberOfChannelsKey: @(t.channels), AVChannelLayoutKey: layoutData,
                               AVEncoderBitRateKey: @(t.channels == 2 ? 256000 : 128000) };
        AVAssetWriterInput* in = [AVAssetWriterInput assetWriterInputWithMediaType: AVMediaTypeAudio outputSettings: audioSettings];
        in.expectsMediaDataInRealTime = YES;
        if (! [m.writer canAddInput: in]) { error = "This format can't take that audio"; return false; }
        [m.writer addInput: in];
        m.audio.push_back (in);

        // what we hand it: interleaved float at the source's rate
        AudioStreamBasicDescription asbd {};
        asbd.mSampleRate = t.sampleRate;
        asbd.mFormatID = kAudioFormatLinearPCM;
        asbd.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
        asbd.mChannelsPerFrame = (UInt32) t.channels;
        asbd.mBitsPerChannel = 32;
        asbd.mBytesPerFrame = 4 * (UInt32) t.channels;
        asbd.mFramesPerPacket = 1;
        asbd.mBytesPerPacket = asbd.mBytesPerFrame;
        CMAudioFormatDescriptionRef fmt = nullptr;
        CMAudioFormatDescriptionCreate (kCFAllocatorDefault, &asbd, sizeof layout, &layout, 0, nullptr, nullptr, &fmt);
        m.formats.push_back (fmt);
    }
    // track names (shown by editing apps)
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        AVMutableMetadataItem* title = [AVMutableMetadataItem metadataItem];
        title.identifier = AVMetadataIdentifierQuickTimeUserDataTrackName;
        title.value = [NSString stringWithUTF8String: tracks[i].name.c_str()];
        if (settings.container == Container::mov) m.audio[i].metadata = @[ title ];
    }

    if (! [m.writer startWriting])
    {
        error = m.writer.error.localizedDescription.UTF8String ?: "Can't start writing";
        return false;
    }
    [m.writer startSessionAtSourceTime: kCMTimeZero];
    m.started = true;
    return true;
}

CVPixelBufferRef ShotWriter::newBuffer()
{
    auto& m = *impl;
    if (! m.started || m.adaptor.pixelBufferPool == nullptr) return nullptr;
    CVPixelBufferRef pb = nullptr;
    CVPixelBufferPoolCreatePixelBuffer (nullptr, m.adaptor.pixelBufferPool, &pb);
    return pb;
}

bool ShotWriter::appendVideo (CVPixelBufferRef pb, double seconds)
{
    auto& m = *impl;
    std::lock_guard l (m.lock);
    if (! m.started || m.writer.status != AVAssetWriterStatusWriting) return false;
    if (! m.video.readyForMoreMediaData) { ++m.dropped; return false; }
    const CMTime t = CMTimeMakeWithSeconds (seconds, 600000);
    if (! [m.adaptor appendPixelBuffer: pb withPresentationTime: t]) { ++m.dropped; return false; }
    return true;
}

void ShotWriter::appendAudio (int track, const float* const* channels, int numChannels, int numFrames, std::int64_t firstSample)
{
    auto& m = *impl;
    if (numFrames <= 0) return;
    AVAssetWriterInput* input = nil;   // (taken under the lock: finish() lets go of the inputs)
    {
        std::lock_guard l (m.lock);
        if (! m.started || track < 0 || track >= (int) m.audio.size()) return;
        input = m.audio[(size_t) track];
    }
    // the encoder may be momentarily busy: wait a little (this is the drain thread, never the audio thread)
    for (int tries = 0; tries < 50 && ! input.readyForMoreMediaData; ++tries)
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    std::lock_guard l (m.lock);
    if (! m.started || m.writer == nil || m.writer.status != AVAssetWriterStatusWriting) return;
    const auto& spec = m.tracks[(size_t) track];
    const int ch = spec.channels;
    m.interleaved.resize ((size_t) numFrames * (size_t) ch);
    for (int i = 0; i < numFrames; ++i)
        for (int c = 0; c < ch; ++c)
            m.interleaved[(size_t) i * (size_t) ch + (size_t) c] = c < numChannels ? channels[c][i] : (numChannels > 0 ? channels[0][i] : 0.0f);
    const size_t bytes = m.interleaved.size() * sizeof (float);
    CMBlockBufferRef block = nullptr;
    if (CMBlockBufferCreateWithMemoryBlock (kCFAllocatorDefault, nullptr, bytes, kCFAllocatorDefault, nullptr, 0, bytes,
                                            kCMBlockBufferAssureMemoryNowFlag, &block) != kCMBlockBufferNoErr) return;
    CMBlockBufferReplaceDataBytes (m.interleaved.data(), block, 0, bytes);
    CMSampleBufferRef sample = nullptr;
    const CMTime pts = CMTimeMake (firstSample, (int32_t) spec.sampleRate);
    CMAudioSampleBufferCreateReadyWithPacketDescriptions (kCFAllocatorDefault, block, m.formats[(size_t) track], numFrames,
                                                          pts, nullptr, &sample);
    CFRelease (block);
    if (sample != nullptr)
    {
        if (m.audio[(size_t) track].readyForMoreMediaData) [m.audio[(size_t) track] appendSampleBuffer: sample];
        CFRelease (sample);
    }
}

void ShotWriter::finish (double endSeconds, std::function<void (std::string)> done)
{
    auto& m = *impl;
    std::lock_guard l (m.lock);
    if (! m.started)
    {
        done (m.problem.empty() ? "The file wasn't started" : m.problem);
        return;
    }
    m.started = false;
    [m.video markAsFinished];
    for (AVAssetWriterInput* a : m.audio) [a markAsFinished];
    [m.writer endSessionAtSourceTime: CMTimeMakeWithSeconds (endSeconds, 600000)];
    __block AVAssetWriter* w = m.writer;
    // (the owner, 2026-12-13: a finished file must be free to delete in Finder) AVAssetWriter keeps the file open
    // until it's released: this object lets go of it now, the completion block once it's done
    m.writer = nil;
    m.video = nil;
    m.adaptor = nil;
    m.audio.clear();
    auto callback = std::make_shared<std::function<void (std::string)>> (std::move (done));
    [w finishWritingWithCompletionHandler: ^{
        std::string e;
        if (w.status != AVAssetWriterStatusCompleted)
            e = w.error.localizedDescription.UTF8String ?: "The file couldn't be finished";
        w = nil;   // (the last reference: the file closes)
        (*callback) (e);
    }];
}

int ShotWriter::droppedFrames() const { return impl->dropped.load(); }
std::string ShotWriter::error() const
{
    if (impl->writer != nil && impl->writer.status == AVAssetWriterStatusFailed)
        return impl->writer.error.localizedDescription.UTF8String ?: "Writing failed";
    return impl->problem;
}
} // namespace wuvi
