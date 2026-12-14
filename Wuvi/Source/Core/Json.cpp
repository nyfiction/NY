#include "Json.h"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace wuvi::json
{
namespace
{
const Value& nullValue() { static const Value n; return n; }
const Array& emptyArray() { static const Array a; return a; }

void writeString (std::string& out, const std::string& s)
{
    out += '"';
    for (unsigned char c : s)
    {
        switch (c)
        {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) { char b[8]; std::snprintf (b, sizeof b, "\\u%04x", c); out += b; }
                else out += (char) c;
        }
    }
    out += '"';
}

void writeValue (std::string& out, const Value& v, bool pretty, int depth)
{
    auto newline = [&] (int d) { if (pretty) { out += '\n'; out.append ((size_t) d * 2, ' '); } };
    switch (v.v.index())
    {
        case 0: out += "null"; break;
        case 1: out += std::get<bool> (v.v) ? "true" : "false"; break;
        case 2:
        {
            const double d = std::get<double> (v.v);
            if (std::isfinite (d) && d == std::floor (d) && std::abs (d) < 1e15) out += std::to_string ((long long) d);
            else
            {
                std::ostringstream s;
                s.imbue (std::locale::classic());
                s.precision (10);
                s << (std::isfinite (d) ? d : 0.0);
                out += s.str();
            }
            break;
        }
        case 3: writeString (out, std::get<std::string> (v.v)); break;
        case 4:
        {
            const auto& a = *std::get<std::shared_ptr<Array>> (v.v);
            out += '[';
            for (size_t i = 0; i < a.size(); ++i)
            {
                if (i) out += ',';
                newline (depth + 1);
                writeValue (out, a[i], pretty, depth + 1);
            }
            if (! a.empty()) newline (depth);
            out += ']';
            break;
        }
        case 5:
        {
            const auto& o = *std::get<std::shared_ptr<Object>> (v.v);
            out += '{';
            bool first = true;
            for (const auto& [k, val] : o)
            {
                if (! first) out += ',';
                first = false;
                newline (depth + 1);
                writeString (out, k);
                out += pretty ? ": " : ":";
                writeValue (out, val, pretty, depth + 1);
            }
            if (! o.empty()) newline (depth);
            out += '}';
            break;
        }
    }
}

struct Parser
{
    const std::string& t;
    size_t i = 0;
    std::string error;

    void skip() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) ++i; }
    bool fail (const std::string& e) { if (error.empty()) error = e + " at " + std::to_string (i); return false; }

    bool parseString (std::string& s)
    {
        if (t[i] != '"') return fail ("expected a string");
        ++i;
        while (i < t.size() && t[i] != '"')
        {
            char c = t[i++];
            if (c == '\\')
            {
                if (i >= t.size()) return fail ("bad escape");
                const char e = t[i++];
                switch (e)
                {
                    case 'n': s += '\n'; break;
                    case 'r': s += '\r'; break;
                    case 't': s += '\t'; break;
                    case 'b': s += '\b'; break;
                    case 'f': s += '\f'; break;
                    case 'u':
                    {
                        if (i + 4 > t.size()) return fail ("bad \\u");
                        unsigned cp = (unsigned) std::stoul (t.substr (i, 4), nullptr, 16);
                        i += 4;
                        if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= t.size() && t[i] == '\\' && t[i + 1] == 'u')
                        {
                            const unsigned lo = (unsigned) std::stoul (t.substr (i + 2, 4), nullptr, 16);
                            i += 6;
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        }
                        if (cp < 0x80) s += (char) cp;
                        else if (cp < 0x800) { s += (char) (0xC0 | (cp >> 6)); s += (char) (0x80 | (cp & 0x3F)); }
                        else if (cp < 0x10000) { s += (char) (0xE0 | (cp >> 12)); s += (char) (0x80 | ((cp >> 6) & 0x3F)); s += (char) (0x80 | (cp & 0x3F)); }
                        else { s += (char) (0xF0 | (cp >> 18)); s += (char) (0x80 | ((cp >> 12) & 0x3F)); s += (char) (0x80 | ((cp >> 6) & 0x3F)); s += (char) (0x80 | (cp & 0x3F)); }
                        break;
                    }
                    default: s += e;
                }
            }
            else s += c;
        }
        if (i >= t.size()) return fail ("unterminated string");
        ++i;
        return true;
    }

    bool parse (Value& out)
    {
        skip();
        if (i >= t.size()) return fail ("unexpected end");
        const char c = t[i];
        if (c == '{')
        {
            ++i;
            Object o;
            skip();
            if (i < t.size() && t[i] == '}') { ++i; out = Value (std::move (o)); return true; }
            for (;;)
            {
                skip();
                std::string key;
                if (i >= t.size() || ! parseString (key)) return fail ("expected a key");
                skip();
                if (i >= t.size() || t[i] != ':') return fail ("expected ':'");
                ++i;
                Value v;
                if (! parse (v)) return false;
                o[key] = std::move (v);
                skip();
                if (i < t.size() && t[i] == ',') { ++i; continue; }
                if (i < t.size() && t[i] == '}') { ++i; break; }
                return fail ("expected ',' or '}'");
            }
            out = Value (std::move (o));
            return true;
        }
        if (c == '[')
        {
            ++i;
            Array a;
            skip();
            if (i < t.size() && t[i] == ']') { ++i; out = Value (std::move (a)); return true; }
            for (;;)
            {
                Value v;
                if (! parse (v)) return false;
                a.push_back (std::move (v));
                skip();
                if (i < t.size() && t[i] == ',') { ++i; continue; }
                if (i < t.size() && t[i] == ']') { ++i; break; }
                return fail ("expected ',' or ']'");
            }
            out = Value (std::move (a));
            return true;
        }
        if (c == '"')
        {
            std::string s;
            if (! parseString (s)) return false;
            out = Value (std::move (s));
            return true;
        }
        if (t.compare (i, 4, "true") == 0) { i += 4; out = Value (true); return true; }
        if (t.compare (i, 5, "false") == 0) { i += 5; out = Value (false); return true; }
        if (t.compare (i, 4, "null") == 0) { i += 4; out = Value(); return true; }
        const size_t start = i;
        while (i < t.size() && (std::isdigit ((unsigned char) t[i]) || t[i] == '-' || t[i] == '+' || t[i] == '.' || t[i] == 'e' || t[i] == 'E')) ++i;
        if (i == start) return fail ("unexpected character");
        std::istringstream s (t.substr (start, i - start));
        s.imbue (std::locale::classic());
        double d = 0;
        s >> d;
        out = Value (d);
        return true;
    }
};
} // namespace

