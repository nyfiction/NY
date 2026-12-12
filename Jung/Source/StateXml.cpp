#include "StateXml.h"
#include <zlib.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace jung::xml
{
//==============================================================================
// Element

const std::string* Element::find (std::string_view name) const
{
    for (const auto& [n, v] : attributes)
        if (n == name)
            return &v;
    return nullptr;
}

bool Element::has (std::string_view name) const { return find (name) != nullptr; }

std::string Element::get (std::string_view name, std::string_view fallback) const
{
    const auto* v = find (name);
    return v != nullptr ? *v : std::string (fallback);
}

int64_t leadingInt (std::string_view s)
{
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'))
        ++i;
    const bool negative = i < s.size() && s[i] == '-';
    if (negative)
        ++i;
    uint64_t v = 0;
    for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i)
        v = v * 10 + (uint64_t) (s[i] - '0');
    return negative ? -(int64_t) v : (int64_t) v;
}

int Element::getInt (std::string_view name, int fallback) const
{
    const auto* v = find (name);
    return v != nullptr ? (int) (uint32_t) (uint64_t) leadingInt (*v) : fallback;
}

int64_t Element::getInt64 (std::string_view name, int64_t fallback) const
{
    const auto* v = find (name);
    return v != nullptr ? leadingInt (*v) : fallback;
}

bool Element::getBool (std::string_view name, bool fallback) const
{
    const auto* v = find (name);
    if (v == nullptr)
        return fallback;
    if ((int) (uint32_t) (uint64_t) leadingInt (*v) != 0)
        return true;
    auto t = std::string_view (*v);
    while (! t.empty() && (unsigned char) t.front() <= ' ') t.remove_prefix (1);
    while (! t.empty() && (unsigned char) t.back() <= ' ') t.remove_suffix (1);
    if (t.size() != 4)
        return false;
    for (size_t i = 0; i < 4; ++i)
        if (std::tolower ((unsigned char) t[i]) != "true"[i])
            return false;
    return true;
}

void Element::set (std::string_view name, std::string value)
{
    for (auto& [n, v] : attributes)
        if (n == name)
        {
            v = std::move (value);
            return;
        }
    attributes.emplace_back (std::string (name), std::move (value));
}

void Element::setNumber (std::string_view name, double value) { set (name, numberText (value)); }

const Element* Element::child (std::string_view tagName) const
{
    for (const auto& c : children)
        if (c.tag == tagName)
            return &c;
    return nullptr;
}

Element* Element::child (std::string_view tagName)
{
    for (auto& c : children)
        if (c.tag == tagName)
            return &c;
    return nullptr;
}

void Element::removeChildren (std::string_view tagName)
{
    std::erase_if (children, [&] (const Element& c) { return c.tag == tagName; });
}

//==============================================================================
// Writing

namespace
{
    // The characters written as they are; every other one becomes an entity.
    bool plainChar (uint32_t c)
    {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            return true;
        return c != 0 && c < 128 && std::strchr (" .,;:-()_+=?!$#@[]/|*%~{}'\\", (int) c) != nullptr;
    }

    // The next code point of UTF-8 text (a broken sequence: its first byte as it is).
    uint32_t nextCodePoint (std::string_view s, size_t& i)
    {
        const auto b = (unsigned char) s[i++];
        if (b < 0x80)
            return b;
        const int extra = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : b >= 0xc0 ? 1 : 0;
        uint32_t c = b & (0x3f >> extra);
        for (int k = 0; k < extra; ++k)
        {
            if (i >= s.size() || ((unsigned char) s[i] & 0xc0) != 0x80)
                return c;
            c = (c << 6) | ((unsigned char) s[i++] & 0x3f);
        }
        return c;
    }

    void appendEscaped (std::string& out, std::string_view text)
    {
        for (size_t i = 0; i < text.size();)
        {
            const uint32_t c = nextCodePoint (text, i);
            if (plainChar (c))
                out += (char) c;
            else if (c == '&')  out += "&amp;";
            else if (c == '"')  out += "&quot;";
            else if (c == '>')  out += "&gt;";
            else if (c == '<')  out += "&lt;";
            else                out += "&#" + std::to_string (c) + ";";
        }
    }

