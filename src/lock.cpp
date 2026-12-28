#include <cairo.h>
#include "identity.h"
#include "oled.h"
#include "shapes.h"
#include "shellfont.h"
#include "fileutil.h"
#include "cairoutil.h"
#include "uitext.h"
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <librsvg/rsvg.h>
#include <pango/pangocairo.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <langinfo.h>
#include <limits.h>
#include <locale.h>
#include <poll.h>
#include <pwd.h>
#include <security/pam_appl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "ext-session-lock-v1-client-protocol.h"
#define namespace namespace_
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace
#include "hidpi.h"
#include "monitor_wallpapers.h"
#include "pattern.h"
#include "lockgrid.h"

namespace {

// REI_LOCK_TIMING=1: says on stderr how long after main() began each step of coming up was reached, to see where the time of a lock goes.
std::chrono::steady_clock::time_point g_t0;
bool g_timing = false;
void mark(const char* what) {
    if (!g_timing) return;
    std::fprintf(stderr, "rei-lock: %8.1f ms  %s\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g_t0).count(), what);
}
// What came before main(): the exec and the dynamic linking (from the start time of the process in /proc, which counts in ticks of 10 ms).
void markBeforeMain() {
    if (!g_timing) return;
    std::ifstream f("/proc/self/stat");
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    size_t p = s.rfind(')');
    if (p == std::string::npos) return;
    for (int i = 0; i < 20 && p != std::string::npos; i++) p = s.find(' ', p + 1);  // (the start time is the 22nd field, the 20th after the name)
    timespec ts{};
    const long hz = sysconf(_SC_CLK_TCK);
    if (p == std::string::npos || hz <= 0 || clock_gettime(CLOCK_BOOTTIME, &ts) != 0) return;
    const double began = std::strtod(s.c_str() + p + 1, nullptr) * 1000.0 / hz;
    std::fprintf(stderr, "rei-lock: %8.0f ms  before main (exec and dynamic linking, to the nearest %ld ms)\n", ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6 - began, 1000 / hz);
}

std::string assetsDir() {
    if (const char* e = std::getenv("REI_ASSETS"); e && *e) return e;
    char buf[4096];
    const ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n > 0) {
        std::string p(buf, n);
        for (int i = 0; i < 2; i++) p = p.substr(0, p.rfind('/'));
        if (access((p + "/assets").c_str(), R_OK) == 0) return p + "/assets";
    }
    const char* d = std::getenv("XDG_DATA_HOME");
    const std::string data = d && *d ? d : homeDir() + "/.local/share";
    return data + "/rei/runtime/assets";  // installed files (the user's settings stay one level up)
}
std::map<std::string, Color, std::less<>> g_colors;  // transparent lookup: no temporary string
std::string g_iconStyle = "filled-color";
void loadColors() {
    std::ifstream f(stateDir() + "/generated/colors.json");
    std::string line;
    while (std::getline(f, line)) {
        const size_t q1 = line.find('"');
        const size_t q2 = q1 == std::string::npos ? q1 : line.find('"', q1 + 1);
        const size_t h = line.find('#', q2 == std::string::npos ? 0 : q2);
        if (q2 == std::string::npos || h == std::string::npos || line.size() < h + 7) continue;
        const unsigned v = static_cast<unsigned>(std::strtoul(line.substr(h + 1, 6).c_str(), nullptr, 16));
        g_colors[line.substr(q1 + 1, q2 - q1 - 1)] = {((v >> 16) & 255) / 255.0, ((v >> 8) & 255) / 255.0, (v & 255) / 255.0};
    }
    std::ifstream cf(configPath());
    std::stringstream cs;
    cs << cf.rdbuf();
    const std::string ct = cs.str();
    std::string uiBg, colorMode;
    jsonValue(ct, "uiBackground", uiBg);
    jsonValue(ct, "colorMode", colorMode);
    const bool light = colorMode == "light";
    if (light && uiBg == "white")
        for (const char* n : {"background", "surface", "surface_container_lowest"}) g_colors[n] = {1, 1, 1};
    if (!light && uiBg == "oled") {
        for (const char* n : {"background", "surface", "surface_dim", "surface_container_lowest"}) g_colors[n] = {0, 0, 0};
        for (const char* n : {"surface_container_low", "surface_container", "surface_container_high", "surface_container_highest", "surface_variant", "surface_bright"}) {
            auto it = g_colors.find(n);
            if (it != g_colors.end()) it->second = {it->second.r * kOledSurfaceLift, it->second.g * kOledSurfaceLift, it->second.b * kOledSurfaceLift};
        }
    }
}
Color themeColor(const std::string& n, const Color& fallback) {
    if (n.size() == 7 && n[0] == '#') {  // a color of your own, like #1e1e2e
        const unsigned v = static_cast<unsigned>(std::strtoul(n.c_str() + 1, nullptr, 16));
        return {((v >> 16) & 255) / 255.0, ((v >> 8) & 255) / 255.0, (v & 255) / 255.0};
    }
    auto it = g_colors.find(n);
    return it != g_colors.end() ? it->second : fallback;
}

struct Profile {
    std::string name, user;
    cairo_surface_t* avatar = nullptr;
} g_profile;
constexpr int kAvatar = 96;

// ---- the pictures, kept decoded -----------------------------------------------------------------------------------------------------------
// Reading the wallpaper (and the avatar) from its PNG or JPEG is most of what a lock waits for before its first frame. So what loadCover() gives is
// written once to the cache folder, as the very pixels cairo paints, and the next lock reads them back: no decoding, no scaling. The file says which
// picture it came from (path, time, size), so another wallpaper, or the same file changed, is decoded again. Nothing stays in memory between locks.
// REI_LOCK_NOCACHE=1 turns it off (to compare).
struct PixHeader {
    char magic[8];
    uint32_t version, w, h, stride;
    uint64_t key;
};
constexpr char kPixMagic[8] = {'e', '4', 'l', 'o', 'c', 'k', 'p', 'x'};
constexpr uint32_t kPixVersion = 1;
constexpr const char* kBgPrefix = "lock-bg-";
constexpr const char* kPixSuffix = ".bgra";
bool g_pixCache = true;
std::atomic<int> g_pixWriting{0};  // the files being written now

// Which picture, at which size: 0 when the file is not there.
uint64_t sourceKey(const std::string& path, int w, int h) {
    struct stat st {};
    if (stat(path.c_str(), &st) != 0) return 0;
    uint64_t k = 1469598103934665603ull;  // (FNV-1a)
    const auto mix = [&k](const void* p, size_t n) {
        const auto* b = static_cast<const unsigned char*>(p);
        for (size_t i = 0; i < n; i++) k = (k ^ b[i]) * 1099511628211ull;
    };
    const int64_t facts[] = {int64_t(st.st_mtim.tv_sec), int64_t(st.st_mtim.tv_nsec), int64_t(st.st_size), int64_t(st.st_ino), w, h};
    mix(path.data(), path.size());
    mix(facts, sizeof facts);
    return k ? k : 1;
}

cairo_surface_t* readPixels(const std::string& file, uint64_t key, int w, int h) {
    const int fd = open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return nullptr;
    cairo_surface_t* s = nullptr;
    PixHeader hd{};
    struct stat st {};
    const int stride = cairo_format_stride_for_width(CAIRO_FORMAT_ARGB32, w);
    const size_t total = static_cast<size_t>(stride) * h;
    // (a file that is not whole, or of another picture or size, is not used: the size is checked before a byte of it is read into the picture)
    if (read(fd, &hd, sizeof hd) == static_cast<ssize_t>(sizeof hd) && std::memcmp(hd.magic, kPixMagic, sizeof kPixMagic) == 0 && hd.version == kPixVersion &&
        hd.w == static_cast<uint32_t>(w) && hd.h == static_cast<uint32_t>(h) && hd.stride == static_cast<uint32_t>(stride) && hd.key == key &&
        fstat(fd, &st) == 0 && static_cast<uint64_t>(st.st_size) == sizeof hd + total) {
        s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        size_t have = 0;
        if (cairo_surface_status(s) == CAIRO_STATUS_SUCCESS && cairo_image_surface_get_stride(s) == stride) {
            cairo_surface_flush(s);
            unsigned char* dst = cairo_image_surface_get_data(s);
            while (have < total) {
                const ssize_t n = read(fd, dst + have, total - have);
                if (n > 0) have += static_cast<size_t>(n);
                else if (n == 0 || errno != EINTR) break;
            }
            cairo_surface_mark_dirty(s);
        }
        if (have != total) { cairo_surface_destroy(s); s = nullptr; }
        else futimens(fd, nullptr);  // (used today: the ones no lock has read for a long time are removed, pruneBackgrounds)
    }
    close(fd);
    return s;
}

// The backgrounds of screen sizes that are no longer used (a monitor that is gone) do not stay for ever.
void pruneBackgrounds() {
    const std::string dir = cacheDir();
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    const time_t old = time(nullptr) - 60 * 24 * 3600;
    while (const dirent* e = readdir(d)) {
        const std::string n = e->d_name;
        if (n.rfind(kBgPrefix, 0) != 0 || n.size() < std::strlen(kPixSuffix) || n.compare(n.size() - std::strlen(kPixSuffix), std::string::npos, kPixSuffix) != 0) continue;
        struct stat st {};
        const std::string path = dir + "/" + n;
        if (lstat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_mtime < old) unlink(path.c_str());
    }
    closedir(d);
}

// Written beside and renamed over, so a lock never reads half a file. The surface is one that lives as long as the program (it is only read here).
void writePixels(const std::string& file, uint64_t key, cairo_surface_t* s) {
    const int w = cairo_image_surface_get_width(s), h = cairo_image_surface_get_height(s), stride = cairo_image_surface_get_stride(s);
    const unsigned char* px = cairo_image_surface_get_data(s);
    if (!px || w <= 0 || h <= 0) return;
    mkdir(cacheDir().c_str(), 0755);
    const std::string tmp = file + ".tmp";
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return;
    PixHeader hd{};
    std::memcpy(hd.magic, kPixMagic, sizeof kPixMagic);
    hd.version = kPixVersion;
    hd.w = static_cast<uint32_t>(w);
    hd.h = static_cast<uint32_t>(h);
    hd.stride = static_cast<uint32_t>(stride);
    hd.key = key;
    const auto all = [fd](const void* p, size_t n) {
        const auto* b = static_cast<const unsigned char*>(p);
        while (n > 0) {
            const ssize_t k = write(fd, b, n);
            if (k > 0) { b += k; n -= static_cast<size_t>(k); }
            else if (k < 0 && errno == EINTR) continue;
            else return false;
        }
        return true;
    };
    const bool ok = all(&hd, sizeof hd) && all(px, static_cast<size_t>(stride) * h);
    if (close(fd) != 0 || !ok || rename(tmp.c_str(), file.c_str()) != 0) unlink(tmp.c_str());
}

// loadCover(), from the file of the last time when it is the same picture; decoded, and kept for the next time, when it is not.
cairo_surface_t* cachedCover(const std::string& path, int w, int h, const std::string& file, bool* decoded = nullptr) {
    const uint64_t key = g_pixCache ? sourceKey(path, w, h) : 0;
    if (decoded) *decoded = true;
    if (key)
        if (cairo_surface_t* s = readPixels(file, key, w, h)) {
            if (decoded) *decoded = false;
            return s;
        }
    cairo_surface_t* s = loadCover(path, w, h);
    if (s && key) {
        cairo_surface_flush(s);
        // (beside the first frame, which does not wait for it; a thread that cannot be made only means the picture is decoded again the next time)
        g_pixWriting++;
        try {
            std::thread([file, key, s]() { writePixels(file, key, s); pruneBackgrounds(); g_pixWriting--; }).detach();
        } catch (...) { g_pixWriting--; }
    }
    return s;
}
// The files are whole before the program ends (the modes that paint and leave; a lock lasts far longer than the writing).
void joinPixWriters() {
    while (g_pixWriting > 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
}

void loadProfile() {
    const std::string ii = readFile(homeDir() + "/.config/illogical-impulse/config.json");
    std::string pic, own, display;
    jsonValue(readFile(configPath()), "avatarPicture", own);
    jsonValue(ii, "avatarPicture", pic);
    jsonValue(readFile(configPath()), "displayName", display);  // (the display name of Settings > Profile)
    std::string st;
    if (jsonValue(readFile(configPath()), "iconStyle", st) && st == "line-duotone") g_iconStyle = "line-duotone";
    else g_iconStyle = "filled-color";
    const passwd* pw = getpwuid(getuid());
    g_profile.user = pw ? pw->pw_name : "";
    g_profile.name = identity::displayName(display, g_profile.user);
    for (const std::string& c : {own, pic, homeDir() + "/.face", homeDir() + "/.face.icon"})
        if (!c.empty() && access(c.c_str(), R_OK) == 0) { g_profile.avatar = cachedCover(c, kAvatar, kAvatar, cacheDir() + "/lock-avatar" + kPixSuffix); break; }
}

int g_wake[2] = {-1, -1};
std::atomic<bool> g_keyringPending{false};  // the keyring unlock of the accepted password is still running
static volatile sig_atomic_t g_term = 0;
static void onTerm(int) { g_term = 1; if (g_wake[1] >= 0) { const char b = 'q'; (void)!write(g_wake[1], &b, 1); } }

static std::string g_prevPowerProfile;
static std::thread g_powerThread;

static std::string runCmdOut(const std::string& cmd) {
    std::string out;
    if (FILE* f = popen(cmd.c_str(), "r")) {
        char buf[256];
        while (fgets(buf, sizeof buf, f)) out += buf;
        pclose(f);
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) out.pop_back();
    return out;
}
static bool safeProfileName(const std::string& s) {
    return !s.empty() && s.size() < 64 &&
           std::all_of(s.begin(), s.end(), [](unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; });
}
static void applyPowerSaverOnLock() {
    g_powerThread = std::thread([] {
        const std::string cur = runCmdOut("powerprofilesctl get 2>/dev/null");
        if (!safeProfileName(cur) || cur == "power-saver") return;
        if (std::system("powerprofilesctl set power-saver >/dev/null 2>&1") == 0) g_prevPowerProfile = cur;
    });
}
static void restorePowerProfile() {
    if (g_powerThread.joinable()) g_powerThread.join();
    if (!safeProfileName(g_prevPowerProfile)) return;
    const std::string prev = g_prevPowerProfile;
    g_prevPowerProfile.clear();
    std::system(("powerprofilesctl set " + prev + " >/dev/null 2>&1").c_str());
}

int pamConv(int n, const pam_message** msg, pam_response** resp, void* data) {
    auto* pw = static_cast<const std::string*>(data);
    auto* r = static_cast<pam_response*>(calloc(n, sizeof(pam_response)));
    if (!r) return PAM_BUF_ERR;
    for (int i = 0; i < n; i++)
        if (msg[i]->msg_style == PAM_PROMPT_ECHO_OFF || msg[i]->msg_style == PAM_PROMPT_ECHO_ON) r[i].resp = strdup(pw->c_str());
    *resp = r;
    return PAM_SUCCESS;
}

bool loginKeyringUnlocked() {
    FILE* pipe = popen("busctl --user --timeout=2s get-property org.freedesktop.secrets "
                       "/org/freedesktop/secrets/collection/login org.freedesktop.Secret.Collection Locked 2>/dev/null", "r");
    if (!pipe) return false;
    char state[32]{};
    const bool unlocked = std::fgets(state, sizeof state, pipe) && std::strcmp(state, "b false\n") == 0;
    return pclose(pipe) == 0 && unlocked;
}

enum class KeyringUnlock { Unavailable, Failed, Accepted };

KeyringUnlock unlockKeyringAt(const std::string& path, const std::string& password) {
    sockaddr_un address{};
    struct stat info{};
    if (path.size() >= sizeof address.sun_path || lstat(path.c_str(), &info) != 0 ||
        !S_ISSOCK(info.st_mode) || info.st_uid != geteuid())
        return KeyringUnlock::Unavailable;
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return KeyringUnlock::Unavailable;

    const timeval timeout{2, 0};
    ucred peer{};
    socklen_t peerSize = sizeof peer;
    if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout) != 0 ||
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) != 0 ||
        connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0 ||
        getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &peerSize) != 0 || peer.uid != geteuid()) {
        close(fd);
        return KeyringUnlock::Unavailable;
    }

    const auto sendAll = [fd](const void* data, size_t size) {
        auto* bytes = static_cast<const char*>(data);
        while (size > 0) {
            const ssize_t sent = send(fd, bytes, size, MSG_NOSIGNAL);
            if (sent < 0 && errno == EINTR) continue;
            if (sent <= 0) return false;
            bytes += sent;
            size -= sent;
        }
        return true;
    };

    // GNOME Keyring's PAM control protocol starts with a credentials byte,
    // followed by a big-endian packet containing the unlock opcode and password.
    constexpr uint32_t unlockOp = 1, success = 0;
    const uint32_t passwordSize = static_cast<uint32_t>(password.size());
    const uint32_t request[] = {htonl(12 + passwordSize), htonl(unlockOp), htonl(passwordSize)};
    uint32_t reply[2]{};
    const char credentials = 0;
    const bool accepted = sendAll(&credentials, 1) && sendAll(request, sizeof request) &&
        sendAll(password.data(), password.size()) &&
        recv(fd, reply, sizeof reply, MSG_WAITALL) == sizeof reply &&
        ntohl(reply[0]) == sizeof reply && ntohl(reply[1]) == success;
    close(fd);
    return accepted ? KeyringUnlock::Accepted : KeyringUnlock::Failed;
}

