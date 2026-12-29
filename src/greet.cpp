// rei-greet — the greetd login screen over the blurred, dimmed wallpaper, on
// layer-shell surfaces of greet-session's host compositor. The password goes to
// greetd (src/greetproto.h), never to PAM directly. The look is published by
// --sync to /var/lib/rei-greet/look (the greeter user cannot read the owner's home).
//
//   rei-greet                 the login screen (GREETD_SOCK from greetd)
//   rei-greet --demo          same face over your session; password "rei", Esc leaves
//   rei-greet --shot DIR      paint the states as PNGs, no Wayland
//   rei-greet --sync          publish the look for the greeter user
//   rei-greet host-config mango [--plain]

#include <cairo.h>
#include "anim.h"
#include "greetdata.h"
#include "greetproto.h"
#include "greetdclient.h"
#include "fileutil.h"
#include "cairoutil.h"
#include "uitext.h"
#include "hidpi.h"
#include "uimetric.h"
#include "oled.h"
#include "shellfont.h"
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <librsvg/rsvg.h>
#include <pango/pangocairo.h>
#include <dirent.h>
#include <fcntl.h>
#include <langinfo.h>
#include <limits.h>
#include <locale.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <utime.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#define namespace namespace_
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace

extern char** environ;

namespace {
using Clock = std::chrono::steady_clock;
std::string readCappedNoFollow(const std::string& path, size_t cap) {
    struct stat st {};
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || static_cast<size_t>(st.st_size) > cap) return "";
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return "";
    std::string out(static_cast<size_t>(st.st_size), '\0');
    size_t have = 0;
    while (have < out.size()) {
        const ssize_t n = read(fd, out.data() + have, out.size() - have);
        if (n <= 0) break;
        have += static_cast<size_t>(n);
    }
    close(fd);
    out.resize(have);
    return out;
}
bool makeDirs(const std::string& path) {
    std::string cur;
    size_t i = 0;
    if (!path.empty() && path[0] == '/') { cur = "/"; i = 1; }
    while (i <= path.size()) {
        const size_t slash = path.find('/', i);
        const std::string part = path.substr(i, (slash == std::string::npos ? path.size() : slash) - i);
        if (!part.empty() && part != ".") {
            cur += part;
            if (mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) return false;
            cur += "/";
        }
        if (slash == std::string::npos) break;
        i = slash + 1;
    }
    return true;
}
bool writeAtomic(const std::string& path, const std::string& data, mode_t mode = 0644) {
    const std::string tmp = path + ".tmp";
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, mode);
    if (fd < 0) return false;
    size_t have = 0;
    bool ok = true;
    while (have < data.size()) {
        const ssize_t n = write(fd, data.data() + have, data.size() - have);
        if (n <= 0) { if (errno == EINTR) continue; ok = false; break; }
        have += static_cast<size_t>(n);
    }
    ok = ok && close(fd) == 0 && chmod(tmp.c_str(), mode) == 0 && rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) unlink(tmp.c_str());
    return ok;
}
// ---- colours and the look -----------------------------------------------------------------------------------------------------------
std::map<std::string, Color, std::less<>> g_colors;  // transparent lookup: no temporary string
Color color(const std::string& n) {
    const auto it = g_colors.find(n);
    if (it != g_colors.end()) return it->second;
    return n.rfind("on_", 0) == 0 ? Color{0.9, 0.9, 0.9} : Color{0.12, 0.12, 0.12};
}
void parseColors(const std::string& text) {
    size_t pos = 0;
    while ((pos = text.find('"', pos)) != std::string::npos) {
        const size_t e1 = text.find('"', pos + 1);
        const size_t colon = e1 == std::string::npos ? e1 : text.find(':', e1);
        const size_t q1 = colon == std::string::npos ? colon : text.find_first_not_of(" \t\r\n", colon + 1);
        if (e1 == std::string::npos || q1 == std::string::npos || q1 >= text.size() || text[q1] != '"') { pos = (e1 == std::string::npos ? text.size() : e1 + 1); continue; }
        const size_t e2 = text.find('"', q1 + 1);
        if (e2 == std::string::npos) break;
        const std::string val = text.substr(q1 + 1, e2 - q1 - 1);
        if (val.size() == 7 && val[0] == '#') {
            const unsigned v = static_cast<unsigned>(std::strtoul(val.c_str() + 1, nullptr, 16));
            g_colors[text.substr(pos + 1, e1 - pos - 1)] = {((v >> 16) & 255) / 255.0, ((v >> 8) & 255) / 255.0, (v & 255) / 255.0};
        }
        pos = e2 + 1;
    }
}
void applyUiBackground(const std::string& colorMode, const std::string& uiBackground) {
    const bool light = colorMode == "light";
    if (light && uiBackground == "white")
        for (const char* n : {"background", "surface", "surface_container_lowest"}) g_colors[n] = {1, 1, 1};
    if (!light && uiBackground == "oled") {
        for (const char* n : {"background", "surface", "surface_dim", "surface_container_lowest"}) g_colors[n] = {0, 0, 0};
        for (const char* n : {"surface_container_low", "surface_container", "surface_container_high", "surface_container_highest", "surface_variant", "surface_bright"}) {
            const auto it = g_colors.find(n);
            if (it != g_colors.end()) it->second = {it->second.r * kOledSurfaceLift, it->second.g * kOledSurfaceLift, it->second.b * kOledSurfaceLift};
        }
    }
}

std::string lookDirPath() {
    if (const char* e = std::getenv("REI_GREET_LOOK")) return e;
    return "/var/lib/rei-greet/look";
}
struct Look {
    bool fromFile = false;
    bool clock24 = true;
    std::array<std::string, 2> clockPeriods{"AM", "PM"};
    double dim = 0.38;
    bool numlock = true;
    bool power = true;
    std::string usersMode = "list";
    std::string kbLayout, kbSwitch;
    std::string wallpaperPath;
    std::string fontFamily;
    int fontWeightText = 450, fontWeightTitle = 550;
};
Look g_look;

void readClockPeriods() {
    const locale_t locale = newlocale(LC_TIME_MASK, "", nullptr);
    if (!locale) return;
    for (size_t i = 0; i < g_look.clockPeriods.size(); i++) {
        const char* p = nl_langinfo_l(i == 0 ? AM_STR : PM_STR, locale);
        if (p && *p && g_utf8_validate(p, -1, nullptr)) g_look.clockPeriods[i] = p;
    }
    freelocale(locale);
}

Look loadLook() {
    Look look;
    const std::string dir = lookDirPath();
    const std::string text = readCappedNoFollow(dir + "/look.json", 1 << 20);
    const std::string cfgPath = text.empty() ? configPath() : dir + "/look.json";
    const std::string fallback = text.empty() ? readFile(cfgPath) : std::string();
    const std::string& src = text.empty() ? fallback : text;
    std::string v;
    if (jsonValue(src, "clock24", v)) look.clock24 = v != "0";
    if (jsonValue(src, "fontFamily", v)) look.fontFamily = v;
    look.fontWeightText = fontWeightFromConfig(cfgPath, "fontWeightText", 450);
    look.fontWeightTitle = fontWeightFromConfig(cfgPath, "fontWeightTitle", 550);
    if (!text.empty()) {
        look.fromFile = true;
        parseColors(text);
        std::string colorMode, uiBackground;
        jsonValue(text, "colorMode", colorMode);
        jsonValue(text, "uiBackground", uiBackground);
        applyUiBackground(colorMode, uiBackground);
        if (jsonValue(text, "greetDim", v)) {
            const double d = std::atof(v.c_str());
            if (d > 0 && d < 1) look.dim = d;
        }
        if (jsonValue(text, "dim", v)) {
            const double d = std::atof(v.c_str());
            if (d > 0 && d < 1) look.dim = d;
        }
        if (jsonValue(text, "greetUsers", v)) look.usersMode = v;
        if (jsonValue(text, "kbLayout", v)) look.kbLayout = v;
        if (jsonValue(text, "kbSwitch", v)) look.kbSwitch = v;
        if (jsonValue(text, "greetNumlock", v)) look.numlock = v != "0" && v != "false";
        if (jsonValue(text, "greetPower", v)) look.power = v != "0" && v != "false";
        if (jsonValue(text, "wallpaper", v) && !v.empty() && v.find('/') == std::string::npos)
            look.wallpaperPath = dir + "/" + v;
    } else {
        // Demo without an installed look: the owner's own files, read as the owner.
        parseColors(readFile(stateDir() + "/generated/colors.json"));
        std::string colorMode, uiBackground;
        jsonValue(src, "colorMode", colorMode);
        jsonValue(src, "uiBackground", uiBackground);
        applyUiBackground(colorMode, uiBackground);
        look.wallpaperPath = greetdata::trim(readFile(stateDir() + "/wallpaper.txt"));
    }
    return look;
}

void srcRole(cairo_t* cr, const char* role, double a = 1) { src(cr, color(role), a); }

// ---- state -----------------------------------------------------------------------------------------------------------------------

enum class Phase { Name, Pass, Busy, Prompt, Done };
enum Act { ActField, ActUserPrev, ActUserNext, ActSession, ActLayout, ActSleep, ActReboot, ActPowerOff, ActUnlock, ActSessionItem = 100 };
struct Zone { double x = 0, y = 0, w = 0, h = 0; int act = ActField; };

struct Output {
    wl_output* output = nullptr;
    uint32_t name = 0;
    std::string connector;
    wl_surface* surface = nullptr;
    zwlr_layer_surface_v1* layer = nullptr;
    hidpi::SurfaceScale scale;
    int w = 0, h = 0;
    bool configured = false;
    std::vector<Zone> zones;
};

struct App {
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    wp_viewporter* viewporter = nullptr;
    wp_fractional_scale_manager_v1* fscaleMgr = nullptr;
    zwlr_layer_shell_v1* layerShell = nullptr;
    wl_seat* seat = nullptr;
    wl_keyboard* keyboard = nullptr;
    wl_pointer* pointer = nullptr;
    std::vector<std::unique_ptr<Output>> outputs;
    xkb_context* xkbCtx = nullptr;
    xkb_keymap* keymap = nullptr;
    xkb_state* xkbState = nullptr;

