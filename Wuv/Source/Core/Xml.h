#pragma once
// A small XML reader and writer for Wuv's own files (Presets.xml; 0.43.0, no JUCE). It handles what those files use:
// elements, attributes, nesting, empty elements, the <?xml ...?> declaration, comments, CDATA and character text
// (kept, but Wuv's files don't use it), and the five named entities plus numeric character references. No DTDs,
// namespaces or processing beyond that - a document using them is read as far as it makes sense, or refused.
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wuv::xml
{
struct Element
{
    std::string tag;
    std::vector<std::pair<std::string, std::string>> attributes;   // in file order
    std::vector<Element> children;
    std::string text;                                              // character data directly inside (trimmed)

    // nullptr when absent
    const std::string* find (std::string_view name) const;
    std::string get (std::string_view name, std::string_view fallback = {}) const;
    double getNumber (std::string_view name, double fallback = 0.0) const;   // a malformed number -> fallback
    bool getFlag (std::string_view name, bool fallback) const;               // "1" / "true" / "0" / "false"
    void set (std::string_view name, std::string_view value);                // replaces an attribute of that name
    void set (std::string_view name, double value);                          // shortest text that reads back exactly
    void setFloat (std::string_view name, float value);                      // the same, for a float ("0.1", not 0.100000001...)
    void setFlag (std::string_view name, bool value) { set (name, value ? "1" : "0"); }
    Element& add (std::string_view childTag);
    std::vector<const Element*> all (std::string_view childTag) const;       // the children with that tag
};

// The root element, or nothing (with the reason in `error` when given) if the text isn't well-formed
std::optional<Element> parse (std::string_view text, std::string* error = nullptr);
// With the XML declaration, two-space indentation, a newline at the end
std::string write (const Element& root);
} // namespace wuv::xml
