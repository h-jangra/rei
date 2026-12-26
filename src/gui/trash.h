// Shared XDG Trash helper (follows freedesktop.org Trash spec 1.0):
// moves files/directories to $XDG_DATA_HOME/Trash/files with a matching .trashinfo.
// Handles name collisions and cross-device moves safely; never permanently deletes.
#pragma once

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>

namespace reitrash {
namespace fs = std::filesystem;

inline std::string dataHome() {
    const char* x = std::getenv("XDG_DATA_HOME");
    if (x && *x) return x;
    const char* h = std::getenv("HOME");
    return std::string(h ? h : "") + "/.local/share";
}
inline std::string filesDir() { return dataHome() + "/Trash/files"; }
inline std::string infoDir() { return dataHome() + "/Trash/info"; }

inline std::string urlEncodePath(const std::string& p) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(p.size() + 8);
    for (unsigned char c : p) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '/' || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0xF]);
        }
    }
    return out;
}

inline std::string freeName(const std::string& dir, const std::string& base) {
    std::error_code ec;
    fs::path p = fs::path(dir) / base;
    if (!fs::exists(fs::symlink_status(p, ec))) return p.string();
    const fs::path bp(base);
    const std::string stem = bp.stem().string(), ext = bp.extension().string();
    for (int i = 2; i < 10000; i++) {
        p = fs::path(dir) / (stem + "." + std::to_string(i) + ext);
        if (!fs::exists(fs::symlink_status(p, ec))) return p.string();
    }
    return "";
}

inline bool moveNoReplace(const fs::path& from, const fs::path& to, std::string& error) {
    if (renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) == 0) return true;
    std::error_code ec(errno, std::generic_category());
    if (ec != std::errc::cross_device_link) { error = ec.message(); return false; }
    if (fs::exists(fs::symlink_status(to, ec))) { error = "destination already exists in Trash"; return false; }
    const bool isDir = fs::is_directory(fs::symlink_status(from, ec));
    if (isDir) fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::copy_symlinks, ec);
    else fs::copy(from, to, fs::copy_options::copy_symlinks, ec);
    if (ec) { error = ec.message(); return false; }
    fs::remove_all(from, ec);
    if (ec) { error = ec.message(); return false; }
    return true;
}

inline bool moveToTrash(const std::string& path, std::string& error, std::string* landed = nullptr) {  // landed: where it landed in the Trash (for undo)
    std::error_code ec;
    const fs::file_status st = fs::symlink_status(path, ec);
    if (ec || !fs::exists(st)) { error = ec ? ec.message() : "file does not exist"; return false; }
    const std::string abs = fs::absolute(path, ec).string();
    const std::string fDir = filesDir(), iDir = infoDir();
    fs::create_directories(fDir, ec);
    if (ec) { error = "cannot create Trash files directory: " + ec.message(); return false; }
    fs::create_directories(iDir, ec);
    if (ec) { error = "cannot create Trash info directory: " + ec.message(); return false; }
    const std::string name = fs::path(abs).filename().string();
    const std::string dest = freeName(fDir, name);
    if (dest.empty()) { error = "could not allocate Trash name"; return false; }
    const std::string stored = fs::path(dest).filename().string();
    const std::string infoPath = iDir + "/" + stored + ".trashinfo";
    {
        std::ofstream info(infoPath, std::ios::trunc);
        char date[32];
        const time_t now = time(nullptr);
        struct tm tmv{};
        localtime_r(&now, &tmv);
        std::strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%S", &tmv);
        info << "[Trash Info]\nPath=" << urlEncodePath(abs) << "\nDeletionDate=" << date << "\n";
        info.flush();
        info.close();
        if (!info.good()) { fs::remove(infoPath, ec); error = "could not write trash metadata"; return false; }
    }
    if (!moveNoReplace(abs, dest, error)) { fs::remove(infoPath, ec); return false; }
    if (landed) *landed = dest;
    return true;
}

}  // namespace reitrash
