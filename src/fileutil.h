#pragma once
// File and JSON helpers shared by the lock and login screens.
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include "jsonmini.h"

inline std::string readFile(const std::string& path) {
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
inline bool jsonValue(const std::string& text, const std::string& key, std::string& out) {
    return jsonmini::field(text, key.c_str(), out);
}
inline void wipeStr(std::string& s) {
    if (!s.empty()) explicit_bzero(s.data(), s.size());
    s.clear();
}
