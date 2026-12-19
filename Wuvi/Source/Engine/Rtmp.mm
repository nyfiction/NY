#include "Rtmp.h"
#import <Foundation/Foundation.h>
#import <Network/Network.h>
#include <algorithm>
#include <cstring>
#include <random>

namespace wuvi
{
namespace rtmp
{
// ------------------------------------------------------------------------------------------ AMF0
void putNumber (std::vector<std::uint8_t>& o, double v)
{
    o.push_back (0x00);
    std::uint64_t bits;
    std::memcpy (&bits, &v, 8);
    for (int i = 7; i >= 0; --i) o.push_back ((std::uint8_t) (bits >> (i * 8)));
}
void putBool (std::vector<std::uint8_t>& o, bool v) { o.push_back (0x01); o.push_back (v ? 1 : 0); }
static void putKey (std::vector<std::uint8_t>& o, const std::string& s)
{
    o.push_back ((std::uint8_t) (s.size() >> 8));
    o.push_back ((std::uint8_t) s.size());
    o.insert (o.end(), s.begin(), s.end());
}
void putString (std::vector<std::uint8_t>& o, const std::string& s) { o.push_back (0x02); putKey (o, s); }
void putNull (std::vector<std::uint8_t>& o) { o.push_back (0x05); }
static void putValue (std::vector<std::uint8_t>& o, const Amf& v)
{
    switch (v.type)
    {
        case Amf::number: putNumber (o, v.num); break;
        case Amf::boolean: putBool (o, v.flag); break;
        case Amf::string: putString (o, v.str); break;
        default: putNull (o); break;
    }
}
void putObject (std::vector<std::uint8_t>& o, const std::vector<std::pair<std::string, Amf>>& props, bool ecmaArray)
{
    if (ecmaArray)
    {
        o.push_back (0x08);
        const auto n = (std::uint32_t) props.size();
        for (int i = 3; i >= 0; --i) o.push_back ((std::uint8_t) (n >> (i * 8)));
    }
    else o.push_back (0x03);
    for (const auto& [k, v] : props) { putKey (o, k); putValue (o, v); }
    o.push_back (0); o.push_back (0); o.push_back (0x09);
}

static bool readValue (const std::uint8_t* p, size_t n, size_t& at, Amf& v);
static bool readKey (const std::uint8_t* p, size_t n, size_t& at, std::string& s)
{
    if (at + 2 > n) return false;
    const size_t len = ((size_t) p[at] << 8) | p[at + 1];
    at += 2;
    if (at + len > n) return false;
    s.assign ((const char*) p + at, len);
    at += len;
    return true;
}
static bool readProps (const std::uint8_t* p, size_t n, size_t& at, Amf& v)
{
    for (;;)
    {
        std::string k;
        if (! readKey (p, n, at, k)) return false;
        if (k.empty() && at < n && p[at] == 0x09) { ++at; return true; }
        Amf child;
        if (! readValue (p, n, at, child)) return false;
        v.props[k] = std::move (child);
    }
}
static bool readValue (const std::uint8_t* p, size_t n, size_t& at, Amf& v)
{
    if (at >= n) return false;
    const auto t = p[at++];
    switch (t)
    {
        case 0x00:
        {
            if (at + 8 > n) return false;
            std::uint64_t bits = 0;
            for (int i = 0; i < 8; ++i) bits = (bits << 8) | p[at + i];
            std::memcpy (&v.num, &bits, 8);
            at += 8;
            v.type = Amf::number;
            return true;
        }
        case 0x01: if (at >= n) return false; v.type = Amf::boolean; v.flag = p[at++] != 0; return true;
        case 0x02: v.type = Amf::string; return readKey (p, n, at, v.str);
        case 0x03: v.type = Amf::object; return readProps (p, n, at, v);
        case 0x05: v.type = Amf::null; return true;
        case 0x06: v.type = Amf::undefined; return true;
        case 0x08: if (at + 4 > n) return false; at += 4; v.type = Amf::array; return readProps (p, n, at, v);
        case 0x0C:
        {
            if (at + 4 > n) return false;
            const size_t len = ((size_t) p[at] << 24) | ((size_t) p[at + 1] << 16) | ((size_t) p[at + 2] << 8) | p[at + 3];
            at += 4;
            if (at + len > n) return false;
            v.type = Amf::string;
            v.str.assign ((const char*) p + at, len);
            at += len;
            return true;
        }
        default: return false;
    }
}
bool readAll (const std::uint8_t* p, size_t n, std::vector<Amf>& out)
{
    size_t at = 0;
    while (at < n)
    {
        Amf v;
        if (! readValue (p, n, at, v)) return false;
        out.push_back (std::move (v));
    }
    return true;
}

// ------------------------------------------------------------------------------------------ chunks
static void put24 (std::vector<std::uint8_t>& o, std::uint32_t v) { o.push_back ((std::uint8_t) (v >> 16)); o.push_back ((std::uint8_t) (v >> 8)); o.push_back ((std::uint8_t) v); }
static void put32 (std::vector<std::uint8_t>& o, std::uint32_t v) { o.push_back ((std::uint8_t) (v >> 24)); put24 (o, v); }

void writeMessage (std::vector<std::uint8_t>& o, int csid, int type, std::uint32_t streamId, std::uint32_t ms,
                   const std::vector<std::uint8_t>& payload, int chunkSize)
{
    const bool extended = ms >= 0xFFFFFF;
    o.push_back ((std::uint8_t) (csid & 0x3F));   // fmt 0 (csid 2 .. 63)
    put24 (o, extended ? 0xFFFFFF : ms);
    put24 (o, (std::uint32_t) payload.size());
    o.push_back ((std::uint8_t) type);
    for (int i = 0; i < 4; ++i) o.push_back ((std::uint8_t) (streamId >> (i * 8)));   // (little-endian)
    if (extended) put32 (o, ms);
    for (size_t at = 0; at < payload.size(); at += (size_t) chunkSize)
    {
        if (at > 0)
        {
            o.push_back ((std::uint8_t) (0xC0 | (csid & 0x3F)));   // fmt 3: the same message goes on
            if (extended) put32 (o, ms);
        }
        const size_t len = std::min ((size_t) chunkSize, payload.size() - at);
        o.insert (o.end(), payload.begin() + (long) at, payload.begin() + (long) (at + len));
    }
}

bool ChunkReader::read (std::vector<std::uint8_t>& in, std::vector<Message>& out)
{
    size_t at = 0;
    for (;;)
    {
        size_t p = at;
        if (p >= in.size()) break;
        const int fmt = in[p] >> 6;
        int csid = in[p] & 0x3F;
        ++p;
        if (csid == 0) { if (p >= in.size()) break; csid = 64 + in[p]; ++p; }
        else if (csid == 1) { if (p + 1 >= in.size()) break; csid = 64 + in[p] + 256 * in[p + 1]; p += 2; }
        const size_t headerLen = fmt == 0 ? 11 : fmt == 1 ? 7 : fmt == 2 ? 3 : 0;
        if (p + headerLen > in.size()) break;
        auto& s = streams[csid];
        std::uint32_t ts = 0;
        if (fmt <= 2) ts = ((std::uint32_t) in[p] << 16) | ((std::uint32_t) in[p + 1] << 8) | in[p + 2];
        bool extended = fmt <= 2 ? ts == 0xFFFFFF : s.extended;
        std::uint32_t length = s.length, streamId = s.streamId;
        int type = s.type;
        if (fmt <= 1)
        {
            length = ((std::uint32_t) in[p + 3] << 16) | ((std::uint32_t) in[p + 4] << 8) | in[p + 5];
            type = in[p + 6];
        }
        if (fmt == 0) streamId = (std::uint32_t) in[p + 7] | ((std::uint32_t) in[p + 8] << 8) | ((std::uint32_t) in[p + 9] << 16) | ((std::uint32_t) in[p + 10] << 24);
        p += headerLen;
        if (extended)
        {
            if (p + 4 > in.size()) break;
            ts = ((std::uint32_t) in[p] << 24) | ((std::uint32_t) in[p + 1] << 16) | ((std::uint32_t) in[p + 2] << 8) | in[p + 3];
            p += 4;
        }
        const bool starting = s.body.empty();
        const size_t want = std::min ((size_t) chunkSize, (size_t) length - (starting ? 0 : s.body.size()));
        if (p + want > in.size()) break;
        // the header is taken: keep it
        s.extended = extended;
        s.length = length;
        s.type = type;
        s.streamId = streamId;
        if (starting)
        {
            if (fmt == 0) s.ms = ts;
            else if (fmt <= 2) { s.delta = ts; s.ms += ts; }
            else s.ms += s.delta;
        }
        s.body.insert (s.body.end(), in.begin() + (long) p, in.begin() + (long) (p + want));
        p += want;
        at = p;
        if (s.body.size() >= s.length)
        {
            out.push_back ({ s.type, s.streamId, s.ms, std::move (s.body) });
            s.body.clear();
            if (s.type == 1 && out.back().body.size() >= 4)   // Set Chunk Size
            {
                const auto& b = out.back().body;
                chunkSize = (int) ((((std::uint32_t) b[0] & 0x7F) << 24) | ((std::uint32_t) b[1] << 16) | ((std::uint32_t) b[2] << 8) | b[3]);
                if (chunkSize < 1) return false;
            }
        }
    }
    in.erase (in.begin(), in.begin() + (long) at);
    return true;
}
} // namespace rtmp

// ------------------------------------------------------------------------------------------ the client
namespace
{
constexpr int outChunk = 4096;
enum Csid { csControl = 2, csCommand = 3, csAudio = 4, csData = 5, csVideo = 6 };
} // namespace

struct RtmpClient::Impl : std::enable_shared_from_this<RtmpClient::Impl>
{
    RtmpClient* owner = nullptr;   // (cleared when the client goes)
    dispatch_queue_t queue = nullptr;
    nw_connection_t conn = nullptr;
    streaming::Url url;
    std::string key;
    Metadata meta;
    std::function<void()> published;
    std::function<void (std::string)> failed;
    enum class Phase { off, handshake, connecting, publishing, live, closing } phase = Phase::off;
    std::vector<std::uint8_t> in;
    rtmp::ChunkReader reader;
    std::uint32_t streamId = 0;
    double txn = 1, connectTxn = 0, createTxn = 0;
    std::uint64_t received = 0, lastAck = 0;
    std::uint32_t windowAck = 2500000;
    bool done = false;

