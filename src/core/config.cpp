#include "core/config.h"
#include "core/filesystem.h"
#include "fileutil.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sys/stat.h>

namespace rei::core {

std::string currentWallpaper() {
    const std::string text = readFile(reiStateDir() + "/wallpaper.txt");
    const size_t nl = text.find('\n');
    return trim(nl == std::string::npos ? text : text.substr(0, nl));
}

bool writeWallpaper(const std::string& wallpaperPath) {
    return atomicWrite(reiStateDir() + "/wallpaper.txt", wallpaperPath + "\n");
}

std::string generatedColorsPath() { return reiGeneratedDir() + "/colors.json"; }
std::string generatedPalettePath() { return reiGeneratedDir() + "/palette.json"; }

void appendLog(const std::string& name, const std::string& message) {
    const std::string dir = reiStateDir();
    mkdirp(dir);
    const std::string path = dir + "/" + name;
    struct stat st{};
    if (::stat(path.c_str(), &st) == 0 && st.st_size > 1048576) {
        const std::string old = path + ".old";
        ::rename(path.c_str(), old.c_str());
    }
    if (FILE* f = std::fopen(path.c_str(), "a")) {
        char ts[32];
        const std::time_t now = std::time(nullptr);
        struct tm tm{};
        localtime_r(&now, &tm);
        std::strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm);
        std::fprintf(f, "%s %s\n", ts, message.c_str());
        std::fclose(f);
    }
}

int readMangoBorderPx() {
    const std::string cfgDir = xdgConfigHome() + "/mango";
    const char* files[] = {"config.conf", "config.toml", "rei.toml"};
    int bw = 0;
    for (const char* name : files) {
        const std::string path = cfgDir + "/" + name;
        std::ifstream f(path);
        if (!f) continue;
        const bool isToml = std::string(name).ends_with(".toml");
        std::string section, line;
        while (std::getline(f, line)) {
            const std::string t = trim(line);
            if (t.empty() || t[0] == '#') continue;
            if (t.front() == '[') {
                const size_t close = t.find(']');
                if (close != std::string::npos) section = trim(t.substr(1, close - 1));
                continue;
            }
            if (isToml && section != "global") continue;
            if (t.rfind("border_px", 0) == 0) {
                const size_t eq = t.find('=');
                if (eq == std::string::npos) continue;
                if (trim(t.substr(0, eq)) != "border_px") continue;
                const std::string val = trim(t.substr(eq + 1));
                if (!val.empty() && std::isdigit(static_cast<unsigned char>(val[0]))) {
                    bw = std::atoi(val.c_str());
                }
            }
        }
    }
    return bw;
}

} // namespace rei::core
