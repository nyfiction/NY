// Zip archives for Jung's bundles (.jung, 0.77.0), plain C++ on the system's zlib (1.0.1). Writing: each entry stored
// as it is or compressed (deflate); reading: stored and deflated entries, by name. Enough for bundles, not a general
// zip library (no zip64, no encryption, no multi-disk archives).
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace jung::zip
{
struct Entry
{
    std::string name;                  // the path inside the archive ("samples/Bass/My Bass.wav")
    std::vector<std::uint8_t> data;    // its bytes
    bool compress = false;             // deflate it (text); else stored (audio gains little)
};

// Writes the archive (through a temporary file beside `dest`, then renamed). False on a write error.
bool write (const std::filesystem::path& dest, const std::vector<Entry>& entries);

// An archive read into memory: the names of its entries, and each entry's bytes on request.
class Reader
{
public:
    bool open (const std::filesystem::path& file);
    std::vector<std::string> names() const;
    // the entry's bytes, or nothing if there is no such entry or it can't be read
    std::optional<std::vector<std::uint8_t>> read (const std::string& name) const;

private:
    struct Item { std::string name; std::uint16_t method = 0; std::uint32_t crc = 0, packed = 0, size = 0, localHeader = 0; };
    std::vector<std::uint8_t> bytes;
    std::vector<Item> items;
};
} // namespace jung::zip