void unlockKeyring(const std::string& password) {
    std::string cfg;
    jsonValue(readFile(configPath()), "unlockKeyring", cfg);
    if (cfg == "0") return;

    const char* control = std::getenv("GNOME_KEYRING_CONTROL");
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    std::vector<std::string> candidates;
    if (control && *control) candidates.push_back(std::string(control) + "/control");
    if (runtime && *runtime) candidates.push_back(std::string(runtime) + "/keyring/control");
    bool hasSock = false;
    struct stat st {};
    for (const auto& p : candidates)
        if (lstat(p.c_str(), &st) == 0 && S_ISSOCK(st.st_mode)) { hasSock = true; break; }
    if (!hasSock || loginKeyringUnlocked()) return;

    KeyringUnlock result = KeyringUnlock::Unavailable;
    for (const auto& p : candidates) {
        result = unlockKeyringAt(p, password);
        if (result != KeyringUnlock::Unavailable) break;
    }
    if (result != KeyringUnlock::Unavailable && (result != KeyringUnlock::Accepted || !loginKeyringUnlocked()))
        std::fprintf(stderr, "rei-lock: GNOME login keyring could not be unlocked\n");
}

bool pamCheck(const std::string& user, std::string password, const std::function<void(bool)>& onResult = {}) {
    pam_conv conv = {pamConv, &password};
    pam_handle_t* h = nullptr;
    bool ok = false;
    int startRc = PAM_SYSTEM_ERR;
    if (access("/etc/pam.d/rei-lock", R_OK) == 0) {
        startRc = pam_start("rei-lock", user.c_str(), &conv, &h);
    } else {
        // Last resort: the native system-local-login service (no pam_securetty; the "login" service rejects Wayland lockers).
        startRc = pam_start("system-local-login", user.c_str(), &conv, &h);
    }
    if (startRc == PAM_SUCCESS && h) {
        int rc = pam_authenticate(h, 0);
        if (rc == PAM_SUCCESS) {  // an expired-password account still unlocks (changing it needs a login), anything else fails
            const int acct = pam_acct_mgmt(h, 0);
            if (acct != PAM_SUCCESS && acct != PAM_NEW_AUTHTOK_REQD)
                std::fprintf(stderr, "rei-lock: PAM account check failed (%d: %s) for user %s\n", acct, pam_strerror(h, acct), user.c_str());
            rc = (acct == PAM_SUCCESS || acct == PAM_NEW_AUTHTOK_REQD) ? PAM_SUCCESS : acct;
        } else if (rc != PAM_AUTH_ERR) {
            std::fprintf(stderr, "rei-lock: PAM auth failed (%d: %s) for user %s\n", rc, pam_strerror(h, rc), user.c_str());
        }
        ok = rc == PAM_SUCCESS;
        pam_end(h, ok ? PAM_SUCCESS : PAM_AUTH_ERR);
        if (onResult) onResult(ok);  // (unlock starts now: the keyring below can be slow and is waited for at exit)
        if (ok) {
            g_keyringPending = true;
            unlockKeyring(password);
            g_keyringPending = false;
        }
    } else {
        std::fprintf(stderr, "rei-lock: PAM start failed (%d) for user %s\n", startRc, user.c_str());
        if (onResult) onResult(false);
    }
    explicit_bzero(password.data(), password.size());
    return ok;
}

// ---- fingerprint ------------------------------------------------------------------------------------------------------------------------
// Like the password, through PAM, but with its own stack (`auth sufficient pam_fprintd.so`) so the finger is waited for while the password can
// still be typed. It is used only when fprintd lists an enrolled finger for the user (`fprintd-list`): without fprintd or without a finger enrolled nothing changes.
// The stack is a file in XDG_RUNTIME_DIR read with pam_start_confdir, so nothing is needed in /etc/pam.d.
int fpConv(int n, const pam_message**, pam_response** resp, void*) {
    *resp = static_cast<pam_response*>(calloc(n, sizeof(pam_response)));  // (the messages only say "place your finger"; there is nothing to answer)
    return *resp ? PAM_SUCCESS : PAM_BUF_ERR;
}

constexpr const char* kFpService = "rei-fprintd";

std::string fpConfDir() {
    const char* rt = std::getenv("XDG_RUNTIME_DIR");
    if (!rt || !*rt) return "";
    const std::string dir = std::string(rt) + "/rei-lock-pam";
    ::mkdir(dir.c_str(), 0700);
    // (the name of the file is all lowercase: libpam lowercases the service name before it looks for the file, so a name with capitals is never found
    // and pam_start fails with "no default config other")
    // O_NOFOLLOW: a same-uid symlink planted here must not redirect the stack PAM will load at unlock.
    const std::string file = dir + "/" + kFpService;
    int fd = open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (fd < 0 && errno == ELOOP) { unlink(file.c_str()); fd = open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600); }
    if (fd < 0) return "";
    struct stat st {};
    if (fstat(fd, &st) != 0 || st.st_uid != geteuid()) { close(fd); return ""; }
    const char* content =
        access("/etc/pam.d/system-local-login", R_OK) == 0
            ? "auth sufficient pam_fprintd.so\nauth required pam_deny.so\naccount include system-local-login\n"
        : access("/etc/pam.d/system-auth", R_OK) == 0
            ? "auth sufficient pam_fprintd.so\nauth required pam_deny.so\naccount include system-auth\n"
            : "auth sufficient pam_fprintd.so\nauth required pam_deny.so\naccount required pam_unix.so\n";
    const bool wrote = write(fd, content, std::strlen(content)) == static_cast<ssize_t>(std::strlen(content));
    close(fd);
    return wrote ? dir : "";
}

// Where the module of fprintd is, if it is installed (the distros keep PAM modules in different folders).
std::string fpModule() {
    for (const char* d : {"/usr/lib/security", "/lib/security", "/usr/lib64/security", "/lib64/security", "/usr/lib/x86_64-linux-gnu/security", "/lib/x86_64-linux-gnu/security",
                          "/usr/lib/aarch64-linux-gnu/security", "/lib/aarch64-linux-gnu/security"}) {
        const std::string path = std::string(d) + "/pam_fprintd.so";
        if (access(path.c_str(), R_OK) == 0) return path;
    }
    return "";
}

bool fpEnrolled(const std::string& user) {
    std::string quoted = "'";
    for (const char c : user) { if (c == '\'') quoted += "'\\''"; else quoted += c; }
    quoted += "'";
    std::string out;
    if (FILE* f = popen(("timeout 4 fprintd-list " + quoted + " 2>/dev/null").c_str(), "r")) {
        char buf[512];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0 && out.size() < 4096) out.append(buf, n);
        pclose(f);
    }
    return out.find("ingerprints for user") != std::string::npos;  // ("Fingerprints for user ...:" lists them; spelled so, it is not taken for a text of the interface)
}

// One try waits for a finger (pam_fprintd gives up after its own timeout); after a miss or a timeout it tries again.
void fingerprintLoop(std::string user);
void startFingerprint() {
    const std::string user = g_profile.user;
    std::thread([user]() { fingerprintLoop(user); }).detach();
}