    void writeElement (std::string& out, const Element& e)
    {
        out += '<';
        out += e.tag;
        for (const auto& [n, v] : e.attributes)
        {
            out += ' ';
            out += n;
            out += "=\"";
            appendEscaped (out, v);
            out += '"';
        }
        if (e.children.empty())
        {
            out += "/>";
            return;
        }
        out += '>';
        for (const auto& c : e.children)
            writeElement (out, c);
        out += "</";
        out += e.tag;
        out += '>';
    }
}

std::string write (const Element& root)
{
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?> ";
    writeElement (out, root);
    return out;
}

std::vector<uint8_t> toBinary (const Element& root)
{
    const auto text = write (root);
    std::vector<uint8_t> out;
    out.reserve (text.size() + 9);
    for (char c : { 'V', 'C', '2', '!' })
        out.push_back ((uint8_t) c);
    const auto n = (uint32_t) text.size();
    for (int k = 0; k < 4; ++k)
        out.push_back ((uint8_t) (n >> (8 * k)));
    out.insert (out.end(), text.begin(), text.end());
    out.push_back (0);
    return out;
}

//==============================================================================
// Reading

namespace
{
    struct Parser
    {
        std::string_view s;
        size_t i = 0;
        bool failed = false;

        bool atEnd() const { return i >= s.size(); }
        void skipSpace() { while (! atEnd() && (unsigned char) s[i] <= ' ') ++i; }
        bool startsWith (std::string_view t) const { return s.substr (i, t.size()) == t; }

        void skipPast (std::string_view t)
        {
            const auto at = s.find (t, i);
            if (at == std::string_view::npos) { failed = true; i = s.size(); }
            else i = at + t.size();
        }

        // Comments, processing instructions and a DOCTYPE before / between elements.
        void skipMisc()
        {
            for (;;)
            {
                skipSpace();
                if (startsWith ("<?"))          skipPast ("?>");
                else if (startsWith ("<!--"))   skipPast ("-->");
                else if (startsWith ("<!DOCTYPE") || startsWith ("<!doctype")) skipPast (">");
                else return;
                if (failed) return;
            }
        }

        static bool nameChar (char c)
        {
            return std::isalnum ((unsigned char) c) || c == '_' || c == '-' || c == '.' || c == ':' || (unsigned char) c >= 0x80;
        }

        std::string name()
        {
            const size_t start = i;
            while (! atEnd() && nameChar (s[i]))
                ++i;
            if (i == start)
                failed = true;
            return std::string (s.substr (start, i - start));
        }

        static void appendUtf8 (std::string& out, uint32_t c)
        {
            if (c < 0x80) out += (char) c;
            else if (c < 0x800) { out += (char) (0xc0 | (c >> 6)); out += (char) (0x80 | (c & 0x3f)); }
            else if (c < 0x10000) { out += (char) (0xe0 | (c >> 12)); out += (char) (0x80 | ((c >> 6) & 0x3f)); out += (char) (0x80 | (c & 0x3f)); }
            else { out += (char) (0xf0 | (c >> 18)); out += (char) (0x80 | ((c >> 12) & 0x3f)); out += (char) (0x80 | ((c >> 6) & 0x3f)); out += (char) (0x80 | (c & 0x3f)); }
        }

        static std::string decode (std::string_view raw)
        {
            std::string out;
            for (size_t k = 0; k < raw.size(); ++k)
            {
                if (raw[k] != '&')
                {
                    out += raw[k];
                    continue;
                }
                const auto semi = raw.find (';', k);
                if (semi == std::string_view::npos || semi - k > 12)
                {
                    out += '&';
                    continue;
                }
                const auto ent = raw.substr (k + 1, semi - k - 1);
                if (ent == "amp") out += '&';
                else if (ent == "lt") out += '<';
                else if (ent == "gt") out += '>';
                else if (ent == "quot") out += '"';
                else if (ent == "apos") out += '\'';
                else if (! ent.empty() && ent[0] == '#')
                {
                    const bool hex = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X');
                    uint32_t c = 0;
                    for (size_t j = hex ? 2 : 1; j < ent.size(); ++j)
                    {
                        const char d = ent[j];
                        const int digit = d >= '0' && d <= '9' ? d - '0'
                                        : hex && d >= 'a' && d <= 'f' ? d - 'a' + 10
                                        : hex && d >= 'A' && d <= 'F' ? d - 'A' + 10 : -1;
                        if (digit < 0) break;
                        c = c * (hex ? 16u : 10u) + (uint32_t) digit;
                    }
                    appendUtf8 (out, c);
                }
                else
                {
                    out += '&';
                    continue;
                }
                k = semi;
            }
            return out;
        }

