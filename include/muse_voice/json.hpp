#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace muse_voice {

// Minimal JSON value + parser, just enough for Chrome DevTools
// Protocol messages (a8 browser adapter). No external dependency so
// the core stays buildable with MinGW / on SteamOS unchanged.
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string str;
    std::vector<Json> array;
    std::map<std::string, Json> object;

    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
    bool isString() const { return type == Type::String; }
    // Member access: returns a shared Null for missing keys / wrong type.
    const Json& operator[](const std::string& key) const;
    const Json& operator[](size_t index) const;
    std::string asString(const std::string& fallback = "") const {
        return type == Type::String ? str : fallback;
    }
    bool asBool(bool fallback = false) const {
        return type == Type::Bool ? boolean : fallback;
    }
    double asNumber(double fallback = 0) const {
        return type == Type::Number ? number : fallback;
    }
};

// Parses UTF-8 JSON. Returns false on malformed input.
bool parseJson(const std::string& text, Json& out);
// JSON string literal (with quotes) for embedding into a message.
std::string jsonEscape(const std::string& s);

}  // namespace muse_voice
