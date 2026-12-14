#pragma once
// A small JSON value, reader and writer: the project file (.wuvi) and the settings. No library needed.
#include <map>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace wuvi::json
{
struct Value;
using Array = std::vector<Value>;
using Object = std::map<std::string, Value>;

struct Value
{
    std::variant<std::nullptr_t, bool, double, std::string, std::shared_ptr<Array>, std::shared_ptr<Object>> v = nullptr;

    Value() = default;
    Value (std::nullptr_t) {}
    Value (bool b) : v (b) {}
    Value (int n) : v ((double) n) {}
    Value (double n) : v (n) {}
    Value (const char* s) : v (std::string (s)) {}
    Value (std::string s) : v (std::move (s)) {}
    Value (Array a) : v (std::make_shared<Array> (std::move (a))) {}
    Value (Object o) : v (std::make_shared<Object> (std::move (o))) {}

    bool isNull() const { return v.index() == 0; }
    bool isObject() const { return v.index() == 5; }
    bool isArray() const { return v.index() == 4; }

    // Lookups that never throw: a missing key / wrong type gives the fallback
    const Value& operator[] (const std::string& key) const;
    const Array& items() const;
    double num (double fallback = 0) const;
    int integer (int fallback = 0) const;
    bool flag (bool fallback = false) const;
    std::string str (const std::string& fallback = {}) const;
};

std::string write (const Value&, bool pretty = true);
// Parses JSON text; false and `error` on a mistake
bool read (const std::string& text, Value& out, std::string& error);
} // namespace wuvi::json