    void fail (const std::string& why)
    {
        if (done) return;
        done = true;
        phase = Phase::off;
        if (owner != nullptr) owner->live = false;
        if (conn != nullptr) nw_connection_cancel (conn);
        if (failed) failed (why);
    }

    void send (std::vector<std::uint8_t> bytes)
    {
        if (conn == nullptr || done || bytes.empty()) return;
        const auto n = (std::int64_t) bytes.size();
        if (owner != nullptr) owner->queued += n;
        auto* heap = new std::vector<std::uint8_t> (std::move (bytes));
        dispatch_data_t data = dispatch_data_create (heap->data(), heap->size(), queue, ^{ delete heap; });
        auto weak = weak_from_this();
        nw_connection_send (conn, data, NW_CONNECTION_DEFAULT_MESSAGE_CONTEXT, true, ^(nw_error_t error) {
            if (auto self = weak.lock())
            {
                if (self->owner != nullptr) { self->owner->queued -= n; self->owner->sentBytes += n; }
                if (error != nullptr) self->fail ("The connection to the server was lost");
            }
        });
    }

    void message (int csid, int type, std::uint32_t sid, std::uint32_t ms, const std::vector<std::uint8_t>& payload)
    {
        std::vector<std::uint8_t> out;
        rtmp::writeMessage (out, csid, type, sid, ms, payload, outChunk);
        send (std::move (out));
    }