void fingerprintGlyph(cairo_t* cr, double cx, double cy, double size, const Color& c, double alpha) {
    cairo_save(cr);
    cairo_translate(cr, cx - size / 2, cy - size / 2);
    cairo_scale(cr, size / 24, size / 24);
    cairo_set_source_rgba(cr, c.r, c.g, c.b, alpha);
    cairo_set_line_width(cr, 1.45);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);

    // The ridges curve around the center and trail downward at different lengths.
    cairo_move_to(cr, 3.6, 8.4);
    cairo_curve_to(cr, 5.2, 2.9, 11.8, 0.9, 16.4, 3.6);
    cairo_curve_to(cr, 20.4, 5.9, 21.2, 9.1, 20.8, 13.4);
    cairo_move_to(cr, 3.3, 11.7);
    cairo_curve_to(cr, 3.3, 14.1, 3.1, 15.8, 2.6, 17.2);
    cairo_move_to(cr, 5.7, 19.2);
    cairo_curve_to(cr, 6.8, 16.4, 6.4, 14.4, 6.5, 11.6);
    cairo_curve_to(cr, 6.5, 8.3, 8.5, 5.9, 11.9, 5.9);
    cairo_curve_to(cr, 15.2, 5.9, 17.6, 8.5, 17.6, 11.6);
    cairo_curve_to(cr, 17.7, 14.8, 17.4, 17.8, 16.4, 21.1);
    cairo_move_to(cr, 20.5, 16.4);
    cairo_curve_to(cr, 20.4, 17.5, 20.2, 18.4, 19.9, 19.3);
    cairo_move_to(cr, 9.1, 21);
    cairo_curve_to(cr, 10.1, 17.9, 9.9, 15.2, 9.9, 11.8);
    cairo_curve_to(cr, 9.9, 8.7, 14.3, 8.5, 14.3, 11.8);
    cairo_curve_to(cr, 14.4, 13.1, 14.3, 14.4, 14.2, 15.6);
    cairo_move_to(cr, 13.8, 18.5);
    cairo_curve_to(cr, 13.6, 19.8, 13.2, 21, 12.8, 22);
    cairo_stroke(cr);
    cairo_restore(cr);
}

enum class LockAnim { None, SplitH, SplitV, Shape, Zoom };

struct Output {
    wl_output* output = nullptr;
    uint32_t name = 0;
    std::string connector;
    bool fullLockScreen = true, wallpaperDrawn = false;
    wl_surface* surface = nullptr;
    hidpi::SurfaceScale scale;
    ext_session_lock_surface_v1* lockSurface = nullptr;
    wl_surface* revealSurface = nullptr;
    zwlr_layer_surface_v1* revealLayer = nullptr;
    hidpi::SurfaceScale revealScale;
    wl_callback* revealFrame = nullptr;
    int revealW = 0, revealH = 0;
    bool revealReady = false;
    int w = 0, h = 0;
    bool configured = false;
    cairo_surface_t* cache = nullptr;  // the lock screen painted once, while it animates
    int cacheW = 0, cacheH = 0;
    bool cacheDirty = true, framePending = false;
    wl_callback* frameCb = nullptr;
    std::chrono::steady_clock::time_point frameAt;
};

struct App {
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    wp_viewporter* viewporter = nullptr;
    wp_fractional_scale_manager_v1* fscaleMgr = nullptr;
    wl_seat* seat = nullptr;
    wl_keyboard* keyboard = nullptr;
    wl_pointer* pointer = nullptr;
    ext_session_lock_manager_v1* manager = nullptr;
    zwlr_layer_shell_v1* layerShell = nullptr;
    ext_session_lock_v1* lock = nullptr;
    std::vector<std::unique_ptr<Output>> outputs;
    std::vector<std::string> lockScreens;
    std::string sharedWallpaper;
    monitor_wallpapers::Paths monitorWallpapers;
    bool clock24 = true;
    std::array<std::string, 2> clockPeriods{"AM", "PM"};
    xkb_context* xkbCtx = nullptr;
    xkb_keymap* keymap = nullptr;
    xkb_state* xkbState = nullptr;
    bool locked = false, finished = false, done = false;
    std::string password;
    enum { Idle, Checking, Wrong } status = Idle;
    std::atomic<bool> fingerprint{false};  // a reader with an enrolled finger was found: the finger unlocks too
    std::chrono::steady_clock::time_point lockedAt;
    LockAnim animMode = LockAnim::None;
    enum { AnimIdle, AnimEntering, AnimExiting } animPhase = AnimIdle;
    bool animStarted = false, unlocking = false;
    bool classicAnimation = false;
    bool entryShown = false, firstFrame = false;  // entryShown: the first frame of coming in was painted (its clock starts there)
    std::chrono::steady_clock::time_point animStart;
    double animSpeed = 1.0, shapeStart = 0;
    int refreshHz = 0;  // fastest panel's rate (wl_output modes): the lock animation ticks aim at it, not at a flat 30 ms
    std::string shapeName = "Cookie7Sided";
    lockgrid::State grid;
    bool pendingUnlock = false;
    bool dirty = false;
} g;

std::map<std::pair<std::string, std::string>, cairo_surface_t*> g_bgCache;
bool g_patternOn = false;
std::string g_patternStyle = "sunflower", g_patternBackground = "surface_container_low", g_patternColor = "primary";
int g_patternOpacity = 18, g_patternSpacing = 28, g_patternSize = 4;

// The still picture of the wallpaper at the size of a screen.
cairo_surface_t* stillBackground(int w, int h, const std::string& connector = {}) {
    const std::string size = std::to_string(w) + "x" + std::to_string(h);
    if (g_patternOn) {
        const std::string sig = "pattern:" + g_patternStyle + g_patternBackground + g_patternColor + std::to_string(g_patternOpacity) +
                                ":" + std::to_string(g_patternSpacing) + ":" + std::to_string(g_patternSize);
        const auto key = std::pair{sig, size};
        if (auto it = g_bgCache.find(key); it != g_bgCache.end()) return it->second;
        cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        cairo_t* cr = mkcr(surf);
        const Color bg = themeColor(g_patternBackground, {0.1, 0.1, 0.12}), fg = themeColor(g_patternColor, {0.8, 0.8, 0.9});
        cairo_set_source_rgb(cr, bg.r, bg.g, bg.b);
        cairo_paint(cr);
        pattern::paint(cr, 0, 0, w, h, g_patternStyle, g_patternSpacing, g_patternSize, fg.r, fg.g, fg.b, g_patternOpacity / 100.0);
        cairo_destroy(cr);
        g_bgCache[key] = surf;
        return surf;
    }
    const auto& path = monitor_wallpapers::resolve(g.monitorWallpapers, connector, g.sharedWallpaper);
    const auto key = std::pair{path, size};
    if (auto it = g_bgCache.find(key); it != g_bgCache.end()) return it->second;
    std::string cacheKey = size;
    if (path != g.sharedWallpaper) cacheKey += "-" + std::to_string(std::hash<std::string>{}(connector));
    bool decoded = true;
    cairo_surface_t* small = path.empty() ? nullptr : cachedCover(path, w, h, cacheDir() + "/" + kBgPrefix + cacheKey + kPixSuffix, &decoded);
    g_bgCache[key] = small;
    mark(!small ? "wallpaper: none" : decoded ? "wallpaper ready (decoded from the picture)" : "wallpaper ready (read from the cache)");
    return small;
}

// `rei-lock --warm`: after the wallpaper changed, decodes it once for every screen size a lock has used, so the next lock finds it ready.
void warmBackgrounds() {
    std::vector<std::pair<int, int>> sizes;
    if (DIR* d = opendir(cacheDir().c_str())) {
        while (const dirent* e = readdir(d)) {
            int w = 0, h = 0, end = 0;
            const std::string format = std::string(kBgPrefix) + "%dx%d" + kPixSuffix + "%n";
            if (std::sscanf(e->d_name, format.c_str(), &w, &h, &end) == 2 && end > 0 && e->d_name[end] == 0 && w > 0 && h > 0 && w <= 16384 && h <= 16384) sizes.emplace_back(w, h);
        }
        closedir(d);
    }
    for (const auto& [w, h] : sizes) stillBackground(w, h);
}

void onBufferRelease(void*, wl_buffer* b) { wl_buffer_destroy(b); }
const wl_buffer_listener kBufferListener = {onBufferRelease};

// ---- Material UI lock screen rendering & helpers -------------------------------------------------------------------------------
lockgrid::ThemePalette buildLockPalette() {
    lockgrid::ThemePalette p;
    const Color bg = themeColor("background", {0x1e / 255.0, 0x1e / 255.0, 0x2e / 255.0});
    const Color surfDim = themeColor("surface_dim", {0x11 / 255.0, 0x11 / 255.0, 0x1b / 255.0});
    const Color surfLowest = themeColor("surface_container_lowest", surfDim);
    const Color surfLow = themeColor("surface_container_low", bg);
    const Color surfCont = themeColor("surface_container", {0x31 / 255.0, 0x32 / 255.0, 0x44 / 255.0});
    const Color surfHigh = themeColor("surface_container_high", {0x45 / 255.0, 0x47 / 255.0, 0x5a / 255.0});
    const Color surfBright = themeColor("surface_bright", surfHigh);
    const Color primary = themeColor("primary", {0xcb / 255.0, 0xa6 / 255.0, 0xf7 / 255.0});
    const Color primCont = themeColor("primary_container", {0x52 / 255.0, 0x47 / 255.0, 0x6a / 255.0});
    const Color onPrimCont = themeColor("on_primary_container", {0xcd / 255.0, 0xd6 / 255.0, 0xf4 / 255.0});
    const Color secondary = themeColor("secondary", {0x89 / 255.0, 0xb4 / 255.0, 0xfa / 255.0});
    const Color onSecondary = themeColor("on_secondary", {0x11 / 255.0, 0x11 / 255.0, 0x1b / 255.0});
    const Color tertiary = themeColor("tertiary", {0xf5 / 255.0, 0xc2 / 255.0, 0xe7 / 255.0});
    const Color onTertiary = themeColor("on_tertiary", {0x11 / 255.0, 0x11 / 255.0, 0x1b / 255.0});
    const Color err = themeColor("error", {0xf3 / 255.0, 0x8b / 255.0, 0xa8 / 255.0});
    const Color onErr = themeColor("on_error", {0x11 / 255.0, 0x11 / 255.0, 0x1b / 255.0});
    const Color outline = themeColor("outline", {0x6c / 255.0, 0x70 / 255.0, 0x86 / 255.0});
    const Color onSurf = themeColor("on_surface", {0xcd / 255.0, 0xd6 / 255.0, 0xf4 / 255.0});

    // Two tones of the theme's own background: darkest at the top, a hint of surface at the bottom.
    p.bgTop = surfLowest;
    p.bgBottom = lockgrid::lerpColor(surfDim, surfCont, 0.40);
    p.bgMid = lockgrid::lerpColor(p.bgTop, p.bgBottom, 0.5);
    p.bgAccent = lockgrid::lerpColor(surfLow, surfCont, 0.5);

    p.tileIdleFill = surfLow;
    p.tileBorder = outline;
    p.idleDot = primary;
    p.bgHexLine = lockgrid::lerpColor(outline, p.bgTop, 0.25);
    p.bgHexAlpha = 0.12;

    p.activeFill = tertiary;
    p.activeDot = onTertiary;

    p.settledFill = primCont;
    p.settledIcon = onPrimCont;

    p.errorFill = err;
    p.errorIcon = onErr;

    p.unlockFill = secondary;
    p.unlockIcon = onSecondary;

    p.textPrimary = onSurf;
    p.badgeFill = primCont;
    p.badgeText = onPrimCont;
    p.badgeBorder = primary;

    p.btnFill = lockgrid::lerpColor(p.bgMid, p.bgAccent, (0.50 - 0.36) / (0.72 - 0.36));
    p.btnHover = surfBright;
    p.btnCircle = primCont;
    p.btnIcon = onPrimCont;
    return p;
}

// Filled-color SVG icon from assets/icons/filled-color/<name>.svg, tinted like the rest of the icon system.
bool drawAssetIcon(cairo_t* cr, const std::string& name, double cx, double cy, int size, const Color& c, double alpha) {
    if (size <= 0 || alpha <= 0.001) return false;
    static std::map<std::string, cairo_surface_t*> cache;
    static std::map<std::string, RsvgHandle*> handles;
    const int px = hidpi::bufferExtent(size, hidpi::scaleOf(cr));
    const std::string key = name + "|" + std::to_string(px);
    cairo_surface_t* mask = nullptr;
    if (auto it = cache.find(key); it != cache.end()) {
        mask = it->second;
    } else {
        RsvgHandle*& h = handles[name];
        if (!h) h = rsvg_handle_new_from_file((assetsDir() + "/icons/filled-color/" + name + ".svg").c_str(), nullptr);
        if (h) {
            mask = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
            cairo_t* mcr = cairo_create(mask);
            RsvgRectangle vp = {0, 0, double(px), double(px)};
            rsvg_handle_render_document(h, mcr, &vp, nullptr);
            cairo_destroy(mcr);
        }
        cache[key] = mask;
    }
    if (!mask) return false;
    src(cr, c, alpha);
    const double x = cx - size * 0.5, y = cy - size * 0.5;
    if (px == size) {
        cairo_mask_surface(cr, mask, x, y);
    } else {
        cairo_save(cr);
        cairo_translate(cr, x, y);
        cairo_scale(cr, double(size) / px, double(size) / px);
        cairo_mask_surface(cr, mask, 0, 0);
        cairo_restore(cr);
    }
    return true;
}

