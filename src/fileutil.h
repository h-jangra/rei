#pragma once
// File and JSON helpers shared by the lock and login screens.
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include "jsonmini.h"

inline std::string homeDir() { const char* h = std::getenv("HOME"); return h ? h : ""; }
inline std::string stateDir() {
    const char* d = std::getenv("XDG_STATE_HOME");
    return (d ? std::string(d) : homeDir() + "/.local/state") + "/rei";
}
inline std::string cacheDir() {
    const char* d = std::getenv("XDG_CACHE_HOME");
    return (d ? std::string(d) : homeDir() + "/.cache") + "/rei";
}
inline std::string configPath() {
    const char* d = std::getenv("XDG_DATA_HOME");
    const std::string data = d && *d ? std::string(d) : homeDir() + "/.local/share";
    return data + "/rei/config.json";
}

inline std::string readFile(const std::string& path) {
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
inline time_t mtimeOf(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 ? st.st_mtime : 0;
}
inline bool jsonValue(const std::string& text, const std::string& key, std::string& out) {
    return jsonmini::field(text, key.c_str(), out);
}
inline void wipeStr(std::string& s) {
    if (!s.empty()) explicit_bzero(s.data(), s.size());
    s.clear();
}
