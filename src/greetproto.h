#pragma once
// The greetd wire protocol, pure text (https://git.sr.ht/~kennylevinsen/greetd):
// u32 native-endian length + JSON object. greet.cpp owns the socket.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "jsonmini.h"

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
    size_t i = 0;
    if (!jsonmini::findKeyValue(json, key.c_str(), 0, i, true) || json[i] != '"') return std::nullopt;
    std::string out;
    size_t end = 0;
    if (!jsonmini::readString(json, i, out, end)) return std::nullopt;
    return out;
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