    bool demo = false;
    std::vector<greetdata::User> users;
    size_t selUser = 0;  // users.size() == "other": the name is typed
    std::string typedName;
    std::vector<greetdata::Session> sessions;
    size_t selSession = 0;
    std::vector<std::string> layouts;
    size_t layoutIdx = 0;
    bool caps = false;
    bool powerOk = false;

    Phase phase = Phase::Pass;
    bool promptHidden = true;
    std::string field;       // password, typed name, or prompt answer — wipes on use
    std::string promptText;
    std::string statusText;
    bool statusBad = false;
    int fails = 0;
    std::optional<Clock::time_point> shakeAt;
    std::optional<Clock::time_point> bornAt;
    std::optional<Clock::time_point> goneAt;
    std::optional<Clock::time_point> lostQuitAt;
    bool blink = true;
    Clock::time_point lastBlinkFlip = Clock::now();
    Clock::time_point lastInput = Clock::now();
    Clock::time_point startedAt = Clock::now();
    int lastMinute = -1;
    bool firstFrame = false;
    int exitCode = 2;
    bool done = false;
    int hoverAct = -1;
    bool sessionMenu = false;
    int menuHover = -1;
    std::optional<std::pair<Output*, int>> press;
    wl_surface* ptrSurface = nullptr;
    double ptrX = 0, ptrY = 0;
} g;

void zone(Output* o, double x, double y, double w, double h, int act) {
    if (o) o->zones.push_back({x, y, w, h, act});
}
bool canPick() { return g_look.usersMode != "name" && !g.users.empty(); }
bool nameMode() { return !canPick() || g.selUser >= g.users.size(); }
Phase firstPhase() { return nameMode() ? Phase::Name : Phase::Pass; }
std::string userName() {
    if (!nameMode() && g.selUser < g.users.size()) return g.users[g.selUser].name;
    return g.typedName;
}
bool editable() { return g.phase == Phase::Pass || g.phase == Phase::Name || g.phase == Phase::Prompt; }

double revealK() {
    if (g.goneAt) {
        const double t = std::chrono::duration<double>(Clock::now() - *g.goneAt).count() / 0.26;
        return 1 - std::pow(std::clamp(t, 0.0, 1.0), 2);
    }
    if (!g.bornAt) return 1;
    const double t = std::chrono::duration<double>(Clock::now() - *g.bornAt).count() / 0.42;
    const double x = std::clamp(t, 0.0, 1.0);
    return rei::anim::easeOutCubic(x);
}

void demoThread() {
    for (;;) {
        const auto a = popAskBlocking();
        if (!a) return;
        if (a->kind == Ask::Login) {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            if (!a->pass) pushEv({Ev::Prompt, true, false, "Password:"});
            else if (*a->pass == "rei") pushEv({Ev::Started});
            else pushEv({Ev::Failed});
        } else if (a->kind == Ask::Answer) {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            pushEv(a->answer && *a->answer == "rei" ? Ev{Ev::Started} : Ev{Ev::Failed});
        }
        wipeStr(const_cast<std::string&>(a->user));
        if (a->pass) wipeStr(const_cast<std::string&>(*a->pass));
        if (a->answer) wipeStr(const_cast<std::string&>(*a->answer));
    }
}

// ---- paint --------------------------------------------------------------------------------------------------------------------------

std::map<std::string, cairo_surface_t*> g_bgCache;
std::mutex g_bgMx;
bool g_wallPending = false;
// Wallpaper as a backdrop (1/8 + box blur), baked into the cache; the dim in
// paintWallpaper applies on top. Takes ownership of `full`.
cairo_surface_t* blurredCover(cairo_surface_t* full) {
    if (!full) return nullptr;
    constexpr int kScale = 8, kRadius = 4, kPasses = 3;
    const int fw = cairo_image_surface_get_width(full), fh = cairo_image_surface_get_height(full);
    const int w = std::max(1, (fw + kScale - 1) / kScale), h = std::max(1, (fh + kScale - 1) / kScale);
    cairo_surface_t* small = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (cairo_surface_status(small) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(small); return full; }
    cairo_t* cr = mkcr(small);
    cairo_scale(cr, double(w) / fw, double(h) / fh);
    cairo_set_source_surface(cr, full, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(full);
    boxBlurArgb32(small, kRadius, kPasses);
    return small;
}
// First frame must not wait for the decode: frames paint colour until the wallpaper lands.
void decodeWallpaperAsync() {
    cairo_surface_t* s = blurredCover(loadCover(g_look.wallpaperPath, 1920, 1080));
    {
        std::lock_guard<std::mutex> lk(g_bgMx);
        g_bgCache["1920x1080"] = s;
        g_wallPending = false;
    }
    if (g_evPipe[1] >= 0) { const char b = 'w'; (void)!write(g_evPipe[1], &b, 1); }
}
cairo_surface_t* background(int W, int H) {
    const std::string key = std::to_string(W) + "x" + std::to_string(H);
    {
        std::lock_guard<std::mutex> lk(g_bgMx);
        if (auto it = g_bgCache.find(key); it != g_bgCache.end()) return it->second;
        if (g_wallPending) return nullptr;
    }
    cairo_surface_t* s = blurredCover(loadCover(g_look.wallpaperPath, W, H));
    std::lock_guard<std::mutex> lk(g_bgMx);
    g_bgCache[key] = s;
    return s;
}
void paintWallpaper(cairo_t* cr, int W, int H) {
    src(cr, color("background"));
    cairo_paint(cr);
    if (cairo_surface_t* bg = background(W, H)) {
        cairo_save(cr);
        cairo_scale(cr, double(W) / cairo_image_surface_get_width(bg), double(H) / cairo_image_surface_get_height(bg));
        cairo_set_source_surface(cr, bg, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
        cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
        cairo_paint(cr);
        cairo_restore(cr);
    }
    cairo_set_source_rgba(cr, 0, 0, 0, g_look.dim);
    cairo_paint(cr);
}

// The desktop clock's "Pixel" face, vertical: hours over minutes in the chunky display digits, each cut out of the one before.
// x, y: top-left of the 276 x 264 design box; scale: its size on screen.
constexpr double kPixelNatW = 276, kPixelNatH = 264, kPixelClockScale = 0.85;
void paintPixelClock(cairo_t* cr, const tm& lt, double x, double y, double scale) {
    const double nw = kPixelNatW, nh = kPixelNatH;
    const double tile = nw * 0.66, tileH = nh * 0.66, glyph = nh * 0.66, fringe = nw * 0.026;
    const double gx[4] = {0, nw * 0.30, 0, nw * 0.30};
    const double gy[4] = {nh * -0.04, nh * -0.04, nh * 0.42, nh * 0.42};
    char hm[8];
    std::snprintf(hm, sizeof hm, "%02d%02d", g_look.clock24 ? lt.tm_hour : (lt.tm_hour % 12 == 0 ? 12 : lt.tm_hour % 12), lt.tm_min);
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
    const Color soft = color("primary_container"), bold = color("primary");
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

// The filled Solar glyphs of the quick settings tiles (the same set as the shell's
// filled-color icons). Embedded: the greeter user cannot read the owner's assets folder.
const char* tileSvg(int kind) {
    static const char* const kSvg[4] = {
        R"ICON(<svg width="24" height="24" viewBox="0 0 24 24" fill="none" xmlns="http://www.w3.org/2000/svg">
<path d="M12 2V6" stroke="black" stroke-width="1.5" stroke-linecap="round"/>
<path d="M12.75 2.75C12.75 2.33579 12.4142 2 12 2C11.5858 2 11.25 2.33579 11.25 2.75V6.75C11.25 7.16421 11.5858 7.5 12 7.5C12.4142 7.5 12.75 7.16421 12.75 6.75V2.75Z" fill="black"/>
<path d="M8.7919 5.14692C9.17345 4.98571 9.35208 4.54571 9.19087 4.16416C9.02966 3.7826 8.58966 3.60398 8.2081 3.76519C4.70832 5.24386 2.25 8.70905 2.25 12.7501C2.25 18.1349 6.61522 22.5001 12 22.5001C17.3848 22.5001 21.75 18.1349 21.75 12.7501C21.75 8.70905 19.2917 5.24386 15.7919 3.76519C15.4103 3.60398 14.9703 3.7826 14.8091 4.16416C14.6479 4.54571 14.8265 4.98571 15.2081 5.14692C18.1722 6.39927 20.25 9.33293 20.25 12.7501C20.25 17.3065 16.5563 21.0001 12 21.0001C7.44365 21.0001 3.75 17.3065 3.75 12.7501C3.75 9.33293 5.82779 6.39927 8.7919 5.14692Z" fill="black"/>
</svg>
)ICON",
        R"ICON(<svg width="24" height="24" viewBox="0 0 24 24" fill="none" xmlns="http://www.w3.org/2000/svg">
<path fill-rule="evenodd" clip-rule="evenodd" d="M14.2788 2.15224C13.9085 2 13.439 2 12.5 2C11.561 2 11.0915 2 10.7212 2.15224C10.2274 2.35523 9.83509 2.74458 9.63056 3.23463C9.53719 3.45834 9.50065 3.7185 9.48635 4.09799C9.46534 4.65568 9.17716 5.17189 8.69017 5.45093C8.20318 5.72996 7.60864 5.71954 7.11149 5.45876C6.77318 5.2813 6.52789 5.18262 6.28599 5.15102C5.75609 5.08178 5.22018 5.22429 4.79616 5.5472C4.47814 5.78938 4.24339 6.1929 3.7739 6.99993C3.30441 7.80697 3.06967 8.21048 3.01735 8.60491C2.94758 9.1308 3.09118 9.66266 3.41655 10.0835C3.56506 10.2756 3.77377 10.437 4.0977 10.639C4.57391 10.936 4.88032 11.4419 4.88029 12C4.88026 12.5581 4.57386 13.0639 4.0977 13.3608C3.77372 13.5629 3.56497 13.7244 3.41645 13.9165C3.09108 14.3373 2.94749 14.8691 3.01725 15.395C3.06957 15.7894 3.30432 16.193 3.7738 17C4.24329 17.807 4.47804 18.2106 4.79606 18.4527C5.22008 18.7756 5.75599 18.9181 6.28589 18.8489C6.52778 18.8173 6.77305 18.7186 7.11133 18.5412C7.60852 18.2804 8.2031 18.27 8.69012 18.549C9.17714 18.8281 9.46533 19.3443 9.48635 19.9021C9.50065 20.2815 9.53719 20.5417 9.63056 20.7654C9.83509 21.2554 10.2274 21.6448 10.7212 21.8478C11.0915 22 11.561 22 12.5 22C13.439 22 13.9085 22 14.2788 21.8478C14.7726 21.6448 15.1649 21.2554 15.3694 20.7654C15.4628 20.5417 15.4994 20.2815 15.5137 19.902C15.5347 19.3443 15.8228 18.8281 16.3098 18.549C16.7968 18.2699 17.3914 18.2804 17.8886 18.5412C18.2269 18.7186 18.4721 18.8172 18.714 18.8488C19.2439 18.9181 19.7798 18.7756 20.2038 18.4527C20.5219 18.2105 20.7566 17.807 21.2261 16.9999C21.6956 16.1929 21.9303 15.7894 21.9827 15.395C22.0524 14.8691 21.9088 14.3372 21.5835 13.9164C21.4349 13.7243 21.2262 13.5628 20.9022 13.3608C20.4261 13.0639 20.1197 12.558 20.1197 11.9999C20.1197 11.4418 20.4261 10.9361 20.9022 10.6392C21.2263 10.4371 21.435 10.2757 21.5836 10.0835C21.9089 9.66273 22.0525 9.13087 21.9828 8.60497C21.9304 8.21055 21.6957 7.80703 21.2262 7C20.7567 6.19297 20.522 5.78945 20.2039 5.54727C19.7799 5.22436 19.244 5.08185 18.7141 5.15109C18.4722 5.18269 18.2269 5.28136 17.8887 5.4588C17.3915 5.71959 16.7969 5.73002 16.3099 5.45096C15.8229 5.17191 15.5347 4.65566 15.5136 4.09794C15.4993 3.71848 15.4628 3.45833 15.3694 3.23463C15.1649 2.74458 14.7726 2.35523 14.2788 2.15224ZM12.5 15C14.1695 15 15.5228 13.6569 15.5228 12C15.5228 10.3431 14.1695 9 12.5 9C10.8305 9 9.47716 10.3431 9.47716 12C9.47716 13.6569 10.8305 15 12.5 15Z" fill="black"/>
</svg>
)ICON",
        R"ICON(<svg width="24" height="24" viewBox="0 0 24 24" fill="none" xmlns="http://www.w3.org/2000/svg">
<path d="M18.2577 3.50828C18.538 3.62437 18.7207 3.89785 18.7207 4.20119V8.44383C18.7207 8.85805 18.3849 9.19383 17.9707 9.19383H13.728C13.4247 9.19383 13.1512 9.0111 13.0351 8.73085C12.9191 8.45059 12.9832 8.128 13.1977 7.9135L14.8007 6.3105C12.1674 5.20912 9.01606 5.7309 6.87348 7.87348C4.04217 10.7048 4.04217 15.2952 6.87348 18.1265C9.70478 20.9578 14.2952 20.9578 17.1265 18.1265C18.7727 16.4803 19.4622 14.2401 19.1935 12.0937C19.142 11.6827 19.4335 11.3078 19.8445 11.2563C20.2555 11.2049 20.6304 11.4963 20.6819 11.9073C21.0057 14.4934 20.1746 17.1997 18.1872 19.1872C14.7701 22.6043 9.2299 22.6043 5.81282 19.1872C2.39573 15.7701 2.39573 10.2299 5.81282 6.81282C8.55119 4.07444 12.6515 3.5312 15.9309 5.18028L17.4404 3.67086C17.6549 3.45637 17.9774 3.3922 18.2577 3.50828Z" fill="black"/>
</svg>
)ICON",
        R"ICON(<svg width="24" height="24" viewBox="0 0 24 24" fill="none" xmlns="http://www.w3.org/2000/svg">
<path fill-rule="evenodd" clip-rule="evenodd" d="M18 2.75C17.5858 2.75 17.25 2.41421 17.25 2C17.25 1.58579 17.5858 1.25 18 1.25H22C22.3034 1.25 22.5768 1.43273 22.6929 1.71299C22.809 1.99324 22.7449 2.31583 22.5304 2.53033L19.8107 5.25H22C22.4142 5.25 22.75 5.58579 22.75 6C22.75 6.41421 22.4142 6.75 22 6.75H18C17.6967 6.75 17.4232 6.56727 17.3071 6.28701C17.191 6.00676 17.2552 5.68417 17.4697 5.46967L20.1894 2.75H18ZM13.5 8.75C13.0858 8.75 12.75 8.41421 12.75 8C12.75 7.58579 13.0858 7.25 13.5 7.25H16.5C16.8034 7.25 17.0768 7.43273 17.1929 7.71299C17.309 7.99324 17.2449 8.31583 17.0304 8.53033L15.3107 10.25H16.5C16.9142 10.25 17.25 10.5858 17.25 11C17.25 11.4142 16.9142 11.75 16.5 11.75H13.5C13.1967 11.75 12.9232 11.5673 12.8071 11.287C12.691 11.0068 12.7552 10.6842 12.9697 10.4697L14.6894 8.75H13.5Z" fill="black"/>
<path d="M12 22C17.5228 22 22 17.5228 22 12C22 11.5373 21.3065 11.4608 21.0672 11.8568C19.9289 13.7406 17.8615 15 15.5 15C11.9101 15 9 12.0899 9 8.5C9 6.13845 10.2594 4.07105 12.1432 2.93276C12.5392 2.69347 12.4627 2 12 2C6.47715 2 2 6.47715 2 12C2 17.5228 6.47715 22 12 22Z" fill="black"/>
</svg>
)ICON",
    };
    return kind >= 0 && kind < 4 ? kSvg[kind] : nullptr;
}