void drawTileIcon(cairo_t* cr, lockgrid::IconKind kind, double cx, double cy, double scale, const Color& c, double alpha) {
    if (alpha <= 0.001) return;
    const char* name = "leaf";
    switch (kind) {
        case lockgrid::IconKind::Leaf: name = "leaf"; break;
        case lockgrid::IconKind::Sprout: name = "waterdrop"; break;
        case lockgrid::IconKind::Lilypad: name = "sun-2"; break;
        case lockgrid::IconKind::Hexagon: name = "flame"; break;
    }
    const int sz = std::max(16, static_cast<int>(std::round(34.0 * scale)));
    drawAssetIcon(cr, name, cx, cy, sz, c, alpha);
}

void drawSleepGlyph(cairo_t* cr, double cx, double cy, double scale, const Color& c) {
    const int sz = std::max(12, static_cast<int>(std::round(26.0 * scale)));
    if (drawAssetIcon(cr, "moon-sleep", cx, cy, sz, c, 0.95)) return;
    cairo_save(cr);
    cairo_translate(cr, cx, cy);
    cairo_scale(cr, scale, scale);
    src(cr, c, 0.95);
    cairo_set_line_width(cr, 1.9);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_new_sub_path(cr);
    cairo_arc(cr, 0.0, -4.5, 9.2, 0.22 * M_PI, 0.78 * M_PI);
    cairo_stroke(cr);
    cairo_restore(cr);
}

void drawPowerGlyph(cairo_t* cr, double cx, double cy, double scale, const Color& c) {
    const int sz = std::max(12, static_cast<int>(std::round(26.0 * scale)));
    if (drawAssetIcon(cr, "power", cx, cy, sz, c, 0.95)) return;
    cairo_save(cr);
    cairo_translate(cr, cx, cy);
    cairo_scale(cr, scale, scale);
    src(cr, c, 0.95);
    cairo_set_line_width(cr, 1.9);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_new_sub_path(cr);
    cairo_arc(cr, 0.0, 1.0, 7.6, -0.32 * M_PI, 1.32 * M_PI);
    cairo_stroke(cr);
    cairo_move_to(cr, 0.0, -8.5);
    cairo_line_to(cr, 0.0, -1.0);
    cairo_stroke(cr);
    cairo_restore(cr);
}

// The greeter's "Pixel" face: hours over minutes in the chunky display digits, each cut out of the one before,
// at three quarters of the greeter's size. x, y: top-left of the 276 x 264 design box; scale: its size on screen.
constexpr double kPixelNatW = 276, kPixelNatH = 264, kPixelClockScale = 0.6375;
void paintPixelClock(cairo_t* cr, const tm& lt, double x, double y, double scale) {
    const double nw = kPixelNatW, nh = kPixelNatH;
    const double tile = nw * 0.66, tileH = nh * 0.66, glyph = nh * 0.66, fringe = nw * 0.026;
    const double gx[4] = {0, nw * 0.30, 0, nw * 0.30};
    const double gy[4] = {nh * -0.04, nh * -0.04, nh * 0.42, nh * 0.42};
    char hm[8];
    std::snprintf(hm, sizeof hm, "%02d%02d", g.clock24 ? lt.tm_hour : (lt.tm_hour % 12 == 0 ? 12 : lt.tm_hour % 12), lt.tm_min);
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, scale, scale);
    PangoLayout* layout = pango_cairo_create_layout(cr);
    PangoFontDescription* fd = pango_font_description_new();
    pango_font_description_set_family(fd, kDisplayFamily);
    pango_font_description_set_weight(fd, static_cast<PangoWeight>(1000));
    pango_font_description_set_variations(fd, "wght=1000");
    pango_font_description_set_absolute_size(fd, glyph * PANGO_SCALE);
    pango_layout_set_font_description(layout, fd);
    pango_font_description_free(fd);
    const auto digitPath = [&](int i) {
        const char one[2] = {hm[i], 0};
        pango_layout_set_text(layout, one, -1);
        int lw = 0, lh = 0;
        pango_layout_get_pixel_size(layout, &lw, &lh);
        cairo_move_to(cr, gx[i] + (tile - lw) / 2.0, gy[i] + (tileH - lh) / 2.0);
        pango_cairo_layout_path(cr, layout);
    };
    const Color soft = themeColor("primary_container", {0x52 / 255.0, 0x47 / 255.0, 0x6a / 255.0});
    const Color bold = themeColor("primary", {0xcb / 255.0, 0xa6 / 255.0, 0xf7 / 255.0});
    cairo_push_group(cr);
    for (int i = 0; i < 4; i++) {
        if (i > 0) {
            digitPath(i);
            cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
            cairo_set_line_width(cr, fringe * 2);
            cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
            cairo_stroke_preserve(cr);
            cairo_fill(cr);
            cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        }
        digitPath(i);
        src(cr, i == 0 || i == 3 ? soft : bold);
        cairo_fill(cr);
    }
    cairo_pop_group_to_source(cr);
    cairo_paint(cr);
    g_object_unref(layout);
    cairo_restore(cr);
}

std::map<std::string, cairo_surface_t*> g_bgGradCache;

cairo_surface_t* lockBackdropSurface(int W, int H, double sc, const lockgrid::ThemePalette& pal) {
    const int pw = hidpi::bufferExtent(W, sc), ph = hidpi::bufferExtent(H, sc);
    auto c8 = [](double v) { return static_cast<int>(std::round(std::clamp(v, 0.0, 1.0) * 255.0)); };
    const std::string key = std::to_string(W) + "x" + std::to_string(H) + "@" + std::to_string(pw) + "#" +
                            std::to_string(c8(pal.bgTop.r)) + "," + std::to_string(c8(pal.bgBottom.b)) + "," +
                            std::to_string(c8(pal.bgHexLine.g)) + "," + std::to_string(c8(pal.bgHexAlpha));
    if (auto it = g_bgGradCache.find(key); it != g_bgGradCache.end()) return it->second;

    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw, ph);
    if (!surfOk(s)) { if (s) cairo_surface_destroy(s); return nullptr; }
    cairo_surface_set_device_scale(s, sc, sc);
    cairo_t* cr = mkcr(s);

    // Smooth two-tone vertical gradient built strictly from the active theme's background colors.
    cairo_pattern_t* grad = cairo_pattern_create_linear(0.0, 0.0, 0.0, double(H));
    cairo_pattern_add_color_stop_rgb(grad, 0.0, pal.bgTop.r, pal.bgTop.g, pal.bgTop.b);
    cairo_pattern_add_color_stop_rgb(grad, 1.0, pal.bgBottom.r, pal.bgBottom.g, pal.bgBottom.b);
    cairo_set_source(cr, grad);
    cairo_paint(cr);
    cairo_pattern_destroy(grad);

    // Honeycomb over the whole screen on the input's own lattice; the password tiles are left out,
    // so they are the only hexagons that read as lit.
    const lockgrid::Layout l = lockgrid::computeLayout(W, H);
    src(cr, pal.bgHexLine, pal.bgHexAlpha);
    cairo_set_line_width(cr, std::max(1.0, l.scale));
    for (const lockgrid::HexCoord& h : lockgrid::backdropHexes(l)) {
        const lockgrid::Point c = l.tileCenter(h);
        pattern::roundedHex(cr, c.x, c.y, l.hexR, l.hexCorner);
        cairo_stroke(cr);
    }

    cairo_destroy(cr);
    g_bgGradCache[key] = s;
    return s;
}

void paintDimmedWallpaper(cairo_t* cr, int W, int H, const std::string&) {
    const double sc = hidpi::scaleOf(cr);
    const lockgrid::ThemePalette pal = buildLockPalette();
    if (cairo_surface_t* bg = lockBackdropSurface(W, H, sc, pal)) {
        cairo_save(cr);
        cairo_set_source_surface(cr, bg, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
    } else {
        src(cr, pal.bgTop, 1.0);
        cairo_paint(cr);
    }
}

enum { kBtnSleep = 100, kBtnPower = 101 };
int g_btnHover = -1;

// Runs a detached system power command (sleep / poweroff).
void runDetachedShell(const char* cmd) {
    const pid_t first = fork();
    if (first == 0) {
        if (fork() == 0) {
            const int nul = open("/dev/null", O_RDWR);
            if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); if (nul > 2) close(nul); }
            execl("/bin/sh", "sh", "-c", cmd, nullptr);
            _exit(127);
        }
        _exit(0);
    }
    if (first > 0) waitpid(first, nullptr, 0);
}

static int g_blankSec = 0;  // 0 = never blank
static std::chrono::steady_clock::time_point g_lastInput = std::chrono::steady_clock::now();
static bool g_blanked = false;

static void noteActivity() {
    g_lastInput = std::chrono::steady_clock::now();
    if (!g_blanked) return;
    g_blanked = false;
    for (auto& o : g.outputs) { o->cacheDirty = true; o->framePending = false; }
    g.dirty = true;
}

static void blankOutputs() {
    if (g_blanked || g_blankSec <= 0 || !g.lock) return;
    g_blanked = true;
    // Black frame only (no DPMS/wlopm): avoids a lingering "display off" system side effect if the lock dies.
    for (auto& o : g.outputs) {
        if (!o->configured || o->w <= 0 || o->h <= 0) continue;
        const double sc = o->scale.factor();
        hidpi::Frame hf;
        if (!hidpi::begin(hf, o->w, o->h, sc, "rei-lock")) continue;
        cairo_t* cr = mkcr(hf.surface);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_paint(cr);
        cairo_destroy(cr);
        wl_buffer* buffer = hidpi::buffer(hf, g.shm);
        if (!buffer) continue;
        wl_buffer_add_listener(buffer, &kBufferListener, nullptr);
        hidpi::present(o->surface, buffer, hf, o->scale);
    }
    wl_display_flush(g.display);
}