    void command (const std::string& name, double t, const std::vector<std::uint8_t>& args, std::uint32_t sid = 0)
    {
        std::vector<std::uint8_t> b;
        rtmp::putString (b, name);
        rtmp::putNumber (b, t);
        b.insert (b.end(), args.begin(), args.end());
        message (sid == 0 ? csCommand : 8, 20, sid, 0, b);
    }

    void startConnection()
    {
        nw_endpoint_t ep = nw_endpoint_create_host (url.host.c_str(), std::to_string (url.port).c_str());
        nw_parameters_t params = url.tls ? nw_parameters_create_secure_tcp (NW_PARAMETERS_DEFAULT_CONFIGURATION, NW_PARAMETERS_DEFAULT_CONFIGURATION)
                                         : nw_parameters_create_secure_tcp (NW_PARAMETERS_DISABLE_PROTOCOL, NW_PARAMETERS_DEFAULT_CONFIGURATION);
        conn = nw_connection_create (ep, params);
        nw_connection_set_queue (conn, queue);
        auto weak = weak_from_this();
        nw_connection_set_state_changed_handler (conn, ^(nw_connection_state_t state, nw_error_t error) {
            auto self = weak.lock();
            if (self == nullptr) return;
            if (state == nw_connection_state_ready) self->handshake();
            else if (state == nw_connection_state_failed)
                self->fail ("Can't reach " + self->url.host + (error != nullptr ? " (error " + std::to_string (nw_error_get_error_code (error)) + ")" : std::string()));
            else if (state == nw_connection_state_waiting)
                self->fail ("No way to " + self->url.host + " right now: is the Mac online?");
        });
        nw_connection_start (conn);
        receive();
    }

