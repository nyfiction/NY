#include "Json.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace json
{
namespace
{
const Value& nothing()
{
    static const Value none;
    return none;
}

void appendUtf8 (std::string& out, unsigned cp)
{
    if (cp < 0x80) out += (char) cp;
    else if (cp < 0x800) { out += (char) (0xc0 | (cp >> 6)); out += (char) (0x80 | (cp & 0x3f)); }
    else if (cp < 0x10000) { out += (char) (0xe0 | (cp >> 12)); out += (char) (0x80 | ((cp >> 6) & 0x3f)); out += (char) (0x80 | (cp & 0x3f)); }
    else { out += (char) (0xf0 | (cp >> 18)); out += (char) (0x80 | ((cp >> 12) & 0x3f)); out += (char) (0x80 | ((cp >> 6) & 0x3f)); out += (char) (0x80 | (cp & 0x3f)); }
}

void quote (std::string& out, const std::string& s)
{
    out += '"';
    for (const char ch : s)
    {
        const auto c = (unsigned char) ch;
        switch (c)
        {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) { char b[8]; std::snprintf (b, sizeof (b), "\\u%04x", c); out += b; }
                else out += ch;
        }
    }
    out += '"';
}

std::string numberText (double v)
{
    if (! std::isfinite (v)) return "null";   // (JSON has no infinity: the page reads null as "none")
    if (v == std::floor (v) && std::abs (v) < 9.0e15) { char b[32]; std::snprintf (b, sizeof (b), "%.0f", v); return b; }
    char b[40];
    for (int digits = 6; digits <= 17; ++digits)   // the fewest digits that read back exactly
    {
        std::snprintf (b, sizeof (b), "%.*g", digits, v);
        if (std::strtod (b, nullptr) == v) break;
    }
    return b;
}
} // namespace

double Value::toNumber (double fallback) const
{
    if (kind == Kind::number) return number;
    if (kind == Kind::boolean) return flag ? 1.0 : 0.0;
    if (kind == Kind::text && ! str.empty())
    {
        char* end = nullptr;
        const double v = std::strtod (str.c_str(), &end);
        if (end != str.c_str()) return v;
    }
    return fallback;
}

bool Value::toFlag (bool fallback) const
{
    if (kind == Kind::boolean) return flag;
    if (kind == Kind::number) return number != 0.0;
    if (kind == Kind::text) return str == "true" || str == "1";
    return fallback;
}

std::string Value::toText() const
{
    switch (kind)
    {
        case Kind::text: return str;
        case Kind::number: return numberText (number);
        case Kind::boolean: return flag ? "true" : "false";
        default: return {};
    }
}

const Value& Value::operator[] (std::string_view key) const
{
    if (kind == Kind::record)
        for (const auto& [k, v] : members)
            if (k == key) return v;
    return nothing();
}

bool Value::has (std::string_view key) const
{
    if (kind == Kind::record)
        for (const auto& m : members)
            if (m.first == key) return true;
    return false;
}

Value& Value::set (std::string_view key, Value v)
{
    if (kind != Kind::record) { *this = makeRecord(); }
    for (auto& [k, existing] : members)
        if (k == key) { existing = std::move (v); return existing; }
    members.emplace_back (std::string (key), std::move (v));
    return members.back().second;
}

void Value::append (Value v)
{
    if (kind != Kind::list) *this = makeList();
    items.push_back (std::move (v));
}

const Value& Value::at (size_t i) const { return isList() && i < items.size() ? items[i] : nothing(); }

void Value::writeTo (std::string& out) const
{
    switch (kind)
    {
        case Kind::null: out += "null"; break;
        case Kind::boolean: out += flag ? "true" : "false"; break;
        case Kind::number: out += numberText (number); break;
        case Kind::text: quote (out, str); break;
        case Kind::list:
            out += '[';
            for (size_t i = 0; i < items.size(); ++i) { if (i > 0) out += ", "; items[i].writeTo (out); }
            out += ']';
            break;
        case Kind::record:
            out += '{';
            for (size_t i = 0; i < members.size(); ++i)
            {
                if (i > 0) out += ", ";
                quote (out, members[i].first);
                out += ": ";
                members[i].second.writeTo (out);
            }
            out += '}';
            break;
    }
}

std::string Value::write() const
{
    std::string out;
    writeTo (out);
    return out;
}

// A recursive-descent reader over the JSON grammar (RFC 8259)
struct Reader
{
    std::string_view s;
    size_t at = 0;
    bool ok = true;

    void space() { while (at < s.size() && (s[at] == ' ' || s[at] == '\t' || s[at] == '\n' || s[at] == '\r')) ++at; }
    bool take (char c) { space(); if (at < s.size() && s[at] == c) { ++at; return true; } return false; }
    bool word (std::string_view w) { if (s.substr (at, w.size()) == w) { at += w.size(); return true; } return false; }

    std::string text()
    {
        std::string out;
        ++at;   // the opening quote
        while (at < s.size() && s[at] != '"')
        {
            char c = s[at++];
            if (c != '\\') { out += c; continue; }
            if (at >= s.size()) { ok = false; break; }
            c = s[at++];
            switch (c)
            {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u':
                {
                    auto hex = [this] () -> unsigned
                    {
                        if (at + 4 > s.size()) { ok = false; return 0; }
                        const unsigned v = (unsigned) std::strtoul (std::string (s.substr (at, 4)).c_str(), nullptr, 16);
                        at += 4;
                        return v;
                    };
                    unsigned cp = hex();
                    if (cp >= 0xd800 && cp < 0xdc00 && s.substr (at, 2) == "\\u")   // a surrogate pair
                    {
                        at += 2;
                        const unsigned low = hex();
                        cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
                    }
                    appendUtf8 (out, cp);
                    break;
                }
                default: out += c; break;   // \" \\ \/
            }
        }
        if (at >= s.size()) ok = false;
        else ++at;   // the closing quote
        return out;
    }

    Value value (int depth = 0)
    {
        space();
        if (at >= s.size() || depth > 200) { ok = false; return {}; }
        const char c = s[at];
        if (c == '{')
        {
            ++at;
            auto v = Value::makeRecord();
            if (take ('}')) return v;
            do
            {
                space();
                if (at >= s.size() || s[at] != '"') { ok = false; return {}; }
                auto key = text();
                if (! take (':')) { ok = false; return {}; }
                v.set (key, value (depth + 1));
            } while (ok && take (','));
            if (! take ('}')) ok = false;
            return v;
        }
        if (c == '[')
        {
            ++at;
            auto v = Value::makeList();
            if (take (']')) return v;
            do v.append (value (depth + 1)); while (ok && take (','));
            if (! take (']')) ok = false;
            return v;
        }
        if (c == '"') return Value (text());
        if (word ("true")) return Value (true);
        if (word ("false")) return Value (false);
        if (word ("null")) return {};
        char* end = nullptr;
        const std::string rest (s.substr (at, 64));
        const double d = std::strtod (rest.c_str(), &end);
        if (end == rest.c_str()) { ok = false; return {}; }
        at += (size_t) (end - rest.c_str());
        return Value (d);
    }
};

Value Value::read (std::string_view text)
{
    Reader r { text };
    auto v = r.value();
    r.space();
    return r.ok && r.at == text.size() ? v : Value();
}
} // namespace json