void paintFrame(cairo_t* cr, int W, int H, const std::string& connector = {}) {
    paintDimmedWallpaper(cr, W, H, connector);

    const lockgrid::ThemePalette pal = buildLockPalette();
    const lockgrid::Layout l = lockgrid::computeLayout(W, H);
    const auto nowTp = std::chrono::steady_clock::now();
    const lockgrid::GridVisual vis = g.grid.evaluate(pal, nowTp);
    const double bw = std::max(1.0, 1.25 * l.scale);

    // 1. Hostname, sleep and shutdown: three hexagons of the grid's size, near the screen edges.
    {
        auto controlHex = [&](const lockgrid::Point& c, bool hovered) {
            src(cr, hovered ? lockgrid::lerpColor(pal.badgeFill, pal.textPrimary, 0.14) : pal.badgeFill, 0.96);
            pattern::roundedHex(cr, c.x, c.y, l.hexR, l.hexCorner);
            cairo_fill(cr);
            pattern::roundedHex(cr, c.x, c.y, std::max(4.0, l.hexR - bw * 0.5), std::max(1.0, l.hexCorner - bw * 0.25));
            src(cr, pal.badgeBorder, hovered ? 0.95 : 0.65);
            cairo_set_line_width(cr, bw);
            cairo_stroke(cr);
        };

        const std::string uname = !g_profile.user.empty() ? g_profile.user : (!g_profile.name.empty() ? g_profile.name : "user");
        controlHex(l.hostHex, false);
        double fontPx = 18.0 * l.scale;
        const double maxW = l.hexW - 20.0 * l.scale;
        TextSize ts = text(cr, uname, 0, 0, fontPx, true, pal.badgeText, 1.0, false);
        if (ts.w > maxW) {
            fontPx *= maxW / ts.w;
            ts = text(cr, uname, 0, 0, fontPx, true, pal.badgeText, 1.0, false);
        }
        text(cr, uname, l.hostHex.x - ts.w * 0.5, l.hostHex.y - ts.h * 0.5, fontPx, true, pal.badgeText, 1.0, true);

        const lockgrid::Point sleepC{l.sleepBtn.x + l.sleepBtn.w * 0.5, l.cy};
        controlHex(sleepC, g_btnHover == kBtnSleep);
        drawSleepGlyph(cr, sleepC.x, sleepC.y, l.scale, pal.badgeText);

        const lockgrid::Point powerC{l.powerBtn.x + l.powerBtn.w * 0.5, l.cy};
        controlHex(powerC, g_btnHover == kBtnPower);
        drawPowerGlyph(cr, powerC.x, powerC.y, l.scale, pal.badgeText);
    }

    // 3. The time in the greeter's pixel digits, at the bottom edge opposite the hostname (no day or date).
    {
        const time_t now = time(nullptr);
        tm lt{};
        localtime_r(&now, &lt);
        const double clockScale = kPixelClockScale * l.scale;
        const double clockW = kPixelNatW * clockScale, clockH = kPixelNatH * clockScale;
        const double edgePad = std::max(0.0, l.hostHex.y - l.hexH * 0.5);  // the same margin the hostname hex keeps
        paintPixelClock(cr, lt, l.cx - clockW * 0.5, l.H - edgePad - clockH, clockScale);
    }

    // 3. Symmetrical 9-tile honeycomb hexagonal interactive grid.
    {
        for (int i = 0; i < lockgrid::kTileCount; i++) {
            const lockgrid::HexCoord hc = lockgrid::kTileOrder[i];
            const lockgrid::Point c = l.tileCenter(hc);
            const lockgrid::TileVisual& tv = vis.tiles[i];

            if (tv.fillAlpha > 0.005) {
                pattern::roundedHex(cr, c.x, c.y, l.hexR, l.hexCorner);
                src(cr, tv.fill, tv.fillAlpha);
                cairo_fill(cr);
            }

            pattern::roundedHex(cr, c.x, c.y, std::max(4.0, l.hexR - bw * 0.5), std::max(1.0, l.hexCorner - bw * 0.25));
            src(cr, vis.borderColor, vis.borderAlpha);
            cairo_set_line_width(cr, bw);
            cairo_stroke(cr);

            if (tv.showIcon && tv.iconAlpha > 0.005) {
                drawTileIcon(cr, tv.icon, c.x, c.y, l.scale, tv.iconColor, tv.iconAlpha);
            }
            if (tv.showDot && tv.dotAlpha > 0.005) {
                src(cr, tv.dotColor, tv.dotAlpha);
                cairo_arc(cr, c.x, c.y, 5.0 * l.scale, 0.0, 2.0 * M_PI);
                cairo_fill(cr);
            }
        }
    }

    // 5. Subtle fingerprint indicator below the cross grid only when enrolled.
    if (g.fingerprint && !g.pendingUnlock && !g.unlocking) {
        const double fy = l.gridY0 + l.gridH + 28.0 * l.scale;
        fingerprintGlyph(cr, l.cx, fy, 22.0 * l.scale, pal.idleDot, g.status == App::Checking ? 0.35 : 0.60);
    }
}

// ---- how the lock screen comes in and goes out (cfg lockAnimation) ----------------------------------------------------------------
double easeOutCubic(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return 1 - (1 - t) * (1 - t) * (1 - t);
}

// Zoom comes in with a short rebound and settles back.
double easeOutBack(double t) {
    const double c1 = g.classicAnimation ? 1.0 : 0.75, c3 = c1 + 1;
    t = std::clamp(t, 0.0, 1.0) - 1;
    return 1 + c3 * t * t * t + c1 * t * t;
}

double entryOpen(double t) {
    t = std::clamp(t, 0.0, 1.0);
    if (g.animMode == LockAnim::Zoom) return easeOutBack(t);
    if (g.classicAnimation && g.animMode == LockAnim::Shape)
        return std::min(1.0, t * t * (3 - 2 * t) * 1.15);
    return easeOutCubic(t);
}

double exitOpen(double t) {
    const double remaining = 1 - std::clamp(t, 0.0, 1.0);
    return g.classicAnimation ? easeOutCubic(remaining) : remaining * remaining;
}

double animDuration() {
    if (g.classicAnimation) {
        const double seconds = g.animMode == LockAnim::Shape ? 0.75 : g.animMode == LockAnim::Zoom ? 0.70 : 0.55;
        return seconds / g.animSpeed;
    }
    const bool exiting = g.animPhase == App::AnimExiting;
    switch (g.animMode) {
        case LockAnim::Shape: return (exiting ? 0.28 : 0.40) / g.animSpeed;
        case LockAnim::Zoom: return (exiting ? 0.19 : 0.38) / g.animSpeed;
        default: return (exiting ? 0.24 : 0.33) / g.animSpeed;
    }
}

double animOpen() {
    if (g.animPhase == App::AnimIdle) return 1;
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - g.animStart).count() / animDuration();
    return g.animPhase == App::AnimEntering ? entryOpen(t) : exitOpen(t);
}

constexpr double kSeamAlpha = 0;

void paintAnimationBackdrop(cairo_t* cr, int W, int H, const std::string& connector) {
    paintDimmedWallpaper(cr, W, H, connector);
}

// The frame (already painted in cache) as it shows when the animation is open of 0..1.
void compose(cairo_t* cr, int W, int H, cairo_surface_t* cache, double open,
             const std::string& connector = {}, bool liveDesktop = false) {
    if (!liveDesktop) paintAnimationBackdrop(cr, W, H, connector);
    if (g.animMode == LockAnim::SplitH || g.animMode == LockAnim::SplitV) {
        const bool horizontal = g.animMode == LockAnim::SplitH;  // (the halves are the top and the bottom one)
        const double len = horizontal ? H : W, off = (1 - open) * len / 2.0;
        auto half = [&](int k) {  // 0: top or left, 1: bottom or right
            const double d = k == 0 ? -off : off, o0 = k == 0 ? 0 : len / 2.0;
            const double x = horizontal ? 0 : o0 + d, y = horizontal ? o0 + d : 0;
            cairo_set_source_surface(cr, cache, horizontal ? 0 : d, horizontal ? d : 0);
            cairo_rectangle(cr, x, y, horizontal ? W : len / 2.0, horizontal ? len / 2.0 : H);
            cairo_fill(cr);
        };
        half(1);
        half(0);
        if (kSeamAlpha > 0 && off > 0.5) {
            const double a = kSeamAlpha * std::min(1.0, off / 60.0);
            for (int k = 0; k < 2; k++) {
                const double e = len / 2.0 + (k == 0 ? -off : off) - 1.5;
                cairo_set_source_rgba(cr, 1, 1, 1, a);
                if (horizontal) cairo_rectangle(cr, 0, e, W, 3); else cairo_rectangle(cr, e, 0, 3, H);
                cairo_fill(cr);
            }
        }
        return;
    }
    if (g.animMode == LockAnim::Zoom) {  // the lock screen settles from a bigger picture, fading in over the desktop (and the other way when it goes out)
        constexpr double kZoomFrom = 0.12;
        const double scale = 1 + kZoomFrom * (1 - open);
        const bool snappyExit = g.animPhase == App::AnimExiting && !g.classicAnimation;
        const double alpha = std::clamp(open * (snappyExit ? 1.0 : 1.6), 0.0, 1.0);
        cairo_save(cr);
        cairo_translate(cr, W / 2.0, H / 2.0);
        cairo_scale(cr, scale, scale);
        cairo_translate(cr, -W / 2.0, -H / 2.0);
        cairo_set_source_surface(cr, cache, 0, 0);
        cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);  // (the rebound goes under 1: the edge pixels fill what the picture no longer covers)
        cairo_paint_with_alpha(cr, alpha);
        cairo_restore(cr);
        return;
    }
    if (g.animMode == LockAnim::Shape) {
        const double full = std::hypot(double(W), double(H)) * 1.4, size = g.shapeStart + (full - g.shapeStart) * std::clamp(open, 0.0, 1.0);
        if (size < 2) return;
        cairo_save(cr);
        cairo_translate(cr, W / 2.0, H / 2.0);
        cairo_rotate(cr, (1 - open) * 0.6);
        shapes::path(cr, shapes::table(assetsDir()), g.shapeName, -size / 2, -size / 2, size);
        cairo_restore(cr);  // (the path keeps the rotation it was built with)
        cairo_clip(cr);
        cairo_set_source_surface(cr, cache, 0, 0);
        const double alpha = g.shapeStart > 0 ? std::clamp(open * 6.0, 0.0, 1.0) : 1.0;
        cairo_paint_with_alpha(cr, alpha);
    }
}

void frameDone(void* d, wl_callback* cb, uint32_t) {
    Output* o = static_cast<Output*>(d);
    o->framePending = false;
    o->frameCb = nullptr;
    wl_callback_destroy(cb);
}
const wl_callback_listener kFrameListener = {frameDone};

void refreshLockCache(Output& o, double sc, int pixelW) {
    if (!o.cache || o.cacheW != o.w || o.cacheH != o.h || o.cacheDirty || cairo_image_surface_get_width(o.cache) != pixelW) {
        if (o.cache) cairo_surface_destroy(o.cache);
        o.cache = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pixelW, hidpi::bufferExtent(o.h, sc));  // (at the buffer's pixels, painting in logical units)
        cairo_surface_set_device_scale(o.cache, sc, sc);
        cairo_t* cc = mkcr(o.cache);
        paintFrame(cc, o.w, o.h, o.connector);
        cairo_destroy(cc);
        o.cacheW = o.w;
        o.cacheH = o.h;
        o.cacheDirty = false;
    }
}

void draw(Output& o, bool force = true) {
    if (!g.lock || !o.configured || o.w <= 0 || o.h <= 0) return;
    if (g_blanked) return;
    if (!o.fullLockScreen && o.wallpaperDrawn) return;
    const bool animating = o.fullLockScreen && g.animPhase != App::AnimIdle;
    if ((animating || !force) && o.framePending) return;  // wait for compositor frame callback during continuous animation
    const int W = o.w, H = o.h;
    const double sc = o.scale.factor();
    hidpi::Frame hf;
    if (!hidpi::begin(hf, W, H, sc, "rei-lock")) return;
    cairo_t* cr = mkcr(hf.surface);

    if (!o.fullLockScreen) {
        paintDimmedWallpaper(cr, W, H, o.connector);
    } else if (animating) {
        refreshLockCache(o, sc, hf.pw);
        // The animation of coming in begins with the first frame that is shown, and not when the screen was ready: what it took to paint that frame
        // (the wallpaper, the type) is not taken from it.
        if (g.animPhase == App::AnimEntering && !g.entryShown) { g.entryShown = true; g.animStart = std::chrono::steady_clock::now(); }
        compose(cr, W, H, o.cache, animOpen(), o.connector);
    } else {
        paintFrame(cr, W, H, o.connector);
    }

    cairo_destroy(cr);
    if (!g.firstFrame) mark("first frame painted");
    wl_buffer* buffer = hidpi::buffer(hf, g.shm);
    if (!buffer) return;
    wl_buffer_add_listener(buffer, &kBufferListener, nullptr);
    // Frame callback only while animating/grid-updating: an idle static screen must not wake the loop every compositor frame.
    if (o.fullLockScreen && !o.framePending && (animating || !force || g.pendingUnlock)) {
        o.framePending = true;
        o.frameAt = std::chrono::steady_clock::now();
        o.frameCb = wl_surface_frame(o.surface);
        wl_callback_add_listener(o.frameCb, &kFrameListener, &o);
    }
    hidpi::present(o.surface, buffer, hf, o.scale);
    if (!g.firstFrame) { g.firstFrame = true; mark("first frame committed"); }
    o.wallpaperDrawn = !o.fullLockScreen;
}
void drawAll(bool force = true) { for (auto& o : g.outputs) draw(*o, force); }

void updateLockOutputs() {
    const auto selected = [](const Output& output) {
        return !output.connector.empty() && std::find(g.lockScreens.begin(), g.lockScreens.end(), output.connector) != g.lockScreens.end();
    };
    const bool matched = std::any_of(g.outputs.begin(), g.outputs.end(), [&](const auto& output) { return selected(*output); });
    for (auto& output : g.outputs) {
        const bool fullLockScreen = !matched || output->connector.empty() || selected(*output);
        if (fullLockScreen == output->fullLockScreen) continue;
        output->fullLockScreen = fullLockScreen;
        output->wallpaperDrawn = false;
        output->cacheDirty = true;
        if (output->frameCb) wl_callback_destroy(output->frameCb);
        output->frameCb = nullptr;
        output->framePending = false;
        if (!fullLockScreen && output->cache) {
            cairo_surface_destroy(output->cache);
            output->cache = nullptr;
        }
        draw(*output);
    }
}

