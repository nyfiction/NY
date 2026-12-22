#pragma once
// The engine's JSON (Wuv web, no JUCE): what the page sends (a job's settings) and what it gets back (results, lists).
// A value is null, true/false, a number, a string, a list or a record (keys kept in the order they were set).
// Numbers are doubles; whole numbers are written without a decimal point.
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace json
{
class Value
{
public:
    enum class Kind { null, boolean, number, text, list, record };

    Value() = default;
    Value (std::nullptr_t) {}
    Value (bool b) : kind (Kind::boolean), flag (b) {}
    Value (double d) : kind (Kind::number), number (d) {}
    Value (float d) : Value ((double) d) {}
    Value (int i) : Value ((double) i) {}
    Value (long long i) : Value ((double) i) {}
    Value (long i) : Value ((double) i) {}
    Value (unsigned i) : Value ((double) i) {}
    Value (unsigned long i) : Value ((double) i) {}
    Value (unsigned long long i) : Value ((double) i) {}
    Value (const char* s) : kind (Kind::text), str (s != nullptr ? s : "") {}
    Value (std::string s) : kind (Kind::text), str (std::move (s)) {}
    Value (std::string_view s) : kind (Kind::text), str (s) {}
    static Value makeList() { Value v; v.kind = Kind::list; return v; }
    static Value makeRecord() { Value v; v.kind = Kind::record; return v; }
    // A list from anything iterable of values convertible to Value
    template <typename Range>
    static Value listOf (const Range& items) { auto v = makeList(); for (const auto& x : items) v.append (Value (x)); return v; }

    Kind type() const { return kind; }
    bool isNull() const { return kind == Kind::null; }
    bool isList() const { return kind == Kind::list; }
    bool isRecord() const { return kind == Kind::record; }

    // Reading, with a fallback when the value isn't of that kind (numbers and true/false convert both ways)
    double toNumber (double fallback = 0) const;
    bool toFlag (bool fallback = false) const;
    std::string toText() const;   // a string as it is; a number or true/false as written; null: ""

    // Records
    const Value& operator[] (std::string_view key) const;   // null when absent (or not a record)
    Value& set (std::string_view key, Value v);              // replaces a key already there
    bool has (std::string_view key) const;
    const std::vector<std::pair<std::string, Value>>& fields() const { return members; }

    // Lists
    void append (Value v);
    size_t size() const { return isList() ? items.size() : isRecord() ? members.size() : 0; }
    const Value& at (size_t i) const;
    const std::vector<Value>& elements() const { return items; }

    std::string write() const;
    static Value read (std::string_view text);   // null for text that isn't JSON

private:
    Kind kind = Kind::null;
    bool flag = false;
    double number = 0;
    std::string str;
    std::vector<Value> items;
    std::vector<std::pair<std::string, Value>> members;
    void writeTo (std::string&) const;
    friend struct Reader;
};
} // namespace json
