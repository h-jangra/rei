#include "core/filesystem.h"
#include "fileutil.h"

#include <cctype>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace rei::core {

static std::string envOr(const char* name, const std::string& fallback) {
    const char* v = std::getenv(name);
    return (v && *v) ? std::string(v) : fallback;
}

std::string xdgDataHome() { return envOr("XDG_DATA_HOME", homeDir() + "/.local/share"); }
std::string xdgStateHome() { return envOr("XDG_STATE_HOME", homeDir() + "/.local/state"); }
std::string xdgCacheHome() { return envOr("XDG_CACHE_HOME", homeDir() + "/.cache"); }
std::string xdgConfigHome() { return envOr("XDG_CONFIG_HOME", homeDir() + "/.config"); }
std::string xdgRuntimeDir() { return envOr("XDG_RUNTIME_DIR", "/tmp"); }

std::string reiDataDir() { return xdgDataHome() + "/rei"; }
std::string reiStateDir() { return xdgStateHome() + "/rei"; }
std::string reiCacheDir() { return xdgCacheHome() + "/rei"; }
std::string reiGeneratedDir() { return reiStateDir() + "/generated"; }
std::string reiThemesDir() { return reiDataDir() + "/themes"; }

std::string reiRuntimeDir() {
    std::error_code ec;
    const std::string installed = reiDataDir() + "/runtime";
    if (fs::exists(installed + "/assets", ec)) return installed;

    char exe[PATH_MAX];
    const ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n > 0) {
        exe[n] = '\0';
        const fs::path binDir = fs::path(exe).parent_path();
        // Repo build directory: <repo>/build/rei -> <repo>
        if (fs::exists(binDir.parent_path() / "assets", ec)) return binDir.parent_path().string();
        if (fs::exists(binDir / "../share/rei/assets", ec)) return (binDir / "../share/rei").string();
    }
    if (fs::exists("assets", ec)) return fs::current_path().string();
    return installed;
}

std::string reiAssetsDir() { return reiRuntimeDir() + "/assets"; }
std::string reiSchemesDir() { return reiRuntimeDir() + "/schemes"; }

std::string expandHome(std::string_view path) {
    if (path == "~") return homeDir();
    if (path.size() >= 2 && path[0] == '~' && path[1] == '/')
        return homeDir() + std::string(path.substr(1));
    return std::string(path);
}

std::string realpathExists(const std::string& path) {
    char buf[PATH_MAX];
    if (::realpath(path.c_str(), buf)) return std::string(buf);
    return "";
}

bool isReadableFile(const std::string& path) {
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && ::access(path.c_str(), R_OK) == 0;
}

bool mkdirp(const std::string& path, unsigned mode) {
    if (path.empty()) return false;
    std::error_code ec;
    if (fs::is_directory(path, ec)) return true;
    fs::create_directories(path, ec);
    if (ec) return false;
    if (mode != 0755) ::chmod(path.c_str(), static_cast<mode_t>(mode));
    return true;
}

bool atomicWrite(const std::string& path, std::string_view content, unsigned mode, std::string* err) {
    const fs::path target(path);
    const fs::path parent = target.parent_path();
    if (!parent.empty() && !mkdirp(parent.string())) {
        if (err) *err = "cannot create directory: " + parent.string();
        return false;
    }
    std::string tmpl = (parent.empty() ? "." : parent.string()) + "/." + target.filename().string() + ".XXXXXX";
    const int fd = ::mkstemp(tmpl.data());
    if (fd < 0) {
        if (err) *err = std::string("cannot create temp file: ") + std::strerror(errno);
        return false;
    }
    size_t written = 0;
    bool ok = true;
    while (written < content.size()) {
        const ssize_t n = ::write(fd, content.data() + written, content.size() - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (err) *err = std::string("write failed: ") + std::strerror(errno);
            ok = false;
            break;
        }
        written += static_cast<size_t>(n);
    }
    if (ok && ::fchmod(fd, static_cast<mode_t>(mode)) != 0) {
        if (err) *err = std::string("chmod failed: ") + std::strerror(errno);
        ok = false;
    }
    if (::close(fd) != 0 && ok) {
        if (err) *err = std::string("close failed: ") + std::strerror(errno);
        ok = false;
    }
    if (!ok) {
        ::unlink(tmpl.c_str());
        return false;
    }
    if (::rename(tmpl.c_str(), path.c_str()) != 0) {
        if (err) *err = std::string("rename failed: ") + std::strerror(errno);
        ::unlink(tmpl.c_str());
        return false;
    }
    return true;
}

std::string fileStatKey(const std::string& path) {
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0) return path;
    const long long mtimeNs = static_cast<long long>(st.st_mtim.tv_sec) * 1000000000LL + st.st_mtim.tv_nsec;
    return path + "|" + std::to_string(mtimeNs) + "|" + std::to_string(static_cast<long long>(st.st_size));
}

std::string sanitizeSlug(std::string_view raw, size_t maxLen) {
    std::string out;
    out.reserve(raw.size());
    bool prevDash = false;
    for (unsigned char c : raw) {
        if (std::isalnum(c)) {
            out += static_cast<char>(std::tolower(c));
            prevDash = false;
        } else if (!out.empty() && !prevDash) {
            out += '-';
            prevDash = true;
        }
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    if (out.size() > maxLen) out.resize(maxLen);
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out;
}

bool isValidHexColor(std::string_view s) {
    if (s.size() != 7 || s[0] != '#') return false;
    for (size_t i = 1; i < 7; ++i) {
        if (!std::isxdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    return true;
}

std::string toLower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out += static_cast<char>(std::tolower(c));
    return out;
}

std::string trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

std::string stripControlChars(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if (c >= ' ' && c != 0x7f) out += static_cast<char>(c);
    }
    return trim(out);
}

FileLock::FileLock(const std::string& path, bool nonBlocking) {
    const fs::path p(path);
    if (!p.parent_path().empty()) mkdirp(p.parent_path().string());
    const int fd = ::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (fd < 0) return;
    const int op = LOCK_EX | (nonBlocking ? LOCK_NB : 0);
    while (::flock(fd, op) != 0) {
        if (errno == EINTR) continue;
        ::close(fd);
        return;
    }
    fd_ = fd;
}

FileLock::~FileLock() { unlock(); }

void FileLock::unlock() {
    if (fd_ >= 0) {
        ::flock(fd_, LOCK_UN);
        ::close(fd_);
        fd_ = -1;
    }
}

} // namespace rei::core
