// A minimal JSON reader and writer: what the model APIs send and expect. Nothing here knows what a request or a
// dialogue is.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace json {

struct Value {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Value> items;                           // Array
    std::vector<std::pair<std::string, Value>> fields;  // Object, in document order

    // A missing key or index gives a null value, so lookups chain: j["a"]["b"][0].
    const Value& operator[](const char* key) const;
    const Value& operator[](size_t i) const;
    const Value& operator[](int i) const { return (*this)[i < 0 ? SIZE_MAX : static_cast<size_t>(i)]; }  // j[0]
    bool isString() const { return type == String; }
    const std::string& str() const { return s; }  // "" unless a string
    double num(double otherwise = 0) const { return type == Number ? n : otherwise; }
};

// Parses a whole JSON text. On failure returns false and says why in err (with the byte offset).
bool parse(const std::string& text, Value& out, std::string& err);

// A JSON string literal, quotes included, for s (UTF-8).
std::string quote(const std::string& s);

}  // namespace json
