// The saved song's container, in plain C++ (1.0.2, the makeasound plan's step 2).
//
// Jung songs since M8 are an XML document wrapped for the host: the 4 bytes "VC2!", the text's length (u32, little
// endian), the text on one line after an XML header, and a terminating zero. Inside, numbers, the packed Groove copy
// and the stored variations are written in the forms Jung has always used:
//   numberText    a real number as Jung writes it (as many decimals as the magnitude needs, trailing zeros dropped)
//   packedText    "<byte count>.<6-bit groups>", Jung's own text form for binary data (not standard base64)
//   zlib          the variations and the Groove copy are zlib-compressed before packing
// Reading is forgiving (any well-formed XML, entities, comments); writing gives the same bytes every time.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace jung::xml
{
struct Element
{
    std::string tag;
    std::vector<std::pair<std::string, std::string>> attributes;   // in the order written
    std::vector<Element> children;

    Element() = default;
    explicit Element (std::string t) : tag (std::move (t)) {}

    bool has (std::string_view name) const;
    const std::string* find (std::string_view name) const;
    std::string get (std::string_view name, std::string_view fallback = {}) const;
    int getInt (std::string_view name, int fallback) const;          // the leading whole number of the text
    int64_t getInt64 (std::string_view name, int64_t fallback) const;
    bool getBool (std::string_view name, bool fallback) const;       // a non-zero number or "true"

    // Sets (in place if present, else appended, keeping the order).
    void set (std::string_view name, std::string value);
    void set (std::string_view name, const char* value) { set (name, std::string (value)); }
    void set (std::string_view name, int value) { set (name, std::to_string (value)); }
    void set (std::string_view name, bool value) { set (name, std::string (value ? "1" : "0")); }
    void setNumber (std::string_view name, double value);

    const Element* child (std::string_view tagName) const;
    Element* child (std::string_view tagName);
    Element& add (Element e) { children.push_back (std::move (e)); return children.back(); }
    void removeChildren (std::string_view tagName);
};

// One line with the XML header, as the songs hold it.
std::string write (const Element& root);
// nullopt if the text isn't well-formed XML with one root element.
std::optional<Element> parse (std::string_view text);

// The host's blob: "VC2!", length, text, zero.
std::vector<uint8_t> toBinary (const Element& root);
std::optional<Element> fromBinary (const void* data, size_t size);

// A real number as Jung writes it (see the top).
std::string numberText (double value);
// The leading whole number of a text (spaces, a sign and digits; anything after is ignored), as songs are read.
int64_t leadingInt (std::string_view text);

// Jung's text form for binary data, and back (nullopt if there is no "<count>." prefix).
std::string packedText (const std::vector<uint8_t>& bytes);
std::optional<std::vector<uint8_t>> unpackedBytes (std::string_view text);

// zlib streams. inflate stops after maxBytes (never trust a song); nullopt if the data is broken.
std::vector<uint8_t> deflate (const void* data, size_t size, int level);
std::optional<std::vector<uint8_t>> inflate (const void* data, size_t size, size_t maxBytes);
} // namespace jung::xml
