#include "Zip.h"
#include "Text.h"
#include <zlib.h>
#include <chrono>
#include <ctime>

namespace jung::zip
{
namespace
{
    void put16 (std::vector<std::uint8_t>& out, std::uint32_t v) { out.push_back ((std::uint8_t) v); out.push_back ((std::uint8_t) (v >> 8)); }
    void put32 (std::vector<std::uint8_t>& out, std::uint32_t v) { put16 (out, v & 0xffff); put16 (out, v >> 16); }
    std::uint32_t get16 (const std::vector<std::uint8_t>& b, size_t at) { return at + 2 <= b.size() ? (std::uint32_t) (b[at] | (b[at + 1] << 8)) : 0; }
    std::uint32_t get32 (const std::vector<std::uint8_t>& b, size_t at) { return get16 (b, at) | (get16 (b, at + 2) << 16); }

    // MS-DOS date and time, as zip entries carry them
    void dosNow (std::uint32_t& time, std::uint32_t& date)
    {
        const auto t = std::chrono::system_clock::to_time_t (std::chrono::system_clock::now());
        std::tm tm {};
#if defined (_WIN32)
        localtime_s (&tm, &t);
#else
        localtime_r (&t, &tm);
#endif
        time = (std::uint32_t) ((tm.tm_hour << 11) | (tm.tm_min << 5) | (tm.tm_sec / 2));
        date = (std::uint32_t) ((std::max (0, tm.tm_year - 80) << 9) | ((tm.tm_mon + 1) << 5) | tm.tm_mday);
    }