void onLockSurfaceConfigure(void* d, ext_session_lock_surface_v1* ls, uint32_t serial, uint32_t w, uint32_t h) {
    auto* o = static_cast<Output*>(d);
    ext_session_lock_surface_v1_ack_configure(ls, serial);
    o->w = static_cast<int>(w);
    o->h = static_cast<int>(h);
    o->configured = true;
    o->cacheDirty = true;
    o->wallpaperDrawn = false;
    if (o->fullLockScreen && !g.animStarted) {  // the first screen that is ready starts the animation of coming in
        mark("first screen configured");
        g.animStarted = true;
        if (g.animMode != LockAnim::None) { g.animPhase = App::AnimEntering; g.animStart = std::chrono::steady_clock::now(); }
    }
    draw(*o);
}
const ext_session_lock_surface_v1_listener kLockSurfaceListener = {onLockSurfaceConfigure};

void createLockSurface(Output& o) {
    if (!g.lock || o.lockSurface) return;
    o.surface = wl_compositor_create_surface(g.compositor);
    hidpi::attach(o.scale, o.surface, g.viewporter, g.fscaleMgr, [op = &o] { op->cacheDirty = true; op->wallpaperDrawn = false; draw(*op); });
    o.lockSurface = ext_session_lock_v1_get_lock_surface(g.lock, o.surface, o.output);
    ext_session_lock_surface_v1_add_listener(o.lockSurface, &kLockSurfaceListener, &o);
}

void onLocked(void*, ext_session_lock_v1*) {
    g.locked = true;
    g.lockedAt = std::chrono::steady_clock::now();
    mark("the compositor says the session is locked");
}
void onFinished(void*, ext_session_lock_v1*) { g.finished = true; }
const ext_session_lock_v1_listener kLockListener = {onLocked, onFinished};

void onKeymap(void*, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) { close(fd); return; }
    void* map = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return;
    xkb_keymap* km = xkb_keymap_new_from_string(g.xkbCtx, static_cast<const char*>(map), XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
    munmap(map, size);
    if (!km) return;
    if (g.xkbState) xkb_state_unref(g.xkbState);
    if (g.keymap) xkb_keymap_unref(g.keymap);
    g.keymap = km;
    g.xkbState = xkb_state_new(km);
}
void onKbEnter(void*, wl_keyboard*, uint32_t, wl_surface*, wl_array*) {}
void onKbLeave(void*, wl_keyboard*, uint32_t, wl_surface*) {}
void onKbModifiers(void*, wl_keyboard*, uint32_t, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
    if (g.xkbState) xkb_state_update_mask(g.xkbState, depressed, latched, locked, 0, 0, group);
}
void onKbRepeatInfo(void*, wl_keyboard*, int32_t, int32_t) {}

void fingerprintLoop(std::string user) {
    if (!fpEnrolled(user)) return;
    if (fpModule().empty()) { std::fprintf(stderr, "rei-lock: fingerprint: the finger is enrolled but pam_fprintd.so is not installed (package fprintd, or libpam-fprintd)\n"); return; }
    const std::string dir = fpConfDir();
    if (dir.empty()) { std::fprintf(stderr, "rei-lock: fingerprint: could not write the PAM stack in XDG_RUNTIME_DIR\n"); return; }
    g.fingerprint = true;
    if (g_wake[1] >= 0) { const char b = 'w'; (void)!write(g_wake[1], &b, 1); }
    int quick = 0;
    while (!g.done && !g.unlocking) {
        const auto began = std::chrono::steady_clock::now();
        pam_conv conv = {fpConv, nullptr};
        pam_handle_t* h = nullptr;
        int rc = pam_start_confdir(kFpService, user.c_str(), &conv, dir.c_str(), &h);
        if (rc == PAM_SUCCESS) {
            rc = pam_authenticate(h, 0);
            if (rc == PAM_SUCCESS) {
                const int acct = pam_acct_mgmt(h, 0);
                rc = (acct == PAM_SUCCESS || acct == PAM_NEW_AUTHTOK_REQD) ? PAM_SUCCESS : acct;
            }
            pam_end(h, rc);
        }
        if (rc == PAM_SUCCESS) {
            const char b = '2';  // (2: the finger; no password to unlock the keyring with)
            (void)!write(g_wake[1], &b, 1);
            return;
        }
        if (quick == 0 && rc != PAM_SUCCESS && rc != PAM_AUTH_ERR && rc != PAM_MAXTRIES) std::fprintf(stderr, "rei-lock: fingerprint: PAM answered %d\n", rc);
        // A reader that fails at once, again and again (unplugged, fprintd gone): give up instead of spinning.
        quick = std::chrono::steady_clock::now() - began < std::chrono::seconds(2) ? quick + 1 : 0;
        if (quick >= 5) { g.fingerprint = false; if (g_wake[1] >= 0) { const char b = 'w'; (void)!write(g_wake[1], &b, 1); } return; }
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}

void submit() {
    if (g.password.empty() || g.status == App::Checking || g.pendingUnlock || g.unlocking) return;
    g.status = App::Checking;
    g.grid.onChecking(std::chrono::steady_clock::now());
    std::string pw = g.password;
    const std::string user = g_profile.user;
    wipeStr(g.password);
    std::thread([pw, user]() mutable {
        pamCheck(user, pw, [](bool ok) {
            const char b = ok ? '1' : '0';
            (void)!write(g_wake[1], &b, 1);
        });
        explicit_bzero(pw.data(), pw.size());
    }).detach();
    g.dirty = true;
}

void onKey(void*, wl_keyboard*, uint32_t, uint32_t, uint32_t key, uint32_t state) {
    if (state != WL_KEYBOARD_KEY_STATE_PRESSED) return;
    noteActivity();
    if (!g.xkbState || g.status == App::Checking || g.pendingUnlock || g.unlocking) return;
    const uint32_t code = key + 8;
    const xkb_keysym_t sym = xkb_state_key_get_one_sym(g.xkbState, code);
    const bool ctrl = xkb_state_mod_name_is_active(g.xkbState, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
    const auto now = std::chrono::steady_clock::now();
    const bool wasWrong = g.status == App::Wrong;
    if (wasWrong) g.status = App::Idle;
    if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter || sym == XKB_KEY_ISO_Enter || sym == XKB_KEY_Linefeed) {
        if (!g.password.empty()) submit();
        else if (wasWrong) g.dirty = true;
        return;
    }
    if (sym == XKB_KEY_Escape || (ctrl && (sym == XKB_KEY_BackSpace || sym == XKB_KEY_u || sym == XKB_KEY_U))) {
        explicit_bzero(g.password.data(), g.password.size());
        wipeStr(g.password);
        g.grid.onClear(now);
    } else if (sym == XKB_KEY_BackSpace) {
        while (!g.password.empty() && (static_cast<unsigned char>(g.password.back()) & 0xC0) == 0x80) g.password.pop_back();
        if (!g.password.empty()) {
            g.password.pop_back();
            g.grid.onBackspace(now);
        }
    } else if (!ctrl) {
        char buf[16];
        const int n = xkb_state_key_get_utf8(g.xkbState, code, buf, sizeof buf);
        if (n <= 0 || static_cast<unsigned char>(buf[0]) < 0x20 || buf[0] == 0x7f) return;
        if (g.password.size() + static_cast<size_t>(n) > 1024) return;
        g.password.append(buf, n);
        g.grid.onType(now);
    } else {
        return;
    }
    g.dirty = true;
}
const wl_keyboard_listener kKeyboardListener = {onKeymap, onKbEnter, onKbLeave, onKey, onKbModifiers, onKbRepeatInfo};

// ---- pointer: lock screen edge action buttons (sleep & power) ---------------------------------------------------------------------------
wl_surface* g_ptrSurface = nullptr;
double g_ptrX = 0, g_ptrY = 0;
int actionHitAt(double x, double y) {
    for (const auto& o : g.outputs) {
        if (o->fullLockScreen && o->surface == g_ptrSurface && o->w > 0 && o->h > 0) {
            const lockgrid::Layout l = lockgrid::computeLayout(o->w, o->h);
            if (l.sleepBtn.contains(x, y)) return kBtnSleep;
            if (l.powerBtn.contains(x, y)) return kBtnPower;
            return -1;
        }
    }
    return -1;
}
void onPtrEnter(void*, wl_pointer*, uint32_t, wl_surface* surface, wl_fixed_t x, wl_fixed_t y) {
    noteActivity();
    g_ptrSurface = surface;
    g_ptrX = wl_fixed_to_double(x);
    g_ptrY = wl_fixed_to_double(y);
    const int hover = actionHitAt(g_ptrX, g_ptrY);
    if (hover != g_btnHover) { g_btnHover = hover; g.dirty = true; }
}
void onPtrLeave(void*, wl_pointer*, uint32_t, wl_surface*) {
    g_ptrSurface = nullptr;
    if (g_btnHover != -1) { g_btnHover = -1; g.dirty = true; }
}
void onPtrMotion(void*, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) {
    noteActivity();
    g_ptrX = wl_fixed_to_double(x);
    g_ptrY = wl_fixed_to_double(y);
    const int hover = actionHitAt(g_ptrX, g_ptrY);
    if (hover != g_btnHover) { g_btnHover = hover; g.dirty = true; }
}
void onPtrButton(void*, wl_pointer*, uint32_t, uint32_t, uint32_t button, uint32_t state) {
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) noteActivity();
    if (state != WL_POINTER_BUTTON_STATE_PRESSED || button != 0x110 || g.unlocking || g.pendingUnlock) return;
    const int id = actionHitAt(g_ptrX, g_ptrY);
    if (id == kBtnSleep) runDetachedShell("systemctl suspend || loginctl suspend || zzz");
    else if (id == kBtnPower) runDetachedShell("systemctl poweroff || loginctl poweroff || poweroff");
}
// (libwayland aborts the program when an event arrives that has no function: every one of them needs one, the scroll ones do nothing)
void onPtrAxis(void*, wl_pointer*, uint32_t, uint32_t, wl_fixed_t) {}
void onPtrFrame(void*, wl_pointer*) {}
void onPtrAxisSource(void*, wl_pointer*, uint32_t) {}
void onPtrAxisStop(void*, wl_pointer*, uint32_t, uint32_t) {}
void onPtrAxisDiscrete(void*, wl_pointer*, uint32_t, int32_t) {}
void onPtrAxisValue120(void*, wl_pointer*, uint32_t, int32_t) {}
void onPtrAxisDirection(void*, wl_pointer*, uint32_t, uint32_t) {}
void onPtrWarp(void*, wl_pointer*, wl_fixed_t, wl_fixed_t) {}
wl_pointer_listener makePointerListener() {
    wl_pointer_listener l{};
    l.enter = onPtrEnter;
    l.leave = onPtrLeave;
    l.motion = onPtrMotion;
    l.button = onPtrButton;
    l.axis = onPtrAxis;
    l.frame = onPtrFrame;
    l.axis_source = onPtrAxisSource;
    l.axis_stop = onPtrAxisStop;
    l.axis_discrete = onPtrAxisDiscrete;
    l.axis_value120 = onPtrAxisValue120;
    l.axis_relative_direction = onPtrAxisDirection;
    l.warp = onPtrWarp;
    return l;
}
const wl_pointer_listener kPointerListener = makePointerListener();

void onSeatCaps(void*, wl_seat* seat, uint32_t caps) {
    const bool hasKeyboard = caps & WL_SEAT_CAPABILITY_KEYBOARD;
    if (hasKeyboard && !g.keyboard) {
        g.keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(g.keyboard, &kKeyboardListener, nullptr);
    } else if (!hasKeyboard && g.keyboard) {
        wl_keyboard_release(g.keyboard);
        g.keyboard = nullptr;
    }
    const bool hasPointer = caps & WL_SEAT_CAPABILITY_POINTER;
    if (hasPointer && !g.pointer) {
        g.pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(g.pointer, &kPointerListener, nullptr);
    } else if (!hasPointer && g.pointer) {
        wl_pointer_release(g.pointer);
        g.pointer = nullptr;
    }
}
void onSeatName(void*, wl_seat*, const char*) {}
const wl_seat_listener kSeatListener = {onSeatCaps, onSeatName};