void paintFrame(cairo_t* cr, int W, int H, Output* o) {
    if (o) o->zones.clear();
    const double k = revealK();
    if (g.goneAt && k <= 0.0) {
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_paint(cr);
        return;
    }
    paintWallpaper(cr, W, H);
    const Color onSurf = color("on_surface");
    const Color onSurfVar = color("on_surface_variant");
    const double S = std::clamp(H / 768.0, 0.55, 1.5);  // the theme's scale: design height 768

    double shakeX = 0;
    if (g.shakeAt) {
        const long e = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - *g.shakeAt).count();
        if (e < 420) { static const int steps[] = {8, -8, 6, -6, 4, -4, 0}; shakeX = steps[(e / 60) % 7] * S; }
    }

    const auto upper = [](std::string s) {
        for (char& c : s) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        return s;
    };

    time_t now = time(nullptr);
    tm lt{};
    localtime_r(&now, &lt);
    char buf[64];
    std::strftime(buf, sizeof buf, "%A, %b %-d", &lt);
    const std::string dateText = upper(buf);
    const TextSize dateS = text(cr, dateText, 0, 0, 11 * S, true, onSurf, 1, false, 0.12);
    const double pillW = dateS.w + 32 * S;
    const double clockScale = kPixelClockScale * S, clockBlockW = kPixelNatW * clockScale, clockBlockH = kPixelNatH * clockScale;
    double leftW = std::max(clockBlockW, pillW);
    const double leftH = clockBlockH + 24 * S + 44 * S;
    const double rightH = 14 * S + 24 * S + 168 * S + 24 * S + 180 * S;
    const double topY = (H - std::max(leftH, rightH)) / 2;
    const double leftY = (H - leftH) / 2;  // the clock column centred on the screen, as the right column is
    const double leftX = std::max(8.0, (W - (leftW + 96 * S + 376 * S)) / 2);
    const double rightX = leftX + leftW + 96 * S;

    paintPixelClock(cr, lt, leftX + (leftW - clockBlockW) / 2, leftY, clockScale);
    {
        const double pillY = leftY + clockBlockH + 24 * S;
        const double pillX = leftX + (leftW - pillW) / 2;
        rrect(cr, pillX, pillY, pillW, 44 * S, uimetric::kControl * S);
        srcRole(cr, "surface_container_high", 0.95);
        cairo_fill(cr);
        text(cr, dateText, pillX + (pillW - dateS.w) / 2, pillY + (44 * S - dateS.h) / 2, 11 * S, true, onSurf, 1, true, 0.12);
    }

    text(cr, "QUICK SETTINGS", rightX, topY, 11 * S, true, onSurfVar, 1, true, 0.14);
    const double gridY = topY + 14 * S + 24 * S;

    const auto tileIcon = [&](int kind, double cx, double cy, const Color& ink) {
        const double u = S, box = 22 * u;  // the Solar glyph's 24u box leaves ~2u padding, so 22u matches the old weight
        static RsvgHandle* handles[4] = {};
        if (!handles[kind]) handles[kind] = rsvg_handle_new_from_data(
            reinterpret_cast<const guint8*>(tileSvg(kind)), std::strlen(tileSvg(kind)), nullptr);
        RsvgHandle* h = handles[kind];
        if (!h) return;
        const int px = hidpi::bufferExtent(static_cast<int>(std::lround(box)), hidpi::scaleOf(cr));
        cairo_surface_t* mask = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
        cairo_t* mc = mkcr(mask);
        RsvgRectangle vp = {0, 0, double(px), double(px)};
        rsvg_handle_render_document(h, mc, &vp, nullptr);
        cairo_destroy(mc);
        cairo_surface_set_device_scale(mask, px / box, px / box);
        cairo_save(cr);
        cairo_set_source_rgba(cr, ink.r, ink.g, ink.b, 0.95);
        cairo_mask_surface(cr, mask, cx - box / 2, cy - box / 2);
        cairo_restore(cr);
        cairo_surface_destroy(mask);
    };
    const auto tile = [&](double x, double y, int act, const char* title, const std::string& sub, int kind, bool selected = false) {
        const bool pressed = g.press && g.press->second == act;
        const bool hover = g.hoverAct == act;
        const double inset = pressed ? 3 * S : 0;
        rrect(cr, x + inset, y + inset, 180 * S - 2 * inset, 76 * S - 2 * inset, uimetric::kWindow * S);
        srcRole(cr, pressed ? "primary" : selected ? "primary_container" : hover ? "surface_container_high" : "surface_container", 0.95);
        cairo_fill(cr);
        zone(o, x, y, 180 * S, 76 * S, act);
        const double ccx = x + 40 * S, ccy = y + 38 * S;
        cairo_arc(cr, ccx, ccy, 24 * S, 0, 2 * M_PI);
        srcRole(cr, pressed ? "primary_container" : "surface_container_high", 0.95);
        cairo_fill(cr);
        tileIcon(kind, ccx, ccy, pressed ? color("on_primary") : onSurf);
        const double tx = x + 76 * S;
        text(cr, title, tx, y + 21 * S, 12 * S, true, pressed ? color("on_primary") : hover ? onSurf : onSurfVar, 1, true, 0.08);
        text(cr, sub, tx, y + 39 * S, 9 * S, false, pressed ? color("on_primary") : onSurfVar, pressed ? 0.8 : hover ? 0.95 : 0.7, true, 0.08);
    };
    tile(rightX, gridY, ActPowerOff, "POWER", "SHUT DOWN", 0);
    const std::string sessSub = g.sessions.empty() ? "SESSION" : upper(g.sessions[g.selSession % g.sessions.size()].name);
    tile(rightX + 196 * S, gridY, ActSession, "SESSION", sessSub, 1, g.sessionMenu);
    tile(rightX, gridY + 92 * S, ActReboot, "REBOOT", "RESTART", 2);
    tile(rightX + 196 * S, gridY + 92 * S, ActSleep, "SLEEP", "SUSPEND", 3);

    const double cardX = rightX + shakeX, cardY = gridY + 168 * S + 24 * S, cardW = 376 * S, cardH = 180 * S;
    rrect(cr, cardX, cardY, cardW, cardH, uimetric::kWindow * S);
    srcRole(cr, "surface_container_lowest", 0.97);
    cairo_fill(cr);
    const double ix = cardX + 20 * S, iw = cardW - 40 * S;
    {
        const double hy = cardY + 20 * S;
        cairo_save(cr);
        src(cr, onSurfVar, 0.95);
        cairo_set_line_width(cr, 1.6 * S);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        rrect(cr, ix + 1 * S, hy + 4 * S, 10 * S, 8 * S, 2 * S);
        cairo_stroke(cr);
        cairo_arc(cr, ix + 6 * S, hy + 4 * S, 3.5 * S, M_PI, 0);
        cairo_stroke(cr);
        cairo_restore(cr);
        const TextSize hs = text(cr, "SYSTEM UI", ix + 20 * S, hy, 10 * S, true, onSurfVar, 1, true, 0.12);
        text(cr, "• now", ix + 20 * S + hs.w + 8 * S, hy, 10 * S, false, onSurfVar, 0.85);
        if (g.caps && editable()) {
            const TextSize cs = text(cr, "CAPS LOCK", 0, 0, 9 * S, true, color("tertiary"), 1, false, 0.12);
            text(cr, "CAPS LOCK", ix + iw - cs.w, hy + S, 9 * S, true, color("tertiary"), 1, true, 0.12);
        }
    }
    const double boxY = cardY + 46 * S, boxH = 52 * S;
    const bool wrongEmpty = g.phase == Phase::Pass && g.fails > 0 && g.field.empty();
    const bool showError = wrongEmpty || (g.statusBad && !g.statusText.empty());
    rrect(cr, ix, boxY, iw, boxH, uimetric::kControl * S);
    srcRole(cr, "surface_container", 0.95);
    cairo_fill_preserve(cr);
    if (showError) { srcRole(cr, "error", 0.95); cairo_set_line_width(cr, 2 * S); cairo_stroke(cr); }
    else if (editable()) { srcRole(cr, "primary", 0.95); cairo_set_line_width(cr, 2 * S); cairo_stroke(cr); }
    zone(o, ix, boxY, iw, boxH, ActField);
    const bool masked = g.phase == Phase::Pass || (g.phase == Phase::Prompt && g.promptHidden);
    cairo_save(cr);
    rrect(cr, ix, boxY, iw, boxH, uimetric::kControl * S);
    cairo_clip(cr);
    if (g.field.empty()) {
        std::string hint;
        Color hc = onSurfVar;
        if (g.phase == Phase::Busy) hint = "CHECKING…";
        else if (g.phase == Phase::Name) hint = "USERNAME";
        else if (g.phase == Phase::Prompt) {
            hint = upper(greetdata::trim(g.promptText));
            while (!hint.empty() && (hint.back() == ':' || hint.back() == ' ')) hint.pop_back();
            if (hint.empty()) hint = "PASSWORD REQUIRED";
        } else if (showError) { hint = "ACCESS DENIED"; hc = color("error"); }
        else if (!g.statusText.empty()) hint = g.statusText;
        else hint = "PASSWORD REQUIRED";
        const TextSize hs = text(cr, hint, 0, 0, 11 * S, true, hc, 1, false, 0.14);
        text(cr, hint, ix + (iw - hs.w) / 2, boxY + (boxH - hs.h) / 2, 11 * S, true, hc, 1, true, 0.14);
    } else if (masked) {
        size_t chars = 0;
        for (unsigned char c : g.field) if ((c & 0xC0) != 0x80) chars++;
        const size_t fit = static_cast<size_t>((iw - 40 * S) / (16 * S));
        const size_t shown = std::min(chars, fit);
        const double dotsW = shown * 16 * S;
        const double dx = ix + (iw - dotsW) / 2;
        for (size_t i = 0; i < shown; i++) {
            cairo_arc(cr, dx + 6 * S + i * 16 * S, boxY + boxH / 2, 4 * S, 0, 2 * M_PI);
            src(cr, onSurf);
            cairo_fill(cr);
        }
        if (editable() && g.blink) {
            srcRole(cr, "primary", 0.95);
            cairo_rectangle(cr, dx + dotsW + 3 * S, boxY + (boxH - 18 * S) / 2, 2 * S, 18 * S);
            cairo_fill(cr);
        }
    } else {
        const TextSize fts = text(cr, g.field, 0, 0, 18 * S, false, onSurf, 1, false);
        double tx = ix + (iw - fts.w) / 2;
        if (fts.w > iw - 16 * S) tx = ix + 8 * S;
        text(cr, g.field, tx, boxY + (boxH - fts.h) / 2, 18 * S, false, onSurf);
        if (editable() && g.blink) {
            srcRole(cr, "primary", 0.95);
            cairo_rectangle(cr, tx + fts.w + 3 * S, boxY + (boxH - 18 * S) / 2, 2 * S, 18 * S);
            cairo_fill(cr);
        }
    }
    cairo_restore(cr);

    const double rowY = boxY + boxH + 12 * S, rowH = 38 * S;
    {
        std::string label;
        if (nameMode()) label = g.typedName.empty() ? (canPick() ? "OTHER USER" : "WHO IS LOGGING IN?") : upper(g.typedName);
        else {
            const auto& u = g.users[g.selUser];
            label = upper(u.real.empty() || u.real == u.name ? u.name : u.real);
        }
        TextSize ls = text(cr, label, 0, 0, 10 * S, true, onSurfVar, 1, false, 0.1);
        while (ls.w > 118 * S && label.size() > 1) {
            size_t cut = label.size() - 1;
            while (cut > 0 && (static_cast<unsigned char>(label[cut]) & 0xC0) == 0x80) cut--;
            label.resize(cut);
            if (label.size() <= 1 || text(cr, label + "…", 0, 0, 10 * S, true, onSurfVar, 1, false, 0.1).w <= 118 * S) { label += "…"; break; }
            ls = text(cr, label, 0, 0, 10 * S, true, onSurfVar, 1, false, 0.1);
        }
        ls = text(cr, label, 0, 0, 10 * S, true, onSurfVar, 1, false, 0.1);
        const double chipW = ls.w + 32 * S;
        const bool pressed = g.press && g.press->second == ActUserNext;
        const bool hover = g.hoverAct == ActUserNext;
        rrect(cr, ix, rowY, chipW, rowH, uimetric::kControl * S);
        srcRole(cr, pressed ? "primary" : hover ? "surface_container_high" : "surface_container", 0.95);
        cairo_fill(cr);
        zone(o, ix, rowY, chipW, rowH, ActUserNext);
        text(cr, label, ix + (chipW - ls.w) / 2, rowY + (rowH - ls.h) / 2, 10 * S, true,
             pressed ? color("on_primary") : hover ? onSurf : onSurfVar, 1, true, 0.1);

        const double ux = ix + chipW + 12 * S, uw = iw - chipW - 12 * S;
        const bool upressed = g.press && g.press->second == ActUnlock;
        const bool uhover = g.hoverAct == ActUnlock;
        rrect(cr, ux, rowY, uw, rowH, uimetric::kControl * S);
        srcRole(cr, upressed ? "primary" : uhover ? "secondary_container" : "primary_container", 0.95);
        cairo_fill(cr);
        zone(o, ux, rowY, uw, rowH, ActUnlock);
        if (editable()) {
            const std::string ul = "UNLOCK →";
            const Color uc = upressed ? color("on_primary") : onSurf;
            const TextSize us = text(cr, ul, 0, 0, 10 * S, true, uc, 1, false, 0.15);
            text(cr, ul, ux + (uw - us.w) / 2, rowY + (rowH - us.h) / 2, 10 * S, true, uc, 1, true, 0.15);
        }
    }
    if (g.demo) {
        const std::string dh = "Demo: password rei, Esc to leave";
        const TextSize ds = text(cr, dh, 0, 0, 11 * S, false, onSurfVar, 1, false);
        text(cr, dh, cardX + (cardW - ds.w) / 2, cardY + cardH + 14 * S, 11 * S, false, onSurfVar, 0.85);
    }

    if (g.sessionMenu && (g.phase == Phase::Pass || g.phase == Phase::Name) && !g.sessions.empty()) {
        const double rowH = 36 * S;
        double mw = 180 * S;
        for (const auto& s : g.sessions) mw = std::max(mw, double(text(cr, s.name, 0, 0, 16 * S, false, onSurf, 1, false).w + 40 * S));
        const double mh = g.sessions.size() * rowH + 16 * S;
        const double mx = rightX + 196 * S, my = gridY + 76 * S + 8 * S;
        rrect(cr, mx, my + 6 * S, mw, mh, uimetric::kWindow * S);
        cairo_set_source_rgba(cr, 0, 0, 0, 0.32);
        cairo_fill(cr);
        rrect(cr, mx, my, mw, mh, uimetric::kWindow * S);
        srcRole(cr, "surface_container_high", 0.97);
        cairo_fill_preserve(cr);
        srcRole(cr, "outline", 0.45);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
        for (size_t i = 0; i < g.sessions.size(); i++) {
            const double ry = my + 8 * S + static_cast<double>(i) * rowH;
            const bool sel = static_cast<int>(i) == static_cast<int>(g.selSession);
            if (sel || static_cast<int>(i) == g.menuHover) {
                rrect(cr, mx + 6 * S, ry, mw - 12 * S, rowH, uimetric::kControl * S);
                srcRole(cr, sel ? "primary_container" : "surface_container_highest", 0.95);
                cairo_fill(cr);
            }
            text(cr, g.sessions[i].name, mx + 18 * S, ry + (rowH - 16 * S) / 2, 16 * S, false,
                 sel ? color("on_primary_container") : onSurf, 0.95);
            zone(o, mx + 6 * S, ry, mw - 12 * S, rowH, ActSessionItem + static_cast<int>(i));
        }
    }

    if (k < 1.0) {
        cairo_set_source_rgba(cr, 0, 0, 0, 1 - k);
        cairo_paint(cr);
    }
}