    bool deflateRaw (const std::vector<std::uint8_t>& in, std::vector<std::uint8_t>& out)
    {
        z_stream z {};
        if (deflateInit2 (&z, 6, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
            return false;
        out.resize (deflateBound (&z, (uLong) in.size()) + 16);
        z.next_in = const_cast<Bytef*> (in.data());
        z.avail_in = (uInt) in.size();
        z.next_out = out.data();
        z.avail_out = (uInt) out.size();
        const int r = deflate (&z, Z_FINISH);
        out.resize (z.total_out);
        deflateEnd (&z);
        return r == Z_STREAM_END;
    }

    bool inflateRaw (const std::uint8_t* in, size_t packed, size_t size, std::vector<std::uint8_t>& out)
    {
        z_stream z {};
        if (inflateInit2 (&z, -MAX_WBITS) != Z_OK)
            return false;
        out.resize (size);
        z.next_in = const_cast<Bytef*> (in);
        z.avail_in = (uInt) packed;
        z.next_out = out.data();
        z.avail_out = (uInt) out.size();
        const int r = inflate (&z, Z_FINISH);
        const bool ok = (r == Z_STREAM_END || (r == Z_BUF_ERROR && z.avail_out == 0)) && z.total_out == size;
        inflateEnd (&z);
        return ok;
    }
}

bool write (const std::filesystem::path& dest, const std::vector<Entry>& entries)
{
    std::vector<std::uint8_t> out, central;
    std::uint32_t time = 0, date = 0;
    dosNow (time, date);
    for (const auto& e : entries)
    {
        const auto crc = (std::uint32_t) crc32 (crc32 (0L, Z_NULL, 0), e.data.data(), (uInt) e.data.size());
        std::vector<std::uint8_t> packed;
        const bool deflated = e.compress && deflateRaw (e.data, packed) && packed.size() < e.data.size();
        const auto& body = deflated ? packed : e.data;
        const auto offset = (std::uint32_t) out.size();
        const std::uint16_t method = deflated ? 8 : 0;
        const std::uint32_t flags = 1u << 11;   // names in UTF-8

        put32 (out, 0x04034b50); put16 (out, 20); put16 (out, flags); put16 (out, method); put16 (out, time); put16 (out, date);
        put32 (out, crc); put32 (out, (std::uint32_t) body.size()); put32 (out, (std::uint32_t) e.data.size());
        put16 (out, (std::uint32_t) e.name.size()); put16 (out, 0);
        out.insert (out.end(), e.name.begin(), e.name.end());
        out.insert (out.end(), body.begin(), body.end());

        put32 (central, 0x02014b50); put16 (central, 20); put16 (central, 20); put16 (central, flags); put16 (central, method);
        put16 (central, time); put16 (central, date); put32 (central, crc); put32 (central, (std::uint32_t) body.size());
        put32 (central, (std::uint32_t) e.data.size()); put16 (central, (std::uint32_t) e.name.size()); put16 (central, 0);
        put16 (central, 0); put16 (central, 0); put16 (central, 0); put32 (central, 0); put32 (central, offset);
        central.insert (central.end(), e.name.begin(), e.name.end());
    }
    const auto centralAt = (std::uint32_t) out.size();
    out.insert (out.end(), central.begin(), central.end());
    put32 (out, 0x06054b50); put16 (out, 0); put16 (out, 0);
    put16 (out, (std::uint32_t) entries.size()); put16 (out, (std::uint32_t) entries.size());
    put32 (out, (std::uint32_t) central.size()); put32 (out, centralAt); put16 (out, 0);
    return platform::writeBytes (dest, out.data(), out.size());
}

bool Reader::open (const std::filesystem::path& file)
{
    items.clear();
    if (! platform::readBytes (file, bytes) || bytes.size() < 22)
        return false;
    // the end record: its signature, searched from the end (a comment may follow it)
    size_t end = std::string::npos;
    for (size_t at = bytes.size() - 22;; --at)
    {
        if (get32 (bytes, at) == 0x06054b50) { end = at; break; }
        if (at == 0 || bytes.size() - at > 22 + 65535) break;
    }
    if (end == std::string::npos)
        return false;
    const auto count = get16 (bytes, end + 10);
    size_t at = get32 (bytes, end + 16);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        if (get32 (bytes, at) != 0x02014b50)
            return false;
        Item it;
        it.method = (std::uint16_t) get16 (bytes, at + 10);
        it.crc = get32 (bytes, at + 16);
        it.packed = get32 (bytes, at + 20);
        it.size = get32 (bytes, at + 24);
        const auto nameLength = get16 (bytes, at + 28), extra = get16 (bytes, at + 30), comment = get16 (bytes, at + 32);
        it.localHeader = get32 (bytes, at + 42);
        if (at + 46 + nameLength > bytes.size())
            return false;
        it.name.assign ((const char*) bytes.data() + at + 46, nameLength);
        items.push_back (std::move (it));
        at += 46 + nameLength + extra + comment;
    }
    return true;
}

std::vector<std::string> Reader::names() const
{
    std::vector<std::string> out;
    for (const auto& it : items)
        out.push_back (it.name);
    return out;
}

std::optional<std::vector<std::uint8_t>> Reader::read (const std::string& name) const
{
    for (const auto& it : items)
    {
        if (it.name != name)
            continue;
        const size_t h = it.localHeader;
        if (get32 (bytes, h) != 0x04034b50)
            return std::nullopt;
        const size_t dataAt = h + 30 + get16 (bytes, h + 26) + get16 (bytes, h + 28);
        if (dataAt + it.packed > bytes.size())
            return std::nullopt;
        std::vector<std::uint8_t> out;
        if (it.method == 0)
            out.assign (bytes.begin() + (std::ptrdiff_t) dataAt, bytes.begin() + (std::ptrdiff_t) (dataAt + it.packed));
        else if (it.method != 8 || ! inflateRaw (bytes.data() + dataAt, it.packed, it.size, out))
            return std::nullopt;
        if ((std::uint32_t) crc32 (crc32 (0L, Z_NULL, 0), out.data(), (uInt) out.size()) != it.crc)
            return std::nullopt;
        return out;
    }
    return std::nullopt;
}
} // namespace jung::zip