const Value& Value::operator[] (const std::string& key) const
{
    if (! isObject()) return nullValue();
    const auto& o = *std::get<std::shared_ptr<Object>> (v);
    const auto it = o.find (key);
    return it == o.end() ? nullValue() : it->second;
}

const Array& Value::items() const { return isArray() ? *std::get<std::shared_ptr<Array>> (v) : emptyArray(); }
double Value::num (double fallback) const { return v.index() == 2 ? std::get<double> (v) : fallback; }
int Value::integer (int fallback) const { return v.index() == 2 ? (int) std::lround (std::get<double> (v)) : fallback; }
bool Value::flag (bool fallback) const { return v.index() == 1 ? std::get<bool> (v) : fallback; }
std::string Value::str (const std::string& fallback) const { return v.index() == 3 ? std::get<std::string> (v) : fallback; }

std::string write (const Value& v, bool pretty)
{
    std::string out;
    writeValue (out, v, pretty, 0);
    if (pretty) out += '\n';
    return out;
}

bool read (const std::string& text, Value& out, std::string& error)
{
    Parser p { text, 0, {} };
    if (! p.parse (out)) { error = p.error; return false; }
    p.skip();
    if (p.i != text.size()) { error = "extra text at " + std::to_string (p.i); return false; }
    return true;
}
} // namespace wuvi::json
