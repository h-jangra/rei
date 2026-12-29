#include "core/json.h"
#include "jsonmini.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace rei::core::json {

namespace {

struct Parser {
    std::string_view s;
    size_t pos = 0;
    int depth = 0;
    std::string* err = nullptr;

    bool fail(const char* msg) {
        if (err && err->empty()) *err = std::string(msg) + " at offset " + std::to_string(pos);
        return false;
    }

    void skipWs() {
        while (pos < s.size()) {
            const char c = s[pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos;
            else break;
        }
    }

    bool hex4(size_t at, unsigned& v) {
        if (at + 4 > s.size()) return false;
        v = 0;
        for (int j = 0; j < 4; ++j) {
            const char h = s[at + j];
            v <<= 4;
            if (h >= '0' && h <= '9') v += static_cast<unsigned>(h - '0');
            else if (h >= 'a' && h <= 'f') v += static_cast<unsigned>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') v += static_cast<unsigned>(h - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool parseString(std::string& out) {
        if (pos >= s.size() || s[pos] != '"') return fail("expected '\"'");
        out.clear();
        size_t i = pos + 1;
        while (i < s.size()) {
            const char c = s[i++];
            if (c == '"') { pos = i; return true; }
            if (c != '\\') { out += c; continue; }
            if (i >= s.size()) return fail("unterminated escape");
            switch (const char e = s[i++]) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    unsigned v = 0;
                    if (!hex4(i, v)) return fail("invalid unicode escape");
                    i += 4;
                    if (v >= 0xD800 && v <= 0xDBFF && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                        unsigned lo = 0;
                        if (hex4(i + 2, lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
                            v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00);
                            i += 6;
                        }
                    }
                    jsonmini::appendUtf8(out, v);
                    break;
                }
                default: out += e; break;
            }
        }
        return fail("unterminated string");
    }

    bool parseNumber(Value& out) {
        const size_t start = pos;
        if (pos < s.size() && s[pos] == '-') ++pos;
        if (pos >= s.size()) return fail("expected digit");
        if (s[pos] == '0') {
            ++pos;
        } else if (s[pos] >= '1' && s[pos] <= '9') {
            while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') ++pos;
        } else {
            return fail("invalid number");
        }
        if (pos < s.size() && s[pos] == '.') {
            ++pos;
            if (pos >= s.size() || s[pos] < '0' || s[pos] > '9') return fail("invalid fraction");
            while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') ++pos;
        }
        if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E')) {
            ++pos;
            if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) ++pos;
            if (pos >= s.size() || s[pos] < '0' || s[pos] > '9') return fail("invalid exponent");
            while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') ++pos;
        }
        const std::string numStr(s.substr(start, pos - start));
        char* endPtr = nullptr;
        const double val = std::strtod(numStr.c_str(), &endPtr);
        if (endPtr == numStr.c_str()) return fail("invalid number");
        out = Value(val);
        return true;
    }

    bool parseArray(Value& out) {
        if (++depth > 128) return fail("nesting too deep");
        ++pos; // '['
        Array arr;
        skipWs();
        if (pos < s.size() && s[pos] == ']') {
            ++pos;
            --depth;
            out = Value(std::move(arr));
            return true;
        }
        while (true) {
            skipWs();
            Value elem;
            if (!parseValue(elem)) return false;
            arr.push_back(std::move(elem));
            skipWs();
            if (pos >= s.size()) return fail("unterminated array");
            if (s[pos] == ']') {
                ++pos;
                --depth;
                out = Value(std::move(arr));
                return true;
            }
            if (s[pos] != ',') return fail("expected ',' or ']'");
            ++pos;
        }
    }

    bool parseObject(Value& out) {
        if (++depth > 128) return fail("nesting too deep");
        ++pos; // '{'
        Object obj;
        skipWs();
        if (pos < s.size() && s[pos] == '}') {
            ++pos;
            --depth;
            out = Value(std::move(obj));
            return true;
        }
        while (true) {
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (pos >= s.size() || s[pos] != ':') return fail("expected ':'");
            ++pos;
            skipWs();
            Value val;
            if (!parseValue(val)) return false;
            obj[std::move(key)] = std::move(val);
            skipWs();
            if (pos >= s.size()) return fail("unterminated object");
            if (s[pos] == '}') {
                ++pos;
                --depth;
                out = Value(std::move(obj));
                return true;
            }
            if (s[pos] != ',') return fail("expected ',' or '}'");
            ++pos;
        }
    }

    bool parseValue(Value& out) {
        skipWs();
        if (pos >= s.size()) return fail("unexpected end of input");
        const char c = s[pos];
        if (c == '"') {
            std::string str;
            if (!parseString(str)) return false;
            out = Value(std::move(str));
            return true;
        }
        if (c == '{') return parseObject(out);
        if (c == '[') return parseArray(out);
        if (c == 't' && s.substr(pos, 4) == "true") { pos += 4; out = Value(true); return true; }
        if (c == 'f' && s.substr(pos, 5) == "false") { pos += 5; out = Value(false); return true; }
        if (c == 'n' && s.substr(pos, 4) == "null") { pos += 4; out = Value(nullptr); return true; }
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(out);
        return fail("unexpected token");
    }
};

} // namespace