const wl_output_listener kLockOutputListener = {
    [](void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {},
    [](void*, wl_output*, uint32_t flags, int32_t, int32_t, int32_t refresh) {
        if ((flags & WL_OUTPUT_MODE_CURRENT) && refresh > 0) g.refreshHz = std::max(g.refreshHz, (refresh + 500) / 1000);
    },
    [](void*, wl_output*) {},
    [](void*, wl_output*, int32_t) {},
    [](void* data, wl_output*, const char* name) {
        auto& output = *static_cast<Output*>(data);
        const std::string connector = name ? name : "";
        if (output.connector == connector) return;
        output.connector = connector;
        output.cacheDirty = true;
        output.wallpaperDrawn = false;
        const bool full = output.fullLockScreen;
        updateLockOutputs();
        if (output.configured && full == output.fullLockScreen) draw(output);
    },
    [](void*, wl_output*, const char*) {},
};

void dropReveal(Output& o) {
    if (!o.revealSurface) return;
    if (o.revealFrame) wl_callback_destroy(o.revealFrame);
    o.revealFrame = nullptr;
    if (o.revealLayer) zwlr_layer_surface_v1_destroy(o.revealLayer);
    hidpi::detach(o.revealScale);
    wl_surface_destroy(o.revealSurface);
    o.revealLayer = nullptr;
    o.revealSurface = nullptr;
    o.revealReady = false;
}

const wl_callback_listener kRevealFrameListener = {
    [](void* data, wl_callback* cb, uint32_t) {
        static_cast<Output*>(data)->revealFrame = nullptr;
        wl_callback_destroy(cb);
    },
};

bool drawReveal(Output& o, double open) {
    if (!o.revealSurface || o.revealW <= 0 || o.revealH <= 0) return false;
    hidpi::Frame frame;
    if (!hidpi::begin(frame, o.revealW, o.revealH, o.revealScale.factor(), "rei-unlock")) return false;
    cairo_t* cr = mkcr(frame.surface);
    cairo_scale(cr, double(o.revealW) / o.w, double(o.revealH) / o.h);
    if (open >= 1) {
        cairo_set_source_surface(cr, o.cache, 0, 0);
        cairo_paint(cr);
    } else {
        compose(cr, o.w, o.h, o.cache, open, o.connector, true);
    }
    cairo_destroy(cr);
    wl_buffer* buffer = hidpi::buffer(frame, g.shm);
    if (!buffer) return false;
    wl_buffer_add_listener(buffer, &kBufferListener, nullptr);
    if (!g.lock && !o.revealFrame) {
        o.revealFrame = wl_surface_frame(o.revealSurface);
        wl_callback_add_listener(o.revealFrame, &kRevealFrameListener, &o);
    }
    hidpi::present(o.revealSurface, buffer, frame, o.revealScale);
    return true;
}

const zwlr_layer_surface_v1_listener kRevealListener = {
    [](void* data, zwlr_layer_surface_v1* surface, uint32_t serial, uint32_t w, uint32_t h) {
        auto& o = *static_cast<Output*>(data);
        zwlr_layer_surface_v1_ack_configure(surface, serial);
        o.revealW = static_cast<int>(w);
        o.revealH = static_cast<int>(h);
        o.revealReady = drawReveal(o, g.lock ? 1 : animOpen());
    },
    [](void* data, zwlr_layer_surface_v1*) { dropReveal(*static_cast<Output*>(data)); },
};

bool stageDesktopReveal() {
    if (!g.layerShell) return false;
    for (auto& o : g.outputs) {
        if (!o->configured || !o->fullLockScreen || o->w <= 0 || o->h <= 0) continue;
        const double sc = o->scale.factor();
        o->cacheDirty = true;
        refreshLockCache(*o, sc, hidpi::bufferExtent(o->w, sc));
        o->revealSurface = wl_compositor_create_surface(g.compositor);
        o->revealLayer = zwlr_layer_shell_v1_get_layer_surface(
            g.layerShell, o->revealSurface, o->output, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "rei-unlock");
        hidpi::attach(o->revealScale, o->revealSurface, g.viewporter, g.fscaleMgr, [] {});
        zwlr_layer_surface_v1_set_anchor(o->revealLayer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_size(o->revealLayer, 0, 0);
        zwlr_layer_surface_v1_set_exclusive_zone(o->revealLayer, -1);
        zwlr_layer_surface_v1_set_keyboard_interactivity(o->revealLayer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
        wl_region* empty = wl_compositor_create_region(g.compositor);
        wl_surface_set_input_region(o->revealSurface, empty);
        wl_region_destroy(empty);
        zwlr_layer_surface_v1_add_listener(o->revealLayer, &kRevealListener, o.get());
        wl_surface_commit(o->revealSurface);
    }
    // Receive the layer configures, then ensure the compositor has processed the initial buffers.
    if (wl_display_roundtrip(g.display) < 0 || wl_display_roundtrip(g.display) < 0) return false;
    bool ready = false;
    for (const auto& o : g.outputs) {
        if (!o->configured || !o->fullLockScreen || o->w <= 0 || o->h <= 0) continue;
        if (!o->revealReady) return false;
        ready = true;
    }
    return ready;
}

void onGlobal(void*, wl_registry* reg, uint32_t name, const char* iface, uint32_t version) {
    if (!std::strcmp(iface, wl_compositor_interface.name)) g.compositor = static_cast<wl_compositor*>(wl_registry_bind(reg, name, &wl_compositor_interface, std::min(version, 4u)));
    else if (!std::strcmp(iface, wl_shm_interface.name)) g.shm = static_cast<wl_shm*>(wl_registry_bind(reg, name, &wl_shm_interface, 1));
    else if (!std::strcmp(iface, wp_viewporter_interface.name) && !hidpi::disabled())  // (sharp drawing at fractional scales, hidpi.h)
        g.viewporter = static_cast<wp_viewporter*>(wl_registry_bind(reg, name, &wp_viewporter_interface, 1));
    else if (!std::strcmp(iface, wp_fractional_scale_manager_v1_interface.name) && !hidpi::disabled())
        g.fscaleMgr = static_cast<wp_fractional_scale_manager_v1*>(wl_registry_bind(reg, name, &wp_fractional_scale_manager_v1_interface, 1));
    else if (!std::strcmp(iface, wl_seat_interface.name)) {
        g.seat = static_cast<wl_seat*>(wl_registry_bind(reg, name, &wl_seat_interface, std::min(version, 5u)));
        wl_seat_add_listener(g.seat, &kSeatListener, nullptr);
    } else if (!std::strcmp(iface, zwlr_layer_shell_v1_interface.name)) {
        g.layerShell = static_cast<zwlr_layer_shell_v1*>(wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, 1));
    } else if (!std::strcmp(iface, ext_session_lock_manager_v1_interface.name)) {
        g.manager = static_cast<ext_session_lock_manager_v1*>(wl_registry_bind(reg, name, &ext_session_lock_manager_v1_interface, 1));
    } else if (!std::strcmp(iface, wl_output_interface.name)) {
        auto o = std::make_unique<Output>();
        o->name = name;
        o->output = static_cast<wl_output*>(wl_registry_bind(reg, name, &wl_output_interface, std::min(version, 4u)));
        Output* raw = o.get();
        wl_output_add_listener(raw->output, &kLockOutputListener, raw);
        g.outputs.push_back(std::move(o));
        createLockSurface(*raw);
    }
}
void onGlobalRemove(void*, wl_registry*, uint32_t name) {
    for (auto it = g.outputs.begin(); it != g.outputs.end(); ++it)
        if ((*it)->name == name) {
            Output& o = **it;
            dropReveal(o);
            if (o.frameCb) wl_callback_destroy(o.frameCb);
            if (o.cache) cairo_surface_destroy(o.cache);
            if (o.lockSurface) ext_session_lock_surface_v1_destroy(o.lockSurface);
            hidpi::detach(o.scale);
            if (o.surface) wl_surface_destroy(o.surface);
            if (o.output) wl_output_destroy(o.output);
            g.outputs.erase(it);
            updateLockOutputs();
            return;
        }
}
const wl_registry_listener kRegistryListener = {onGlobal, onGlobalRemove};

void releaseSessionLock() {
    ext_session_lock_v1_unlock_and_destroy(g.lock);
    g.lock = nullptr;
    wl_display_roundtrip(g.display);
    for (auto& o : g.outputs) {
        if (o->frameCb) wl_callback_destroy(o->frameCb);
        o->frameCb = nullptr;
        if (o->lockSurface) ext_session_lock_surface_v1_destroy(o->lockSurface);
        o->lockSurface = nullptr;
        hidpi::detach(o->scale);
        if (o->surface) wl_surface_destroy(o->surface);
        o->surface = nullptr;
        o->configured = false;
    }
}

void unlockAndExit() {
    if (g.lock) releaseSessionLock();
    for (auto& o : g.outputs) dropReveal(*o);
    wl_display_flush(g.display);
    // The keyring unlock runs after the screen started going away; it can take a while, so wait for it here,
    // where the session is already unlocked and nothing of it is seen.
    for (int i = 0; i < 300 && g_keyringPending; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    g.done = true;
}

// After authentication, stage a click-through copy before releasing the session lock.
void startUnlock() {
    if (!g.lock || g.unlocking) return;
    bool shown = false;
    for (const auto& o : g.outputs) shown = shown || o->configured;
    if (g.animMode == LockAnim::None || !shown) { unlockAndExit(); return; }
    g.unlocking = true;
    if (stageDesktopReveal()) {
        g.animPhase = App::AnimExiting;
        g.animStart = std::chrono::steady_clock::now();
        releaseSessionLock();
        return;
    }
    for (auto& o : g.outputs) dropReveal(*o);
    g.animPhase = App::AnimExiting;
    g.animStart = std::chrono::steady_clock::now();
    for (auto& o : g.outputs) { o->cacheDirty = true; o->framePending = false; }
    drawAll();
}

// Moves the animation on: false when there is none.
void animTick(bool& redraw) {
    if (g.animPhase == App::AnimIdle) return;
    const auto now = std::chrono::steady_clock::now();
    for (auto& o : g.outputs)
        if (o->framePending && now - o->frameAt > std::chrono::milliseconds(120)) o->framePending = false;  // (no frame callback came: do not stall)
    if (std::chrono::duration<double>(now - g.animStart).count() < animDuration()) {
        if (g.lock) redraw = true;
        else {
            const double open = animOpen();
            for (auto& o : g.outputs) if (o->revealReady && !o->revealFrame) drawReveal(*o, open);
        }
        return;
    }
    if (g.animPhase == App::AnimExiting) { unlockAndExit(); return; }
    g.animPhase = App::AnimIdle;
    for (auto& o : g.outputs) {
        if (o->cache) { cairo_surface_destroy(o->cache); o->cache = nullptr; }
        o->framePending = false;
    }
    redraw = true;
}
}

// The animation of coming in never shows the live desktop: that needs the compositor to keep drawing the other surfaces under the
// session lock (some compositors support xray), and MangoWC does not. The frame's own backdrop is painted instead.

// The animation of coming in and going out, from the config (off when the shell's animations are off).
void readAnimConfig() {
    const std::string cfg = readFile(configPath());
    std::string v;
    g.animMode = LockAnim::None;
    if (jsonValue(cfg, "lockAnimation", v))
        g.animMode = v == "split_h" ? LockAnim::SplitH : v == "split_v" ? LockAnim::SplitV : v == "shape" ? LockAnim::Shape : v == "zoom" ? LockAnim::Zoom : LockAnim::None;
    g.classicAnimation = jsonValue(cfg, "lockAnimationPace", v) && v == "classic";
    if (jsonValue(cfg, "animEnabled", v) && v == "0") g.animMode = LockAnim::None;
    double speed = 100;
    if (jsonValue(cfg, "animSpeed", v) && !v.empty()) speed = std::clamp(std::atof(v.c_str()), 50.0, 200.0);
    g.animSpeed = speed * 0.9 / 100.0;  // the same calibration as the shell: 100 % is 10 % slower than the raw number
    g_patternOn = jsonValue(cfg, "patternWallpaper", v) && v == "1";
    if (jsonValue(cfg, "patternStyle", v) && !v.empty()) g_patternStyle = v;
    if (jsonValue(cfg, "patternBackground", v) && !v.empty()) g_patternBackground = v;
    if (jsonValue(cfg, "patternColor", v) && !v.empty()) g_patternColor = v;
    if (jsonValue(cfg, "patternOpacity", v) && !v.empty()) g_patternOpacity = std::atoi(v.c_str());
    if (jsonValue(cfg, "patternSpacing", v) && !v.empty()) g_patternSpacing = std::atoi(v.c_str());
    if (jsonValue(cfg, "patternSize", v) && !v.empty()) g_patternSize = std::atoi(v.c_str());
    if (jsonValue(cfg, "lockBlankSec", v) && !v.empty()) g_blankSec = std::max(0, std::atoi(v.c_str()));
}

// `rei-lock --dump-frames DIR`: writes pictures of every animation at some points of it (no lock is taken), to look at them.
void dumpFrames(const std::string& dir) {
    constexpr int W = 1280, H = 720;
    cairo_surface_t* cache = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H);
    cairo_t* cc = mkcr(cache);
    paintFrame(cc, W, H);
    cairo_destroy(cc);
    struct Case { const char* name; LockAnim mode; };
    for (const Case& c : {Case{"split-h", LockAnim::SplitH}, Case{"split-v", LockAnim::SplitV}, Case{"shape", LockAnim::Shape}, Case{"zoom", LockAnim::Zoom}}) {
        g.animMode = c.mode;
        g.shapeStart = 0;
        for (const bool exiting : {false, true}) {
            g.animPhase = exiting ? App::AnimExiting : App::AnimEntering;
            for (int i = 0; i <= 6; i++) {
                cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H);
                cairo_t* cr = mkcr(s);
                const double t = i / 6.0;
                compose(cr, W, H, cache, exiting ? exitOpen(t) : entryOpen(t));
                cairo_destroy(cr);
                const std::string path = dir + "/" + c.name + (exiting ? "-exit-" : "-") + std::to_string(i) + ".png";
                cairo_surface_write_to_png(s, path.c_str());
                cairo_surface_destroy(s);
            }
        }
    }
    cairo_surface_destroy(cache);
}

