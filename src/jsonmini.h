#pragma once
// The one small JSON reader/writer every binary shares for config.json-shaped text:
// flat "key": value lookup with proper string escapes, plus the escaper for writing.
// (Full documents still use the recursive readers in
// software/model.h; this is only for flat fields, and it is the escape-aware one that
// all the old naive copies — gui/draw.h, fileutil.h, settings.cpp, tools.cpp — now use.)
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace jsonmini {

inline void appendUtf8(std::string& out, unsigned code) {
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0 | (code >> 6));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        out += static_cast<char>(0xE0 | (code >> 12));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (code >> 18));
        out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    }
}

inline std::string escape(const std::string& in) {
    std::string out;
    for (const char ch : in) {
        const unsigned char c = static_cast<unsigned char>(ch);
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

// Reads the JSON string starting at text[pos] (a '"'); end receives the index just past the closing quote.
inline bool readString(const std::string& text, size_t pos, std::string& out, size_t& end) {
    if (pos >= text.size() || text[pos] != '"') return false;
    out.clear();
    size_t i = pos + 1;
    auto hex4 = [&](size_t at, unsigned& v) {
        if (at + 4 > text.size()) return false;
        v = 0;
        for (int j = 0; j < 4; j++) {
            const char h = text[at + j];
            v <<= 4;
            if (h >= '0' && h <= '9') v += static_cast<unsigned>(h - '0');
            else if (h >= 'a' && h <= 'f') v += static_cast<unsigned>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') v += static_cast<unsigned>(h - 'A' + 10);
            else return false;
        }
        return true;
    };
    while (i < text.size()) {
        const char c = text[i++];
        if (c == '"') { end = i; return true; }
        if (c != '\\') { out += c; continue; }
        if (i >= text.size()) return false;
        switch (const char e = text[i++]) {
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
                if (!hex4(i, v)) return false;
                i += 4;
                if (v >= 0xD800 && v <= 0xDBFF && i + 6 <= text.size() && text[i] == '\\' && text[i + 1] == 'u') {
                    unsigned lo = 0;
                    if (hex4(i + 2, lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
                        v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00);
                        i += 6;
                    }
                }
                appendUtf8(out, v);
                break;
            }
            default: out += e; break;
        }
    }
    return false;
}

// Finds the value start of object key `key` starting at `from`, skipping JSON string literals
// (including escaped quotes). When `topLevelOnly` is true, only matches keys at depth 1.
inline bool findKeyValue(const std::string& text, const char* key, size_t from, size_t& valPos, bool topLevelOnly = false) {
    size_t i = from;
    int depth = 0;
    std::string tok;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '{' || c == '[') { depth++; i++; continue; }
        if (c == '}' || c == ']') { if (depth > 0) depth--; i++; continue; }
        if (c != '"') { i++; continue; }
        size_t end = 0;
        if (!readString(text, i, tok, end)) return false;
        size_t j = end;
        while (j < text.size() && (text[j] == ' ' || text[j] == '\t' || text[j] == '\r' || text[j] == '\n')) j++;
        if (j < text.size() && text[j] == ':' && (!topLevelOnly || depth == 1) && tok == key) {
            j++;
            while (j < text.size() && (text[j] == ' ' || text[j] == '\t' || text[j] == '\r' || text[j] == '\n')) j++;
            if (j >= text.size()) return false;
            valPos = j;
            return true;
        }
        i = end;
    }
    return false;
}

// The value of "key": a decoded string, or the raw token for numbers/booleans/null.
inline bool field(const std::string& text, const char* key, std::string& out) {
    size_t i = 0;
    if (!findKeyValue(text, key, 0, i)) return false;
    if (text[i] == '"') {
        size_t end = 0;
        return readString(text, i, out, end);
    }
    size_t e = i;
    while (e < text.size() && text[e] != ',' && text[e] != '}' && text[e] != ']' && text[e] != '\n') e++;
    while (e > i && (text[e - 1] == ' ' || text[e - 1] == '\t' || text[e - 1] == '\r')) e--;
    out = text.substr(i, e - i);
    return !out.empty();
}

// Top-level object keys, in order seen.
inline std::vector<std::string> keys(const std::string& text) {
    std::vector<std::string> out;
    size_t i = 0;
    int depth = 0;
    std::string tok;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '{' || c == '[') { depth++; i++; continue; }
        if (c == '}' || c == ']') { if (depth > 0) depth--; i++; continue; }
        if (c != '"') { i++; continue; }
        size_t end = 0;
        if (!readString(text, i, tok, end)) break;
        size_t j = end;
        while (j < text.size() && (text[j] == ' ' || text[j] == '\t' || text[j] == '\r' || text[j] == '\n')) j++;
        if (j < text.size() && text[j] == ':' && depth == 1) out.push_back(tok);
        i = end;
    }
    return out;
}

// The string items of "key": [ ... ] (non-string items are skipped as raw tokens).
inline bool arrayField(const std::string& text, const char* key, std::vector<std::string>& out, size_t from = 0) {
    size_t open = 0;
    if (!findKeyValue(text, key, from, open) || text[open] != '[') return false;
    std::vector<std::string> items;
    size_t i = open + 1;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r' || text[i] == '\n' || text[i] == ',')) i++;
        if (i >= text.size()) return false;
        if (text[i] == ']') { out = std::move(items); return true; }
        if (text[i] == '"') {
            size_t end = 0;
            std::string s;
            if (!readString(text, i, s, end)) return false;
            items.push_back(std::move(s));
            i = end;
        } else {
            while (i < text.size() && text[i] != ',' && text[i] != ']') i++;
        }
    }
    return false;
}

}  // namespace jsonmini
