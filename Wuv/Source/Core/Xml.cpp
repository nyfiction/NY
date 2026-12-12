// The XML reader and writer (0.43.0): see Xml.h. A recursive-descent reader over the text, following the XML 1.0
// grammar for the parts it supports.
#include "Xml.h"
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

namespace wuv::xml
{
namespace
{
bool isSpace (char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
bool isNameChar (char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'
        || c == ':' || (unsigned char) c >= 0x80;
}

void appendUtf8 (std::string& out, unsigned long cp)
{
    if (cp < 0x80) out += (char) cp;
    else if (cp < 0x800) { out += (char) (0xc0 | (cp >> 6)); out += (char) (0x80 | (cp & 0x3f)); }
    else if (cp < 0x10000) { out += (char) (0xe0 | (cp >> 12)); out += (char) (0x80 | ((cp >> 6) & 0x3f)); out += (char) (0x80 | (cp & 0x3f)); }
    else { out += (char) (0xf0 | (cp >> 18)); out += (char) (0x80 | ((cp >> 12) & 0x3f)); out += (char) (0x80 | ((cp >> 6) & 0x3f)); out += (char) (0x80 | (cp & 0x3f)); }
}

struct Reader
{
    std::string_view s;
    std::size_t at = 0;
    std::string problem;

    bool fail (const std::string& why) { if (problem.empty()) problem = why + " (at character " + std::to_string (at) + ")"; return false; }
    bool starts (std::string_view w) const { return s.substr (at, w.size()) == w; }
    void skipSpace() { while (at < s.size() && isSpace (s[at])) ++at; }
    bool skipPast (std::string_view end)
    {
        const auto e = s.find (end, at);
        if (e == std::string_view::npos) return fail ("unfinished " + std::string (end));
        at = e + end.size();
        return true;
    }
    // Comments, processing instructions (<?xml ...?>) and a DOCTYPE line between elements
    bool skipMisc()
    {
        for (;;)
        {
            skipSpace();
            if (starts ("<!--")) { if (! skipPast ("-->")) return false; }
            else if (starts ("<?")) { if (! skipPast ("?>")) return false; }
            else if (starts ("<!DOCTYPE")) { if (! skipPast (">")) return false; }
            else return true;
        }
    }
    std::string name()
    {
        const auto from = at;
        while (at < s.size() && isNameChar (s[at])) ++at;
        return std::string (s.substr (from, at - from));
    }
    // Text with entities replaced, up to (not including) `stop`
    bool decode (char stop, std::string& out)
    {
        while (at < s.size() && s[at] != stop && ! (stop == '<' && s[at] == '<'))
        {
            if (s[at] != '&') { out += s[at++]; continue; }
            const auto semi = s.find (';', at);
            if (semi == std::string_view::npos || semi - at > 12) return fail ("a bad '&'");
            const auto ent = s.substr (at + 1, semi - at - 1);
            if (ent == "amp") out += '&';
            else if (ent == "lt") out += '<';
            else if (ent == "gt") out += '>';
            else if (ent == "quot") out += '"';
            else if (ent == "apos") out += '\'';
            else if (ent.size() > 1 && ent[0] == '#')
            {
                const bool hex = ent[1] == 'x' || ent[1] == 'X';
                const std::string digits (ent.substr (hex ? 2 : 1));
                char* end = nullptr;
                const unsigned long cp = std::strtoul (digits.c_str(), &end, hex ? 16 : 10);
                if (digits.empty() || *end != 0 || cp == 0 || cp > 0x10ffff) return fail ("a bad character reference");
                appendUtf8 (out, cp);
            }
            else return fail ("an unknown entity &" + std::string (ent) + ";");
            at = semi + 1;
        }
        return true;
    }
    bool element (Element& e)
    {
        if (! starts ("<")) return fail ("expected an element");
        ++at;
        e.tag = name();
        if (e.tag.empty()) return fail ("an element without a name");
        for (;;)
        {
            skipSpace();
            if (starts ("/>")) { at += 2; return true; }
            if (starts (">")) { ++at; break; }
            auto key = name();
            if (key.empty()) return fail ("a bad attribute in <" + e.tag + ">");
            skipSpace();
            if (! starts ("=")) return fail ("expected '=' after " + key);
            ++at;
            skipSpace();
            if (at >= s.size() || (s[at] != '"' && s[at] != '\'')) return fail ("expected a quoted value for " + key);
            const char quote = s[at++];
            std::string value;
            if (! decode (quote, value)) return false;
            if (at >= s.size()) return fail ("an unfinished value for " + key);
            ++at;
            e.attributes.emplace_back (std::move (key), std::move (value));
        }
        // content: children, text, comments, CDATA, then the end tag
        for (;;)
        {
            if (at >= s.size()) return fail ("<" + e.tag + "> is never closed");
            if (starts ("</"))
            {
                at += 2;
                if (name() != e.tag) return fail ("the end tag doesn't match <" + e.tag + ">");
                skipSpace();
                if (! starts (">")) return fail ("a bad end tag");
                ++at;
                const auto a = e.text.find_first_not_of (" \t\r\n"), b = e.text.find_last_not_of (" \t\r\n");
                e.text = a == std::string::npos ? std::string() : e.text.substr (a, b - a + 1);
                return true;
            }
            if (starts ("<!--")) { if (! skipPast ("-->")) return false; continue; }
            if (starts ("<![CDATA["))
            {
                const auto from = at + 9, end = s.find ("]]>", from);
                if (end == std::string_view::npos) return fail ("unfinished CDATA");
                e.text += s.substr (from, end - from);
                at = end + 3;
                continue;
            }
            if (starts ("<?")) { if (! skipPast ("?>")) return false; continue; }
            if (starts ("<"))
            {
                e.children.emplace_back();
                if (! element (e.children.back())) return false;
                continue;
            }
            if (! decode ('<', e.text)) return false;
        }
    }
};

void escape (std::string& out, std::string_view v)
{
    for (const char c : v)
        switch (c)
        {
            case '&':  out += "&amp;"; break;
            case '<':  out += "&lt;"; break;
            case '>':  out += "&gt;"; break;
            case '"':  out += "&quot;"; break;
            case '\n': out += "&#10;"; break;
            case '\r': out += "&#13;"; break;
            case '\t': out += "&#9;"; break;
            default:   out += c;
        }
}

void writeElement (std::string& out, const Element& e, int depth)
{
    out.append ((std::size_t) depth * 2, ' ');
    out += '<';
    out += e.tag;
    for (const auto& [k, v] : e.attributes)
    {
        out += ' '; out += k; out += "=\"";
        escape (out, v);
        out += '"';
    }
    if (e.children.empty() && e.text.empty()) { out += "/>\n"; return; }
    out += '>';
    if (e.children.empty()) { escape (out, e.text); out += "</" + e.tag + ">\n"; return; }
    out += '\n';
    if (! e.text.empty()) { out.append ((std::size_t) depth * 2 + 2, ' '); escape (out, e.text); out += '\n'; }
    for (const auto& c : e.children) writeElement (out, c, depth + 1);
    out.append ((std::size_t) depth * 2, ' ');
    out += "</" + e.tag + ">\n";
}

// The fewest digits that read back as exactly the same value (C locale, whatever the user's settings)
template <typename T>
std::string shortest (T v)
{
    if (! std::isfinite (v)) return "0";
    for (int digits = 1; digits <= std::numeric_limits<T>::max_digits10; ++digits)
    {
        std::ostringstream out;
        out.imbue (std::locale::classic());
        out << std::setprecision (digits) << v;
        std::istringstream back (out.str());
        back.imbue (std::locale::classic());
        T x {};
        if ((back >> x) && x == v) return out.str();
    }
    return "0";
}
} // namespace

const std::string* Element::find (std::string_view name) const
{
    for (const auto& [k, v] : attributes)
        if (k == name) return &v;
    return nullptr;
}

std::string Element::get (std::string_view name, std::string_view fallback) const
{
    const auto* v = find (name);
    return v != nullptr ? *v : std::string (fallback);
}

double Element::getNumber (std::string_view name, double fallback) const
{
    const auto* v = find (name);
    if (v == nullptr) return fallback;
    const auto a = v->find_first_not_of (" \t"), b = v->find_last_not_of (" \t");
    if (a == std::string::npos) return fallback;
    std::istringstream in (v->substr (a, b - a + 1));
    in.imbue (std::locale::classic());
    double x = 0;
    if (! (in >> x)) return fallback;
    return x;
}

bool Element::getFlag (std::string_view name, bool fallback) const
{
    const auto* v = find (name);
    if (v == nullptr) return fallback;
    if (*v == "1" || *v == "true") return true;
    if (*v == "0" || *v == "false") return false;
    return fallback;
}

void Element::set (std::string_view name, std::string_view value)
{
    for (auto& [k, v] : attributes)
        if (k == name) { v = value; return; }
    attributes.emplace_back (std::string (name), std::string (value));
}

void Element::set (std::string_view name, double value) { set (name, shortest (value)); }
void Element::setFloat (std::string_view name, float value) { set (name, shortest (value)); }

Element& Element::add (std::string_view childTag)
{
    children.emplace_back();
    children.back().tag = std::string (childTag);
    return children.back();
}

std::vector<const Element*> Element::all (std::string_view childTag) const
{
    std::vector<const Element*> out;
    for (const auto& c : children)
        if (c.tag == childTag) out.push_back (&c);
    return out;
}

std::optional<Element> parse (std::string_view text, std::string* error)
{
    Reader r { text };
    if (r.starts ("\xef\xbb\xbf")) r.at = 3;   // a UTF-8 byte-order mark
    Element root;
    const bool ok = r.skipMisc() && r.element (root) && r.skipMisc();
    if (ok && r.at < text.size()) r.fail ("text after the root element");
    if (! r.problem.empty())
    {
        if (error != nullptr) *error = r.problem;
        return std::nullopt;
    }
    return root;
}

std::string write (const Element& root)
{
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n";
    writeElement (out, root, 0);
    return out;
}
} // namespace wuv::xml
