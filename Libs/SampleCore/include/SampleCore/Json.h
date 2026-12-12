// JSON for SampleCore's files (zone files; the apps' notes, logs and presets), in plain C++ (2.0.0).
//
// A Value is null, a flag (true / false), a whole number, a real number, text, a list or an object. An object keeps
// its members in the order they were set, so a file is written in the order it was built. Reading is forgiving: a
// missing member or one of another kind gives null / 0 / "" / an empty list, never an exception.
//
// toText writes it the way SampleCore's files have always looked: two spaces per level, one member or item per line,
// "[]" for an empty list, a real number with at most `maxDecimals` decimals (always with a decimal point: 1.0), in
// exponent form below 1e-5 or from 1e6 on (1.0e-6, 1.2346e8).

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace samplecore::json
{
class Value
{
public:
    using List = std::vector<Value>;
    using Member = std::pair<std::string, Value>;
    using Members = std::vector<Member>;

    Value() = default;   // null
    Value (std::nullptr_t) {}
    Value (bool b) : data (b) {}
    template <typename Whole>
        requires (std::is_integral_v<Whole> && ! std::is_same_v<Whole, bool>)
    Value (Whole n) : data ((std::int64_t) n) {}
    Value (double d) : data (d) {}
    Value (float f) : data ((double) f) {}
    Value (const char* s) : data (std::string (s != nullptr ? s : "")) {}
    Value (std::string s) : data (std::move (s)) {}
    Value (List items) : data (std::move (items)) {}

    static Value object() { Value v; v.data = Members {}; return v; }
    static Value list() { Value v; v.data = List {}; return v; }

    bool isNull() const { return std::holds_alternative<std::monostate> (data); }
    bool isFlag() const { return std::holds_alternative<bool> (data); }
    bool isWhole() const { return std::holds_alternative<std::int64_t> (data); }
    bool isReal() const { return std::holds_alternative<double> (data); }
    bool isNumber() const { return isWhole() || isReal(); }
    bool isText() const { return std::holds_alternative<std::string> (data); }
    bool isList() const { return std::holds_alternative<List> (data); }
    bool isObject() const { return std::holds_alternative<Members> (data); }

    // reading: another kind gives the default
    std::int64_t whole() const;   // a real number cut toward zero; a flag 0 / 1
    int asInt() const { return (int) whole(); }
    double number() const;
    bool flag() const;            // a number: not 0
    const std::string& text() const;
    const List& items() const;
    const Members& members() const;
    size_t size() const { return isList() ? items().size() : isObject() ? members().size() : 0; }
    const Value& at (size_t index) const;             // a list's item; null past the end
    const Value& get (std::string_view key) const;    // an object's member; null if it has none
    bool has (std::string_view key) const;

    // building
    Value& add (Value item);                          // to a list (a null value becomes one)
    Value& set (std::string key, Value member);       // in an object (a null value becomes one); an existing key keeps its place

private:
    std::variant<std::monostate, bool, std::int64_t, double, std::string, List, Members> data;
};

// The text of `v` (lines end with "\n"; writeText turns them into the files' "\r\n").
std::string toText (const Value& v, int maxDecimals = 4);

// The value in JSON text; nullopt (and `error`, if given) if it isn't JSON. A number with a decimal point or an
// exponent is real, any other number whole.
std::optional<Value> parse (std::string_view text, std::string* error = nullptr);
} // namespace samplecore::json