// ---- actions ------------------------------------------------------------------------------------------------------------------------

void statusFile(const char* what, long ms) {
    if (g.demo) return;
    const char* rt = std::getenv("XDG_RUNTIME_DIR");
    if (!rt || !*rt) return;
    const std::string path = std::string(rt) + "/rei-greet.status";
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return;
    char buf[64];
    const int n = std::snprintf(buf, sizeof buf, "%s %ld\n", what, ms);
    (void)!write(fd, buf, static_cast<size_t>(n));
    close(fd);
}
std::string greeterStateDir() {
    if (const char* e = std::getenv("REI_GREET_STATE")) return e;
    if (access("/var/lib/rei-greet/state", X_OK) == 0) return "/var/lib/rei-greet/state";
    return cacheDir() + "/greet-state";
}
void rememberLast() {
    if (g.demo) return;
    const std::string dir = greeterStateDir();
    if (access(dir.c_str(), X_OK) != 0 && !makeDirs(dir)) return;
    const std::string session = g.sessions.empty() ? "" : g.sessions[g.selSession % g.sessions.size()].id;
    writeAtomic(dir + "/last", userName() + "\n" + session + "\n", 0600);
}

void runDetached(const char* file, std::initializer_list<const char*> args) {
    const pid_t pid = fork();
    if (pid == 0) {
        pid_t extra = fork();
        if (extra == 0) {
            const int nul = open("/dev/null", O_RDWR);
            if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
            char* argv[16];
            int n = 0;
            argv[n++] = const_cast<char*>(file);
            for (const char* a : args) if (n < 15) argv[n++] = const_cast<char*>(a);
            argv[n] = nullptr;
            execvp(file, argv);
            _exit(127);
        }
        _exit(0);
    }
    if (pid > 0) { int st = 0; waitpid(pid, &st, 0); }
}
void hostQuit() {
    // Only quit a host greet-session spawned for us (REI_GREET_HOST): quitting a host we
    // are merely a guest on would close the owner's session. MangoWC is the only host;
    // any other name is an explicit no-op, never another compositor's quit command.
    if (g.demo) return;
    const char* host = std::getenv("REI_GREET_HOST");
    if (!host || !*host) return;
    if (std::strcmp(host, "mango") == 0) runDetached("mmsg", {"dispatch", "quit"});
}