    void receive()
    {
        auto weak = weak_from_this();
        nw_connection_receive (conn, 1, 65536, ^(dispatch_data_t content, nw_content_context_t, bool complete, nw_error_t error) {
            auto self = weak.lock();
            if (self == nullptr || self->done) return;
            if (content != nullptr)
                dispatch_data_apply (content, ^bool (dispatch_data_t, size_t, const void* buffer, size_t size) {
                    const auto* b = (const std::uint8_t*) buffer;
                    self->in.insert (self->in.end(), b, b + size);
                    return true;
                });
            if (content != nullptr)
            {
                self->received += dispatch_data_get_size (content);
                self->got();
            }
            if (error != nullptr || complete)
            {
                if (self->phase == Phase::closing) return;
                self->fail (self->phase == Phase::live ? "The server ended the stream" : "The server closed the connection (is the stream key right?)");
                return;
            }
            self->receive();
        });
    }

    void handshake()
    {
        phase = Phase::handshake;
        std::vector<std::uint8_t> c0c1 (1 + 1536, 0);
        c0c1[0] = 3;
        std::mt19937 rng (std::random_device {}());
        for (size_t i = 9; i < c0c1.size(); ++i) c0c1[i] = (std::uint8_t) rng();
        send (std::move (c0c1));
    }

