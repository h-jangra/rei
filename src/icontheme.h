#pragma once

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace icon_theme {

inline std::vector<std::string> splitList(const std::string& value) {
    std::vector<std::string> out;
    std::istringstream in(value);
    for (std::string item; std::getline(in, item, ',');)
        if (!item.empty()) out.push_back(item);
    return out;
}

inline std::string lowercase(std::string value) {
    for (char& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}

struct ThemeDir {
    std::string path;
    int size = 0, minSize = 0, maxSize = 0, threshold = 2;
    bool scalable = false;
};
struct IconTheme {
    std::vector<std::string> roots;
    std::vector<ThemeDir> dirs;
    std::vector<std::string> inherits;
};

inline std::vector<std::string> iconBaseDirs(const std::string& home) {
    return {home + "/.local/share/icons", home + "/.icons", "/usr/share/icons", "/usr/local/share/icons",
            "/var/lib/flatpak/exports/share/icons", home + "/.local/share/flatpak/exports/share/icons"};
}

inline IconTheme loadTheme(const std::string& name, const std::string& home) {
    IconTheme t;
    std::string indexPath;
    // A theme can span multiple icon directories. Only one needs to provide its index.
    for (const auto& base : iconBaseDirs(home)) {
        const std::string root = base + "/" + name;
        struct stat st{};
        if (stat(root.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        t.roots.push_back(root);
        if (indexPath.empty() && access((root + "/index.theme").c_str(), R_OK) == 0)
            indexPath = root + "/index.theme";
    }
    if (indexPath.empty()) return t;
    std::ifstream f(indexPath);
    std::string line, section;
    std::vector<std::string> listed;
    std::map<std::string, ThemeDir> dirs;
    while (std::getline(f, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (line[0] == '[') { section = line.substr(1, line.find(']') - 1); continue; }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (section == "Icon Theme") {
            if (k == "Directories") listed = splitList(v);
            else if (k == "Inherits") t.inherits = splitList(v);
        } else {
            ThemeDir& d = dirs[section];
            d.path = section;
            if (k == "Size") { d.size = std::atoi(v.c_str()); if (!d.minSize) d.minSize = d.size; if (!d.maxSize) d.maxSize = d.size; }
            else if (k == "MinSize") d.minSize = std::atoi(v.c_str());
            else if (k == "MaxSize") d.maxSize = std::atoi(v.c_str());
            else if (k == "Threshold") d.threshold = std::atoi(v.c_str());
            else if (k == "Type") d.scalable = v == "Scalable";
        }
    }
    for (const auto& name2 : listed) {
        auto it = dirs.find(name2);
        if (it == dirs.end()) continue;
        const std::string path = lowercase(name2);
        if (path.find("symbolic") != std::string::npos) continue;
        t.dirs.push_back(it->second);
    }
    return t;
}

inline int dirDistance(const ThemeDir& d, int want) {
    if (d.scalable || d.minSize != d.maxSize) {
        if (want < d.minSize) return d.minSize - want;
        if (want > d.maxSize) return want - d.maxSize;
        return 0;
    }
    return std::abs(d.size - want);
}

inline std::string findInTheme(const IconTheme& t, const std::string& name, int want) {
    std::vector<const ThemeDir*> order;
    for (const auto& d : t.dirs) order.push_back(&d);
    std::stable_sort(order.begin(), order.end(),
                     [&](const ThemeDir* a, const ThemeDir* b) { return dirDistance(*a, want) < dirDistance(*b, want); });
    for (const ThemeDir* d : order)
        for (const auto& root : t.roots)
            for (const char* ext : {".svg", ".png"}) {
                const std::string path = root + "/" + d->path + "/" + name + ext;
                if (access(path.c_str(), R_OK) == 0) return path;
            }
    return "";
}

inline std::string currentIconTheme(const std::string& home) {
    static std::string kept;
    static std::string keptHome;
    static struct timespec keptStamp = {};
    static std::chrono::steady_clock::time_point keptAt{};
    static bool have = false;
    struct stat st = {};
    const bool statOk = stat((home + "/.config/dconf/user").c_str(), &st) == 0;
    const auto now = std::chrono::steady_clock::now();
    if (have && home == keptHome &&
        (statOk ? (st.st_mtim.tv_sec == keptStamp.tv_sec && st.st_mtim.tv_nsec == keptStamp.tv_nsec)
                : now - keptAt < std::chrono::seconds(30)))
        return kept;
    std::string v;
    if (!statOk) {
        for (const char* rel : {"/.config/gtk-4.0/settings.ini", "/.config/gtk-3.0/settings.ini"}) {
            std::ifstream gf(home + rel);
            std::string line;
            while (std::getline(gf, line)) {
                if (line.rfind("gtk-icon-theme-name", 0) != 0) continue;
                const size_t eq = line.find('=');
                if (eq == std::string::npos) continue;
                const size_t b = line.find_first_not_of(" \t", eq + 1);
                const size_t e = line.find_last_not_of(" \t\r\n");
                if (b != std::string::npos && e != std::string::npos && e >= b) { v = line.substr(b, e - b + 1); break; }
            }
            if (!v.empty()) break;
        }
    }
    if (v.empty()) {
        FILE* f = popen("gsettings get org.gnome.desktop.interface icon-theme 2>/dev/null", "r");
        char buf[128] = {};
        const char* got = f ? std::fgets(buf, sizeof buf, f) : nullptr;
        if (f) pclose(f);
        v = got ? buf : "";
    }
    v.erase(std::remove_if(v.begin(), v.end(), [](char c) { return c == '\'' || c == '\n' || c == '"'; }), v.end());
    kept = v.empty() ? "hicolor" : v;
    keptHome = home;
    keptStamp = st.st_mtim;
    keptAt = now;
    have = true;
    return kept;
}

inline std::string lookup(const std::string& name, int size, const std::string& home) {
    if (name.empty()) return "";
    if (name[0] == '/') return access(name.c_str(), R_OK) == 0 ? name : "";
    static std::map<std::string, IconTheme> cache;
    static std::string cachedTheme, cachedHome;
    struct LookupEntry {
        std::string path;
        std::chrono::steady_clock::time_point checkedAt{};
    };
    static std::unordered_map<std::string, LookupEntry> lookupCache;
    const std::string curTheme = currentIconTheme(home);
    if (curTheme != cachedTheme || home != cachedHome) {
        lookupCache.clear();
        cachedTheme = curTheme;
        cachedHome = home;
    }
    const auto now = std::chrono::steady_clock::now();
    const std::string key = std::to_string(size) + "\n" + name;
    if (auto it = lookupCache.find(key); it != lookupCache.end()) {
        if (!it->second.path.empty()) {
            if (now - it->second.checkedAt < std::chrono::seconds(10) || access(it->second.path.c_str(), R_OK) == 0) {
                it->second.checkedAt = now;
                return it->second.path;
            }
        } else if (now - it->second.checkedAt < std::chrono::seconds(30)) {
            return "";
        }
    }
    const auto theme = [&](const std::string& k) -> const IconTheme& {
        auto it = cache.find(k);
        if (it == cache.end()) it = cache.emplace(k, loadTheme(k, home)).first;
        return it->second;
    };
    std::string found;
    std::vector<std::string> todo = {curTheme}, seen;
    for (size_t i = 0; i < todo.size(); i++) {
        const std::string th = todo[i];
        if (std::find(seen.begin(), seen.end(), th) != seen.end()) continue;
        seen.push_back(th);
        const IconTheme& entry = theme(th);
        found = findInTheme(entry, name, size);
        if (!found.empty()) break;
        for (const auto& parent : entry.inherits) todo.push_back(parent);
    }
    if (found.empty() && std::find(seen.begin(), seen.end(), "hicolor") == seen.end())
        found = findInTheme(theme("hicolor"), name, size);
    if (found.empty()) {
        for (const char* ext : {".svg", ".png"}) {
            const std::string path = std::string("/usr/share/pixmaps/") + name + ext;
            if (access(path.c_str(), R_OK) == 0) { found = path; break; }
        }
    }
    // The installer ships Papirus, which covers applications missing from some themes.
    if (found.empty() && std::find(seen.begin(), seen.end(), "Papirus") == seen.end())
        found = findInTheme(theme("Papirus"), name, size);
    if (lookupCache.size() >= 4096) lookupCache.clear();
    lookupCache[key] = LookupEntry{found, now};
    return found;
}

}  // namespace icon_theme
