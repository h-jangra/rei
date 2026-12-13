#pragma once
// The greetd wire protocol, pure text (https://git.sr.ht/~kennylevinsen/greetd):
// u32 native-endian length + JSON object. greet.cpp owns the socket.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace greetproto {

inline std::string jsonEscape(const std::string& s) {
    std::string out = "\"";
    static const char* hex = "0123456789abcdef";
    for (const unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
                else out += static_cast<char>(c);
        }
    }
    return out + "\"";
}

inline std::string jsonList(const std::vector<std::string>& xs) {
    std::string out = "[";
    for (size_t i = 0; i < xs.size(); i++) {
        if (i) out += ",";
        out += jsonEscape(xs[i]);
    }
    return out + "]";
}

inline std::string buildCreateSession(const std::string& user) {
    return "{\"type\":\"create_session\",\"username\":" + jsonEscape(user) + "}";
}

inline std::string buildAnswer(const std::optional<std::string>& response) {
    return "{\"type\":\"post_auth_message_response\",\"response\":" +
           (response ? jsonEscape(*response) : std::string("null")) + "}";
}

inline std::string buildStartSession(const std::vector<std::string>& cmd, const std::vector<std::string>& env) {
    return "{\"type\":\"start_session\",\"cmd\":" + jsonList(cmd) + ",\"env\":" + jsonList(env) + "}";
}

inline std::string buildCancelSession() { return "{\"type\":\"cancel_session\"}"; }

// One JSON string field, with the usual escapes undone (greetd replies are flat).
inline std::optional<std::string> jsonField(const std::string& json, const std::string& key) {
    const std::string pat = "\"" + key + "\"";
    // A value can spell a key ("type":"auth_message"): only a match actually followed by ':' is the key.
    size_t k = json.find(pat), i = std::string::npos;
    while (k != std::string::npos) {
        const size_t colon = json.find_first_not_of(" \t\r\n", k + pat.size());
        if (colon != std::string::npos && json[colon] == ':') {
            i = json.find_first_not_of(" \t\r\n", colon + 1);
            break;
        }
        k = json.find(pat, k + 1);
    }
    if (i == std::string::npos || i >= json.size() || json[i] != '"') return std::nullopt;
    std::string out;
    for (size_t p = i + 1; p < json.size(); p++) {
        const char c = json[p];
        if (c == '"') return out;
        if (c != '\\' || p + 1 >= json.size()) { out += c; continue; }
        const char e = json[++p];
        switch (e) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                if (p + 4 >= json.size()) return std::nullopt;
                auto hex4 = [&json](size_t at, unsigned& v) {
                    v = 0;
                    for (int j = 0; j < 4; j++) {
                        const char h = json[at + j];
                        v <<= 4;
                        if (h >= '0' && h <= '9') v += static_cast<unsigned>(h - '0');
                        else if (h >= 'a' && h <= 'f') v += static_cast<unsigned>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') v += static_cast<unsigned>(h - 'A' + 10);
                        else return false;
                    }
                    return true;
                };
                unsigned v = 0;
                if (!hex4(p + 1, v)) return std::nullopt;
                p += 4;
                // A character outside the basic plane comes as two \u escapes (a high then a low surrogate): joined, as everywhere else.
                if (v >= 0xD800 && v <= 0xDBFF && p + 6 < json.size() && json[p + 1] == '\\' && json[p + 2] == 'u') {
                    unsigned lo = 0;
                    if (hex4(p + 3, lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
                        v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00);
                        p += 6;
                    }
                }
                if (v < 0x80) out += static_cast<char>(v);
                else if (v < 0x800) { out += static_cast<char>(0xC0 | (v >> 6)); out += static_cast<char>(0x80 | (v & 63)); }
                else if (v < 0x10000) { out += static_cast<char>(0xE0 | (v >> 12)); out += static_cast<char>(0x80 | ((v >> 6) & 63)); out += static_cast<char>(0x80 | (v & 63)); }
                else { out += static_cast<char>(0xF0 | (v >> 18)); out += static_cast<char>(0x80 | ((v >> 12) & 63)); out += static_cast<char>(0x80 | ((v >> 6) & 63)); out += static_cast<char>(0x80 | (v & 63)); }
                break;
            }
            default: out += e;
        }
    }
    return std::nullopt;
}

struct Reply {
    std::string type;            // success | error | auth_message
    std::string authMessageType; // secret | visible | info | error
    std::string authMessage;
    std::string errorType;       // auth_error | …
    std::string description;
};

inline Reply parseReply(const std::string& json) {
    const auto get = [&json](const char* key) {
        const auto v = jsonField(json, key);
        return v ? *v : std::string();
    };
    return {get("type"), get("auth_message_type"), get("auth_message"), get("error_type"), get("description")};
}

}  // namespace greetproto