void cycleUser(int dir) {
    if (!canPick() || g.phase == Phase::Busy || g.phase == Phase::Done) return;
    if (g.phase == Phase::Prompt) {  // switching user abandons the PAM prompt greetd is waiting on
        Ask a;
        a.kind = Ask::Cancel;
        pushAsk(std::move(a));
    }
    const int n = static_cast<int>(g.users.size()) + 1;
    int cur = static_cast<int>(g.selUser);
    cur = (cur + dir) % n;
    if (cur < 0) cur += n;
    g.selUser = static_cast<size_t>(cur);
    g.sessionMenu = false;
    g.typedName.clear();
    wipeStr(g.field);
    g.fails = 0;
    g.statusText.clear();
    g.phase = firstPhase();
}
void switchLayout() {
    if (g.layouts.size() < 2) return;
    const char* host = std::getenv("REI_GREET_HOST");
    if (!host || !*host) return;
    // MangoWC only: mmsg switches through its dispatcher (the group event updates g.layoutIdx).
    if (std::strcmp(host, "mango") == 0) runDetached("mmsg", {"dispatch", "switch_layout"});
}

void submit() {
    if (!editable()) return;
    g.sessionMenu = false;
    std::string text = g.field;
    wipeStr(g.field);
    g.statusText.clear();
    g.statusBad = false;
    if (g.phase == Phase::Name) {
        const std::string name = greetdata::trim(text);
        wipeStr(text);
        const bool okChars = !name.empty() && name.size() <= 64 &&
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-@") == std::string::npos;
        if (!okChars) { g.field = name; return; }
        g.typedName = name;
        Ask a;
        a.kind = Ask::Login;
        a.user = name;
        a.pass = std::nullopt;
        if (!g.sessions.empty()) {
            a.cmd = g.sessions[g.selSession % g.sessions.size()].cmd;
            a.env = g.sessions[g.selSession % g.sessions.size()].env();
        } else { a.cmd = {"mango"}; a.env = {"XDG_SESSION_TYPE=wayland"}; }
        g.phase = Phase::Busy;
        pushAsk(std::move(a));
    } else if (g.phase == Phase::Pass) {
        if (text.empty()) return;
        Ask a;
        a.kind = Ask::Login;
        a.user = userName();
        a.pass = text;
        wipeStr(text);
        if (!g.sessions.empty()) {
            a.cmd = g.sessions[g.selSession % g.sessions.size()].cmd;
            a.env = g.sessions[g.selSession % g.sessions.size()].env();
        } else { a.cmd = {"mango"}; a.env = {"XDG_SESSION_TYPE=wayland"}; }
        g.phase = Phase::Busy;
        pushAsk(std::move(a));
    } else if (g.phase == Phase::Prompt) {
        if (text.empty()) return;
        Ask a;
        a.kind = Ask::Answer;
        a.answer = text;
        wipeStr(text);
        g.phase = Phase::Busy;
        pushAsk(std::move(a));
    }
}

void onEv(const Ev& e) {
    const Phase back = firstPhase();
    switch (e.kind) {
        case Ev::Prompt:
            g.phase = Phase::Prompt;
            g.promptHidden = e.hidden;
            g.promptText = e.text;
            g.statusText.clear();
            break;
        case Ev::Info:
            g.statusText = e.text;
            g.statusBad = e.error;
            break;
        case Ev::Failed:
            g.fails++;
            g.shakeAt = Clock::now();
            g.statusText.clear();
            g.phase = back;
            break;
        case Ev::Error:
            g.statusText = e.text.empty() ? "Session failed to start" : e.text;
            g.statusBad = true;
            g.phase = back;
            break;
        case Ev::Started:
            statusFile("session", std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - g.startedAt).count());
            rememberLast();
            g.phase = Phase::Done;
            g.statusText.clear();
            if (!g.goneAt) g.goneAt = Clock::now();
            hostQuit();  // host dies in parallel with the fade; greetd proceeds only once greet-session exits (5 s grace, then force-kill)
            break;
        case Ev::Lost:
            std::fprintf(stderr, "rei-greet: greetd: %s\n", e.text.c_str());
            g.statusText = "No connection to greetd";
            g.statusBad = true;
            g.phase = back;
            g.lostQuitAt = Clock::now() + std::chrono::seconds(3);
            g.exitCode = 1;
            break;
    }
    wipeStr(g.field);
    if (g.phase == Phase::Name && !g.typedName.empty() && !g.goneAt) {
        g.field = g.typedName;
        g.field.reserve(1024);
    }
    g.field.reserve(1024);
}

// ---- Wayland --------------------------------------------------------------------------------------------------------------------------

void onBufferRelease(void*, wl_buffer* b) { wl_buffer_destroy(b); }
const wl_buffer_listener kBufferListener = {onBufferRelease};

void draw(Output& o);
void drawAll() { for (auto& o : g.outputs) if (o) draw(*o); }

void draw(Output& o) {
    if (!o.configured || o.w <= 0 || o.h <= 0) return;
    if (!g.bornAt) g.bornAt = Clock::now();
    hidpi::Frame hf;
    if (!hidpi::begin(hf, o.w, o.h, o.scale.factor(), "rei-greet")) return;
    cairo_t* cr = mkcr(hf.surface);
    paintFrame(cr, o.w, o.h, &o);
    cairo_destroy(cr);
    wl_buffer* buffer = hidpi::buffer(hf, g.shm);
    if (!buffer) return;
    wl_buffer_add_listener(buffer, &kBufferListener, nullptr);
    hidpi::present(o.surface, buffer, hf, o.scale);
    if (!g.firstFrame) {
        g.firstFrame = true;
        stamp("first-frame");
        statusFile("up", std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - g.startedAt).count());
    }
}

void onLayerConfigure(void* data, zwlr_layer_surface_v1* ls, uint32_t serial, uint32_t w, uint32_t h) {
    auto& o = *static_cast<Output*>(data);
    zwlr_layer_surface_v1_ack_configure(ls, serial);
    o.w = static_cast<int>(w);
    o.h = static_cast<int>(h);
    o.configured = true;
    draw(o);
}
void onLayerClosed(void* data, zwlr_layer_surface_v1*) {
    auto& o = *static_cast<Output*>(data);
    if (o.layer) zwlr_layer_surface_v1_destroy(o.layer);
    o.layer = nullptr;
    o.configured = false;
}
const zwlr_layer_surface_v1_listener kLayerListener = {onLayerConfigure, onLayerClosed};

