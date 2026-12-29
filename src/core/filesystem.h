#pragma once

#include <string>
#include <string_view>

namespace rei::core {

std::string xdgDataHome();
std::string xdgStateHome();
std::string xdgCacheHome();
std::string xdgConfigHome();
std::string xdgRuntimeDir();

std::string reiDataDir();
std::string reiStateDir();
std::string reiCacheDir();
std::string reiGeneratedDir();
std::string reiThemesDir();

// Finds runtime data directory (installed ~/.local/share/rei/runtime, repo checkout, or next to binary).
std::string reiRuntimeDir();
std::string reiAssetsDir();
std::string reiSchemesDir();

std::string expandHome(std::string_view path);
std::string realpathExists(const std::string& path);
bool isReadableFile(const std::string& path);
bool mkdirp(const std::string& path, unsigned mode = 0755);

// Writes `content` to a temporary file in the same directory and renames it atomically onto `path`.
bool atomicWrite(const std::string& path, std::string_view content, unsigned mode = 0644, std::string* err = nullptr);

// Cache key matching Python schemes.py: "<path>|<mtime_ns>|<size>" (or "<path>" if missing).
std::string fileStatKey(const std::string& path);

std::string sanitizeSlug(std::string_view raw, size_t maxLen = 64);
bool isValidHexColor(std::string_view s);
std::string toLower(std::string_view s);
std::string trim(std::string_view s);
std::string stripControlChars(std::string_view s);

// RAII advisory file lock (flock).
class FileLock {
public:
    explicit FileLock(const std::string& path, bool nonBlocking = false);
    ~FileLock();
    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;
    bool locked() const { return fd_ >= 0; }
    void unlock();
private:
    int fd_ = -1;
};

} // namespace rei::core