        bool element (Element& e, int depth)
        {
            if (depth > 64 || ! startsWith ("<"))
                return false;
            ++i;
            e.tag = name();
            if (failed)
                return false;
            for (;;)
            {
                skipSpace();
                if (atEnd()) return false;
                if (startsWith ("/>")) { i += 2; return true; }
                if (s[i] == '>') { ++i; break; }
                auto attr = name();
                skipSpace();
                if (failed || atEnd() || s[i] != '=') return false;
                ++i;
                skipSpace();
                if (atEnd() || (s[i] != '"' && s[i] != '\'')) return false;
                const char quote = s[i++];
                const auto end = s.find (quote, i);
                if (end == std::string_view::npos) return false;
                e.attributes.emplace_back (std::move (attr), decode (s.substr (i, end - i)));
                i = end + 1;
            }
            // children (text between them is not part of Jung's documents: skipped)
            for (;;)
            {
                const auto lt = s.find ('<', i);
                if (lt == std::string_view::npos) return false;
                i = lt;
                if (startsWith ("<!--")) { skipPast ("-->"); if (failed) return false; continue; }
                if (startsWith ("<![CDATA[")) { skipPast ("]]>"); if (failed) return false; continue; }
                if (startsWith ("<?")) { skipPast ("?>"); if (failed) return false; continue; }
                if (startsWith ("</"))
                {
                    i += 2;
                    const auto closing = name();
                    skipSpace();
                    if (failed || closing != e.tag || atEnd() || s[i] != '>') return false;
                    ++i;
                    return true;
                }
                Element c;
                if (! element (c, depth + 1)) return false;
                e.children.push_back (std::move (c));
            }
        }
    };
}

std::optional<Element> parse (std::string_view text)
{
    Parser p { text };
    p.skipMisc();
    Element root;
    if (p.failed || ! p.element (root, 0))
        return std::nullopt;
    return root;
}

std::optional<Element> fromBinary (const void* data, size_t size)
{
    if (data == nullptr || size <= 8)
        return std::nullopt;
    const auto* b = static_cast<const uint8_t*> (data);
    if (std::memcmp (b, "VC2!", 4) != 0)
        return std::nullopt;
    const uint32_t n = (uint32_t) b[4] | ((uint32_t) b[5] << 8) | ((uint32_t) b[6] << 16) | ((uint32_t) b[7] << 24);
    if (n == 0 || (int32_t) n < 0)
        return std::nullopt;
    std::string_view text ((const char*) b + 8, std::min ((size_t) n, size - 8));
    if (const auto zero = text.find ('\0'); zero != std::string_view::npos)
        text = text.substr (0, zero);
    return parse (text);
}

//==============================================================================
// Numbers

namespace
{
    // Drops the zeros a printf left at the end of the fraction (keeping one digit after the point), and the exponent's
    // '+' and leading zeros (the whole exponent when it is zero).
    std::string tidy (const std::string& printed)
    {
        const auto e = printed.find_first_of ("eE");
        std::string mantissa = printed.substr (0, e);
        std::string exponent = e == std::string::npos ? std::string() : printed.substr (e + 1);
        if (const auto dot = mantissa.find ('.'); dot != std::string::npos)
        {
            size_t last = mantissa.size();
            while (last > dot + 2 && mantissa[last - 1] == '0')
                --last;
            mantissa.resize (last);
        }
        if (e == std::string::npos)
            return mantissa;
        std::string sign;
        size_t k = 0;
        if (k < exponent.size() && (exponent[k] == '-' || exponent[k] == '+'))
            sign = exponent[k++] == '-' ? "-" : "";
        while (k < exponent.size() && exponent[k] == '0')
            ++k;
        if (k == exponent.size())
            return mantissa;
        return mantissa + printed[e] + sign + exponent.substr (k);
    }

    std::string printed (const char* format, int places, double v)
    {
        char b[96];
        std::snprintf (b, sizeof (b), format, places, v);
        return b;
    }
}