    void got()
    {
        if (phase == Phase::handshake)
        {
            if (in.size() < 1 + 1536 + 1536) return;
            std::vector<std::uint8_t> c2 (in.begin() + 1, in.begin() + 1 + 1536);   // (S1, echoed)
            in.erase (in.begin(), in.begin() + 1 + 1536 + 1536);
            send (std::move (c2));
            // our chunk size, then connect
            std::vector<std::uint8_t> size;
            rtmp::put32 (size, outChunk);
            message (csControl, 1, 0, 0, size);
            phase = Phase::connecting;
            connectTxn = txn++;
            std::vector<std::uint8_t> args;
            rtmp::Amf app, type, ver, tc;
            app.type = type.type = ver.type = tc.type = rtmp::Amf::string;
            app.str = url.app;
            type.str = "nonprivate";
            ver.str = "FMLE/3.0 (compatible; Wuvi)";
            tc.str = url.tcUrl;
            rtmp::putObject (args, { { "app", app }, { "type", type }, { "flashVer", ver }, { "tcUrl", tc } });
            command ("connect", connectTxn, args);
        }
        std::vector<rtmp::ChunkReader::Message> msgs;
        if (! reader.read (in, msgs)) { fail ("The server sent something Wuvi can't read"); return; }
        for (auto& m : msgs) handle (m);
        if (received - lastAck >= windowAck / 2)
        {
            lastAck = received;
            std::vector<std::uint8_t> b;
            rtmp::put32 (b, (std::uint32_t) received);
            message (csControl, 3, 0, 0, b);
        }
    }

    void handle (const rtmp::ChunkReader::Message& m)
    {
        const auto& b = m.body;
        auto u32 = [&] (size_t at) { return at + 4 <= b.size() ? ((std::uint32_t) b[at] << 24) | ((std::uint32_t) b[at + 1] << 16) | ((std::uint32_t) b[at + 2] << 8) | b[at + 3] : 0u; };
        if (m.type == 5) windowAck = std::max (4096u, u32 (0));
        else if (m.type == 6)
        {
            std::vector<std::uint8_t> w;
            rtmp::put32 (w, u32 (0));
            message (csControl, 5, 0, 0, w);
        }
        else if (m.type == 4 && b.size() >= 6 && b[0] == 0 && b[1] == 6)   // ping: answered with its time
        {
            std::vector<std::uint8_t> pong { 0, 7, b[2], b[3], b[4], b[5] };
            message (csControl, 4, 0, 0, pong);
        }
        else if (m.type == 20)
        {
            std::vector<rtmp::Amf> v;
            if (! rtmp::readAll (b.data(), b.size(), v) || v.empty()) return;
            const auto name = v[0].str;
            const double t = v.size() > 1 ? v[1].num : 0;
            auto info = [&] () -> const rtmp::Amf* { for (size_t i = 2; i < v.size(); ++i) if (v[i].type == rtmp::Amf::object) return &v[i]; return nullptr; };
            if (name == "_result" && t == connectTxn)
            {
                std::vector<std::uint8_t> a;
                rtmp::putNull (a);
                rtmp::putString (a, key);
                command ("releaseStream", txn++, a);
                command ("FCPublish", txn++, a);
                std::vector<std::uint8_t> n;
                rtmp::putNull (n);
                createTxn = txn++;
                command ("createStream", createTxn, n);
            }
            else if (name == "_result" && t == createTxn)
            {
                streamId = v.size() > 3 && v[3].type == rtmp::Amf::number ? (std::uint32_t) v[3].num : 1;
                phase = Phase::publishing;
                std::vector<std::uint8_t> a;
                rtmp::putNull (a);
                rtmp::putString (a, key);
                rtmp::putString (a, "live");
                command ("publish", 0, a, streamId);
            }
            else if (name == "_error")
            {
                const auto* i = info();
                const auto* d = i != nullptr ? (*i)["description"] : nullptr;
                fail ("The server refused: " + (d != nullptr ? d->str : std::string ("no reason given")));
            }
            else if (name == "onStatus")
            {
                const auto* i = info();
                const auto* code = i != nullptr ? (*i)["code"] : nullptr;
                const std::string c = code != nullptr ? code->str : std::string();
                if (c == "NetStream.Publish.Start")
                {
                    phase = Phase::live;
                    sendMetadata();
                    if (owner != nullptr) owner->live = true;
                    if (published) published();
                }
                else if (c.find ("Error") != std::string::npos || c.find ("Failed") != std::string::npos
                         || c.find ("BadName") != std::string::npos || c.find ("Rejected") != std::string::npos)
                {
                    const auto* d = i != nullptr ? (*i)["description"] : nullptr;
                    fail ("The server refused the stream (" + c + (d != nullptr && ! d->str.empty() ? ": " + d->str : std::string()) + ")");
                }
            }
        }
    }