void createLayerSurface(Output& o) {
    if (!g.layerShell || o.layer) return;
    o.surface = wl_compositor_create_surface(g.compositor);
    hidpi::attach(o.scale, o.surface, g.viewporter, g.fscaleMgr, [op = &o] { draw(*op); });
    o.layer = zwlr_layer_shell_v1_get_layer_surface(g.layerShell, o.surface, o.output,
                                                    ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "rei-greet");
    zwlr_layer_surface_v1_add_listener(o.layer, &kLayerListener, &o);
    zwlr_layer_surface_v1_set_anchor(o.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                                  ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(o.layer, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(o.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    zwlr_layer_surface_v1_set_size(o.layer, 0, 0);
    wl_surface_commit(o.surface);
}

const wl_output_listener kOutputListener = {
    [](void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {},
    [](void*, wl_output*, uint32_t, int32_t, int32_t, int32_t) {},
    [](void*, wl_output*) {},
    [](void*, wl_output*, int32_t) {},
    [](void* data, wl_output*, const char* name) {
        auto& o = *static_cast<Output*>(data);
        const std::string connector = name ? name : "";
        if (o.connector == connector) return;
        o.connector = connector;
        if (o.configured) draw(o);
    },
    [](void*, wl_output*, const char*) {},
};

void wakeInput() {
    g.lastInput = Clock::now();
    g.blink = true;
    g.lastBlinkFlip = Clock::now();
}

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
    if (!g.xkbState) return;
    xkb_state_update_mask(g.xkbState, depressed, latched, locked, 0, 0, group);
    const bool caps = xkb_state_mod_name_is_active(g.xkbState, XKB_MOD_NAME_CAPS, XKB_STATE_MODS_LOCKED) > 0;
    if (caps != g.caps || group != g.layoutIdx) {
        g.caps = caps;
        if (group < g.layouts.size()) g.layoutIdx = group;
        drawAll();
    }
}
void onKbRepeatInfo(void*, wl_keyboard*, int32_t, int32_t) {}

void handleTextKey(xkb_keysym_t sym, uint32_t code, bool ctrl) {
    if (g.sessionMenu) {
        const int n = static_cast<int>(g.sessions.size());
        if (sym == XKB_KEY_Up) { if (n) g.menuHover = ((g.menuHover - 1) % n + n) % n; return; }
        if (sym == XKB_KEY_Down || sym == XKB_KEY_Tab) { if (n) g.menuHover = (g.menuHover + 1) % n; return; }
        if (sym == XKB_KEY_ISO_Left_Tab) { if (n) g.menuHover = ((g.menuHover - 1) % n + n) % n; return; }
        if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) {
            if (n && g.menuHover >= 0) g.selSession = static_cast<size_t>(g.menuHover);
            g.sessionMenu = false;
            g.menuHover = -1;
            return;
        }
        if (sym == XKB_KEY_Escape) { g.sessionMenu = false; g.menuHover = -1; return; }
        g.sessionMenu = false;  // typing anything else closes the menu and continues into the field
        g.menuHover = -1;
    }
    if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) { submit(); return; }
    if (g.demo && sym == XKB_KEY_Escape && g.field.empty() && g.phase != Phase::Prompt) { g.done = true; g.exitCode = 2; return; }
    if (sym == XKB_KEY_Escape) {
        if (g.phase == Phase::Prompt) {
            Ask a;
            a.kind = Ask::Cancel;
            pushAsk(std::move(a));
            g.phase = firstPhase();
            g.statusText.clear();
        }
        wipeStr(g.field);
        return;
    }
    if (sym == XKB_KEY_Up || sym == XKB_KEY_Left) { cycleUser(-1); return; }
    if (sym == XKB_KEY_Down || sym == XKB_KEY_Right) { cycleUser(1); return; }
    if (sym == XKB_KEY_Tab || sym == XKB_KEY_ISO_Left_Tab) {
        if (!g.sessions.empty() && (g.phase == Phase::Pass || g.phase == Phase::Name)) {
            g.sessionMenu = true;
            g.menuHover = static_cast<int>(g.selSession);
            if (sym == XKB_KEY_ISO_Left_Tab && g.sessions.size() > 1)
                g.menuHover = (g.menuHover - 1 + static_cast<int>(g.sessions.size())) % static_cast<int>(g.sessions.size());
        }
        return;
    }
    if (ctrl && (sym == XKB_KEY_u || sym == XKB_KEY_U)) { wipeStr(g.field); return; }
    if (sym == XKB_KEY_BackSpace) {
        while (!g.field.empty() && (static_cast<unsigned char>(g.field.back()) & 0xC0) == 0x80) g.field.pop_back();
        if (!g.field.empty()) g.field.pop_back();
        return;
    }
    if (ctrl) return;
    if (!g.xkbState) return;
    char buf[16];
    const int n = xkb_state_key_get_utf8(g.xkbState, code, buf, sizeof buf);
    if (n <= 0 || static_cast<unsigned char>(buf[0]) < 0x20 || buf[0] == 0x7f) return;
    if (g.field.size() + static_cast<size_t>(n) > 4096) return;
    g.field.append(buf, static_cast<size_t>(n));
    if (g.statusBad) { g.statusText.clear(); g.statusBad = false; }
}

void onKey(void*, wl_keyboard*, uint32_t, uint32_t, uint32_t key, uint32_t state) {
    if (state != WL_KEYBOARD_KEY_STATE_PRESSED || !g.xkbState || !editable()) return;
    wakeInput();
    const uint32_t code = key + 8;
    const xkb_keysym_t sym = xkb_state_key_get_one_sym(g.xkbState, code);
    const bool ctrl = xkb_state_mod_name_is_active(g.xkbState, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
    const bool alt = xkb_state_mod_name_is_active(g.xkbState, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0;
    const bool super = xkb_state_mod_name_is_active(g.xkbState, XKB_MOD_NAME_LOGO, XKB_STATE_MODS_EFFECTIVE) > 0;
    if (!ctrl && !alt && !super) handleTextKey(sym, code, false);
    else if (ctrl && !alt && !super) handleTextKey(sym, code, true);
    else return;
    drawAll();
}
const wl_keyboard_listener kKeyboardListener = {onKeymap, onKbEnter, onKbLeave, onKey, onKbModifiers, onKbRepeatInfo};

int zoneAt(Output& o, double x, double y) {
    for (auto it = o.zones.rbegin(); it != o.zones.rend(); ++it)
        if (x >= it->x && x <= it->x + it->w && y >= it->y && y <= it->y + it->h) return it->act;
    return -1;
}
Output* outputOf(wl_surface* s) {
    for (auto& o : g.outputs) if (o && o->surface == s) return o.get();
    return nullptr;
}
void activate(int act, bool back) {
    wakeInput();
    if (act >= ActSessionItem) {
        const int idx = act - ActSessionItem;
        if (idx >= 0 && idx < static_cast<int>(g.sessions.size())) g.selSession = static_cast<size_t>(idx);
        g.sessionMenu = false;
        g.menuHover = -1;
        drawAll();
        return;
    }
    switch (act) {
        case ActField: g.sessionMenu = false; break;
        case ActUserPrev: cycleUser(back ? 1 : -1); break;
        case ActUserNext: cycleUser(back ? -1 : 1); break;
        case ActSession:
            if (!g.sessions.empty() && (g.phase == Phase::Pass || g.phase == Phase::Name)) {
                g.sessionMenu = !g.sessionMenu;
                if (g.sessionMenu) g.menuHover = static_cast<int>(g.selSession);
            }
            break;
        case ActLayout: switchLayout(); break;
        case ActUnlock: submit(); break;
        case ActSleep: case ActReboot: case ActPowerOff: {
            if (g.demo) { g.statusText = "Not in demo"; g.statusBad = false; break; }
            const char* cmd = act == ActSleep ? "suspend" : act == ActReboot ? "reboot" : "poweroff";
            g.statusText = act == ActSleep ? "Sleeping…" : act == ActReboot ? "Rebooting…" : "Powering off…";
            runDetached("loginctl", {cmd});
            break;
        }
        default: break;
    }
    drawAll();
}
void onPtrEnter(void*, wl_pointer*, uint32_t, wl_surface* surface, wl_fixed_t x, wl_fixed_t y) {
    g.ptrSurface = surface;
    g.ptrX = wl_fixed_to_double(x);
    g.ptrY = wl_fixed_to_double(y);
}
void onPtrLeave(void*, wl_pointer*, uint32_t, wl_surface* surface) {
    if (g.ptrSurface == surface) g.ptrSurface = nullptr;
    g.press.reset();
}
void onPtrMotion(void*, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) {
    wakeInput();
    g.ptrX = wl_fixed_to_double(x);
    g.ptrY = wl_fixed_to_double(y);
    if (Output* o = outputOf(g.ptrSurface)) {
        const int act = zoneAt(*o, g.ptrX, g.ptrY);
        if (act != g.hoverAct) {
            g.hoverAct = act;
            if (act >= ActSessionItem) g.menuHover = act - ActSessionItem;
            drawAll();
        }
    }
}
void onPtrButton(void*, wl_pointer*, uint32_t, uint32_t, uint32_t button, uint32_t state) {
    Output* o = outputOf(g.ptrSurface);
    if (!o) return;
    if (state == WL_POINTER_BUTTON_STATE_PRESSED && (button == 0x110 || button == 0x111)) {
        const int act = zoneAt(*o, g.ptrX, g.ptrY);
        if (act >= 0) g.press = std::pair<Output*, int>{o, act};
    } else if (state == WL_POINTER_BUTTON_STATE_RELEASED && g.press) {
        const int act = zoneAt(*o, g.ptrX, g.ptrY);
        if (g.press->first == o && act == g.press->second) activate(act, button == 0x111);
        g.press.reset();
    }
}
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
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !g.keyboard) {
        g.keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(g.keyboard, &kKeyboardListener, nullptr);
    }
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !g.pointer) {
        g.pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(g.pointer, &kPointerListener, nullptr);
    }
}
void onSeatName(void*, wl_seat*, const char*) {}
const wl_seat_listener kSeatListener = {onSeatCaps, onSeatName};