// Renders key lock screen states at 1920x1080 into DIR for visual verification.
void dumpLock(const std::string& dir) {
    constexpr int W = 1920, H = 1080;
    mkdir(dir.c_str(), 0755);
    auto snap = [&](const char* name) {
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H);
        cairo_t* cr = mkcr(s);
        paintFrame(cr, W, H);
        cairo_destroy(cr);
        cairo_surface_write_to_png(s, (dir + "/" + name + ".png").c_str());
        cairo_surface_destroy(s);
    };
    g.grid = {};
    snap("01_idle");

    const auto oldSettled = [&] {
        for (auto& t : g.grid.settledAt) t -= std::chrono::milliseconds(300);
    };
    g.grid.onType();
    g.grid.lastTypeAt -= std::chrono::milliseconds(100);
    snap("02_char1_active");

    g.grid.onType();
    oldSettled();
    g.grid.lastTypeAt -= std::chrono::milliseconds(100);
    snap("03_char2_settled_active");

    g.grid.lastTypeAt -= std::chrono::milliseconds(400);
    snap("04_char2_settled_dot");

    g.grid.onType();
    g.grid.onType();
    g.grid.onType();
    g.grid.lastTypeAt -= std::chrono::milliseconds(100);
    oldSettled();
    snap("05_char5_full");

    g.grid.onBackspace();
    snap("06_backspace_error");

    g.grid.onClear();
    snap("07_cleared_idle");

    for (int i = 0; i < 5; i++) g.grid.onType();
    g.grid.onWrong();
    snap("08_wrong_flash");

    g.grid = {};
    for (int i = 0; i < 5; i++) g.grid.onType();
    g.grid.onUnlock();
    g.grid.unlockAt -= std::chrono::milliseconds(260);
    snap("09_unlock_cascade");
    g.grid = {};
}

void readClockConfig(const std::string& config) {
    std::string clock24;
    g.clock24 = !jsonValue(config, "clock24", clock24) || clock24.empty() || clock24.front() != '0' ||
                clock24.find_first_not_of(" \t\r\n", 1) != std::string::npos;
    if (g.clock24) return;

    // Keep the process time locale for the date.
    const locale_t locale = newlocale(LC_TIME_MASK, "", nullptr);
    if (!locale) return;
    for (size_t i = 0; i < g.clockPeriods.size(); ++i) {
        const char* period = nl_langinfo_l(i == 0 ? AM_STR : PM_STR, locale);
        if (period && *period && g_utf8_validate(period, -1, nullptr)) g.clockPeriods[i] = period;
    }
    freelocale(locale);
}

int main(int argc, char** argv) {
    std::signal(SIGCHLD, SIG_DFL);
    std::signal(SIGPIPE, SIG_IGN);
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);  // the typed password must not be readable via ptrace or a core dump (the greeter does the same)
    const struct rlimit core{0, 0};
    setrlimit(RLIMIT_CORE, &core);
    g_t0 = std::chrono::steady_clock::now();
    if (const char* t = std::getenv("REI_LOCK_TIMING")) g_timing = *t && std::strcmp(t, "0") != 0;
    if (const char* n = std::getenv("REI_LOCK_NOCACHE")) g_pixCache = !*n || std::strcmp(n, "0") == 0;
    markBeforeMain();
    if (pipe(g_wake) != 0) return 1;
    std::signal(SIGTERM, onTerm);
    std::signal(SIGINT, onTerm);
    loadColors();
    applyShellFont(fontFamilyFromConfig(configPath()), fontWeightFromConfig(configPath(), "fontWeightText", 450), fontWeightFromConfig(configPath(), "fontWeightTitle", 550));
    const std::string config = readFile(configPath());
    readClockConfig(config);
    g.sharedWallpaper = readFile(stateDir() + "/wallpaper.txt");
    while (!g.sharedWallpaper.empty() && (g.sharedWallpaper.back() == '\n' || g.sharedWallpaper.back() == '\r'))
        g.sharedWallpaper.pop_back();
    std::string perMonitor;
    if (jsonValue(config, "perMonitorWallpapers", perMonitor) && perMonitor == "1")
        g.monitorWallpapers = monitor_wallpapers::load(stateDir() + "/wallpapers-by-monitor.txt");
    mark("config, colors, font, language");
    loadProfile();
    mark("profile and avatar");
    readAnimConfig();
    std::string screens;
    jsonValue(config, "lockScreens", screens);
    std::istringstream monitorList(screens);
    for (std::string name; std::getline(monitorList, name, ',');)
        if (!name.empty()) g.lockScreens.push_back(name);
    if (argc >= 2 && std::strcmp(argv[1], "--warm") == 0) { warmBackgrounds(); joinPixWriters(); return 0; }
    if (argc >= 3 && std::strcmp(argv[1], "--dump-frames") == 0) { dumpFrames(argv[2]); joinPixWriters(); return 0; }
    if (argc >= 3 && std::strcmp(argv[1], "--dump-lock") == 0) { dumpLock(argv[2]); joinPixWriters(); return 0; }

    g.xkbCtx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    g.display = wl_display_connect(nullptr);
    if (!g.display) { std::fprintf(stderr, "rei-lock: no Wayland display\n"); return 1; }
    g.registry = wl_display_get_registry(g.display);
    wl_registry_add_listener(g.registry, &kRegistryListener, nullptr);
    wl_display_roundtrip(g.display);
    wl_display_roundtrip(g.display);
    if (!g.manager || !g.compositor || !g.shm) { std::fprintf(stderr, "rei-lock: the compositor lacks ext-session-lock-v1\n"); return 1; }
    mark("Wayland connected");

    // Warm caches before locking so the first committed frame is fast (less black gap before it appears).
    { cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 64, 64);
      if (surfOk(s)) { cairo_t* cr = mkcr(s); paintFrame(cr, 64, 64); cairo_destroy(cr); }
      if (s) cairo_surface_destroy(s);
      g_bgGradCache.clear(); }

    g.lock = ext_session_lock_manager_v1_lock(g.manager);
    ext_session_lock_v1_add_listener(g.lock, &kLockListener, nullptr);
    for (auto& o : g.outputs) createLockSurface(*o);
    wl_display_roundtrip(g.display);
    if (g.finished) { std::fprintf(stderr, "rei-lock: another lock screen is already running\n"); return 1; }
    mark("lock asked for, first events handled");
    applyPowerSaverOnLock();

    // The startup lock needs the login password to unlock the keyring after autologin.
    if (argc < 2 || std::strcmp(argv[1], "--startup") != 0) startFingerprint();

    int lastMinute = -1;
    while (!g.done && !g.finished) {
        if (g_blanked) g.dirty = false;
        if (g.dirty && g.lock) { g.dirty = false; drawAll(true); }
        wl_display_flush(g.display);
        while (wl_display_prepare_read(g.display) != 0) wl_display_dispatch_pending(g.display);
        if (g_blanked) g.dirty = false;
        if (g.dirty && g.lock) {
            wl_display_cancel_read(g.display);
            g.dirty = false;
            drawAll(true);
            continue;
        }
        std::vector<pollfd> fds = {{wl_display_get_fd(g.display), POLLIN, 0}, {g_wake[0], POLLIN, 0}};
        const auto loopNow = std::chrono::steady_clock::now();
        const bool gridMoving = g.grid.isAnimating(loopNow);
        const int frameMs = g.refreshHz > 30 ? std::max(1, 1000 / g.refreshHz) : 16;
        int pollMs = frameMs;
        if (g.animPhase == App::AnimIdle && !gridMoving && !g.pendingUnlock) {
            timespec ts{};
            clock_gettime(CLOCK_REALTIME, &ts);
            const int msIntoMinute = static_cast<int>((ts.tv_sec % 60) * 1000 + ts.tv_nsec / 1000000);
            const int msToMinute = 60000 - msIntoMinute + 10;  // wake just after the minute rolls, not every second
            if (g_blankSec > 0) {
                const auto idleMs = std::chrono::duration_cast<std::chrono::milliseconds>(loopNow - g_lastInput).count();
                if (!g_blanked && idleMs >= g_blankSec * 1000) blankOutputs();
                if (g_blanked) pollMs = 60000;  // black screen: no minute redraw, wake on input
                else pollMs = std::max(1, std::min(msToMinute, g_blankSec * 1000 - static_cast<int>(idleMs)));
            } else {
                pollMs = std::max(1, msToMinute);
            }
        }
        if (poll(fds.data(), fds.size(), pollMs) < 0 && errno != EINTR) { wl_display_cancel_read(g.display); break; }
        if (fds[0].revents & POLLIN) wl_display_read_events(g.display);
        else wl_display_cancel_read(g.display);
        if (fds[0].revents & (POLLERR | POLLHUP)) break;
        wl_display_dispatch_pending(g.display);
        if (wl_display_get_error(g.display) != 0) break;

        const auto tickNow = std::chrono::steady_clock::now();
        for (auto& o : g.outputs)
            if (o->framePending && tickNow - o->frameAt > std::chrono::milliseconds(120)) o->framePending = false;
        bool redraw = gridMoving && !g.unlocking;
        if (fds[1].revents & POLLIN) {
            char b[16];
            const ssize_t n = read(g_wake[0], b, sizeof b);
            if (n > 0) noteActivity();
            for (ssize_t i = 0; i < n; i++) {
                if (b[i] == 'w') g.dirty = true;
                if (b[i] == '1' || b[i] == '2') {
                    if (!g.pendingUnlock && !g.unlocking) {
                        g.pendingUnlock = true;
                        g.grid.onUnlock(tickNow);
                        g.dirty = true;
                    }
                    break;
                }
                if (b[i] == '0' && !g.pendingUnlock && !g.unlocking) {
                    g.status = App::Wrong;
                    g.grid.onWrong(tickNow);
                    g.dirty = true;
                }
            }
        }
        if (g_term) break;
        if (g.pendingUnlock && g.grid.unlockCascadeDone(tickNow)) {
            g.pendingUnlock = false;
            startUnlock();
        }
        if (g.done) break;
        animTick(redraw);
        if (g.done) break;
        const time_t now = time(nullptr);
        tm lt{};
        localtime_r(&now, &lt);
        if (lt.tm_min != lastMinute) { lastMinute = lt.tm_min; if (!g_blanked) g.dirty = true; }
        if ((g.dirty || redraw) && g.lock && !g_blanked) {
            const bool force = g.dirty;
            g.dirty = false;
            drawAll(force);
            wl_display_flush(g.display);
        }
#ifdef LOCK_DEBUG
        if (g.locked && !g.unlocking && std::chrono::steady_clock::now() - g.lockedAt > std::chrono::seconds(LOCK_DEBUG)) startUnlock();
#endif
    }
    if (g.finished && g.lock) std::fprintf(stderr, "rei-lock: the compositor ended the lock\n");
    restorePowerProfile();
    std::fflush(nullptr);
    _exit(g.done ? 0 : 1);
}