    void sendMetadata()
    {
        std::vector<std::uint8_t> b;
        rtmp::putString (b, "@setDataFrame");
        rtmp::putString (b, "onMetaData");
        auto num = [] (double v) { rtmp::Amf a; a.type = rtmp::Amf::number; a.num = v; return a; };
        rtmp::Amf stereo, enc;
        stereo.type = rtmp::Amf::boolean;
        stereo.flag = true;
        enc.type = rtmp::Amf::string;
        enc.str = "Wuvi";
        rtmp::putObject (b, { { "width", num (meta.width) }, { "height", num (meta.height) }, { "framerate", num (meta.fps) },
                              { "videodatarate", num (meta.videoKbps) }, { "videocodecid", num (7) },
                              { "audiodatarate", num (meta.audioKbps) }, { "audiosamplerate", num (meta.sampleRate) },
                              { "audiosamplesize", num (16) }, { "stereo", stereo }, { "audiocodecid", num (10) },
                              { "encoder", enc } }, true);
        message (csData, 18, streamId, 0, b);
    }
};

RtmpClient::RtmpClient() : impl (std::make_shared<Impl>())
{
    impl->owner = this;
    impl->queue = dispatch_queue_create ("wuvi.rtmp", DISPATCH_QUEUE_SERIAL);
}

RtmpClient::~RtmpClient()
{
    auto i = impl;
    dispatch_sync (i->queue, ^{
        i->owner = nullptr;
        i->published = nullptr;
        i->failed = nullptr;
        i->done = true;
        if (i->conn != nullptr) nw_connection_cancel (i->conn);
    });
}

void RtmpClient::start (const streaming::Url& url, const std::string& streamKey, const Metadata& meta,
                        std::function<void()> published, std::function<void (std::string)> failed)
{
    auto i = impl;
    i->url = url;
    i->key = streamKey;
    i->meta = meta;
    i->published = std::move (published);
    i->failed = std::move (failed);
    dispatch_async (i->queue, ^{ i->startConnection(); });
}

void RtmpClient::sendVideo (std::uint32_t ms, std::vector<std::uint8_t> body)
{
    auto i = impl;
    auto* b = new std::vector<std::uint8_t> (std::move (body));
    dispatch_async (i->queue, ^{
        if (i->phase == Impl::Phase::live) i->message (csVideo, 9, i->streamId, ms, *b);
        delete b;
    });
}

void RtmpClient::sendAudio (std::uint32_t ms, std::vector<std::uint8_t> body)
{
    auto i = impl;
    auto* b = new std::vector<std::uint8_t> (std::move (body));
    dispatch_async (i->queue, ^{
        if (i->phase == Impl::Phase::live) i->message (csAudio, 8, i->streamId, ms, *b);
        delete b;
    });
}

void RtmpClient::stop()
{
    auto i = impl;
    live = false;
    dispatch_async (i->queue, ^{
        if (i->conn == nullptr || i->done) return;
        if (i->phase == Impl::Phase::live)
        {
            std::vector<std::uint8_t> a;
            rtmp::putNull (a);
            rtmp::putString (a, i->key);
            i->command ("FCUnpublish", i->txn++, a);
            std::vector<std::uint8_t> d;
            rtmp::putNull (d);
            rtmp::putNumber (d, i->streamId);
            i->command ("deleteStream", i->txn++, d);
        }
        i->phase = Impl::Phase::closing;
        i->done = true;
        // (a moment for the last bytes to leave)
        dispatch_after (dispatch_time (DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), i->queue, ^{ nw_connection_cancel (i->conn); });
    });
}
} // namespace wuvi