void onGlobal(void*, wl_registry* reg, uint32_t name, const char* iface, uint32_t version) {
    if (!std::strcmp(iface, wl_compositor_interface.name))
        g.compositor = static_cast<wl_compositor*>(wl_registry_bind(reg, name, &wl_compositor_interface, std::min(version, 4u)));
    else if (!std::strcmp(iface, wl_shm_interface.name))
        g.shm = static_cast<wl_shm*>(wl_registry_bind(reg, name, &wl_shm_interface, 1));
    else if (!std::strcmp(iface, wp_viewporter_interface.name) && !hidpi::disabled())
        g.viewporter = static_cast<wp_viewporter*>(wl_registry_bind(reg, name, &wp_viewporter_interface, 1));
    else if (!std::strcmp(iface, wp_fractional_scale_manager_v1_interface.name) && !hidpi::disabled())
        g.fscaleMgr = static_cast<wp_fractional_scale_manager_v1*>(wl_registry_bind(reg, name, &wp_fractional_scale_manager_v1_interface, 1));
    else if (!std::strcmp(iface, wl_seat_interface.name)) {
        g.seat = static_cast<wl_seat*>(wl_registry_bind(reg, name, &wl_seat_interface, std::min(version, 5u)));
        wl_seat_add_listener(g.seat, &kSeatListener, nullptr);
    } else if (!std::strcmp(iface, zwlr_layer_shell_v1_interface.name))
        g.layerShell = static_cast<zwlr_layer_shell_v1*>(wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, 1));
    else if (!std::strcmp(iface, wl_output_interface.name)) {
        auto o = std::make_unique<Output>();
        o->name = name;
        o->output = static_cast<wl_output*>(wl_registry_bind(reg, name, &wl_output_interface, std::min(version, 4u)));
        Output* raw = o.get();
        wl_output_add_listener(raw->output, &kOutputListener, raw);
        g.outputs.push_back(std::move(o));
        createLayerSurface(*raw);
    }
}
void onGlobalRemove(void*, wl_registry*, uint32_t name) {
    for (auto it = g.outputs.begin(); it != g.outputs.end(); ++it) {
        if ((*it)->name != name) continue;
        Output& o = **it;
        if (o.layer) zwlr_layer_surface_v1_destroy(o.layer);
        hidpi::detach(o.scale);
        if (o.surface) wl_surface_destroy(o.surface);
        if (o.output) wl_output_destroy(o.output);
        g.outputs.erase(it);
        return;
    }
}
const wl_registry_listener kRegistryListener = {onGlobal, onGlobalRemove};

// ---- data loading ---------------------------------------------------------------------------------------------------------------------

bool runnable(const std::string& p) {
    const auto x = [](const std::string& f) { return access(f.c_str(), X_OK) == 0; };
    if (p.find('/') != std::string::npos) return x(p);
    std::string path = "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin";
    if (const char* e = std::getenv("PATH")) path = e;
    std::stringstream ss(path);
    std::string dir;
    while (std::getline(ss, dir, ':')) if (!dir.empty() && x(dir + "/" + p)) return true;
    return false;
}
std::vector<greetdata::Session> loadSessions() {
    std::vector<std::string> dirs;
    std::string dataDirs = "/usr/local/share:/usr/share";
    if (const char* e = std::getenv("XDG_DATA_DIRS")) if (*e) dataDirs = e;
    std::stringstream ss(dataDirs);
    std::string d;
    while (std::getline(ss, d, ':')) if (!d.empty() && d[0] == '/') dirs.push_back(d + "/wayland-sessions");
    for (const char* extra : {"/usr/local/share/wayland-sessions", "/usr/share/wayland-sessions"})
        if (std::find(dirs.begin(), dirs.end(), extra) == dirs.end()) dirs.push_back(extra);
    std::vector<greetdata::Session> out;
    for (const std::string& dir : dirs) {
        DIR* id = opendir(dir.c_str());
        if (!id) continue;
        std::vector<std::string> files;
        while (const dirent* e = readdir(id)) {
            const std::string n = e->d_name;
            if (n.ends_with(".desktop")) files.push_back(dir + "/" + n);
        }
        closedir(id);
        std::sort(files.begin(), files.end());
        for (const std::string& f : files) {
            const std::string stem = f.substr(f.rfind('/') + 1, f.size() - f.rfind('/') - 1 - 8);
            if (std::any_of(out.begin(), out.end(), [&](const greetdata::Session& s) { return s.id == stem; })) continue;
            if (const auto s = greetdata::parseDesktop(stem, readFile(f), runnable)) out.push_back(*s);
        }
    }
    return out;
}
std::pair<std::string, std::string> loadLast() {
    for (const std::string& dir : {greeterStateDir(), std::string("/var/lib/rei-greet/state")}) {
        const std::string t = readFile(dir + "/last");
        if (t.empty()) continue;
        std::istringstream in(t);
        std::string a, b;
        std::getline(in, a);
        std::getline(in, b);
        return {greetdata::trim(a), greetdata::trim(b)};
    }
    return {};
}

void loadData() {
    const auto defs = greetdata::loginDefs(readFile("/etc/login.defs"));
    g.users = greetdata::parseUsers(readFile("/etc/passwd"), defs.first, defs.second);
    g.sessions = loadSessions();
    const auto [lastUser, lastSession] = loadLast();
    g.selUser = 0;
    for (size_t i = 0; i < g.users.size(); i++) if (g.users[i].name == lastUser) g.selUser = i;
    g.selSession = 0;
    bool found = false;
    for (size_t i = 0; i < g.sessions.size(); i++)
        if (g.sessions[i].id == lastSession) { g.selSession = i; found = true; }
    if (!found)
        for (size_t i = 0; i < g.sessions.size(); i++)
            if (g.sessions[i].id.find("mango") != std::string::npos) { g.selSession = i; break; }
    {
        std::stringstream ss(g_look.kbLayout);
        std::string cell;
        while (std::getline(ss, cell, ',')) {
            cell = greetdata::trim(cell.substr(0, cell.find('(')));
            if (!cell.empty()) g.layouts.push_back(cell);
        }
    }
    g.powerOk = access("/run/systemd/seats", X_OK) == 0 && runnable("loginctl");
    g.phase = firstPhase();
    g.field.reserve(1024);
    if (!g_look.wallpaperPath.empty() && access(g_look.wallpaperPath.c_str(), R_OK) != 0) g_look.wallpaperPath.clear();
    if (!g_look.wallpaperPath.empty()) {
        g_wallPending = true;
        std::thread(decodeWallpaperAsync).detach();
    }
}

// ---- --sync ---------------------------------------------------------------------------------------------------------------------------

bool copyQuotedField(const std::string& text, const char* key, std::string& out) {
    const std::string pat = std::string("\"") + key + "\"";
    const size_t k = text.find(pat);
    if (k == std::string::npos) return false;
    const size_t q1 = text.find('"', text.find(':', k) + 1);
    if (q1 == std::string::npos) return false;
    const size_t q2 = text.find('"', q1 + 1);
    if (q2 == std::string::npos) return false;
    out = text.substr(q1 + 1, q2 - q1 - 1);
    return true;
}
std::string fileExt(const std::string& path) {
    const size_t dot = path.rfind('.');
    if (dot == std::string::npos) return "";
    std::string e = path.substr(dot + 1);
    std::string kept;
    for (char c : e) if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) kept += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return kept.size() >= 1 && kept.size() <= 5 ? "." + kept : "";
}
bool copyIntoLook(const std::string& src, const std::string& dstDir, const std::string& base, std::string& writtenName) {
    writtenName = base + fileExt(src);
    const std::string dst = dstDir + "/" + writtenName;
    struct stat ss {}, ds {};
    if (stat(src.c_str(), &ss) == 0 && stat(dst.c_str(), &ds) == 0 && ss.st_size == ds.st_size && ss.st_mtime == ds.st_mtime) return true;
    const std::string data = readCappedNoFollow(src, 64u << 20);
    if (data.empty()) return false;
    if (!writeAtomic(dst, data, 0644)) return false;
    const struct utimbuf ut{ss.st_atime, ss.st_mtime};  // stamp the copy with the source time so the check above can skip a later sync
    utime(dst.c_str(), &ut);
    return true;
}
std::pair<std::string, std::string> findKbLayout() {
    // MangoWC only; anything else (or nothing) falls back to the plain default.
    std::string layout, options;
    const std::string mango = readFile(homeDir() + "/.config/mango/config.toml");
    if (copyQuotedField(mango, "xkb_rules_layout", layout)) {
        copyQuotedField(mango, "xkb_rules_options", options);
        return {layout, options};
    }
    return {"us", "grp:alt_shift_toggle"};
}
int syncLook() {
    const std::string dir = lookDirPath();
    struct stat st {};
    if (stat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) return 0;  // not installed: apply.sh calls this unconditionally
    const std::string colors = readFile(stateDir() + "/generated/colors.json");
    const std::string trimmed = greetdata::trim(colors);
    if (trimmed.empty() || trimmed.front() != '{') {
        std::fprintf(stderr, "rei-greet --sync: no colours at %s\n", (stateDir() + "/generated/colors.json").c_str());
        return 1;
    }
    const std::string cfg = readFile(configPath());
    const auto num = [&cfg](const char* key, const char* dflt) {
        std::string v;
        return jsonValue(cfg, key, v) ? v : std::string(dflt);
    };
    const auto str = [&cfg](const char* key) {
        std::string v;
        return jsonValue(cfg, key, v) ? v : std::string();
    };
    std::string wallpaper = greetdata::trim(readFile(stateDir() + "/wallpaper.txt"));
    std::string wallName;
    if (!wallpaper.empty() && !copyIntoLook(wallpaper, dir, "wallpaper", wallName)) wallName.clear();
    const auto [kbLayout, kbSwitch] = findKbLayout();
    std::string out = "{\n\"colors\": " + trimmed + ",\n";
    out += "\"clock24\": " + num("clock24", "1") + ",\n";
    out += "\"language\": " + greetproto::jsonEscape(str("language").empty() ? "en" : str("language")) + ",\n";
    out += "\"fontFamily\": " + greetproto::jsonEscape(str("fontFamily")) + ",\n";
    out += "\"fontWeightText\": " + num("fontWeightText", "450") + ",\n";
    out += "\"fontWeightTitle\": " + num("fontWeightTitle", "550") + ",\n";
    out += "\"colorMode\": " + greetproto::jsonEscape(str("colorMode")) + ",\n";
    out += "\"uiBackground\": " + greetproto::jsonEscape(str("uiBackground")) + ",\n";
    std::string dimV = str("greetDim").empty() ? num("dim", "0.38") : str("greetDim");
    {   // only a plain number in [0,1] may reach look.json (the greeter user reads it)
        char* endp = nullptr;
        const double d = std::strtod(dimV.c_str(), &endp);
        dimV = (endp && *endp == '\0' && d >= 0.0 && d <= 1.0) ? dimV : "0.38";
    }
    out += "\"greetDim\": " + dimV + ", \"dim\": " + dimV + ",\n";
    out += "\"greetUsers\": " + greetproto::jsonEscape(str("greetUsers").empty() ? "list" : str("greetUsers")) + ",\n";
    out += "\"greetNumlock\": " + num("greetNumlock", "true") + ", \"greetPower\": " + num("greetPower", "true") + ",\n";
    out += "\"kbLayout\": " + greetproto::jsonEscape(kbLayout.empty() ? "us" : kbLayout) + ",\n";
    out += "\"kbSwitch\": " + greetproto::jsonEscape(kbSwitch) + ",\n";
    if (!wallName.empty()) out += "\"wallpaper\": " + greetproto::jsonEscape(wallName) + ",\n";
    out += "\"_\": \"written by rei-greet --sync (the greeter user reads this; do not edit colours by hand)\"\n}\n";
    if (!writeAtomic(dir + "/look.json", out, 0644)) {
        std::fprintf(stderr, "rei-greet --sync: cannot write %s/look.json\n", dir.c_str());
        return 1;
    }
    return 0;
}

