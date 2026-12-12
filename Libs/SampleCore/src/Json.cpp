#include <SampleCore/Json.h>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace samplecore::json
{
namespace
{
    const Value& nothing()
    {
        static const Value none;
        return none;
    }
}

std::int64_t Value::whole() const
{
    if (const auto* n = std::get_if<std::int64_t> (&data)) return *n;
    if (const auto* d = std::get_if<double> (&data)) return std::isfinite (*d) ? (std::int64_t) *d : 0;
    if (const auto* b = std::get_if<bool> (&data)) return *b ? 1 : 0;
    return 0;
}

double Value::number() const
{
    if (const auto* d = std::get_if<double> (&data)) return *d;
    if (const auto* n = std::get_if<std::int64_t> (&data)) return (double) *n;
    if (const auto* b = std::get_if<bool> (&data)) return *b ? 1.0 : 0.0;
    return 0.0;
}

bool Value::flag() const
{
    if (const auto* b = std::get_if<bool> (&data)) return *b;
    return isNumber() && number() != 0.0;
}

const std::string& Value::text() const
{
    static const std::string empty;
    const auto* s = std::get_if<std::string> (&data);
    return s != nullptr ? *s : empty;
}

const Value::List& Value::items() const
{
    static const List empty;
    const auto* l = std::get_if<List> (&data);
    return l != nullptr ? *l : empty;
}

const Value::Members& Value::members() const
{
    static const Members empty;
    const auto* m = std::get_if<Members> (&data);
    return m != nullptr ? *m : empty;
}

const Value& Value::at (size_t index) const
{
    const auto& l = items();
    return index < l.size() ? l[index] : nothing();
}

const Value& Value::get (std::string_view key) const
{
    for (const auto& [k, v] : members())
        if (k == key)
            return v;
    return nothing();
}

bool Value::has (std::string_view key) const
{
    for (const auto& m : members())
        if (m.first == key)
            return true;
    return false;
}

Value& Value::add (Value item)
{
    if (! isList())
        data = List {};
    std::get<List> (data).push_back (std::move (item));
    return *this;
}

Value& Value::set (std::string key, Value member)
{
    if (! isObject())
        data = Members {};
    auto& m = std::get<Members> (data);
    for (auto& [k, v] : m)
        if (k == key)
        {
            v = std::move (member);
            return *this;
        }
    m.emplace_back (std::move (key), std::move (member));
    return *this;
}

// ------------------------------------------------------------------------------------------------------- writing
namespace
{
    // At most `decimals` decimals with the zeros at the end dropped, but always one digit after the point
    std::string trimmed (std::string s)
    {
        const auto point = s.find ('.');
        if (point == std::string::npos)
            return s + ".0";
        auto last = s.find_last_not_of ('0');
        if (last == point)
            ++last;
        return s.substr (0, last + 1);
    }

    std::string realText (double d, int decimals)
    {
        if (! std::isfinite (d))
            return "null";
        const double size = std::abs (d);
        char buf[64];
        if (size != 0.0 && (size >= 1.0e6 || size <= 1.0e-5))
        {
            // exponent form: "1.2346e+08" -> "1.2346e8", "1.25e-06" -> "1.25e-6"
            std::snprintf (buf, sizeof (buf), "%.*e", decimals, d);
            const std::string s (buf);
            const auto e = s.find ('e');
            const int exponent = std::atoi (s.c_str() + e + 1);
            return trimmed (s.substr (0, e)) + "e" + std::to_string (exponent);
        }
        std::snprintf (buf, sizeof (buf), "%.*f", decimals, d);
        return trimmed (buf);
    }

    void quoted (const std::string& s, std::string& out)
    {
        out += '"';
        for (const unsigned char c : s)
        {
            switch (c)
            {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                default:
                    if (c < 0x20)
                    {
                        char esc[8];
                        std::snprintf (esc, sizeof (esc), "\\u%04x", (unsigned) c);
                        out += esc;
                    }
                    else
                        out += (char) c;   // (text beyond ASCII stays UTF-8)
            }
        }
        out += '"';
    }

    void write (const Value& v, std::string& out, int indent, int decimals)
    {
        const std::string inside ((size_t) indent + 2, ' '), here ((size_t) indent, ' ');
        if (v.isNull()) out += "null";
        else if (v.isFlag()) out += v.flag() ? "true" : "false";
        else if (v.isWhole()) out += std::to_string (v.whole());
        else if (v.isReal()) out += realText (v.number(), decimals);
        else if (v.isText()) quoted (v.text(), out);
        else if (v.isList())
        {
            if (v.items().empty())
            {
                out += "[]";
                return;
            }
            out += "[\n";
            for (size_t i = 0; i < v.items().size(); ++i)
            {
                out += inside;
                write (v.items()[i], out, indent + 2, decimals);
                out += i + 1 < v.items().size() ? ",\n" : "\n";
            }
            out += here + "]";
        }
        else
        {
            out += "{\n";
            const auto& m = v.members();
            for (size_t i = 0; i < m.size(); ++i)
            {
                out += inside;
                quoted (m[i].first, out);
                out += ": ";
                write (m[i].second, out, indent + 2, decimals);
                out += i + 1 < m.size() ? ",\n" : "\n";
            }
            out += here + "}";
        }
    }
}

std::string toText (const Value& v, int maxDecimals)
{
    std::string out;
    write (v, out, 0, maxDecimals);
    return out;
}

// ------------------------------------------------------------------------------------------------------- reading
namespace
{
    struct Reader
    {
        std::string_view s;
        size_t at = 0;
        std::string problem;

        bool fail (const char* what)
        {
            if (problem.empty())
                problem = std::string (what) + " at character " + std::to_string (at);
            return false;
        }
        void skipSpace()
        {
            while (at < s.size() && (s[at] == ' ' || s[at] == '\n' || s[at] == '\r' || s[at] == '\t'))
                ++at;
        }
        bool literal (std::string_view word)
        {
            if (s.substr (at, word.size()) != word)
                return false;
            at += word.size();
            return true;
        }
        static void appendUtf8 (std::string& out, unsigned code)
        {
            if (code < 0x80) out += (char) code;
            else if (code < 0x800) { out += (char) (0xC0 | (code >> 6)); out += (char) (0x80 | (code & 0x3F)); }
            else if (code < 0x10000) { out += (char) (0xE0 | (code >> 12)); out += (char) (0x80 | ((code >> 6) & 0x3F)); out += (char) (0x80 | (code & 0x3F)); }
            else { out += (char) (0xF0 | (code >> 18)); out += (char) (0x80 | ((code >> 12) & 0x3F)); out += (char) (0x80 | ((code >> 6) & 0x3F)); out += (char) (0x80 | (code & 0x3F)); }
        }
        bool hex4 (unsigned& code)
        {
            if (at + 4 > s.size()) return false;
            code = 0;
            for (int i = 0; i < 4; ++i)
            {
                const char c = s[at++];
                code <<= 4;
                if (c >= '0' && c <= '9') code |= (unsigned) (c - '0');
                else if (c >= 'a' && c <= 'f') code |= (unsigned) (c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') code |= (unsigned) (c - 'A' + 10);
                else return false;
            }
            return true;
        }
        bool string (std::string& out)
        {
            ++at;   // the opening quote
            while (at < s.size())
            {
                const char c = s[at++];
                if (c == '"') return true;
                if (c != '\\') { out += c; continue; }
                if (at >= s.size()) break;
                const char e = s[at++];
                switch (e)
                {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u':
                    {
                        unsigned code = 0;
                        if (! hex4 (code)) return fail ("a bad \\u escape");
                        if (code >= 0xD800 && code < 0xDC00 && s.substr (at, 2) == "\\u")   // a surrogate pair
                        {
                            at += 2;
                            unsigned low = 0;
                            if (! hex4 (low)) return fail ("a bad \\u escape");
                            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        }
                        appendUtf8 (out, code);
                        break;
                    }
                    default: return fail ("an unknown escape");
                }
            }
            return fail ("an unfinished string");
        }
        bool number (Value& out)
        {
            const size_t start = at;
            bool real = false;
            if (at < s.size() && (s[at] == '-' || s[at] == '+')) ++at;
            while (at < s.size())
            {
                const char c = s[at];
                if (c >= '0' && c <= '9') ++at;
                else if (c == '.' || c == 'e' || c == 'E' || ((c == '-' || c == '+') && (s[at - 1] == 'e' || s[at - 1] == 'E'))) { real = true; ++at; }
                else break;
            }
            std::string digits (s.substr (start, at - start));
            if (digits.empty() || digits == "-" || digits == "+") return fail ("a bad number");
            if (digits[0] == '+') digits.erase (0, 1);
            if (! real)
            {
                std::int64_t n = 0;
                const auto r = std::from_chars (digits.data(), digits.data() + digits.size(), n);
                if (r.ec == std::errc() && r.ptr == digits.data() + digits.size())
                {
                    out = Value (n);
                    return true;
                }
            }
            char* end = nullptr;
            const double d = std::strtod (digits.c_str(), &end);
            if (end != digits.c_str() + digits.size()) return fail ("a bad number");
            out = Value (d);
            return true;
        }
        bool value (Value& out, int depth)
        {
            if (depth > 200) return fail ("too deep");
            skipSpace();
            if (at >= s.size()) return fail ("nothing");
            const char c = s[at];
            if (c == '{')
            {
                ++at;
                out = Value::object();
                skipSpace();
                if (at < s.size() && s[at] == '}') { ++at; return true; }
                for (;;)
                {
                    skipSpace();
                    if (at >= s.size() || s[at] != '"') return fail ("a member without a name");
                    std::string key;
                    if (! string (key)) return false;
                    skipSpace();
                    if (at >= s.size() || s[at] != ':') return fail ("a missing ':'");
                    ++at;
                    Value member;
                    if (! value (member, depth + 1)) return false;
                    out.set (std::move (key), std::move (member));
                    skipSpace();
                    if (at < s.size() && s[at] == ',') { ++at; continue; }
                    if (at < s.size() && s[at] == '}') { ++at; return true; }
                    return fail ("a missing ',' or '}'");
                }
            }
            if (c == '[')
            {
                ++at;
                out = Value::list();
                skipSpace();
                if (at < s.size() && s[at] == ']') { ++at; return true; }
                for (;;)
                {
                    Value item;
                    if (! value (item, depth + 1)) return false;
                    out.add (std::move (item));
                    skipSpace();
                    if (at < s.size() && s[at] == ',') { ++at; continue; }
                    if (at < s.size() && s[at] == ']') { ++at; return true; }
                    return fail ("a missing ',' or ']'");
                }
            }
            if (c == '"')
            {
                std::string text;
                if (! string (text)) return false;
                out = Value (std::move (text));
                return true;
            }
            if (literal ("true")) { out = Value (true); return true; }
            if (literal ("false")) { out = Value (false); return true; }
            if (literal ("null")) { out = Value(); return true; }
            return number (out);
        }
    };
}

std::optional<Value> parse (std::string_view text, std::string* error)
{
    Reader r { text };
    if (text.substr (0, 3) == "\xEF\xBB\xBF")   // a UTF-8 byte-order mark
        r.at = 3;
    Value v;
    if (! r.value (v, 0))
    {
        if (error != nullptr) *error = r.problem;
        return std::nullopt;
    }
    r.skipSpace();
    if (r.at < text.size())
    {
        if (error != nullptr) *error = "more after the end at character " + std::to_string (r.at);
        return std::nullopt;
    }
    return v;
}
} // namespace samplecore::json
