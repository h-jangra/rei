#include "commands/screenshot.h"
#include "core/config.h"
#include "core/filesystem.h"
#include "core/json.h"
#include "core/process.h"
#include "fileutil.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace rei::commands::screenshot {

namespace {

std::string timestampedPath(const std::string& dir) {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t tt = system_clock::to_time_t(now);
    struct tm tm{};
    localtime_r(&tt, &tm);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "Screenshot_%04d-%02d-%02d_%02d.%02d.%02d.%03lld.png",
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                  tm.tm_hour, tm.tm_min, tm.tm_sec,
                  static_cast<long long>(ms.count()));
    return dir + "/" + buf;
}

bool fileNonEmpty(const std::string& path) {
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0 && st.st_size > 0;
}

void copyFileToClipboard(const std::string& file) {
    if (core::findInPath("wl-copy").empty()) return;
    const std::string data = readFile(file, 128 * 1024 * 1024);
    if (!data.empty()) core::runCapture({"wl-copy"}, 5000, data);
}

void spawnNotifyWithEdit(const std::string& file) {
    if (core::findInPath("notify-send").empty()) return;
    const pid_t pid = ::fork();
    if (pid != 0) return;
    ::setsid();
    const pid_t grand = ::fork();
    if (grand > 0) _exit(0);
    const int nul = ::open("/dev/null", O_RDWR);
    if (nul >= 0) { ::dup2(nul, STDIN_FILENO); ::dup2(nul, STDERR_FILENO); if (nul > 2) ::close(nul); }
    const auto res = core::runCapture(
        {"notify-send", "-a", "rei", "-i", file, "-A", "edit=Edit", "-w", "Screenshot saved", file},
        900000);
    if (core::trim(res.stdoutData) == "edit" && !core::findInPath("swappy").empty()) {
        execlp("swappy", "swappy", "-f", file.c_str(), "-o", file.c_str(), static_cast<char*>(nullptr));
    }
    _exit(0);
}

std::string activeMonitorName() {
    const auto res = core::runCapture({"mmsg", "get", "all-monitors"}, 3000);
    core::json::Value root;
    if (!core::json::parse(res.stdoutData, root)) return "";
    const auto* monitors = root.get("monitors");
    if (!monitors || !monitors->isArray()) return "";
    for (const auto& m : monitors->asArray()) {
        const auto* active = m.get("active");
        if (active && active->isBool() && active->asBool()) {
            return m.getString("name");
        }
    }
    return "";
}

bool focusedWindowGeometry(std::string& outGeom) {
    const auto res = core::runCapture({"mmsg", "get", "focusing-client"}, 3000);
    core::json::Value root;
    if (!core::json::parse(res.stdoutData, root) || !root.isObject()) return false;
    const auto* id = root.get("id");
    if (!id || id->isNull()) return false;

    int wx = static_cast<int>(root.getInt("x"));
    int wy = static_cast<int>(root.getInt("y"));
    int ww = static_cast<int>(root.getInt("width"));
    int wh = static_cast<int>(root.getInt("height"));
    if (ww <= 0 || wh <= 0) return false;

    int bw = core::readMangoBorderPx();
    if (ww - 2 * bw > 0 && wh - 2 * bw > 0) {
        wx += bw;
        wy += bw;
        ww -= 2 * bw;
        wh -= 2 * bw;
    }
    outGeom = std::to_string(wx) + "," + std::to_string(wy) + " " + std::to_string(ww) + "x" + std::to_string(wh);
    return true;
}

} // namespace

int run(const std::string& mode,
        const std::string& accent,
        const std::string& folder,
        bool copyToClipboard) {
    const std::string dir = (folder.empty() || folder == "-")
        ? homeDir() + "/Pictures/Screenshots"
        : core::expandHome(folder);
    core::mkdirp(dir);
    const std::string file = timestampedPath(dir);
    const std::string borderColor = (core::isValidHexColor(accent) ? accent : "#ffffff") + "ff";

    if (mode == "region" || mode == "edit") {
        const auto sres = core::runCapture(
            {"slurp", "-d", "-b", "#00000070", "-c", borderColor, "-s", "#00000000", "-w", "2"},
            300000);
        const std::string geom = core::trim(sres.stdoutData);
        if (sres.exitCode != 0 || geom.empty()) return 0;
        core::runCapture({"grim", "-g", geom, file}, 15000);
    } else if (mode == "screen") {
        const std::string mon = activeMonitorName();
        if (mon.empty()) {
            std::fputs("no active monitor\n", stderr);
            return 1;
        }
        core::runCapture({"grim", "-o", mon, file}, 15000);
    } else if (mode == "window") {
        std::string geom;
        if (!focusedWindowGeometry(geom)) {
            std::fputs("no active window\n", stderr);
            return 1;
        }
        core::runCapture({"grim", "-g", geom, file}, 15000);
    } else {
        std::fputs("usage: rei screenshot-run region|screen|window|edit [#rrggbb] [folder|-] [0|1]\n", stderr);
        return 2;
    }

    if (!fileNonEmpty(file)) {
        std::fputs("screenshot failed\n", stderr);
        return 1;
    }

    if (mode == "edit") {
        execlp("swappy", "swappy", "-f", file.c_str(), "-o", file.c_str(), static_cast<char*>(nullptr));
        std::perror("swappy");
        return 1;
    }

    if (copyToClipboard) copyFileToClipboard(file);
    std::puts(file.c_str());
    std::fflush(stdout);
    spawnNotifyWithEdit(file);
    return 0;
}

int runCli(int argc, char** argv) {
    const std::string mode = argc > 0 ? argv[0] : "region";
    const std::string accent = argc > 1 ? argv[1] : "#ffffff";
    const std::string folder = argc > 2 ? argv[2] : "-";
    const bool copy = argc > 3 ? (std::string(argv[3]) != "0") : true;
    return run(mode, accent, folder, copy);
}

} // namespace rei::commands::screenshot
