#pragma once
// Sending a live stream over RTMP (the owner, 2026-12-18: Wuvi's own code, no library): a client on macOS's Network
// framework (TCP, or TLS for rtmps://). It does the handshake, connect / createStream / publish (the stream key is the
// stream's name), sends the metadata, then FLV tag bodies (H.264 video, AAC audio) as RTMP messages, cut in 4096-byte
// chunks; it answers the server's pings and acknowledges what it received. Written from the RTMP specification
// (Adobe's, 2012) and the FLV one; everything runs on the client's own queue, so any thread may call it.
#include "Core/Streaming.h"
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace wuvi
{
class RtmpClient
{
public:
    struct Metadata
    {
        int width = 0, height = 0, fps = 30, videoKbps = 0, audioKbps = 160, sampleRate = 48000;
    };
    RtmpClient();
    ~RtmpClient();
    // Connects and publishes; `published` once the server accepts the stream, `failed` (with why) on any error, also
    // later (the connection dropped). Both on the client's queue.
    void start (const streaming::Url&, const std::string& streamKey, const Metadata&,
                std::function<void()> published, std::function<void (std::string)> failed);
    // FLV tag bodies (the bytes after an FLV tag's header), at `ms` from the stream's start
    void sendVideo (std::uint32_t ms, std::vector<std::uint8_t> body);
    void sendAudio (std::uint32_t ms, std::vector<std::uint8_t> body);
    void stop();   // an orderly end (FCUnpublish, deleteStream), then closes
    bool publishing() const { return live.load(); }
    // Bytes handed to the network and not yet sent (for dropping frames when the upload can't keep up), and sent
    std::int64_t backlog() const { return queued.load(); }
    std::int64_t sent() const { return sentBytes.load(); }

private:
    struct Impl;
    std::shared_ptr<Impl> impl;
    std::atomic<bool> live { false };
    std::atomic<std::int64_t> queued { 0 }, sentBytes { 0 };
};

// ---- the bits both sides need (also the tests' receiver) ----
namespace rtmp
{
// AMF0 values: what the commands carry
struct Amf
{
    enum Type { number, boolean, string, object, null, undefined, array } type = null;
    double num = 0;
    bool flag = false;
    std::string str;
    std::map<std::string, Amf> props;
    const Amf* operator[] (const std::string& k) const { auto it = props.find (k); return it != props.end() ? &it->second : nullptr; }
};
void putNumber (std::vector<std::uint8_t>&, double);
void putBool (std::vector<std::uint8_t>&, bool);
void putString (std::vector<std::uint8_t>&, const std::string&);
void putNull (std::vector<std::uint8_t>&);
void putObject (std::vector<std::uint8_t>&, const std::vector<std::pair<std::string, Amf>>&, bool ecmaArray = false);
// Every value in a message body (false: it didn't parse)
bool readAll (const std::uint8_t*, size_t, std::vector<Amf>&);

// One RTMP message, cut into chunks of `chunkSize` (fmt 0 first, then fmt 3)
void writeMessage (std::vector<std::uint8_t>& out, int csid, int type, std::uint32_t streamId, std::uint32_t ms,
                   const std::vector<std::uint8_t>& payload, int chunkSize);

// Reads chunks into whole messages (the receiving side of both)
class ChunkReader
{
public:
    struct Message { int type = 0; std::uint32_t streamId = 0, ms = 0; std::vector<std::uint8_t> body; };
    // Takes what it can from `in` (removing it); complete messages go to `out`. False: a malformed stream.
    bool read (std::vector<std::uint8_t>& in, std::vector<Message>& out);
    int chunkSize = 128;
private:
    struct Stream { std::uint32_t ms = 0, delta = 0, length = 0, streamId = 0; int type = 0; bool extended = false; std::vector<std::uint8_t> body; };
    std::map<int, Stream> streams;
};
} // namespace rtmp
} // namespace wuvi