bool parsePrefix(std::string_view input, Value& out, size_t& consumed, std::string* err) {
    Parser p{input, 0, 0, err};
    p.skipWs();
    if (p.pos >= input.size()) return false;
    if (!p.parseValue(out)) return false;
    consumed = p.pos;
    return true;
}

bool parse(std::string_view input, Value& out, std::string* err) {
    size_t consumed = 0;
    if (!parsePrefix(input, out, consumed, err)) return false;
    while (consumed < input.size()) {
        const char c = input[consumed];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++consumed;
        else {
            if (err) *err = "trailing characters at offset " + std::to_string(consumed);
            return false;
        }
    }
    return true;
}

static void appendIndent(std::string& out, int n) { out.append(static_cast<size_t>(n) * 2, ' '); }

std::string stringify(const Value& value, bool pretty, int indent) {
    std::string out;
    if (value.isNull()) {
        return "null";
    } else if (value.isBool()) {
        return value.asBool() ? "true" : "false";
    } else if (value.isNumber()) {
        const double d = value.asNumber();
        if (!std::isfinite(d)) return "null";
        char buf[64];
        if (std::floor(d) == d && std::abs(d) < 9e15) {
            std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(d));
        } else {
            std::snprintf(buf, sizeof(buf), "%.15g", d);
        }
        return buf;
    } else if (value.isString()) {
        return "\"" + jsonmini::escape(value.asString()) + "\"";
    } else if (value.isArray()) {
        const auto& arr = value.asArray();
        if (arr.empty()) return "[]";
        out = "[";
        for (size_t i = 0; i < arr.size(); ++i) {
            if (i > 0) out += ',';
            if (pretty) { out += '\n'; appendIndent(out, indent + 1); }
            out += stringify(arr[i], pretty, indent + 1);
        }
        if (pretty) { out += '\n'; appendIndent(out, indent); }
        out += ']';
        return out;
    } else {
        const auto& obj = value.asObject();
        if (obj.empty()) return "{}";
        out = "{";
        bool first = true;
        for (const auto& [k, v] : obj) {
            if (!first) out += ',';
            first = false;
            if (pretty) { out += '\n'; appendIndent(out, indent + 1); }
            out += "\"" + jsonmini::escape(k) + "\":";
            if (pretty) out += ' ';
            out += stringify(v, pretty, indent + 1);
        }
        if (pretty) { out += '\n'; appendIndent(out, indent); }
        out += '}';
        return out;
    }
}

} // namespace rei::core::json
