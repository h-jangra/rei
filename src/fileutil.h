#pragma once
// File and JSON helpers shared by the lock and login screens.
#include <algorithm>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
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
inline std::string configDir() {
    const char* d = std::getenv("XDG_DATA_HOME");
    const std::string data = d && *d ? std::string(d) : homeDir() + "/.local/share";
    return data + "/rei";
}
inline std::string configPath() { return configDir() + "/config.json"; }

inline std::string readFile(const std::string& path, size_t cap = 1024 * 1024) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return "";
    std::string out;
    char buf[4096];
    while (f && out.size() < cap) {
        f.read(buf, sizeof buf);
        const std::streamsize n = f.gcount();
        if (n <= 0) break;
        const size_t take = std::min(static_cast<size_t>(n), cap - out.size());
        out.append(buf, take);
    }
    return out;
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

inline void pruneCacheFiles(const std::string& dir, size_t keep) {
    struct E { std::string path; time_t m = 0; };
    std::vector<E> v;
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        std::string p = dir + "/" + e->d_name;
        struct stat st{};
        if (stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode)) v.push_back({p, st.st_mtime});
    }
    closedir(d);
    if (v.size() <= keep) return;
    std::sort(v.begin(), v.end(), [](const E& a, const E& b) { return a.m > b.m; });
    for (size_t i = keep; i < v.size(); i++) unlink(v[i].path.c_str());
}