std::string numberText (double v)
{
    const double a = std::abs (v);
    if (a >= 1.0e6 || a <= 1.0e-5)
        return tidy (printed ("%.*e", 15, v));
    if ((double) (int) v == v)
        return printed ("%.*f", 1, v);
    int places;
    if (a < 1.0)
        places = a >= 1.0e-1 ? 16 : a >= 1.0e-2 ? 17 : a >= 1.0e-3 ? 18 : a >= 1.0e-4 ? 19 : 20;
    else
        places = a < 1.0e1 ? 15 : a < 1.0e2 ? 14 : a < 1.0e3 ? 13 : a < 1.0e4 ? 12 : a < 1.0e5 ? 11 : 10;
    return tidy (printed ("%.*f", places, v));
}

//==============================================================================
// Packed binary text: "<count>." then 6 bits per character, least significant bits first.

namespace
{
    constexpr char packAlphabet[] = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+";
}

std::string packedText (const std::vector<uint8_t>& bytes)
{
    const size_t bits = bytes.size() * 8;
    std::string out = std::to_string (bytes.size()) + ".";
    out.reserve (out.size() + (bits + 5) / 6);
    for (size_t pos = 0; pos < bits; pos += 6)
    {
        int value = 0;
        for (int k = 0; k < 6 && pos + (size_t) k < bits; ++k)
        {
            const size_t bit = pos + (size_t) k;
            if ((bytes[bit >> 3] >> (bit & 7)) & 1)
                value |= 1 << k;
        }
        out += packAlphabet[value];
    }
    return out;
}

std::optional<std::vector<uint8_t>> unpackedBytes (std::string_view text)
{
    const auto dot = text.find ('.');
    if (dot == std::string_view::npos)
        return std::nullopt;
    const int64_t count = leadingInt (text.substr (0, dot));
    if (count < 0 || count > (int64_t) 256 * 1024 * 1024)
        return std::nullopt;
    std::vector<uint8_t> bytes ((size_t) count, 0);
    const size_t bits = bytes.size() * 8;
    size_t pos = 0;
    for (size_t k = dot + 1; k < text.size() && text[k] != '\0'; ++k)
    {
        const char* at = std::strchr (packAlphabet, text[k]);
        if (at == nullptr || text[k] == '\0')
            continue;
        const int value = (int) (at - packAlphabet);
        for (int b = 0; b < 6; ++b)
        {
            const size_t bit = pos * 6 + (size_t) b;
            if (bit >= bits)
                break;
            if ((value >> b) & 1)
                bytes[bit >> 3] = (uint8_t) (bytes[bit >> 3] | (1 << (bit & 7)));
            else
                bytes[bit >> 3] = (uint8_t) (bytes[bit >> 3] & ~(1 << (bit & 7)));
        }
        ++pos;
    }
    return bytes;
}

//==============================================================================
// zlib

std::vector<uint8_t> deflate (const void* data, size_t size, int level)
{
    z_stream z {};
    std::vector<uint8_t> out;
    if (deflateInit2 (&z, level, Z_DEFLATED, MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return out;
    z.next_in = (Bytef*) data;
    z.avail_in = (uInt) size;
    uint8_t buffer[32768];
    int result = Z_OK;
    while (result == Z_OK)
    {
        z.next_out = buffer;
        z.avail_out = sizeof (buffer);
        result = ::deflate (&z, Z_FINISH);
        out.insert (out.end(), buffer, buffer + (sizeof (buffer) - z.avail_out));
    }
    deflateEnd (&z);
    return out;
}

std::optional<std::vector<uint8_t>> inflate (const void* data, size_t size, size_t maxBytes)
{
    z_stream z {};
    std::vector<uint8_t> out;
    if (inflateInit2 (&z, MAX_WBITS) != Z_OK)
        return std::nullopt;
    z.next_in = (Bytef*) data;
    z.avail_in = (uInt) size;
    uint8_t buffer[32768];
    int result = Z_OK;
    while (result == Z_OK && out.size() < maxBytes)
    {
        z.next_out = buffer;
        z.avail_out = sizeof (buffer);
        result = ::inflate (&z, Z_NO_FLUSH);
        const size_t got = sizeof (buffer) - z.avail_out;
        out.insert (out.end(), buffer, buffer + std::min (got, maxBytes - out.size()));
        if (got == 0 && result == Z_OK)
            break;
    }
    inflateEnd (&z);
    return out;   // a broken stream gives what was readable before the damage
}
} // namespace jung::xml