// ---- --shot ----------------------------------------------------------------------------------------------------------------------------

int shot(const std::string& outDir) {
    g_look = loadLook();
    applyShellFont(g_look.fontFamily, g_look.fontWeightText, g_look.fontWeightTitle);
    g.users = {{"hj", "H J"}, {"guest", ""}};
    g.sessions = {{"mango", "Mango", {"mango"}, "mango"}};
    g.selUser = 0;
    g.selSession = 0;
    g.layouts = {"us", "ru"};
    g.powerOk = true;
    g.bornAt = Clock::now() - std::chrono::seconds(5);
    if (mkdir(outDir.c_str(), 0755) != 0 && errno != EEXIST) return 1;
    struct Case { const char* name; Phase phase; const char* field; int fails; const char* prompt; };
    const Case cases[] = {
        {"pass", Phase::Pass, "xxxxxx", 0, ""},
        {"wrong", Phase::Pass, "", 1, ""},
        {"busy", Phase::Busy, "xxxxxx", 0, ""},
        {"name", Phase::Name, "some", 0, ""},
        {"prompt", Phase::Prompt, "12345", 0, "Verification code:"},
        {"menu", Phase::Pass, "xxxxxx", 0, ""},
    };
    for (const Case& c : cases) {
        g.phase = c.phase;
        g.selUser = c.phase == Phase::Name ? g.users.size() : 0;
        g.field = c.field;
        g.fails = c.fails;
        g.promptText = c.prompt;
        g.promptHidden = c.phase != Phase::Prompt;
        g.typedName = c.phase == Phase::Name ? "some" : "";
        g.sessionMenu = std::string(c.name) == "menu";
        g.menuHover = g.sessionMenu ? static_cast<int>(g.selSession) : -1;
        g.goneAt.reset();
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720);
        cairo_t* cr = mkcr(s);
        paintFrame(cr, 1280, 720, nullptr);
        cairo_destroy(cr);
        const std::string path = outDir + "/greet-" + c.name + ".png";
        const int rc = cairo_surface_write_to_png(s, path.c_str());
        cairo_surface_destroy(s);
        if (rc != 0) return 1;
        std::printf("%s\n", path.c_str());
    }
    return 0;
}

// ---- main loop --------------------------------------------------------------------------------------------------------------------------

void harden() {
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    const struct rlimit core{0, 0};
    setrlimit(RLIMIT_CORE, &core);
}

int run() {
    if (!g.demo) harden();
    if (!g.demo && !std::getenv("GREETD_SOCK")) {
        // Started by hand instead of by greetd: say so instead of flashing the face for 3 s.
        std::fprintf(stderr, "rei-greet: GREETD_SOCK is not set — greetd starts this greeter via installer/greetd/greet-session;\n"
                             "run with --demo to try it inside your session.\n");
        hostQuit();
        return 1;
    }
    pipe(g_askPipe);
    pipe(g_evPipe);
    fcntl(g_evPipe[0], F_SETFL, O_NONBLOCK);
    std::thread(g.demo ? demoThread : greetdThread).detach();

    g.xkbCtx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    g.display = wl_display_connect(nullptr);
    if (!g.display) { std::fprintf(stderr, "rei-greet: no Wayland display\n"); hostQuit(); return 1; }  // quit the host too: greet-session waits on it; a live host with no greeter is a blank screen forever
    g.registry = wl_display_get_registry(g.display);
    wl_registry_add_listener(g.registry, &kRegistryListener, nullptr);
    wl_display_roundtrip(g.display);
    wl_display_roundtrip(g.display);
    if (!g.compositor || !g.shm || !g.layerShell) {
        std::fprintf(stderr, "rei-greet: the compositor lacks layer-shell\n");
        hostQuit();  // same reason as the display failure above
        return 1;
    }
    for (auto& o : g.outputs) createLayerSurface(*o);

    const int wlfd = wl_display_get_fd(g.display);
    while (!g.done) {
        wl_display_flush(g.display);
        while (wl_display_prepare_read(g.display) != 0) wl_display_dispatch_pending(g.display);
        const bool fading = g.goneAt && revealK() > 0;
        const bool blinkActive = editable() && !g.goneAt && Clock::now() - g.lastInput < std::chrono::seconds(30);
        const bool entering = g.bornAt && Clock::now() - *g.bornAt < std::chrono::milliseconds(450) && !g.goneAt;
        int timeout = 1000;
        if (fading || entering || g.goneAt) timeout = 33;  // goneAt: poll finely until the exit below fires, not once a second
        else if (blinkActive) timeout = 500;
        if (g.lostQuitAt) {
            const long msLeft = std::chrono::duration_cast<std::chrono::milliseconds>(*g.lostQuitAt - Clock::now()).count();
            timeout = static_cast<int>(std::clamp<long>(msLeft, 0, timeout));
        }
        struct pollfd fds[2] = {{wlfd, POLLIN, 0}, {g_evPipe[0], POLLIN, 0}};
        if (poll(fds, 2, timeout) < 0 && errno != EINTR) { wl_display_cancel_read(g.display); break; }
        if (fds[0].revents & POLLIN) wl_display_read_events(g.display);
        else wl_display_cancel_read(g.display);
        wl_display_dispatch_pending(g.display);

        if (fds[1].revents & POLLIN) {
            char buf[64];
            (void)!read(g_evPipe[0], buf, sizeof buf);
            std::deque<Ev> evs;
            { std::lock_guard<std::mutex> lk(g_chanMx); evs.swap(g_evs); }
            for (const Ev& e : evs) onEv(e);
            drawAll();
        }

        const auto now = Clock::now();
        bool redraw = false;
        tm lt{};
        const time_t tt = time(nullptr);
        localtime_r(&tt, &lt);
        if (lt.tm_min != g.lastMinute) { g.lastMinute = lt.tm_min; redraw = true; }
        if (blinkActive && now - g.lastBlinkFlip >= std::chrono::milliseconds(530)) {
            g.blink = !g.blink;
            g.lastBlinkFlip = now;
            redraw = true;
        }
        if (editable() && now - g.lastInput > std::chrono::seconds(60) && !g.field.empty()) {
            wipeStr(g.field);
            redraw = true;
        }
        if (fading || entering) redraw = true;
        if (g.goneAt && now - *g.goneAt >= std::chrono::milliseconds(300)) {  // fade is 260 ms; exit on time alone so a host that already quit (dead display, no black frame ever paints) cannot strand the loop
            g.exitCode = 0;
            break;
        }
        if (g.lostQuitAt && now >= *g.lostQuitAt) break;
        if (g.demo && now - g.startedAt > std::chrono::seconds(180)) break;
        if (redraw) drawAll();
    }
    hostQuit();  // every exit path: a hosted greeter that dies without quitting its host strands greet-session on a blank host
    return g.exitCode;
}

}  // namespace

void stamp(const char* what) {  // stage times in greet.log: which leg of a login is slow
    if (g.demo) return;
    const auto now = std::chrono::system_clock::now();
    const long ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm lt{};
    localtime_r(&tt, &lt);
    char buf[64];
    std::strftime(buf, sizeof buf, "%F %T", &lt);
    std::fprintf(stderr, "%s.%03ld rei-greet: %s\n", buf, ms, what);
}

int main(int argc, char** argv) {
    const std::string arg1 = argc > 1 ? argv[1] : "";
    if (arg1 == "--version") { std::printf("rei-greet %s\n", REI_VERSION); return 0; }
    if (arg1 == "-h" || arg1 == "--help") {
        std::printf("rei-greet [--demo] | --shot DIR | --sync | host-config mango [--plain]\n");
        return 0;
    }
    if (arg1 == "--sync") return syncLook();
    if (arg1 == "host-config") {
        const std::string host = argc > 2 ? argv[2] : "mango";
        const bool plain = argc > 3 && std::strcmp(argv[3], "--plain") == 0;
        Look look = loadLook();
        std::string layout = look.kbLayout.empty() ? "us" : look.kbLayout;
        if (host != "mango") {  // MangoWC is the only host; anything else fails, no config
            std::fprintf(stderr, "rei-greet host-config: mango\n");
            return 2;
        }
        std::fputs(greetdata::buildMangoConfig(layout, look.kbSwitch, look.numlock, plain).c_str(), stdout);
        return 0;
    }
    if (arg1 == "--shot") {
        if (argc < 3) { std::fprintf(stderr, "rei-greet --shot DIR\n"); return 2; }
        return shot(argv[2]);
    }
    g.demo = arg1 == "--demo";
    g.startedAt = Clock::now();
    g_look = loadLook();
    readClockPeriods();
    applyShellFont(g_look.fontFamily, g_look.fontWeightText, g_look.fontWeightTitle);
    loadData();
    if (g.sessions.empty() && !g.demo) std::fprintf(stderr, "rei-greet: no Wayland sessions found\n");
    return run();
}
