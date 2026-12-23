// Shared Vaults configuration used by both Rei Tools Notes and Rei Text.
// A vault is simply a directory on disk containing Markdown notes and other files.
// Stored as flat TSV in <XDG_DATA_HOME>/rei/notes-vaults.txt (no database or proprietary format).
#pragma once

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace reivaults {
namespace fs = std::filesystem;

struct Vault {
    std::string name;
    std::string path;
};

inline std::string canonicalDir(const std::string& raw) {
    std::error_code ec;
    const fs::path p = fs::weakly_canonical(raw, ec);
    return ec ? raw : p.string();
}

inline std::string defaultName(const std::string& path) {
    const std::string base = fs::path(path).filename().string();
    return base.empty() ? path : base;
}

inline std::string storePath(const std::string& dataDir) {
    return dataDir + "/notes-vaults.txt";
}

inline void load(const std::string& file, std::vector<Vault>& vaults, std::string& activePath) {
    vaults.clear();
    activePath.clear();
    std::ifstream f(file);
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("active=", 0) == 0) {
            activePath = line.substr(7);
        } else if (line.rfind("vault=", 0) == 0) {
            const std::string rest = line.substr(6);
            const size_t tab = rest.find('\t');
            std::string name, path;
            if (tab == std::string::npos) { path = rest; name = defaultName(path); }
            else { name = rest.substr(0, tab); path = rest.substr(tab + 1); }
            if (path.empty()) continue;
            if (name.empty()) name = defaultName(path);
            const std::string canon = canonicalDir(path);
            if (std::none_of(vaults.begin(), vaults.end(), [&](const Vault& v) { return v.path == canon; })) {
                vaults.push_back({name, canon});
            }
        }
    }
    if (!activePath.empty()) activePath = canonicalDir(activePath);
    if (activePath.empty() && !vaults.empty()) activePath = vaults.front().path;
}

inline bool save(const std::string& file, const std::vector<Vault>& vaults, const std::string& activePath) {
    std::error_code ec;
    const fs::path parent = fs::path(file).parent_path();
    if (!parent.empty()) fs::create_directories(parent, ec);
    const std::string tmp = file + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        if (!f) return false;
        f << "active=" << activePath << "\n";
        for (const auto& v : vaults) {
            std::string safeName = v.name;
            std::replace(safeName.begin(), safeName.end(), '\t', ' ');
            std::replace(safeName.begin(), safeName.end(), '\n', ' ');
            f << "vault=" << safeName << '\t' << v.path << "\n";
        }
        f.flush();
        if (!f.good()) return false;
    }
    fs::rename(tmp, file, ec);
    return !ec;
}

inline bool add(std::vector<Vault>& vaults, const std::string& rawPath, const std::string& customName = "") {
    if (rawPath.empty()) return false;
    const std::string path = canonicalDir(rawPath);
    auto it = std::find_if(vaults.begin(), vaults.end(), [&](const Vault& v) { return v.path == path; });
    if (it != vaults.end()) return false;
    vaults.push_back({customName.empty() ? defaultName(path) : customName, path});
    return true;
}

inline bool rename(std::vector<Vault>& vaults, const std::string& path, const std::string& newName) {
    if (newName.empty()) return false;
    const std::string canon = canonicalDir(path);
    for (auto& v : vaults) {
        if (v.path == canon) { v.name = newName; return true; }
    }
    return false;
}

inline bool remove(std::vector<Vault>& vaults, const std::string& path, std::string& activePath) {
    const std::string canon = canonicalDir(path);
    const size_t before = vaults.size();
    vaults.erase(std::remove_if(vaults.begin(), vaults.end(), [&](const Vault& v) { return v.path == canon; }), vaults.end());
    if (activePath == canon) activePath = vaults.empty() ? "" : vaults.front().path;
    return vaults.size() != before;
}

inline bool createEmptyMarkdown(const std::string& dir, std::string& outPath, std::string& error) {
    std::error_code ec;
    if (dir.empty() || !fs::is_directory(dir, ec)) { error = "vault directory does not exist"; return false; }
    for (int i = 1; i < 10000; i++) {
        const std::string name = i == 1 ? "Untitled.md" : ("Untitled " + std::to_string(i) + ".md");
        const fs::path cand = fs::path(dir) / name;
        const int fd = open(cand.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0644);
        if (fd >= 0) {
            close(fd);
            outPath = cand.string();
            return true;
        }
        if (errno != EEXIST) { error = std::strerror(errno); return false; }
    }
    error = "could not allocate filename";
    return false;
}

}  // namespace reivaults
