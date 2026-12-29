#include "muse_voice/json.hpp"
#include <cctype>
#include <cstdlib>

namespace muse_voice {

const Json& Json::operator[](const std::string& key) const {
    static const Json kNull;
    if (type != Type::Object) return kNull;
    auto it = object.find(key);
    return it == object.end() ? kNull : it->second;
}
const Json& Json::operator[](size_t index) const {
    static const Json kNull;
    if (type != Type::Array || index >= array.size()) return kNull;
    return array[index];
}

namespace {
struct Parser {
    const char* p;
    const char* end;
    int depth = 0;

    void ws() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' ||
                           *p == '\r'))
            ++p;
    }
    bool consume(char c) {
        ws();
        if (p < end && *p == c) { ++p; return true; }
        return false;
    }
    bool literal(const char* lit) {
        ws();
        size_t n = std::char_traits<char>::length(lit);
        if ((size_t)(end - p) >= n &&
            std::char_traits<char>::compare(p, lit, n) == 0) {
            p += n;
            return true;
        }
        return false;
    }
    static void appendUtf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out += (char)cp;
        } else if (cp < 0x800) {
            out += (char)(0xC0 | (cp >> 6));
            out += (char)(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += (char)(0xE0 | (cp >> 12));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        } else {
            out += (char)(0xF0 | (cp >> 18));
            out += (char)(0x80 | ((cp >> 12) & 0x3F));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        }
    }
    bool hex4(unsigned& cp) {
        if (end - p < 4) return false;
        cp = 0;
        for (int i = 0; i < 4; ++i) {
            char c = *p++;
            cp <<= 4;
            if (c >= '0' && c <= '9') cp |= (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f') cp |= (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') cp |= (unsigned)(c - 'A' + 10);
            else return false;
        }
        return true;
    }
    bool string(std::string& out) {
        ws();
        if (p >= end || *p != '"') return false;
        ++p;
        out.clear();
        while (p < end && *p != '"') {
            unsigned char c = (unsigned char)*p++;
            if (c == '\\') {
                if (p >= end) return false;
                char e = *p++;
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        unsigned cp;
                        if (!hex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF && end - p >= 6 &&
                            p[0] == '\\' && p[1] == 'u') {
                            const char* save = p;
                            p += 2;
                            unsigned lo;
                            if (hex4(lo) && lo >= 0xDC00 && lo <= 0xDFFF)
                                cp = 0x10000 + ((cp - 0xD800) << 10) +
                                     (lo - 0xDC00);
                            else
                                p = save;
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: return false;
                }
            } else if (c < 0x20) {
                return false;
            } else {
                out += (char)c;
            }
        }
        if (p >= end) return false;
        ++p;  // closing quote
        return true;
    }
    bool value(Json& out) {
        if (++depth > 100) return false;
        ws();
        bool ok = false;
        if (p >= end) {
            ok = false;
        } else if (*p == '{') {
            ++p;
            out.type = Json::Type::Object;
            ok = true;
            if (!consume('}')) {
                while (ok) {
                    std::string key;
                    ok = string(key) && consume(':');
                    if (ok) ok = value(out.object[key]);
                    if (ok && consume(',')) continue;
                    if (ok) ok = consume('}');
                    break;
                }
            }
        } else if (*p == '[') {
            ++p;
            out.type = Json::Type::Array;
            ok = true;
            if (!consume(']')) {
                while (ok) {
                    out.array.emplace_back();
                    ok = value(out.array.back());
                    if (ok && consume(',')) continue;
                    if (ok) ok = consume(']');
                    break;
                }
            }
        } else if (*p == '"') {
            out.type = Json::Type::String;
            ok = string(out.str);
        } else if (literal("true")) {
            out.type = Json::Type::Bool; out.boolean = true; ok = true;
        } else if (literal("false")) {
            out.type = Json::Type::Bool; out.boolean = false; ok = true;
        } else if (literal("null")) {
            out.type = Json::Type::Null; ok = true;
        } else {
            char* numEnd = nullptr;
            out.number = std::strtod(p, &numEnd);
            ok = numEnd != p;
            if (ok) { out.type = Json::Type::Number; p = numEnd; }
        }
        --depth;
        return ok;
    }
};
}  // namespace

bool parseJson(const std::string& text, Json& out) {
    Parser parser{text.data(), text.data() + text.size(), 0};
    out = Json{};
    if (!parser.value(out)) return false;
    parser.ws();
    return parser.p == parser.end;
}

std::string jsonEscape(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += (char)c;
                }
        }
    }
    return out + "\"";
}

}  // namespace muse_voice
