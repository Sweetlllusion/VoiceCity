// A minimal JSON reader and writer: what the model APIs send and expect. Nothing here knows what a request
// or a dialogue is (llm.h has the transport, provider.h the two wire dialects).
#include "json.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace json {

namespace {
const Value kNull;

struct Parser {
    const std::string& t;
    size_t i = 0;
    std::string err;
    int depth = 0;

    explicit Parser(const std::string& text) : t(text) {}

    bool fail(const char* why) {
        if (err.empty()) err = std::string(why) + " at byte " + std::to_string(i);
        return false;
    }
    void ws() {
        while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\n' || t[i] == '\r')) i++;
    }
    bool lit(const char* w) {
        size_t n = strlen(w);
        if (t.compare(i, n, w) != 0) return fail("unknown word");
        i += n;
        return true;
    }
    static void utf8(std::string& o, uint32_t c) {
        if (c < 0x80) {
            o += static_cast<char>(c);
        } else if (c < 0x800) {
            o += static_cast<char>(0xC0 | (c >> 6));
            o += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            o += static_cast<char>(0xE0 | (c >> 12));
            o += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            o += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            o += static_cast<char>(0xF0 | (c >> 18));
            o += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            o += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            o += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    bool hex4(uint32_t& v) {
        if (i + 4 > t.size()) return fail("short \\u escape");
        v = 0;
        for (int k = 0; k < 4; k++) {
            char c = t[i++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else return fail("bad \\u escape");
        }
        return true;
    }
    bool str(std::string& o) {
        if (i >= t.size() || t[i] != '"') return fail("string expected");
        i++;
        while (i < t.size()) {
            char c = t[i++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return fail("control character in a string");
            if (c != '\\') {
                o += c;
                continue;
            }
            if (i >= t.size()) break;
            char e = t[i++];
            switch (e) {
                case '"': o += '"'; break;
                case '\\': o += '\\'; break;
                case '/': o += '/'; break;
                case 'b': o += '\b'; break;
                case 'f': o += '\f'; break;
                case 'n': o += '\n'; break;
                case 'r': o += '\r'; break;
                case 't': o += '\t'; break;
                case 'u': {
                    uint32_t c1;
                    if (!hex4(c1)) return false;
                    if (c1 >= 0xD800 && c1 < 0xDC00 && t.compare(i, 2, "\\u") == 0) {
                        i += 2;
                        uint32_t c2;
                        if (!hex4(c2)) return false;
                        if (c2 >= 0xDC00 && c2 < 0xE000) c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
                        else utf8(o, c1), c1 = c2;
                    }
                    utf8(o, c1);
                    break;
                }
                default: return fail("bad escape");
            }
        }
        return fail("unterminated string");
    }
    bool value(Value& v) {
        if (++depth > 64) return fail("nested too deep");
        ws();
        if (i >= t.size()) return fail("value expected");
        bool ok = true;
        char c = t[i];
        if (c == '{') {
            v.type = Value::Object;
            i++;
            ws();
            if (i < t.size() && t[i] == '}') {
                i++;
            } else {
                for (;;) {
                    ws();
                    std::string k;
                    if (!str(k)) { ok = false; break; }
                    ws();
                    if (i >= t.size() || t[i] != ':') { ok = fail("':' expected"); break; }
                    i++;
                    v.fields.emplace_back(std::move(k), Value());
                    if (!value(v.fields.back().second)) { ok = false; break; }
                    ws();
                    if (i < t.size() && t[i] == ',') { i++; continue; }
                    if (i < t.size() && t[i] == '}') { i++; break; }
                    ok = fail("',' or '}' expected");
                    break;
                }
            }
        } else if (c == '[') {
            v.type = Value::Array;
            i++;
            ws();
            if (i < t.size() && t[i] == ']') {
                i++;
            } else {
                for (;;) {
                    v.items.emplace_back();
                    if (!value(v.items.back())) { ok = false; break; }
                    ws();
                    if (i < t.size() && t[i] == ',') { i++; continue; }
                    if (i < t.size() && t[i] == ']') { i++; break; }
                    ok = fail("',' or ']' expected");
                    break;
                }
            }
        } else if (c == '"') {
            v.type = Value::String;
            ok = str(v.s);
        } else if (c == 't') {
            v.type = Value::Bool, v.b = true;
            ok = lit("true");
        } else if (c == 'f') {
            v.type = Value::Bool;
            ok = lit("false");
        } else if (c == 'n') {
            ok = lit("null");
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            const char* start = t.c_str() + i;
            char* end = nullptr;
            v.type = Value::Number;
            // strtod follows the C locale, and the plugin's is always "C": it links its own runtime (/MT), which a
            // locale the game sets does not reach. The same holds for the "%.3f" of the request bodies.
            v.n = strtod(start, &end);
            if (end == start) ok = fail("bad number");
            else i += static_cast<size_t>(end - start);
        } else {
            ok = fail("unexpected character");
        }
        depth--;
        return ok;
    }
};
}  // namespace

const Value& Value::operator[](const char* key) const {
    if (type == Object)
        for (auto& f : fields)
            if (f.first == key) return f.second;
    return kNull;
}

const Value& Value::operator[](size_t i) const { return type == Array && i < items.size() ? items[i] : kNull; }

bool parse(const std::string& text, Value& out, std::string& err) {
    Parser p(text);
    out = Value();
    if (!p.value(out)) {
        err = p.err;
        return false;
    }
    p.ws();
    if (p.i != text.size()) {
        err = "text after the value at byte " + std::to_string(p.i);
        return false;
    }
    return true;
}

std::string quote(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) {
                    char b[8];
                    snprintf(b, sizeof(b), "\\u%04x", c);
                    o += b;
                } else {
                    o += static_cast<char>(c);
                }
        }
    }
    return o + "\"";
}

}  // namespace json
