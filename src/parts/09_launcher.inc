

constexpr int kLaunPadTop = 16;
constexpr int kLaunW = 500 + 2 * 20, kLaunH = 700;
constexpr double kLaunCollapsedW = 370, kLaunExpandedW = 500;
constexpr double kLaunBarH = 56, kLaunRadius = uimetric::kWindow;
constexpr double kLaunPreviewH = 420;
constexpr size_t kClipQrMax = 1150;  // characters in a clipboard QR: more does not scan from a phone screen anyway
constexpr double kLaunItemH = 48, kLaunItemGap = 2, kLaunListPad = 10, kLaunListMax = 600;
constexpr int kLaunMaxResults = 15;
constexpr const char* kLaunFieldFont = "Sans 11";
constexpr const char* kLaunNameFont = "Sans 11";
constexpr const char* kLaunSmallFont = "Sans 9";
constexpr int kGridCols = 5, kGridRows = 4;
constexpr double kGridCellW = 90, kGridCellH = 96, kGridPad = 14, kGridIcon = 50, kGridRadius = uimetric::kControl;
constexpr double kGridOpenSeconds = 0.38, kGridCloseSeconds = 0.14;
constexpr double kGridIconSeconds = 0.34, kGridIconDelay = 0.022, kGridBoing = 1.8;

double gridEaseOutBack(double t, double boing) {
    return g_animStyle == "boing" ? rei::anim::easeOutBack(t, boing) : rei::anim::easeOutCubic(t);
}
double gridReveal(const Launcher& L) {
    if (!L.gridMode) return 0;
    if (!g_animEnabled) return L.gridClosing ? 0.0 : 1.0;
    if (L.gridClosing) return 1 - std::clamp(L.gridT / kGridCloseSeconds, 0.0, 1.0);
    return gridEaseOutBack(L.gridT / kGridOpenSeconds, 1.4);
}
int gridTotalRows(const Launcher& L) { return (static_cast<int>(L.gridShown.size()) + kGridCols - 1) / kGridCols; }
void launcherLeaveGrid(App& app) {
    Launcher& L = app.launcher;
    L.gridMode = false;
    L.gridClosing = false;
    L.gridT = 0;
    L.gridHover = -1;
    L.gridScroll = 0;
}

void closeLauncher(App& app);
void closeOverview(App& app);
void openOverview(App& app, const std::string& output = {});
// With the overview strip at the top, the launcher sits below it. (The shell's own overview is gone: MangoWC's overview does not reserve room.)
double launcherTopMargin(const App& app) {
    return app.cfg.frame + (app.cfg.barPosition == "top" ? kBarHeight : 0) + 30 - kLaunPadTop;
}
void drawLauncher(App& app);
void retractLauncher(App& app);
void toggleSettings();
void toggleControlCenter(App& app, bool fromAvatar, const std::string& connector, double clickAlong);
void setDoNotDisturb(App& app, bool on);
void startLock();
void ccRunScript(const char* a, const char* b);

std::string stripFieldCodes(const std::string& exec) {
    std::string out;
    for (size_t i = 0; i < exec.size(); i++) {
        if (exec[i] == '%' && i + 1 < exec.size()) {
            if (exec[i + 1] == '%') out += '%';
            i++;
            continue;
        }
        out += exec[i];
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

std::vector<std::string> applicationDirs() {
    return {homeDir() + "/.local/share/applications", "/usr/share/applications", "/usr/local/share/applications",
            "/var/lib/flatpak/exports/share/applications", homeDir() + "/.local/share/flatpak/exports/share/applications"};
}

time_t newestAppDirTime(const std::string& dir, int depth = 0) {
    time_t t = 0;
    struct stat st{};
    if (stat(dir.c_str(), &st) == 0) t = st.st_mtime;
    if (depth >= 4) return t;
    if (DIR* d = opendir(dir.c_str())) {
        while (const dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            const std::string sub = dir + "/" + e->d_name;
            if (stat(sub.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) t = std::max(t, newestAppDirTime(sub, depth + 1));
        }
        closedir(d);
    }
    return t;
}
time_t newestAppDirTime() {
    time_t t = 0;
    for (const auto& d : applicationDirs()) t = std::max(t, newestAppDirTime(d));
    return t;
}

bool parseDesktopEntry(const std::string& file, const std::string& id, AppEntry& out) {
    std::ifstream f(file);
    if (!f) return false;
    std::string line, group;
    bool noDisplay = false, hidden = false, isApp = true;
    std::vector<std::string> actionNames;
    std::map<std::string, AppAction> actions;
    out = AppEntry{};
    out.id = id;
    out.desktopPath = file;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        if (line[0] == '[') { group = line.substr(1, line.rfind(']') - 1); continue; }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (group == "Desktop Entry") {
            if (k == "Name" && out.name.empty()) out.name = v;
            else if (k == "GenericName" && out.generic.empty()) out.generic = v;
            else if (k == "Comment" && out.comment.empty()) out.comment = v;
            else if (k == "Keywords" && out.keywords.empty()) out.keywords = v;
            else if (k == "Icon") out.icon = v;
            else if (k == "Exec") out.exec = v;
            else if (k == "StartupWMClass") out.wmClass = v;
            else if (k == "Path") out.workDir = v;
            else if (k == "Terminal") out.terminal = v == "true";
            else if (k == "NoDisplay") noDisplay = v == "true";
            else if (k == "Hidden") hidden = v == "true";
            else if (k == "Type") isApp = v == "Application";
            else if (k == "Actions") actionNames = splitList(v, ';');
        } else if (group.rfind("Desktop Action ", 0) == 0) {
            AppAction& a = actions[group.substr(15)];
            if (k == "Name" && a.name.empty()) a.name = v;
            else if (k == "Icon") a.icon = v;
            else if (k == "Exec") a.exec = v;
        }
    }
    if (noDisplay || hidden || !isApp || out.name.empty() || out.exec.empty()) return false;
    for (const auto& n : actionNames)
        if (auto it = actions.find(n); it != actions.end() && !it->second.name.empty() && !it->second.exec.empty())
            out.actions.push_back(it->second);
    return true;
}

void ensureApps(App& app) {
    const auto now = std::chrono::steady_clock::now();
    if (!app.apps.empty() && app.appsCheckedAt != std::chrono::steady_clock::time_point{} &&
        now - app.appsCheckedAt < std::chrono::seconds(5))
        return;
    app.appsCheckedAt = now;
    const time_t stamp = newestAppDirTime();
    if (!app.apps.empty() && stamp == app.appsStamp) return;
    app.appsStamp = stamp;
    app.apps.clear();
    std::set<std::string> seen;
    std::function<void(const std::string&, const std::string&, int)> walk = [&](const std::string& dir, const std::string& prefix, int depth) {
        DIR* d = opendir(dir.c_str());
        if (!d) return;
        std::vector<std::string> subdirs;
        while (const dirent* e = readdir(d)) {
            const std::string name = e->d_name;
            if (name[0] == '.') continue;
            if (name.size() >= 9 && name.compare(name.size() - 8, 8, ".desktop") == 0) {
                const std::string id = prefix + name.substr(0, name.size() - 8);
                if (!seen.insert(id).second) continue;
                AppEntry entry;
                if (parseDesktopEntry(dir + "/" + name, id, entry)) app.apps.push_back(std::move(entry));
            } else if (depth < 4) {
                struct stat st{};
                if (stat((dir + "/" + name).c_str(), &st) == 0 && S_ISDIR(st.st_mode)) subdirs.push_back(name);
            }
        }
        closedir(d);
        for (const auto& sub : subdirs) walk(dir + "/" + sub, prefix + sub + "-", depth + 1);
    };
    for (const auto& dir : applicationDirs()) walk(dir, "", 0);
}

std::string trimmed(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

std::string cleanPrefix(const std::string& q, char prefix) {
    return !q.empty() && q[0] == prefix ? trimmed(q.substr(1)) : q;
}

void gridFilter(App& app) {
    Launcher& L = app.launcher;
    L.gridShown.clear();
    const std::string q = lowerCopy(trimmed(cleanPrefix(L.text, kPfxApp)));
    if (q.empty()) { L.gridShown = L.gridApps; return; }
    std::vector<int> rest;
    for (int idx : L.gridApps) {
        const AppEntry& e = app.apps[idx];
        const std::string name = lowerCopy(e.name);
        if (name.rfind(q, 0) == 0) L.gridShown.push_back(idx);
        else if (name.find(q) != std::string::npos || lowerCopy(e.generic).find(q) != std::string::npos ||
                 lowerCopy(e.keywords).find(q) != std::string::npos || lowerCopy(e.id).find(q) != std::string::npos) rest.push_back(idx);
    }
    L.gridShown.insert(L.gridShown.end(), rest.begin(), rest.end());
}
void gridCollect(App& app) {
    Launcher& L = app.launcher;
    ensureApps(app);
    if (L.gridAppsFor == app.apps.size() && !L.gridApps.empty()) { gridFilter(app); return; }
    L.gridApps.clear();
    for (size_t i = 0; i < app.apps.size(); i++) L.gridApps.push_back(static_cast<int>(i));
    std::sort(L.gridApps.begin(), L.gridApps.end(), [&](int a, int b) {
        const int c = strcasecmp(app.apps[a].name.c_str(), app.apps[b].name.c_str());
        return c != 0 ? c < 0 : app.apps[a].name < app.apps[b].name;
    });
    L.gridAppsFor = app.apps.size();
    gridFilter(app);
}

double fuzzyScore(const std::string& needle, const std::string& hayRaw) {
    if (needle.empty() || hayRaw.empty()) return -1;
    const std::string h = lowerCopy(hayRaw);
    if (h == needle) return 1000;
    if (const size_t pos = h.find(needle); pos != std::string::npos) {
        if (pos == 0) return 900 - static_cast<double>(h.size() - needle.size());
        const char before = h[pos - 1];
        if (before == ' ' || before == '-' || before == '_' || before == '.') return 700 - static_cast<double>(pos);
        return 500 - static_cast<double>(pos);
    }
    size_t j = 0, gaps = 0, last = std::string::npos;
    for (size_t i = 0; i < h.size() && j < needle.size(); i++)
        if (h[i] == needle[j]) {
            if (last != std::string::npos && i != last + 1) gaps++;
            last = i;
            j++;
        }
    return j < needle.size() ? -1 : 300 - static_cast<double>(gaps) * 10 - static_cast<double>(h.size() - needle.size());
}

// What was launched before, so the daily apps come first: a count and the last use, kept in the state folder.
struct AppUsage { int count = 0; long last = 0; };
std::map<std::string, AppUsage> g_appUsage;
bool g_appUsageLoaded = false;
void loadAppUsage() {
    if (g_appUsageLoaded) return;
    g_appUsageLoaded = true;
    std::ifstream in(stateDir() + "/launcher-usage.txt");
    int count = 0;
    long last = 0;
    while (in >> count >> last) {
        std::string id;
        std::getline(in, id);
        if (!id.empty() && id.front() == ' ') id.erase(0, 1);
        if (!id.empty()) g_appUsage[id] = {count, last};
    }
}
void saveAppUsage() {
    std::error_code ec;
    std::filesystem::create_directories(stateDir(), ec);
    if (ec) return;
    const std::string path = stateDir() + "/launcher-usage.txt", tmp = path + ".tmp";
    std::ofstream out(tmp, std::ios::trunc);
    for (const auto& [id, u] : g_appUsage) out << u.count << ' ' << u.last << ' ' << id << '\n';
    out.close();
    if (!out || std::rename(tmp.c_str(), path.c_str()) != 0) std::filesystem::remove(tmp, ec);
}
void noteAppLaunch(const std::string& id) {
    loadAppUsage();
    AppUsage& u = g_appUsage[id];
    u.count++;
    u.last = static_cast<long>(std::time(nullptr));
    saveAppUsage();
}
double appUsageBoost(const std::string& id) {
    loadAppUsage();
    const auto it = g_appUsage.find(id);
    if (it == g_appUsage.end()) return 0;
    const double freq = std::min(80.0, 20.0 * std::log2(1.0 + it->second.count));  // (an exact name match, 1000, still wins)
    const double age = std::max(0.0, double(std::time(nullptr) - it->second.last)) / 86400.0;
    return freq + std::max(0.0, 40.0 - age * 2.0);
}

std::vector<const AppEntry*> searchApps(const App& app, const std::string& queryRaw) {
    const std::string needle = lowerCopy(trimmed(queryRaw));
    std::vector<std::pair<double, const AppEntry*>> scored;
    for (const auto& e : app.apps) {
        double best = fuzzyScore(needle, e.name);
        best = std::max(best, fuzzyScore(needle, e.generic) * 0.8);
        best = std::max(best, fuzzyScore(needle, e.keywords) * 0.7);
        best = std::max(best, fuzzyScore(needle, e.id) * 0.6);
        if (best <= 0 && lowerCopy(e.comment).find(needle) != std::string::npos) best = 120;
        if (best > 0) scored.emplace_back(best + appUsageBoost(e.id), &e);
    }
    std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) {
        return a.first != b.first ? a.first > b.first : strcasecmp(a.second->name.c_str(), b.second->name.c_str()) < 0;
    });
    std::vector<const AppEntry*> out;
    for (size_t i = 0; i < scored.size() && static_cast<int>(i) < kLaunMaxResults; i++) out.push_back(scored[i].second);
    return out;
}

std::vector<std::string> launcherActions() {
    std::vector<std::string> out = {"dark", "light", "wallpaper", "lock", "settings", "controlcenter", "dnd", "nightlight", "screenshot", "wipeclipboard", "clearcache", "forcequit"};
    const std::string dir = configDir() + "/actions";
    if (DIR* d = opendir(dir.c_str())) {
        while (const dirent* e = readdir(d)) {
            const std::string name = e->d_name;
            if (name[0] == '.') continue;
            if (access((dir + "/" + name).c_str(), X_OK) != 0) continue;
            out.push_back(name.substr(0, name.rfind('.')));
        }
        closedir(d);
    }
    return out;
}

void openClearCacheConfirm(App& app);
void openForceQuit(App& app);

void runLauncherAction(App& app, const std::string& name, const std::string& args) {
    if (name == "dark" || name == "light") {
        app.cfg.colorMode = name;
        app.sel.modeTarget = name == "dark" ? 1 : 0;
        saveConfig(app);
        runPalette(app, app.wallpaper, true);
    } else if (name == "wallpaper") {
        closeLauncher(app);
        openSelector(app);
    } else if (name == "lock") {
        closeLauncher(app);
        startLock();
    } else if (name == "settings") {
        closeLauncher(app);
        toggleSettings();
    } else if (name == "controlcenter") {
        closeLauncher(app);
        toggleControlCenter(app, false, {}, -1);
    } else if (name == "dnd") {
        closeLauncher(app);
        setDoNotDisturb(app, !app.cfg.doNotDisturb);
    } else if (name == "nightlight") {
        closeLauncher(app);
        ccRunScript("toggle", "night");
    } else if (name == "screenshot") {
        closeLauncher(app);
        openCapture(app, false, 0);
    } else if (name == "forcequit") {
        closeLauncher(app);
        openForceQuit(app);
    } else if (name == "clearcache") {
        closeLauncher(app);
        openClearCacheConfirm(app);
    } else if (name == "wipeclipboard") {
        closeLauncher(app);
        const char* x = std::getenv("XDG_CACHE_HOME");
        const std::string db = (x && *x ? std::string(x) : homeDir() + "/.cache") + "/cliphist/db";
        struct stat st{};
        const long long bytes = (stat(db.c_str(), &st) == 0) ? static_cast<long long>(st.st_size) : 0;
        runDetached({"wl-copy", "--clear"});
        runDetached({"cliphist", "wipe"});
        unlink(db.c_str());
        char msg[64];
        if (bytes >= 1048576) std::snprintf(msg, sizeof msg, "History emptied (%.1f MiB freed).", bytes / 1048576.0);
        else if (bytes >= 1024) std::snprintf(msg, sizeof msg, "History emptied (%.1f KiB freed).", bytes / 1024.0);
        else std::snprintf(msg, sizeof msg, "History emptied (%lld B freed).", bytes);
        runDetached({"notify-send", "-a", "rei", "-i", "edit-clear-all", "Clipboard wiped", msg});
    } else {
        const std::string dir = configDir() + "/actions";
        if (DIR* d = opendir(dir.c_str())) {
            while (const dirent* e = readdir(d)) {
                const std::string file = e->d_name;
                if (file[0] != '.' && file.substr(0, file.rfind('.')) == name && access((dir + "/" + file).c_str(), X_OK) == 0) {
                    const std::string path = dir + "/" + file;
                    runDetached({path.c_str(), args.c_str()});
                    break;
                }
            }
            closedir(d);
        }
    }
}

std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += static_cast<char>(c);
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

// What a QR code is offered for: a link (http(s)://, ftp://, www.) typed or pasted, or anything after "qr ".
std::string qrSource(const std::string& q) {
    const std::string t = trimmed(q);
    if (t.size() > 3 && lowerCopy(t.substr(0, 3)) == "qr " && !trimmed(t.substr(3)).empty()) return trimmed(t.substr(3));
    const std::string low = lowerCopy(t);
    if (t.find(' ') != std::string::npos || t.find('\n') != std::string::npos) return "";
    for (const char* p : {"http://", "https://", "ftp://", "www."})
        if (low.rfind(p, 0) == 0 && low.size() > std::strlen(p)) return t;
    return "";
}

// "1usd to eur", "5 km in miles", "cuanto es 100 dolares a pesos mexicanos": the answer as one row. With the math prefix ("=1GB", "=2km")
// the unit alone is enough: one row per other unit of its category. Currency rates are the ones the Tools page keeps (refreshed here, in the
// background, when they are missing or old).
struct LauncherConversion { bool ok = false, waiting = false; std::string text, copy, type; };
std::vector<LauncherConversion> launcherConversions(const std::string& q) {
    using namespace unitconv;
    static std::map<std::string, double> rates;
    static long long ratesAt = 0, fileStamp = 0, askedAt = 0;
    static std::vector<UnCategory> cats = unStaticCategories();
    std::vector<LauncherConversion> out;
    const std::string path = configDir() + "/tools/rates.json";
    struct stat st {};
    if (stat(path.c_str(), &st) == 0 && static_cast<long long>(st.st_mtime) != fileStamp) {
        fileStamp = st.st_mtime;
        std::ifstream f(path);
        std::stringstream ss;
        ss << f.rdbuf();
        if (unParseRates(ss.str(), rates, ratesAt)) cats[0].units = unCurrencyUnits(rates);
    }
    const bool eq = !q.empty() && (q[0] == kPfxMath || q[0] == '=');
    const std::string stripped = eq ? trimmed(q.substr(1)) : q;
    if (stripped.size() > 120) return out;
    const long long now = static_cast<long long>(std::time(nullptr));
    const auto fetchRates = [&](bool needs, bool currency) {
        if ((needs || currency && now - ratesAt > 6 * 3600) && now - askedAt > 600) {
            askedAt = now;
            std::filesystem::create_directories(configDir() + "/tools");
            runDetached({"bash", "-c", "curl -sf -m 15 https://open.er-api.com/v6/latest/USD -o \"$1.tmp\" && mv \"$1.tmp\" \"$1\"", "bash", path.c_str()});
        }
    };
    const auto plainCopy = [](double v, const std::string& sym) {
        std::string plain;
        for (char c : unFmt(v)) if (c != ',') plain += c;
        return plain + " " + sym;
    };
    const auto waiting = [&] { LauncherConversion r; r.waiting = true; out.push_back(r); };
    if (eq) {
        const UnAmountUnit single = unParseAmountUnit(stripped, cats, !rates.empty());
        if (single.needsRates) { fetchRates(true, false); waiting(); return out; }
        if (single.ok) {
            bool currency = false;
            for (const UnRef& ref : single.refs) {
                const UnCategory& cat = cats[static_cast<size_t>(ref.cat)];
                const UnUnit& from = cat.units[static_cast<size_t>(ref.unit)];
                currency = currency || ref.cat == 0;
                int shown = 0;
                for (size_t u = 0; u < cat.units.size(); u++) {
                    if (static_cast<int>(u) == ref.unit || (ref.cat == 0 && shown >= 12) || out.size() >= 25) continue;  // the popular currencies first (cats[0] is ordered so)
                    const double v = unConvert(ref.cat == kUnTemperature, single.amount, from, cat.units[u]);
                    if (!std::isfinite(v)) continue;
                    LauncherConversion r;
                    r.ok = true;
                    r.text = unFmt(v) + " " + cat.units[u].sym;
                    r.copy = plainCopy(v, cat.units[u].sym);
                    r.type = "Conversion · " + unFmt(single.amount) + " " + from.sym + " · " + cat.name + " → " + cat.units[u].name;
                    out.push_back(std::move(r));
                    shown++;
                }
            }
            fetchRates(false, currency);
            return out;
        }
    }
    if (stripped.size() < 4) return out;
    const UnQuery r = unParseQuery(stripped, cats, !rates.empty());
    fetchRates(r.needsRates, r.ok && r.fromSym.size() == 3);
    if (r.needsRates) { waiting(); return out; }
    if (!r.ok) return out;
    LauncherConversion row;
    row.ok = true;
    row.text = unFmt(r.value) + " " + r.toSym;
    row.copy = plainCopy(r.value, r.toSym);
    if (eq) row.type = "Conversion · " + unFmt(r.amount) + " " + r.fromSym + " → " + r.toName;
    out.push_back(std::move(row));
    return out;
}

bool looksLikeMath(const std::string& q) {
    if (q.empty()) return false;
    if (q[0] == kPfxMath || std::isdigit(static_cast<unsigned char>(q[0]))) return true;
    if (q[0] == kPfxAction || q[0] == kPfxApp || q[0] == kPfxClipboard || q[0] == kPfxEmoji ||
        q[0] == kPfxShell || q[0] == kPfxWeb || q[0] == kPfxKeybind || q[0] == kPfxTranslate) return false;
    return q.find_first_of("+-*/^%()") != std::string::npos && q.find_first_of("0123456789") != std::string::npos;
}

void requestMath(App& app, const std::string& expr) {
    Launcher& L = app.launcher;
    if (L.mathPid > 0) { kill(L.mathPid, SIGKILL); L.mathPid = 0; }
    if (L.mathFd >= 0) { close(L.mathFd); L.mathFd = -1; }
    L.mathBuf.clear();
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK) < 0) return;
    const pid_t pid = fork();
    if (pid == 0) {
        childSignalReset();
        dup2(p[1], STDOUT_FILENO);
        int nul = open("/dev/null", O_RDWR);
        dup2(nul, STDERR_FILENO);
        execlp("qalc", "qalc", "-t", expr.c_str(), nullptr);
        _exit(127);
    }
    close(p[1]);
    if (pid < 0) { close(p[0]); return; }
    L.mathPid = pid;
    L.mathFd = p[0];
}

// ---- Files: the recently used ones (GTK's recently-used.xbel) and, from three letters on, those `fd` finds under the home folder.
void loadRecentFiles(Launcher& L) {
    L.recentLoaded = true;
    L.recent.clear();
    const char* data = std::getenv("XDG_DATA_HOME");
    std::ifstream in((data && *data ? std::string(data) : homeDir() + "/.local/share") + "/recently-used.xbel");
    if (!in) return;
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string xml = ss.str();
    std::vector<std::pair<std::string, std::string>> found;  // modified, path
    for (size_t at = xml.find("<bookmark href=\""); at != std::string::npos; at = xml.find("<bookmark href=\"", at + 1)) {
        const size_t end = xml.find('>', at);
        if (end == std::string::npos) break;
        const std::string tag = xml.substr(at, end - at);
        const size_t h0 = tag.find("href=\"") + 6, h1 = tag.find('"', h0);
        if (h1 == std::string::npos || tag.compare(h0, 7, "file://") != 0) continue;
        std::string path = percentDecode(tag.substr(h0 + 7, h1 - h0 - 7));
        const size_t m0 = tag.find("modified=\"");
        found.emplace_back(m0 == std::string::npos ? "" : tag.substr(m0 + 10, tag.find('"', m0 + 10) - m0 - 10), std::move(path));
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& f : found) {
        if (L.recent.size() >= 300) break;
        if (access(f.second.c_str(), F_OK) == 0) L.recent.push_back(f.second);
    }
}

void requestFiles(App& app, const std::string& needle) {
    Launcher& L = app.launcher;
    if (L.filePid > 0) { kill(L.filePid, SIGKILL); L.filePid = 0; }
    if (L.fileFd >= 0) { close(L.fileFd); L.fileFd = -1; }
    L.fileBuf.clear();
    L.fileHits.clear();
    L.fileFor = needle;
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK) < 0) return;
    const pid_t pid = fork();
    if (pid == 0) {
        childSignalReset();
        dup2(p[1], STDOUT_FILENO);
        const int nul = open("/dev/null", O_RDWR);
        dup2(nul, STDERR_FILENO);
        const std::string home = homeDir();
        execlp("timeout", "timeout", "2", "fd", "--type", "f", "--type", "d", "--max-results", "40", "--max-depth", "8", "--ignore-case", "--absolute-path",
               "--fixed-strings", "--exclude", "node_modules", "--exclude", ".cache", "--", needle.c_str(), home.c_str(), nullptr);
        _exit(127);
    }
    close(p[1]);
    if (pid < 0) { close(p[0]); return; }
    L.filePid = pid;
    L.fileFd = p[0];
}

LauncherResult fileResult(const std::string& path) {
    LauncherResult r;
    const bool dir = std::filesystem::is_directory(path);
    std::string parent = path.substr(0, path.rfind('/'));
    const std::string home = homeDir();
    if (parent.compare(0, home.size(), home) == 0) parent = "~" + parent.substr(home.size());
    r.kind = ResFile; r.name = path.substr(path.rfind('/') + 1); r.type = parent.empty() ? "/" : parent; r.verb = dir ? "Open folder" : "Open"; r.icon = dir ? "folder" : "description"; r.payload = path;
    return r;
}

bool translateMode(const Launcher& L) { return !L.text.empty() && L.text[0] == kPfxTranslate; }
std::string translatePhrase(const Launcher& L) { return trimmed(cleanPrefix(L.text, kPfxTranslate)); }

void requestTranslate(App& app, const std::string& phrase) {
    Launcher& L = app.launcher;
    if (L.mathPid > 0) { kill(L.mathPid, SIGKILL); L.mathPid = 0; }
    if (L.mathFd >= 0) { close(L.mathFd); L.mathFd = -1; }
    L.mathBuf.clear();
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK) < 0) return;
    std::string a = "en", b = "es";
    {
        std::ifstream in(configDir() + "/tools/translator-state.json");
        std::stringstream ss;
        ss << in.rdbuf();
        const std::string pair = ss.str();
        std::string x, y;
        readStringKey(pair, "src", x);
        readStringKey(pair, "tgt", y);
        if (!x.empty()) a = x;
        if (!y.empty()) b = y;
    }
    const char* sh =
        "text=\"$1\"; [ -z \"$text\" ] && exit 1; a=\"${2:-en}\"; b=\"${3:-es}\"; [ -z \"$b\" ] || [ \"$b\" = auto ] && b=es; "
        "det=$(trans -id -- \"$text\" 2>/dev/null | sed 's/\\x1b\\[[0-9;]*m//g' | awk '$1 == \"Code\" { print $2; exit }'); "
        "if [ \"$a\" = auto ]; then src=\"${det:-auto}\"; tgt=\"$b\"; if [ \"$det\" = \"$b\" ]; then [ \"$b\" = en ] && tgt=es || tgt=en; fi; "
        "elif [ \"$det\" = \"$b\" ]; then src=\"$b\"; tgt=\"$a\"; else src=\"$a\"; tgt=\"$b\"; fi; "
        "out=$(trans -b -s \"$src\" -t \"$tgt\" -- \"$text\" 2>/dev/null); [ -z \"$out\" ] && exit 2; "
        "printf '%s\\t%s\\t%s\\n' \"$src\" \"$tgt\" \"$out\"";
    const pid_t pid = fork();
    if (pid == 0) {
        childSignalReset();
        dup2(p[1], STDOUT_FILENO);
        int nul = open("/dev/null", O_RDWR);
        dup2(nul, STDERR_FILENO);
        execlp("bash", "bash", "-c", sh, "bash", phrase.c_str(), a.c_str(), b.c_str(), nullptr);
        _exit(127);
    }
    close(p[1]);
    if (pid < 0) { close(p[0]); return; }
    L.mathPid = pid;
    L.mathFd = p[0];
    L.mathIsTr = true;
    L.trFor = phrase;
}

int g_clipFd = -1;
int g_clipWrite = -1;

void copyToClipboard(const std::string& text) {
    clipboard::copy(text);
}

bool clipIsImage(const std::string& line) { return line.find("[[ binary data") != std::string::npos && line.rfind("]]") != std::string::npos; }
std::string clipId(const std::string& line) { return line.substr(0, line.find('\t')); }
std::string clipText(const std::string& line) {
    const size_t t = line.find('\t');
    return t == std::string::npos ? line : line.substr(t + 1);
}

std::string clipLabel(const std::string& line) {
    const std::string text = clipText(line);
    if (!clipIsImage(line)) return text;
    char amount[32], unit[16], fmt[16], dims[32];
    if (std::sscanf(text.c_str(), "[[ binary data %31s %15s %15s %31s ]]", amount, unit, fmt, dims) == 4)
        return std::string("Image  ·  ") + dims + "  ·  " + fmt + "  ·  " + amount + " " + unit;
    return "Image";
}

std::vector<std::pair<std::string, std::string>> loadClipPins() {
    std::vector<std::pair<std::string, std::string>> pins;
    std::ifstream f(stateDir() + "/clipboard-pins.txt");
    std::string line;
    while (std::getline(f, line)) {
        const size_t t = line.find('\t');
        if (t != std::string::npos) pins.emplace_back(line.substr(0, t), line.substr(t + 1));
    }
    return pins;
}
void saveClipPins(const std::vector<std::pair<std::string, std::string>>& pins) {
    mkdir(stateDir().c_str(), 0755);
    std::ofstream f(stateDir() + "/clipboard-pins.txt");
    for (const auto& [id, text] : pins) f << id << '\t' << text << '\n';
}
bool pinMatches(const std::pair<std::string, std::string>& pin, const std::string& line) {
    return pin.first == clipId(line) || (!clipIsImage(line) && !pin.second.empty() && pin.second == clipText(line));
}
bool clipIsPinned(const std::vector<std::pair<std::string, std::string>>& pins, const std::string& line) {
    return std::any_of(pins.begin(), pins.end(), [&](const auto& pin) { return pinMatches(pin, line); });
}
void clipTogglePin(const std::string& line) {
    auto pins = loadClipPins();
    const auto it = std::find_if(pins.begin(), pins.end(), [&](const auto& pin) { return pinMatches(pin, line); });
    if (it != pins.end()) pins.erase(it);
    else pins.emplace_back(clipId(line), clipIsImage(line) ? "" : clipText(line).substr(0, 400));
    saveClipPins(pins);
}

void loadClipboardLines(Launcher& L) {
    L.clipLines.clear();
    L.clipLoaded = true;
    FILE* f = popen("cliphist list 2>/dev/null", "r");
    if (!f) return;
    char* buf = nullptr;
    size_t cap = 0;
    ssize_t n;
    while (L.clipLines.size() < 600 && (n = getline(&buf, &cap, f)) > 0) {
        std::string line(buf, n);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
        if (!line.empty()) L.clipLines.push_back(std::move(line));
    }
    free(buf);
    pclose(f);
}

std::string clipThumbPath(const std::string& id) {
    const char* c = std::getenv("XDG_CACHE_HOME");
    return (c ? std::string(c) : homeDir() + "/.cache") + "/rei/clip/" + id + ".png";
}

void requestClipThumb(Launcher& L, const std::string& id) {
    if (!L.clipThumbAsked.insert(id).second || g_clipWrite < 0) return;
    const std::string out = clipThumbPath(id);
    if (access(out.c_str(), R_OK) == 0) return;
    pruneCacheFiles(out.substr(0, out.rfind('/')), 256);
    if (fork() == 0) {
        childSignalReset();
        dup2(g_clipWrite, STDOUT_FILENO);
        int nul = open("/dev/null", O_RDWR);
        dup2(nul, STDERR_FILENO);
        execlp("sh", "sh", "-c",
               "mkdir -p \"$(dirname \"$2\")\" && cliphist decode \"$1\" | magick - -thumbnail 96x96^ -gravity center -extent 96x96 \"$2.tmp.png\""
               " && mv \"$2.tmp.png\" \"$2\"; echo done",
               "sh", id.c_str(), out.c_str(), nullptr);
        _exit(127);
    }
}

std::string clipBigPath(const std::string& id) {
    const std::string t = clipThumbPath(id);
    return t.substr(0, t.size() - 4) + "-big.png";
}
void requestClipBig(Launcher& L, const std::string& id) {
    const std::string out = clipBigPath(id);
    if (!L.clipThumbAsked.insert("big:" + id).second || g_clipWrite < 0 || access(out.c_str(), R_OK) == 0) return;
    if (fork() == 0) {
        childSignalReset();
        dup2(g_clipWrite, STDOUT_FILENO);
        int nul = open("/dev/null", O_RDWR);
        dup2(nul, STDERR_FILENO);
        execlp("sh", "sh", "-c",
               "mkdir -p \"$(dirname \"$2\")\" && cliphist decode \"$1\" | magick - -resize '900x700>' \"$2.tmp.png\""
               " && mv \"$2.tmp.png\" \"$2\"; echo done",
               "sh", id.c_str(), out.c_str(), nullptr);
        _exit(127);
    }
}
// The text of a clipboard entry, up to ~30 KB (cut at a UTF-8 boundary).
std::string clipFullText(const std::string& line) {
    std::string out;
    const std::string id = clipId(line);
    if (id.empty() || id.find_first_not_of("0123456789") != std::string::npos) return clipText(line);
    FILE* f = popen(("cliphist decode " + id + " 2>/dev/null").c_str(), "r");
    if (!f) return clipText(line);
    char buf[2048];
    size_t n;
    while (out.size() < 30000 && (n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    pclose(f);
    if (out.size() > 30000) {
        out.resize(30000);
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();
        if (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0xC0) out.pop_back();
    }
    return out.empty() ? clipText(line) : out;
}
// The characters in a clipboard entry (the full text is decoded: the list line may be cut), kept per id.
size_t clipCharCount(Launcher& L, const std::string& line) {
    const std::string id = clipId(line);
    if (const auto it = L.clipChars.find(id); it != L.clipChars.end()) return it->second;
    const std::string text = clipIsImage(line) ? clipLabel(line) : clipFullText(line);
    size_t chars = 0;
    for (const char c : text) if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) chars++;
    return L.clipChars[id] = chars;
}

const std::vector<std::string>& emojiLines() {
    static const auto lines = [] {
        std::vector<std::string> out;
        std::ifstream f(assetsDir() + "/emojis.txt");
        std::string line;
        while (std::getline(f, line))
            if (!trimmed(line).empty()) out.push_back(trimmed(line));
        return out;
    }();
    return lines;
}

// The binds of MangoWC's own config (`"SUPER+Return" = "spawn,foot"` under a [bind...] table), as (the command, "SUPER + Return").
// MangoWC's binds carry no description, so the launcher searches the command itself.
std::vector<std::pair<std::string, std::string>> mangoKeybinds() {
    std::vector<std::pair<std::string, std::string>> out;
    if (wmKind() != Wm::Mango) return out;
    std::set<std::string> seen;
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const std::string dir = std::string(xdg && *xdg ? xdg : homeDir() + "/.config") + "/mango/";
    for (const char* name : {"rei.toml", "config.toml"}) {
        std::ifstream in(dir + name);
        bool inBinds = false;
        for (std::string line; std::getline(in, line);) {
            const std::string t = trimmed(line);
            if (t.empty() || t[0] == '#') continue;
            if (t[0] == '[') { inBinds = t.rfind("[bind", 0) == 0; continue; }
            if (!inBinds || t[0] != '"') continue;
            const size_t q = t.find('"', 1);
            if (q == std::string::npos || t.find("=", q + 1) == std::string::npos) continue;
            std::string key = t.substr(1, q - 1), cmd = trimmed(t.substr(t.find('=', q) + 1));
            if (cmd.size() >= 2 && cmd.front() == '"' && cmd.back() == '"') cmd = cmd.substr(1, cmd.size() - 2);
            for (size_t i = 0; (i = key.find('+', i)) != std::string::npos; i += 3) key.replace(i, 1, " + ");
            if (!key.empty() && !cmd.empty() && seen.insert(key).second) out.emplace_back(cmd, key);
        }
    }
    return out;
}

void updateLauncherResults(App& app, bool keepSelection = false) {
    Launcher& L = app.launcher;
    const int prevSelected = L.selected;
    L.results.clear();
    L.hover = -1;
    if (L.gridMode) {
        gridCollect(app);
        L.gridScroll = 0;
        L.gridHover = -1;
        L.selected = 0;
        L.scroll = 0;
        return;
    }
    const std::string q = L.text;
    if (q.empty()) { L.selected = 0; L.scroll = 0; return; }
    const char first = q[0];
    auto push = [&](LauncherResult r) { L.results.push_back(std::move(r)); };
    if (first == kPfxTranslate) {
        const std::string phrase = translatePhrase(L);
        L.selected = 0;
        L.scroll = 0;
        if (phrase != L.trFor) {
            L.trOut.clear();
            L.trFailed = false;
            if (L.mathPid > 0) { kill(L.mathPid, SIGKILL); L.mathPid = 0; }
            if (L.mathFd >= 0) { close(L.mathFd); L.mathFd = -1; }
            L.trPending = !phrase.empty();
            L.trDue = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
            L.trFor.clear();
        }
        return;
    }

    const bool queryIsMath = looksLikeMath(q);
    if (!queryIsMath) L.mathResult.clear();
    auto mathRow = [&] {
        if (!queryIsMath || L.mathResult.empty() || L.mathResult.find("error") != std::string::npos) return;
        LauncherResult r;
        r.kind = ResMath; r.name = L.mathResult; r.type = "Math result"; r.verb = "Copy"; r.icon = "calculate";
        push(r);
    };
    auto commandRow = [&](bool asPriority = false) {
        LauncherResult r;
        r.kind = ResCommand; r.name = cleanPrefix(q, kPfxShell); r.type = "Command"; r.verb = "Run"; r.icon = "terminal";
        r.payload = r.name;
        r.footer = !asPriority;
        if (!r.name.empty()) push(r);
    };
    auto webRow = [&](bool asPriority = false) {
        LauncherResult r;
        r.kind = ResWeb; r.name = cleanPrefix(q, kPfxWeb); r.type = "Web search"; r.verb = "Search"; r.icon = "travel_explore";
        r.payload = r.name;
        r.footer = !asPriority;
        if (!r.name.empty()) push(r);
    };
    auto convRow = [&](const LauncherConversion& c) {
        LauncherResult r;
        r.kind = ResConv; r.name = c.waiting ? "Getting the exchange rates…" : c.text; r.type = c.type.empty() ? "Conversion" : c.type; r.verb = c.waiting ? "" : "Copy"; r.icon = "transfer-horizontal"; r.payload = c.copy;
        push(r);
    };
    auto qrRow = [&](const std::string& text) {
        LauncherResult r;
        r.kind = ResQr; r.name = text; r.type = "QR code"; r.verb = "Create"; r.icon = "qr-code"; r.payload = text;
        push(r);
    };
    auto actionRows = [&] {
        std::vector<std::string> names = launcherActions();
        if (app.cfg.launcherFiles) names.push_back("recent");  // (the list of recent files belongs to the files search)
        for (const auto& name : names) {
            const std::string s = std::string(1, kPfxAction) + name;
            if (s.rfind(q, 0) == 0 || q.rfind(s, 0) == 0) {
                LauncherResult r;
                r.kind = ResAction; r.name = q.rfind(s, 0) == 0 ? q : s; r.type = "Action"; r.verb = "Run"; r.icon = "settings_suggest";
                r.payload = name;
                push(r);
            }
        }
    };

    if (first == kPfxClipboard) {
        if (!L.clipLoaded) loadClipboardLines(L);
        const std::string needle = lowerCopy(trimmed(cleanPrefix(q, kPfxClipboard)));
        const auto pins = loadClipPins();
        std::vector<std::pair<double, const std::string*>> hits;
        for (const auto& line : L.clipLines) {
            const double sc = needle.empty() ? 1 : fuzzyScore(needle, clipLabel(line));
            if (sc > 0) hits.emplace_back(sc, &line);
        }
        std::stable_sort(hits.begin(), hits.end(), [&](const auto& a, const auto& b) {
            const bool pa = clipIsPinned(pins, *a.second), pb = clipIsPinned(pins, *b.second);
            if (pa != pb) return pa;
            return needle.empty() ? false : a.first > b.first;
        });
        for (size_t i = 0; i < hits.size() && i < 200; i++) {
            const std::string& line = *hits[i].second;
            LauncherResult r;
            r.kind = ResClip; r.name = clipLabel(line).substr(0, 300); r.type = "#" + clipId(line); r.verb = "Copy";
            r.icon = "content_paste"; r.payload = line; r.image = clipIsImage(line); r.pinned = clipIsPinned(pins, line);
            push(r);
        }
    } else if (first == kPfxEmoji) {
        const std::string needle = lowerCopy(trimmed(cleanPrefix(q, kPfxEmoji)));
        std::vector<std::pair<double, const std::string*>> hits;
        for (const auto& line : emojiLines()) {
            const size_t sp = line.find(' ');
            const double sc = needle.empty() ? 1 : fuzzyScore(needle, sp == std::string::npos ? line : line.substr(sp + 1));
            if (sc > 0) hits.emplace_back(sc, &line);
        }
        std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (size_t i = 0; i < hits.size() && i < 120; i++) {
            const std::string& line = *hits[i].second;
            const size_t sp = line.find(' ');
            LauncherResult r;
            r.kind = ResEmoji; r.payload = line.substr(0, sp); r.name = sp == std::string::npos ? line : line.substr(sp + 1);
            r.type = "Emoji"; r.verb = "Copy";
            push(r);
        }
    } else if (first == kPfxKeybind) {
        const std::string needle = lowerCopy(trimmed(cleanPrefix(q, kPfxKeybind)));
        for (const auto& [cmd, keys] : mangoKeybinds()) {
            if (!needle.empty() && lowerCopy(cmd).find(needle) == std::string::npos && lowerCopy(keys).find(needle) == std::string::npos) continue;
            LauncherResult r;
            r.kind = ResKeybind; r.name = cmd; r.type = "Keybind"; r.verb = keys; r.icon = "keyboard"; r.payload = keys;
            push(r);
        }
    } else if (first == kPfxAction && app.cfg.launcherFiles && q.rfind("/recent", 0) == 0) {  // "/recent [words]": the files used lately
        if (!L.recentLoaded) loadRecentFiles(L);
        const std::string needle = lowerCopy(trimmed(q.substr(7)));
        for (const std::string& path : L.recent) {
            if (L.results.size() >= 60) break;
            if (!needle.empty() && fuzzyScore(needle, path.substr(path.rfind('/') + 1)) <= 0) continue;
            push(fileResult(path));
        }
    } else if (first == kPfxAction) {
        actionRows();
    } else {
        const std::string qrText = qrSource(q);
        const bool shell = first == kPfxShell, web = first == kPfxWeb;
        const bool eqMode = first == kPfxMath || first == '=';
        const std::vector<LauncherConversion> convs = qrText.empty() && !shell && !web ? launcherConversions(q) : std::vector<LauncherConversion>{};
        const bool eqConv = eqMode && !convs.empty();  // "=1GB": the conversions are the whole list, nothing else follows
        const bool math = qrText.empty() && convs.empty() && (eqMode || looksLikeMath(q));
        if (!qrText.empty()) qrRow(qrText);
        for (const LauncherConversion& c : convs) convRow(c);
        if (math) requestMath(app, eqMode ? trimmed(q.substr(1)) : q);
        if (math) mathRow();
        else if (shell) commandRow(true);
        else if (web) webRow(true);
        if (!eqConv) {
        std::vector<LauncherResult> appRows;
        for (const AppEntry* e : searchApps(app, cleanPrefix(q, kPfxApp))) {
            LauncherResult r;
            r.kind = ResApp; r.name = e->name; r.type = "App"; r.verb = "Open"; r.icon = e->icon; r.payload = e->id; r.comment = e->comment;
            r.terminal = e->terminal;
            appRows.push_back(std::move(r));
        }
        constexpr size_t kAppsBeforeFiles = 4;  // the best apps first, then the files, then the other apps
        size_t appAt = 0;
        for (; appAt < appRows.size() && appAt < kAppsBeforeFiles; appAt++) push(appRows[appAt]);
        if (!math && !shell && !web && app.cfg.launcherFiles) {  // files: the ones used lately that match, then what `fd` has found
            const std::string needle = trimmed(cleanPrefix(q, kPfxApp));
            if (!L.recentLoaded) loadRecentFiles(L);
            std::set<std::string> seen;
            int recentShown = 0;
            for (const std::string& path : L.recent) {
                if (recentShown >= 3) break;
                if (needle.empty() || fuzzyScore(lowerCopy(needle), path.substr(path.rfind('/') + 1)) <= 0) continue;
                if (seen.insert(path).second) { push(fileResult(path)); recentShown++; }
            }
            if (needle.size() >= 3) {
                if (needle != L.fileFor) requestFiles(app, needle);
                int found = 0;
                for (const std::string& path : L.fileHits) {
                    if (found >= 6) break;
                    if (seen.insert(path).second) { push(fileResult(path)); found++; }
                }
            }
        }
        for (; appAt < appRows.size(); appAt++) push(appRows[appAt]);
        actionRows();
        if (!shell) commandRow();
        if (!math) mathRow();
        if (!web) webRow();
        }
    }
    L.selected = keepSelection ? std::clamp(prevSelected, 0, std::max(0, static_cast<int>(L.results.size()) - 1)) : 0;
    if (!keepSelection) L.scroll = 0;
}

const AppEntry* findApp(const App& app, const std::string& id) {
    for (const auto& e : app.apps)
        if (e.id == id) return &e;
    return nullptr;
}

const AppEntry* appEntryForClass(const App& app, const std::string& key) {
    if (key.empty()) return nullptr;
    const std::string want = lowerCopy(key);
    for (const AppEntry& e : app.apps) if (e.id == key) return &e;
    for (const AppEntry& e : app.apps) if (lowerCopy(e.id) == want) return &e;
    for (const AppEntry& e : app.apps) {
        const std::string id = lowerCopy(e.id);
        if (id.size() > want.size() && id.ends_with("." + want)) return &e;
    }
    for (const AppEntry& e : app.apps) if (!e.wmClass.empty() && lowerCopy(e.wmClass) == want) return &e;
    for (const AppEntry& e : app.apps) if (lowerCopy(e.name) == want) return &e;
    return nullptr;
}

void launchAppEntry(const App& app, const AppEntry& e) {
    noteAppLaunch(e.id);
    const char* cwd = e.workDir.empty() ? nullptr : e.workDir.c_str();
    const std::string cmd = stripFieldCodes(e.exec);
    if (e.terminal)
        runDetachedInDir({app.cfg.terminal.c_str(), "-e", "sh", "-c", cmd.c_str()}, cwd);
    else
        runDetachedInDir({"sh", "-c", cmd.c_str()}, cwd);
}

void launcherActivate(App& app, int index) {
    Launcher& L = app.launcher;
    if (translateMode(L)) {
        if (!L.trOut.empty() && L.trFor == translatePhrase(L)) { const std::string out = L.trOut; copyToClipboard(out); closeLauncher(app); }
        return;
    }
    if (index < 0 || index >= static_cast<int>(L.results.size())) return;
    const LauncherResult r = L.results[index];
    if (r.kind == ResAction && r.payload == "recent") {  // not an action: it opens the list of recent files in the same box
        L.text = "/recent ";
        L.cursor = L.anchor = L.text.size();
        updateLauncherResults(app);
        drawLauncher(app);
        return;
    }
    switch (r.kind) {
        case ResFile: runDetached({"xdg-open", r.payload.c_str()}); break;
        case ResApp:
            if (const AppEntry* e = findApp(app, r.payload)) launchAppEntry(app, *e);
            break;
        case ResMath: copyToClipboard(r.name); break;
        case ResEmoji: copyToClipboard(r.payload); break;
        case ResKeybind: copyToClipboard(r.payload); break;
        case ResClip:
            runDetached({"sh", "-c", "printf '%s' \"$1\" | cliphist decode | wl-copy", "sh", r.payload.c_str()});
            break;
        case ResCommand: {
            const bool sudo = r.payload.rfind("sudo", 0) == 0;
            if (sudo) {
                const std::string cmd = r.payload + "; exec bash";
                runDetached({app.cfg.terminal.c_str(), "-e", "bash", "-c", cmd.c_str()});
            } else {
                runDetached({"bash", "-c", r.payload.c_str()});
            }
            break;
        }
        case ResQr: openQrCard(app, r.payload); return;
        case ResConv: if (!r.payload.empty()) copyToClipboard(r.payload); break;
        case ResWeb: {
            const std::string url = app.cfg.searchEngine + urlEncode(r.payload);
            runDetached({"xdg-open", url.c_str()});
            break;
        }
        case ResAction: {
            const std::string args = L.text.find(' ') == std::string::npos ? "" : L.text.substr(L.text.find(' ') + 1);
            runLauncherAction(app, r.payload, args);
            break;
        }
    }
    if (L.open()) retractLauncher(app);
}

void gridLaunch(App& app, int appIdx) {
    if (appIdx < 0 || appIdx >= static_cast<int>(app.apps.size())) return;
    launchAppEntry(app, app.apps[appIdx]);
    retractLauncher(app);
}

constexpr double kLaunFooterGap = 8;

double launcherPy(const App& app) { return app.pointerY - kLaunPadTop; }

struct LaunButton { const char* icon; const char* key; };
const LaunButton kLaunButtons[] = {{"apps", "gridApps"}};  // clipboard history stays on ';', no button needed
constexpr int kLaunButtonCount = 1;
constexpr double kLaunBtn = 34, kLaunBtnGap = 4, kLaunBtnMargin = 8;
Rect launcherButtonRect(double px, double pw, int i) {
    const double x = px + pw - kLaunBtnMargin - (kLaunButtonCount - i) * kLaunBtn - (kLaunButtonCount - 1 - i) * kLaunBtnGap;
    return {x, (kLaunBarH - kLaunBtn) / 2.0, kLaunBtn, kLaunBtn};
}
int launcherButtonAt(const App& app, double x, double y);

struct LaunLayout {
    double px, pw, ph;
    double listTop, listH;
    int nMain, nFooter;
    int mainVisible;
    int totalRows;
};

constexpr double kTrPad = 12, kTrGap = 10;
double trTextHeight(const std::string& s, double width) {
    static cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    static PangoLayout* l = [] { cairo_t* c = mkcr(surf); PangoLayout* x = pango_cairo_create_layout(c); cairo_destroy(c); return x; }();
    PangoFontDescription* fd = pango_font_description_from_string("Sans 12");
    pango_layout_set_font_description(l, fd);
    pango_font_description_free(fd);
    pango_layout_set_width(l, static_cast<int>(width * PANGO_SCALE));
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_text(l, s.c_str(), -1);
    int w = 0, h = 0;
    pango_layout_get_pixel_size(l, &w, &h);
    return h;
}
double trCardW(double pw) { return (pw - 2 * kTrPad - kTrGap) / 2; }
std::string trTargetText(const Launcher& L) {
    const std::string phrase = translatePhrase(L);
    if (!L.trOut.empty() && L.trFor == phrase) return L.trOut;
    return phrase.empty() ? "Translation" : (L.trFailed ? "Could not translate" : "Translating…");
}
double trCardH(const Launcher& L, double pw) {
    const double tw = trCardW(pw) - 28;
    const std::string phrase = translatePhrase(L);
    const double h = std::max(trTextHeight(phrase.empty() ? "Type to translate" : phrase, tw), trTextHeight(trTargetText(L), tw));
    return std::clamp(28 + 8 + h + 28, 140.0, 340.0);
}

// cubic-bezier(x1, y1, x2, y2) like Qt's BezierSpline: the y for a time x in 0..1 (the curve may overshoot).
double bezierEase(double x, double x1, double y1, double x2, double y2) {
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    double lo = 0, hi = 1, t = x;
    for (int i = 0; i < 24; i++) {
        t = (lo + hi) / 2;
        const double bx = 3 * (1 - t) * (1 - t) * t * x1 + 3 * (1 - t) * t * t * x2 + t * t * t;
        (bx < x ? lo : hi) = t;
    }
    return 3 * (1 - t) * (1 - t) * t * y1 + 3 * (1 - t) * t * t * y2 + t * t * t;
}
constexpr double kLaunHMs = 500, kLaunWMs = 300;
double launAnimValue(double from, double to, std::chrono::steady_clock::time_point start, double ms) {
    const double x = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / ms;
    return x >= 1 ? to : from + (to - from) * bezierEase(x, 0.38, 1.21, 0.22, 1.00);
}

LaunLayout launcherLayoutTarget(const App& app) {
    const Launcher& L = app.launcher;
    LaunLayout g{};
    g.pw = L.text.empty() ? kLaunCollapsedW : kLaunExpandedW;
    g.px = (kLaunW - g.pw) / 2.0;
    g.listTop = kLaunBarH + 1;
    if (L.gridMode) {
        g.pw = kGridCols * kGridCellW + 2 * kGridPad;
        g.px = (kLaunW - g.pw) / 2.0;
        g.listH = kGridRows * kGridCellH + 2 * kGridPad;
        g.ph = kLaunBarH + 1 + g.listH;
        return g;
    }
    if (L.text.empty()) {
        g.ph = kLaunBarH;
        return g;
    }
    if (translateMode(L)) {
        g.listH = 2 * kTrPad + trCardH(L, g.pw);
        g.ph = kLaunBarH + 1 + g.listH;
        return g;
    }
    if (L.qrOpen) {
        g.listH = kLaunPreviewH;  // room for the code, like the preview
        g.ph = kLaunBarH + 1 + g.listH;
        return g;
    }
    if (L.previewOpen) {
        g.listH = kLaunPreviewH;
        g.ph = kLaunBarH + 1 + g.listH;
        return g;
    }
    for (const auto& r : L.results) (r.footer ? g.nFooter : g.nMain)++;
    const double step = kLaunItemH + kLaunItemGap;
    const double fixedExtra = 2 * kLaunListPad - kLaunItemGap + (g.nFooter > 0 && g.nMain > 0 ? kLaunFooterGap : 0);
    const int maxRows = static_cast<int>((kLaunListMax - fixedExtra) / step);
    g.mainVisible = std::min(g.nMain, std::max(g.nMain > 0 ? 1 : 0, maxRows - g.nFooter));
    g.totalRows = g.mainVisible + g.nFooter;
    g.listH = g.totalRows == 0 ? 64 : g.totalRows * step + fixedExtra - (g.nFooter > 0 && g.nMain > 0 && g.mainVisible == 0 ? kLaunFooterGap : 0);
    g.ph = kLaunBarH + 1 + g.listH;
    return g;
}

Rect launcherItemRect(const LaunLayout& g, int row) {
    const double extra = g.mainVisible > 0 && row >= g.mainVisible ? kLaunFooterGap : 0;
    return {g.px + 10, g.listTop + kLaunListPad + row * (kLaunItemH + kLaunItemGap) + extra, g.pw - 20, kLaunItemH};
}

LaunLayout launcherLayout(const App& app) {
    LaunLayout g = launcherLayoutTarget(app);
    const Launcher& L = app.launcher;
    if (L.animInit) {
        g.ph = std::min<double>(launAnimValue(L.hFrom, L.hTo, L.hStart, kLaunHMs), kLaunH - kLaunPadTop - 8);
        g.pw = std::min<double>(launAnimValue(L.wFrom, L.wTo, L.wStart, kLaunWMs), kLaunW - 4);
        g.px = (kLaunW - g.pw) / 2.0;
    }
    return g;
}

int launcherRowIndex(const LaunLayout& g, const Launcher& L, int row) {
    return row < g.mainVisible ? L.scroll + row : g.nMain + (row - g.mainVisible);
}

int gridCellAt(const App& app) {
    const Launcher& L = app.launcher;
    if (!L.gridMode || L.gridClosing) return -1;
    const LaunLayout g = launcherLayout(app);
    const int total = static_cast<int>(L.gridShown.size());
    for (int vr = 0; vr < kGridRows; vr++) {
        for (int col = 0; col < kGridCols; col++) {
            const int slot = (L.gridScroll + vr) * kGridCols + col;
            if (slot >= total) return -1;
            const Rect cell{g.px + kGridPad + col * kGridCellW, g.listTop + kGridPad + vr * kGridCellH, kGridCellW, kGridCellH};
            if (cell.contains(app.pointerX, launcherPy(app))) return L.gridShown[slot];
        }
    }
    return -1;
}

void launcherPrefixStyle(const std::string& q, std::string& shape, std::string& icon) {
    const char c = q.empty() ? 0 : q[0];
    if (c == kPfxAction) { shape = "Pill"; icon = "settings_suggest"; }
    else if (c == kPfxApp) { shape = "Clover4Leaf"; icon = "apps"; }
    else if (c == kPfxClipboard) { shape = "Gem"; icon = "content_paste_search"; }
    else if (c == kPfxEmoji) { shape = "Sunny"; icon = "add_reaction"; }
    else if (c == kPfxMath) { shape = "PuffyDiamond"; icon = "calculate"; }
    else if (c == kPfxShell) { shape = "PixelCircle"; icon = "terminal"; }
    else if (c == kPfxWeb) { shape = "SoftBurst"; icon = "travel_explore"; }
    else if (c == kPfxKeybind) { shape = "Cookie4Sided"; icon = "keyboard_command_key"; }
    else if (c == kPfxTranslate) { shape = "SoftBurst"; icon = "chat-line"; }
    else { shape = "Cookie7Sided"; icon = "search"; }
}

cairo_surface_t* launcherAppIcon(App& app, const std::string& name) {
    Launcher& L = app.launcher;
    if (auto it = L.icons.find(name); it != L.icons.end()) return it->second;
    cairo_surface_t* surf = nullptr;
    const std::string path = lookupIcon(name, picturePx(32));
    if (!path.empty()) surf = loadIconScaled(path, 32);
    L.icons[name] = surf;
    return surf;
}

cairo_surface_t* launcherGridIcon(App& app, const std::string& name) {
    if (name.empty()) return nullptr;
    Launcher& L = app.launcher;
    const std::string key = name + "@grid";
    if (auto it = L.icons.find(key); it != L.icons.end()) return it->second;
    cairo_surface_t* surf = nullptr;
    const std::string path = lookupIcon(name, picturePx(kGridIcon));
    if (!path.empty()) surf = loadIconScaled(path, kGridIcon);
    L.icons[key] = surf;
    return surf;
}

double caretX(PangoLayout* layout, const std::string& text, size_t byteIndex) {
    pango_layout_set_text(layout, text.c_str(), -1);
    PangoRectangle r;
    pango_layout_index_to_pos(layout, static_cast<int>(byteIndex), &r);
    return r.x / static_cast<double>(PANGO_SCALE);
}

size_t launcherIndexAtX(const std::string& text, double x) { return textsel::indexAtXInFont(text, kLaunFieldFont, x); }

// ---- Space on a clipboard entry: a big preview inside the pill (the picture, or the whole text) ----
bool launcherPreviewable(const Launcher& L) {
    return L.selected >= 0 && L.selected < static_cast<int>(L.results.size()) && L.results[L.selected].kind == ResClip;
}
void launcherPreviewLoad(Launcher& L) {  // the selected entry's content (the text now; the picture is decoded in the background)
    if (!launcherPreviewable(L)) return;
    const std::string& line = L.results[L.selected].payload;
    L.prevId = clipId(line);
    L.prevImage = clipIsImage(line);
    L.prevText.clear();
    L.prevScroll = 0;
    L.prevBand.reset();
    if (L.prevImage) requestClipBig(L, L.prevId);
    else L.prevText = clipFullText(line);
}
void launcherPreviewOpen(App& app) {
    Launcher& L = app.launcher;
    if (!launcherPreviewable(L)) return;
    launcherPreviewLoad(L);
    L.previewOpen = true;
    L.prev.overshoot = 1.05;  // (the same motion as the launcher opening)
    L.prev.inSeconds = 0.26;
    L.prev.outSeconds = 0.13;
    popStart(L.prev);
    L.hover = -1;
    L.prevHover = -1;
    drawLauncher(app);
}
void launcherPreviewClose(App& app) {
    Launcher& L = app.launcher;
    if (!L.previewOpen) return;
    L.previewOpen = false;
    popRetract(L.prev, std::chrono::steady_clock::now());
    const LaunLayout lg = launcherLayoutTarget(app);  // (the arrows moved the selection while the list was hidden: bring it into view)
    if (L.selected < lg.nMain) {
        if (L.selected < L.scroll) L.scroll = L.selected;
        else if (L.selected >= L.scroll + lg.mainVisible) L.scroll = L.selected - lg.mainVisible + 1;
    }
    drawLauncher(app);
}

void drawLauncherPreview(App& app, cairo_t* cr, PangoLayout* layout, const LaunLayout& g) {
    Launcher& L = app.launcher;
    const double rev = std::max(0.0, L.prev.reveal);
    if (rev <= 0.001) return;
    const double cx = g.px + 14, cy = g.listTop + 8, cw = g.pw - 28, chFull = kLaunPreviewH - 22;  // (14 px on the sides and below; closer to the divider above)
    const double ch = std::max(0.0, std::min(chFull, g.ph - g.listTop - 22));
    if (ch < 40) return;
    popGroupBegin(cr);
    cairo_save(cr);
    roundedRect(cr, cx, cy, cw, ch, uimetric::kWindow);
    cairo_clip(cr);
    constexpr double kHead = 46, kFoot = 64, kPadIn = 14;
    const Color ink = app.color("on_surface"), sub = app.color("on_surface_variant");
    int tw = 0, th = 0;
    auto font = [&](const char* name) {
        PangoFontDescription* fd = pango_font_description_from_string(name);
        pango_layout_set_font_description(layout, fd);
        pango_font_description_free(fd);
    };
    pango_layout_set_width(layout, -1);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
    pango_layout_set_height(layout, -1);
    // header: kind chip
    std::string label;
    if (L.prevImage) label = L.selected < static_cast<int>(L.results.size()) ? clipLabel(L.results[L.selected].payload) : "Image";
    else {
        int lines = 1;
        for (char c : L.prevText) if (c == '\n') lines++;
        size_t chars = 0;
        for (unsigned char c : L.prevText) if ((c & 0xC0) != 0x80) chars++;
        label = std::to_string(chars) + " " + ("characters") + "  ·  " + std::to_string(lines) + " " + ("lines");
    }
    font("Sans Medium 10");
    pango_layout_set_text(layout, label.c_str(), -1);
    pango_layout_set_width(layout, static_cast<int>((cw - 2 * kPadIn - 44) * PANGO_SCALE));
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_get_pixel_size(layout, &tw, &th);
    const double chipW = tw + 14 + 18 + 8 + 14;
    roundedRect(cr, cx + kPadIn, cy + 10, chipW, 28, 14);
    setSource(cr, app.color("secondary_container"));
    cairo_fill(cr);
    drawIcon(cr, L.prevImage ? "image" : "content_paste", cx + kPadIn + 12, cy + 10 + 5, 18, app.color("on_secondary_container"));
    setSource(cr, app.color("on_secondary_container"));
    cairo_move_to(cr, cx + kPadIn + 12 + 18 + 8, cy + 10 + (28 - th) / 2.0);
    pango_cairo_show_layout(cr, layout);
    pango_layout_set_width(layout, -1);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
    // body
    const double bx = cx + kPadIn, by = cy + kHead + 4, bw = cw - 2 * kPadIn, bh = chFull - kHead - kFoot - 4;
    if (L.prevImage) {
        if (!L.prevImg || L.prevImgId != L.prevId) {
            const std::string path = clipBigPath(L.prevId);
            if (access(path.c_str(), R_OK) == 0) {
                cairo_surface_t* img = cairo_image_surface_create_from_png(path.c_str());
                if (cairo_surface_status(img) == CAIRO_STATUS_SUCCESS) {
                    if (L.prevImg) cairo_surface_destroy(L.prevImg);
                    L.prevImg = img;
                    L.prevImgId = L.prevId;
                } else cairo_surface_destroy(img);
            }
        }
        if (L.prevImg && L.prevImgId == L.prevId) {
            const double iw = cairo_image_surface_get_width(L.prevImg), ih = cairo_image_surface_get_height(L.prevImg);
            const double k = std::min(bw / iw, bh / ih);
            const double dw = iw * k, dh = ih * k, dx = bx + (bw - dw) / 2, dy = by + (bh - dh) / 2;
            roundedRect(cr, dx, dy, dw, dh, uimetric::kControl);
            setSource(cr, app.color("surface_container_highest"));
            cairo_fill(cr);
            cairo_save(cr);
            roundedRect(cr, dx, dy, dw, dh, uimetric::kControl);
            cairo_clip(cr);
            cairo_translate(cr, dx, dy);
            cairo_scale(cr, k, k);
            cairo_set_source_surface(cr, L.prevImg, 0, 0);
            cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
            cairo_paint(cr);
            cairo_restore(cr);
        } else {
            font("Sans 11");
            pango_layout_set_text(layout, ("Loading…"), -1);
            pango_layout_get_pixel_size(layout, &tw, &th);
            setSource(cr, sub);
            cairo_move_to(cr, bx + (bw - tw) / 2.0, by + (bh - th) / 2.0);
            pango_cairo_show_layout(cr, layout);
        }
    } else {
        roundedRect(cr, bx, by, bw, bh, uimetric::kControl);
        setSource(cr, app.color("surface_container_highest"));
        cairo_fill(cr);
        font("Sans 11");
        pango_layout_set_width(layout, static_cast<int>((bw - 24) * PANGO_SCALE));
        pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_text(layout, L.prevText.c_str(), -1);
        pango_layout_get_pixel_size(layout, &tw, &th);
        L.prevMax = std::max(0.0, th - (bh - 24));
        L.prevScroll = std::clamp(L.prevScroll, 0.0, L.prevMax);
        cairo_save(cr);
        roundedRect(cr, bx, by, bw, bh, uimetric::kControl);
        cairo_clip(cr);
        setSource(cr, ink);
        cairo_move_to(cr, bx + 12, by + 12 - (L.prevScroll + L.prevBand.over));
        pango_cairo_show_layout(cr, layout);
        if (L.prevMax > 0 && L.prevBand.thumbAlpha() > 0) {  // a thin scroll mark: shown while the wheel moves, faded out soon after (the rule everywhere)
            const double trackH = bh - 16, thumbH = std::max(24.0, trackH * (bh - 24) / th);
            roundedRect(cr, bx + bw - 7, by + 8 + (trackH - thumbH) * (L.prevScroll / L.prevMax), 3, thumbH, 1.5);
            setSource(cr, app.color("outline"), 0.7 * L.prevBand.thumbAlpha());
            cairo_fill(cr);
        }
        cairo_restore(cr);
        pango_layout_set_width(layout, -1);
    }
    // footer hint
    {  // Back (outlined) and Copy (filled): 40 px pills
        const char* labels[2] = {("Back"), ("Copy")};
        font("Sans Medium 11");
        double bwid[2];
        for (int i = 0; i < 2; i++) {
            pango_layout_set_text(layout, labels[i], -1);
            pango_layout_get_pixel_size(layout, &tw, &th);
            bwid[i] = std::max(88.0, tw + 48.0);
        }
        const double by2 = cy + chFull - kPadIn - 40, total = bwid[0] + 12 + bwid[1];
        double x = cx + cw - kPadIn - total;  // (right aligned, as Material dialogs do)
        for (int i = 0; i < 2; i++) {
            L.prevBtn[i][0] = x; L.prevBtn[i][1] = by2; L.prevBtn[i][2] = bwid[i]; L.prevBtn[i][3] = 40;
            const bool filled = i == 1, hot = L.prevHover == i;
            roundedRect(cr, x, by2, bwid[i], 40, uimetric::kControl);
            if (filled) { setSource(cr, app.color("primary")); cairo_fill(cr); }
            else { setSource(cr, app.color("outline")); cairo_set_line_width(cr, 1); cairo_save(cr); roundedRect(cr, x + 0.5, by2 + 0.5, bwid[i] - 1, 39, uimetric::kControl - 0.5); cairo_stroke(cr); cairo_restore(cr); cairo_new_path(cr); }
            const Color labelInk = app.color(filled ? "on_primary" : "primary");
            if (hot) { roundedRect(cr, x, by2, bwid[i], 40, uimetric::kControl); setSource(cr, labelInk, 0.10); cairo_fill(cr); }
            pango_layout_set_text(layout, labels[i], -1);
            pango_layout_get_pixel_size(layout, &tw, &th);
            setSource(cr, labelInk);
            cairo_move_to(cr, x + (bwid[i] - tw) / 2.0, by2 + (40 - th) / 2.0);
            pango_cairo_show_layout(cr, layout);
            x += bwid[i] + 12;
        }
    }
    cairo_restore(cr);
    // (the pop motion, done here: the group sits inside the pill's clip, so popGroupEnd's device-space matrix would shift it)
    const double r = std::clamp(rev, 0.0, 1.0);
    cairo_matrix_t move;  // where the group is painted: the identity, or a small slide / zoom while it appears
    cairo_matrix_init_identity(&move);
    if (g_animStyle == "slide") cairo_matrix_init_translate(&move, 0, kPopSlidePx * 0.5 * (1 - r));
    else if (g_animStyle == "zoom" || g_animStyle == "boing") {
        const double s2 = 0.9 + 0.1 * rev, mx = cx + cw / 2, my = cy + 30;
        cairo_matrix_init(&move, s2, 0, 0, s2, mx * (1 - s2), my * (1 - s2));
    }
    cairo_pop_group_to_source(cr);
    cairo_matrix_t back, base;
    cairo_pattern_t* group = cairo_get_source(cr);
    cairo_pattern_get_matrix(group, &base);
    back = move;
    if (cairo_matrix_invert(&back) == CAIRO_STATUS_SUCCESS) {
        cairo_matrix_multiply(&base, &back, &base);
        cairo_pattern_set_matrix(group, &base);
    }
    cairo_paint_with_alpha(cr, r);
}

void launcherClearFrame(cairo_t* cr) {
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
}

void paintLauncherGrid(App& app, cairo_t* cr, PangoLayout* layout, const LaunLayout& g) {
    Launcher& L = app.launcher;
    const double rev = gridReveal(L);
    if (rev <= 0.001) return;
    const double alpha = std::clamp(rev * 1.6, 0.0, 1.0);
    const double scale = 0.35 + 0.65 * rev;
    const double cx = g.px + g.pw / 2.0, cy = g.listTop + g.listH / 2.0;
    const bool useGroup = alpha < 0.999;
    cairo_save(cr);
    if (useGroup) cairo_push_group(cr);
    cairo_translate(cr, cx, cy);
    cairo_scale(cr, scale, scale);
    cairo_translate(cr, -cx, -cy);
    const int total = static_cast<int>(L.gridShown.size());
    const int maxScroll = std::max(0, gridTotalRows(L) - kGridRows);
    L.gridScroll = std::clamp(L.gridScroll, 0, maxScroll);
    PangoFontDescription* fd = pango_font_description_from_string(kLaunSmallFont);
    pango_layout_set_font_description(layout, fd);
    pango_layout_set_width(layout, static_cast<int>((kGridCellW - 8) * PANGO_SCALE));
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
    for (int vr = 0; vr < kGridRows; vr++) {
        for (int col = 0; col < kGridCols; col++) {
            const int slot = (L.gridScroll + vr) * kGridCols + col;
            if (slot >= total) break;
            const int appIdx = L.gridShown[slot];
            const AppEntry& e = app.apps[appIdx];
            const double x = g.px + kGridPad + col * kGridCellW;
            const double y = g.listTop + kGridPad + vr * kGridCellH;
            if (L.gridHover == appIdx) {
                roundedRect(cr, x + 3, y + 3, kGridCellW - 6, kGridCellH - 6, uimetric::kControl);
                setSource(cr, app.color("surface_container_highest"));
                cairo_fill(cr);
            }
            const double u = L.gridClosing ? 1.0 : std::clamp((L.gridT - 0.04 - kGridIconDelay * (vr + col)) / kGridIconSeconds, 0.0, 1.0);
            if (u <= 0) continue;
            const double pop = L.gridClosing ? 1.0 : gridEaseOutBack(u, kGridBoing);
            const double size = kGridIcon * pop;
            const double gcx = x + kGridCellW / 2.0, gcy = y + 8 + kGridIcon / 2.0;
            cairo_surface_t* img = launcherGridIcon(app, e.icon.empty() ? e.id : e.icon);
            if (size > 0.5) {
                if (img) paintPictureBox(cr, img, gcx - size / 2, gcy - size / 2, size);
                else {
                    const int isz = std::max(1, static_cast<int>(std::lround(size)));
                    drawIcon(cr, e.icon.empty() ? "apps" : e.icon, gcx - isz / 2.0, gcy - isz / 2.0, isz, app.color("on_surface"));
                }
            }
            pango_layout_set_text(layout, e.name.c_str(), -1);
            int tw = 0, th = 0;
            pango_layout_get_pixel_size(layout, &tw, &th);
            cairo_move_to(cr, x + 4, y + 8 + kGridIcon + 6);
            setSource(cr, app.color("on_surface"), std::min(1.0, u * 1.5));
            pango_cairo_show_layout(cr, layout);
        }
    }
    if (total == 0) {
        pango_font_description_free(fd);
        fd = pango_font_description_from_string(kLaunNameFont);
        pango_layout_set_font_description(layout, fd);
        pango_layout_set_width(layout, -1);
        pango_layout_set_alignment(layout, PANGO_ALIGN_LEFT);
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
        pango_layout_set_text(layout, "No apps found", -1);
        int tw = 0, th = 0;
        pango_layout_get_pixel_size(layout, &tw, &th);
        cairo_move_to(cr, g.px + (g.pw - tw) / 2.0, g.listTop + kGridPad + 2 * kGridCellH - th / 2.0);
        setSource(cr, app.color("on_surface_variant"));
        pango_cairo_show_layout(cr, layout);
    }
    pango_font_description_free(fd);
    pango_layout_set_width(layout, -1);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
    pango_layout_set_alignment(layout, PANGO_ALIGN_LEFT);
    if (useGroup) {
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, alpha);
    }
    cairo_restore(cr);
}

// The QR of a clipboard entry, over the list: a scrim and the code, or why there is none.
void drawClipQr(App& app, cairo_t* cr, PangoLayout* layout, const LaunLayout& g) {
    Launcher& L = app.launcher;
    if (!L.qrOpen) return;
    setSource(cr, app.color("scrim"), 0.5);
    cairo_rectangle(cr, g.px, g.listTop, g.pw, g.listH);
    cairo_fill(cr);
    const double side = std::clamp(std::min(g.pw, g.listH) - 80, 96.0, 280.0);
    const double x = g.px + (g.pw - side) / 2, y = g.listTop + (g.listH - side) / 2;
    roundedRect(cr, x - 12, y - 12, side + 24, side + 24, uimetric::kWindow);
    setSource(cr, app.color("surface_container_high"));
    cairo_fill(cr);
    if (!L.qrCode.ok) {
        pango_layout_set_width(layout, -1);
        pango_layout_set_text(layout, "Too long for a QR code", -1);
        int tw = 0, th = 0;
        pango_layout_get_pixel_size(layout, &tw, &th);
        setSource(cr, app.color("on_surface_variant"));
        cairo_move_to(cr, x + (side - tw) / 2, y + (side - th) / 2);
        pango_cairo_show_layout(cr, layout);
        return;
    }
    roundedRect(cr, x, y, side, side, uimetric::kControl);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    qrPaint(cr, L.qrCode, x + 10, y + 10, side - 20);
}

void paintLauncher(App& app, cairo_surface_t* surface, const LaunLayout& g) {
    Launcher& L = app.launcher;
    cairo_t* cr = mkcr(surface);
    launcherClearFrame(cr);
    const double slide = 1;

    // Drop shadow around the pill instead of a border. It is kept out of
    // the pill itself so it does not darken a translucent background, and faint enough that the compositor's blur
    // (ignore_alpha 0.25) leaves it alone.
    if (!L.shadow || L.shadowW != static_cast<int>(g.pw) || L.shadowH != static_cast<int>(g.ph)) {
        if (L.shadow) cairo_surface_destroy(L.shadow);
        L.shadow = makeShadowMask(g.pw, g.ph, kLaunRadius);
        L.shadowW = static_cast<int>(g.pw);
        L.shadowH = static_cast<int>(g.ph);
    }
    setSource(cr, app.color("shadow"), 0.3);
    cairo_mask_surface(cr, L.shadow, g.px - kLaunShadow, kLaunPadTop - kLaunShadow + 2);
    cairo_translate(cr, 0, kLaunPadTop);
    cairo_save(cr);
    roundedRect(cr, g.px, 0, g.pw, g.ph, kLaunRadius);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_fill(cr);
    cairo_restore(cr);
    roundedRect(cr, g.px, 0, g.pw, g.ph, kLaunRadius);
    setSource(cr, app.color("surface"), app.cfg.barOpacity / 100.0);
    cairo_fill(cr);

    PangoLayout* layout = pango_cairo_create_layout(cr);
    auto font = [&](const char* name) {
        PangoFontDescription* fd2 = pango_font_description_from_string(name);
        pango_layout_set_font_description(layout, fd2);
        pango_font_description_free(fd2);
    };

    std::string shape, icon;
    if (L.gridMode) { shape = "Clover4Leaf"; icon = "apps"; }
    else launcherPrefixStyle(L.text, shape, icon);
    const double sx = g.px + 10, sy = (kLaunBarH - 40) / 2.0;
    shapePath(cr, shape, sx, sy, 40);
    setSource(cr, app.color("secondary_container"));
    cairo_fill(cr);
    drawIcon(cr, icon, sx + 9, sy + 9, 22, app.color("on_secondary_container"));

    const bool showButtons = L.gridMode || L.text.empty();
    const double fx = sx + 40 + 10;
    const double buttonArea = kLaunButtonCount * kLaunBtn + (kLaunButtonCount - 1) * kLaunBtnGap + kLaunBtnMargin + 6;
    const double fw = showButtons ? g.pw - (fx - g.px) - buttonArea : g.pw - (fx - g.px) - 16;
    L.fieldX = fx;
    L.fieldW = fw;
    font(kLaunFieldFont);
    int th = 0, tw = 0;
    if (L.text.empty()) {
        pango_layout_set_text(layout, L.gridMode ? "Search apps" : "Search, calculate or run", -1);
        pango_layout_get_pixel_size(layout, &tw, &th);
        setSource(cr, app.color("on_surface_variant"));
        cairo_move_to(cr, fx, (kLaunBarH - th) / 2.0);
        pango_cairo_show_layout(cr, layout);
    } else {
        const double cx = caretX(layout, L.text, L.cursor);
        const double scrollX = std::max(0.0, cx - fw + 6);
        pango_layout_set_text(layout, L.text.c_str(), -1);
        pango_layout_get_pixel_size(layout, &tw, &th);
        cairo_save(cr);
        L.scrollX = scrollX;
        cairo_rectangle(cr, fx, 0, fw + 8, kLaunBarH);
        cairo_clip(cr);
        if (L.cursor != L.anchor) {
            const double x0 = caretX(layout, L.text, std::min(L.cursor, L.anchor)), x1 = caretX(layout, L.text, std::max(L.cursor, L.anchor));
            roundedRect(cr, fx - scrollX + x0 - 1, (kLaunBarH - 28) / 2.0, x1 - x0 + 2, 28, 7);
            setSource(cr, app.color("primary"), 0.35);
            cairo_fill(cr);
        }
        setSource(cr, app.color("on_surface"));
        cairo_move_to(cr, fx - scrollX, (kLaunBarH - th) / 2.0);
        pango_cairo_show_layout(cr, layout);
        cairo_restore(cr);
        cairo_rectangle(cr, fx + cx - scrollX, (kLaunBarH - 22) / 2.0, 2, 22);
        setSource(cr, app.color("primary"));
        cairo_fill(cr);
    }

    if (showButtons) {
        for (int i = 0; i < kLaunButtonCount; i++) {
            const Rect b = launcherButtonRect(g.px, g.pw, i);
            const bool gridBtn = std::string(kLaunButtons[i].key) == "gridApps";
            const bool active = gridBtn && L.gridMode;
            if (L.btnHover == i || active) {
                cairo_arc(cr, b.x + b.w / 2, b.y + b.h / 2, b.w / 2, 0, 2 * M_PI);
                setSource(cr, app.color(active ? "primary_container" : "surface_container_high"));
                cairo_fill(cr);
            }
            drawIcon(cr, kLaunButtons[i].icon, b.x + (b.w - 20) / 2.0, b.y + (b.h - 20) / 2.0, 20,
                     app.color(active ? "on_primary_container" : L.btnHover == i ? "on_surface" : "on_surface_variant"));
        }
    }

    if (L.gridMode || !L.text.empty()) {
        cairo_rectangle(cr, g.px + 1, kLaunBarH, g.pw - 2, 1);
        setSource(cr, app.color("outline_variant"));
        cairo_fill(cr);
        cairo_save(cr);
        roundedRect(cr, g.px, g.listTop, g.pw, g.ph - g.listTop, kLaunRadius);
        cairo_clip(cr);
        cairo_push_group(cr);
        if (L.gridMode) {
            paintLauncherGrid(app, cr, layout, g);
        } else if (translateMode(L)) {
            const double cw = trCardW(g.pw), ch = trCardH(L, g.pw), cy = g.listTop + kTrPad;
            const std::string phrase = translatePhrase(L);
            const bool ready = !L.trOut.empty() && L.trFor == phrase;
            auto langName = [](const std::string& c) {
                static const std::pair<const char*, const char*> kNames[] = {
                    {"en", "English"}, {"es", "Spanish"}, {"ar", "Arabic"}, {"be", "Belarusian"}, {"ca", "Catalan"}, {"cs", "Czech"}, {"de", "German"},
                    {"fr", "French"}, {"gl", "Galician"}, {"he", "Hebrew"}, {"hu", "Hungarian"}, {"it", "Italian"}, {"ja", "Japanese"}, {"ko", "Korean"},
                    {"nl", "Dutch"}, {"no", "Norwegian"}, {"pl", "Polish"}, {"pt", "Portuguese"}, {"ru", "Russian"}, {"sv", "Swedish"}, {"tr", "Turkish"},
                    {"uk", "Ukrainian"}, {"vi", "Vietnamese"}, {"zh-CN", "Chinese (Simplified)"}, {"zh-TW", "Chinese (Traditional)"}};
                for (const auto& [code, name] : kNames) if (c == code) return std::string(name);
                if (c.empty()) return std::string("…");
                if (c == "auto") return std::string("Detected");
                std::string u = c;
                for (auto& x : u) x = static_cast<char>(std::toupper(static_cast<unsigned char>(x)));
                return u;
            };
            for (int side = 0; side < 2; side++) {
                const double cx = g.px + kTrPad + side * (cw + kTrGap);
                const bool target = side == 1;
                roundedRect(cr, cx, cy, cw, ch, uimetric::kWindow);
                setSource(cr, app.color(target ? "secondary_container" : "surface_container_high"));
                cairo_fill(cr);
                const Color ink = app.color(target ? "on_secondary_container" : "on_surface");
                const std::string lang = langName(ready ? (target ? L.trTgt : L.trSrc) : "");
                font("Sans 10");
                pango_layout_set_width(layout, -1);
                pango_layout_set_text(layout, lang.c_str(), -1);
                pango_layout_get_pixel_size(layout, &tw, &th);
                const double chipW = tw + 24 + 22 + 6;
                roundedRect(cr, cx + 14, cy + 14, chipW, 28, uimetric::kControl);
                setSource(cr, ink, 0.12);
                cairo_fill(cr);
                drawIcon(cr, target ? "chat-line" : "keyboard", cx + 14 + 10, cy + 14 + 5, 18, ink);
                setSource(cr, ink);
                cairo_move_to(cr, cx + 14 + 10 + 18 + 6, cy + 14 + (28 - th) / 2.0);
                pango_cairo_show_layout(cr, layout);
                if (target) {
                    drawIcon(cr, "copy", cx + cw - 14 - 20, cy + 14 + 4, 20, ink, false);
                    if (!ready) { }
                }
                const bool real = target ? ready : !phrase.empty();
                const std::string body = target ? trTargetText(L) : (phrase.empty() ? "Type to translate" : phrase);
                font("Sans 12");
                pango_layout_set_width(layout, static_cast<int>((cw - 28) * PANGO_SCALE));
                pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
                pango_layout_set_text(layout, body.c_str(), -1);
                cairo_save(cr);
                cairo_rectangle(cr, cx + 14, cy + 50, cw - 28, ch - 50 - 12);
                cairo_clip(cr);
                setSource(cr, ink, real ? 1.0 : 0.5);
                cairo_move_to(cr, cx + 14, cy + 50);
                pango_cairo_show_layout(cr, layout);
                cairo_restore(cr);
                pango_layout_set_width(layout, -1);
            }
        } else if (L.results.empty()) {
            font(kLaunNameFont);
            pango_layout_set_text(layout, "No results", -1);
            pango_layout_get_pixel_size(layout, &tw, &th);
            setSource(cr, app.color("on_surface_variant"));
            cairo_move_to(cr, g.px + (g.pw - tw) / 2.0, g.listTop + (g.listH - th) / 2.0);
            pango_cairo_show_layout(cr, layout);
        }
        for (int row = 0; row < g.totalRows; row++) {
            const int idx = launcherRowIndex(g, L, row);
            if (idx >= static_cast<int>(L.results.size())) break;
            const LauncherResult& r = L.results[idx];
            const Rect it = launcherItemRect(g, row);
            const bool sel = idx == L.selected;
            if (sel || idx == L.hover) {
                roundedRect(cr, it.x, it.y, it.w, it.h, uimetric::kControl);
                if (sel) setSource(cr, app.color("primary_container"));
                else setSource(cr, app.color("surface_container_high"));
                cairo_fill(cr);
            }
            if (sel) {
                cairo_save(cr);
                roundedRect(cr, it.x, it.y, it.w, it.h, uimetric::kControl);
                cairo_clip(cr);
                shapePath(cr, "Cookie12Sided", it.x + it.w - 96, it.y + it.h / 2.0 - 70, 140);
                setSource(cr, app.color("on_primary_container"), 0.09);
                cairo_fill(cr);
                cairo_restore(cr);
            }
            const Color ink = app.color(sel ? "on_primary_container" : "on_surface");
            const Color sub = app.color(sel ? "on_primary_container" : "on_surface_variant");
            const double ix = it.x + 12, iy = it.y + (it.h - 32) / 2.0;
            cairo_surface_t* appIcon = nullptr;
            if (r.kind == ResApp) appIcon = launcherAppIcon(app, r.icon);
            else if (r.kind == ResClip && r.image) {
                const std::string id = clipId(r.payload), key = "clip:" + id;
                if (auto cached = L.icons.find(key); cached != L.icons.end()) appIcon = cached->second;
                else if (access(clipThumbPath(id).c_str(), R_OK) == 0) appIcon = L.icons[key] = loadIconScaled(clipThumbPath(id), 32);
                else requestClipThumb(L, id);
                if (appIcon) {
                    cairo_save(cr);
                    roundedRect(cr, ix, iy, 32, 32, 7);
                    cairo_clip(cr);
                    paintPictureBox(cr, appIcon, ix, iy, 32);
                    cairo_restore(cr);
                    appIcon = nullptr;
                } else {
                    drawIcon(cr, "image", ix + 3, iy + 3, 26, ink, sel);
                }
            }
            if (r.kind == ResEmoji) {
                font("Sans 18");
                pango_layout_set_text(layout, r.payload.c_str(), -1);
                pango_layout_get_pixel_size(layout, &tw, &th);
                cairo_move_to(cr, ix + (32 - tw) / 2.0, iy + (32 - th) / 2.0);
                pango_cairo_show_layout(cr, layout);
            } else if (appIcon) {
                paintPictureBox(cr, appIcon, ix, iy, 32);
            } else if (!(r.kind == ResClip && r.image)) {
                drawIcon(cr, r.kind == ResApp ? "apps" : r.icon, ix + 3, iy + 3, 26, ink, sel);
            }
            const bool clip = r.kind == ResClip;
            const bool showButtons = clip && (sel || idx == L.hover);
            const double right = it.x + it.w - 10;
            const double tx = ix + 32 + 12;
            double verbW = 0;
            if (showButtons) {
                const Rect del{right - 30, it.y + (it.h - 30) / 2.0, 30, 30}, pin{right - 64, it.y + (it.h - 30) / 2.0, 30, 30}, qrb{right - 98, it.y + (it.h - 30) / 2.0, 30, 30};
                const bool canQr = clipCharCount(L, r.payload) <= kClipQrMax;  // no QR icon for text a code cannot hold
                const bool onQr = canQr && L.hover == idx && qrb.contains(app.pointerX, launcherPy(app)), onPin = L.hover == idx && pin.contains(app.pointerX, launcherPy(app)), onDel = L.hover == idx && del.contains(app.pointerX, launcherPy(app));
                for (const auto& [rect, hot] : {std::make_pair(qrb, onQr), std::make_pair(pin, onPin), std::make_pair(del, onDel)})
                    if (hot) {
                        cairo_arc(cr, rect.x + 15, rect.y + 15, 15, 0, 2 * M_PI);
                        setSource(cr, ink, 0.14);
                        cairo_fill(cr);
                    }
                if (canQr) drawIcon(cr, "qr-code", qrb.x + 5, qrb.y + 5, 20, ink, onQr);
                drawIcon(cr, r.pinned ? "keep_off" : "keep", pin.x + 5, pin.y + 5, 20, ink, r.pinned || onPin);
                drawIcon(cr, "delete", del.x + 5, del.y + 5, 20, ink, onDel);
                verbW = (canQr ? 98 : 64) + 8;
            } else if (clip && r.pinned) {
                drawIcon(cr, "keep", right - 20, it.y + (it.h - 18) / 2.0, 18, sub, true);
                verbW = 28;
            }
            if (sel && r.kind != ResKeybind && !clip) {
                font(kLaunSmallFont);
                pango_layout_set_text(layout, r.verb.c_str(), -1);
                pango_layout_get_pixel_size(layout, &tw, &th);
                setSource(cr, ink);
                cairo_move_to(cr, right - 4 - verbW - tw, it.y + (it.h - th) / 2.0);
                pango_cairo_show_layout(cr, layout);
                verbW += tw + 16;
            } else if (r.kind == ResKeybind) {
                font(kLaunSmallFont);
                pango_layout_set_text(layout, r.verb.c_str(), -1);
                pango_layout_get_pixel_size(layout, &tw, &th);
                setSource(cr, sub);
                cairo_move_to(cr, right - 4 - tw, it.y + (it.h - th) / 2.0);
                pango_cairo_show_layout(cr, layout);
                verbW = tw + 20;
            }
            const double textW = it.w - (tx - it.x) - 14 - verbW;
            const bool showType = r.kind != ResApp && r.kind != ResEmoji;
            int typeH = 0, nameH = 0;
            if (showType) {
                font(kLaunSmallFont);
                pango_layout_set_width(layout, static_cast<int>(textW * PANGO_SCALE));
                pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
                pango_layout_set_text(layout, r.type.c_str(), -1);
                pango_layout_get_pixel_size(layout, &tw, &typeH);
            }
            font(kLaunNameFont);
            pango_layout_set_width(layout, static_cast<int>(textW * PANGO_SCALE));
            pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
            pango_layout_set_text(layout, r.name.c_str(), -1);
            pango_layout_get_pixel_size(layout, &tw, &nameH);
            const double top = it.y + (it.h - (typeH + nameH)) / 2.0;
            if (showType) {
                font(kLaunSmallFont);
                pango_layout_set_text(layout, r.type.c_str(), -1);
                setSource(cr, sub);
                cairo_move_to(cr, tx, top);
                pango_cairo_show_layout(cr, layout);
            }
            font(kLaunNameFont);
            pango_layout_set_text(layout, r.name.c_str(), -1);
            setSource(cr, ink);
            cairo_move_to(cr, tx, top + typeH);
            pango_cairo_show_layout(cr, layout);
            pango_layout_set_width(layout, -1);
            pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
        }
        drawLauncherPreview(app, cr, layout, g);
        drawClipQr(app, cr, layout, g);
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, slide);
        cairo_restore(cr);
    }

    g_object_unref(layout);
    cairo_destroy(cr);
}

void launcherFrameDone(void* data, wl_callback* callback, uint32_t) {
    wl_callback_destroy(callback);
    static_cast<Launcher*>(data)->frameCallback = nullptr;
}
const wl_callback_listener kLauncherFrameListener = {launcherFrameDone};

void presentLauncher(App& app) {
    Launcher& L = app.launcher;
    if (!L.configured || !L.redrawPending || L.frameCallback) return;
    const int W = kLaunW, H = kLaunH;
    const double scale = L.scale.factor();
    hidpi::Frame temporary;
    const bool reuse = app.cfg.renderOptimizations;
    auto* slot = reuse ? hidpi::acquire(L.frames, app.shm, W, H, scale, "rei-launcher") : nullptr;
    if (reuse ? !slot : !hidpi::begin(temporary, W, H, scale, "rei-launcher")) return;
    auto& frame = slot ? slot->frame : temporary;
    {
        const LaunLayout want = launcherLayoutTarget(app);
        const auto now = std::chrono::steady_clock::now();
        if (!L.animInit) { L.animInit = true; L.hFrom = L.hTo = want.ph; L.wFrom = L.wTo = want.pw; }
        else {
            const LaunLayout cur = launcherLayout(app);
            if (want.ph != L.hTo) { L.hFrom = cur.ph; L.hTo = want.ph; L.hStart = now; }
            if (want.pw != L.wTo) { L.wFrom = cur.pw; L.wTo = want.pw; L.wStart = now; }
        }
        L.sliding = std::chrono::duration<double, std::milli>(now - L.hStart).count() < kLaunHMs || std::chrono::duration<double, std::milli>(now - L.wStart).count() < kLaunWMs;
    }
    const LaunLayout g = launcherLayout(app);
    const double rev = std::max(0.0, L.anim.reveal), ox = W / 2.0, oy = kLaunPadTop + 24.0;
    if (rev == 1) {
        paintLauncher(app, frame.surface, g);
        if (L.animatedContent) {
            cairo_surface_destroy(L.animatedContent);
            L.animatedContent = nullptr;
        }
    } else {
        if (!L.animatedContent || L.animatedScale != scale) {
            if (L.animatedContent) cairo_surface_destroy(L.animatedContent);
            L.animatedContent = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, frame.pw, frame.ph);
            L.animatedScale = scale;
            cairo_surface_set_device_scale(L.animatedContent, scale, scale);
            L.contentDirty = true;
        }
        if (!reuse || L.contentDirty || L.sliding) paintLauncher(app, L.animatedContent, g);
        cairo_t* cr = mkcr(frame.surface);
        launcherClearFrame(cr);
        if (rev > 0.001) {
            cairo_set_source_surface(cr, L.animatedContent, 0, 0);
            popPaintSource(cr, rev, ox, oy, L.anim.phase == kPopOut ? 1.0 : std::min(1.0, rev * 8));
        }
        cairo_destroy(cr);
    }
    L.contentDirty = L.redrawPending = false;
    const std::string sig = "laun:" + std::to_string(static_cast<int>(g.px)) + ":" + std::to_string(static_cast<int>(g.pw)) + "x" + std::to_string(static_cast<int>(g.ph));
    updateBlurRegionPop(app, L.surface, L.blur, sig, rev, ox, oy, W, H, [&](cairo_t* m) {
        cairo_translate(m, 0, kLaunPadTop);
        roundedRect(m, g.px, 0, g.pw, g.ph, kLaunRadius);
        cairo_fill(m);
    });
    cairo_surface_flush(frame.surface);
    wl_buffer* buffer = slot ? slot->output : hidpi::buffer(temporary, app.shm);
    if (!buffer) return;
    if (slot) slot->busy = true;
    else wl_buffer_add_listener(buffer, &kBufferListener, nullptr);
    L.frameCallback = wl_surface_frame(L.surface);
    if (L.frameCallback) wl_callback_add_listener(L.frameCallback, &kLauncherFrameListener, &L);
    hidpi::present(L.surface, buffer, frame, L.scale);
}

void drawLauncher(App& app) {
    Launcher& L = app.launcher;
    if (!L.open() || !L.configured) return;
    L.contentDirty = L.redrawPending = true;
    presentLauncher(app);
}

void closeLauncher(App& app) {
    Launcher& L = app.launcher;
    if (!L.open()) return;
    if (L.mathPid > 0) kill(L.mathPid, SIGKILL);
    if (L.mathFd >= 0) close(L.mathFd);
    if (L.filePid > 0) kill(L.filePid, SIGKILL);
    if (L.fileFd >= 0) close(L.fileFd);
    if (L.frameCallback) wl_callback_destroy(L.frameCallback);
    for (auto& slot : L.frames) slot.clear();
    if (L.animatedContent) cairo_surface_destroy(L.animatedContent);
    if (L.layer) zwlr_layer_surface_v1_destroy(L.layer);
    releaseBlurSurface(L.blur);
    hidpi::detach(L.scale);
    wl_surface_destroy(L.surface);
    for (auto& [name, surf] : L.icons)
        if (surf) cairo_surface_destroy(surf);
    if (L.shadow) cairo_surface_destroy(L.shadow);
    if (L.prevImg) cairo_surface_destroy(L.prevImg);
    L = Launcher{};
    app.onLauncher = false;
    app.repeatKey = 0;
    updateCursor(app);
    malloc_trim(0);
}

void onLauncherConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t, uint32_t) {
    auto* app = static_cast<App*>(d);
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    if (!app->launcher.configured) app->launcher.anim.animStart = std::chrono::steady_clock::now();
    app->launcher.configured = true;
    drawLauncher(*app);
}
void onLauncherClosed(void* d, zwlr_layer_surface_v1*) { closeLauncher(*static_cast<App*>(d)); }
const zwlr_layer_surface_v1_listener kLauncherListener = {onLauncherConfigure, onLauncherClosed};

void openLauncher(App& app) {
    Launcher& L = app.launcher;
    if (L.open()) return;
    closeSelector(app);
    closeNotifPanel(app);
    closeMediaPanel(app); closeClockPanel(app);
    ensureApps(app);
    L = Launcher{};
    L.anim.overshoot = 1.05;
    L.anim.inSeconds = 0.26;
    L.anim.outSeconds = 0.13;
    popStart(L.anim);
    L.surface = wl_compositor_create_surface(app.compositor);
    attachScale(app, L.scale, L.surface, [&app] { drawLauncher(app); });
    L.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, L.surface, nullptr, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "rei-launcher");
    zwlr_layer_surface_v1_set_anchor(L.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP);
    zwlr_layer_surface_v1_set_margin(L.layer, static_cast<int>(launcherTopMargin(app)), 0, 0, 0);
    zwlr_layer_surface_v1_set_size(L.layer, kLaunW, kLaunH);
    zwlr_layer_surface_v1_set_exclusive_zone(L.layer, -1);
    // (MangoWC's own overview does not hold the keyboard, so the launcher takes it when the compositor gives it any)
    zwlr_layer_surface_v1_set_keyboard_interactivity(L.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
    zwlr_layer_surface_v1_add_listener(L.layer, &kLauncherListener, &app);
    wl_surface_commit(L.surface);
}

void retractLauncher(App& app) {
    Launcher& L = app.launcher;
    if (!L.open() || popIsOut(L.anim)) return;
    if (!L.configured) { closeLauncher(app); return; }
    popRetract(L.anim, std::chrono::steady_clock::now());
    L.hover = -1;
    L.btnHover = -1;
    drawLauncher(app);
}
// Opens the launcher; with "Include the launcher" on, the overview opens with it (it opens the launcher itself).
void openLauncherOrOverview(App& app) {
    if (app.cfg.overviewLauncher && !app.launcher.open()) { openOverview(app); if (app.launcher.open()) return; }
    openLauncher(app);
}
void toggleLauncher(App& app) {
    Launcher& L = app.launcher;
    if (!L.open()) { openLauncherOrOverview(app); return; }
    if (popIsOut(L.anim)) {
        popReverse(L.anim, std::chrono::steady_clock::now());
        drawLauncher(app);
    } else retractLauncher(app);
}
bool launcherWaitsForRates(const Launcher& L) {
    for (const LauncherResult& r : L.results) if (r.kind == ResConv && r.payload.empty()) return true;
    return false;
}
bool gridAnimating(const Launcher& L) {
    if (!L.gridMode || !g_animEnabled) return false;
    if (L.gridClosing) return L.gridT < kGridCloseSeconds;
    const double settle = kGridOpenSeconds + kGridIconDelay * (kGridCols + kGridRows) + kGridIconSeconds;
    return L.gridT < settle;
}
void tickLauncher(App& app, std::chrono::steady_clock::time_point now) {
    Launcher& L = app.launcher;
    if (!L.open() || !L.configured) return;
    if (launcherWaitsForRates(L) && now >= L.convPoll) {  // the exchange rates are being fetched: show the answer as soon as they arrive
        L.convPoll = now + std::chrono::milliseconds(500);
        updateLauncherResults(app);
        drawLauncher(app);
    }
    if (L.gridMode) {
        const double speed = g_animEnabled ? g_animSpeed / 100.0 : 1e6;
        const double elapsed = std::chrono::duration<double>(now - L.gridStart).count() * speed;
        if (L.gridClosing) {
            const bool was = L.gridT < kGridCloseSeconds;
            L.gridT = elapsed;
            if (!g_animEnabled || L.gridT >= kGridCloseSeconds) {
                launcherLeaveGrid(app);
                updateLauncherResults(app);
                drawLauncher(app);
            } else if (was) {
                L.contentDirty = L.redrawPending = true;
            }
        } else {
            const double settle = kGridOpenSeconds + kGridIconDelay * (kGridCols + kGridRows) + kGridIconSeconds;
            const bool was = L.gridT < settle;
            L.gridT = elapsed;
            if (was) L.contentDirty = L.redrawPending = true;
        }
    }
    bool moving = false, prevMoving = false;
    if (popTick(L.anim, now, moving)) { closeLauncher(app); return; }
    if (popTick(L.prev, now, prevMoving)) { L.prev.phase = kPopOpen; L.prev.reveal = 0; prevMoving = true; }  // (the preview faded out: idle)
    if (L.prevBand.step() || prevMoving || L.sliding) L.contentDirty = L.redrawPending = true;
    if (moving) L.redrawPending = true;
    presentLauncher(app);
}
std::chrono::steady_clock::time_point launcherWake(const App& app) {
    const Launcher& L = app.launcher;
    if (!L.open() || !L.configured) return std::chrono::steady_clock::time_point::max();
    const auto now = std::chrono::steady_clock::now();
    if (L.redrawPending && !L.frameCallback) return now;
    auto wake = std::min(popWake(L.anim.phase, L.anim.settleAt, now, frameStepMs(app)), popWake(L.prev.phase, L.prev.settleAt, now, frameStepMs(app)));
    if (L.sliding || gridAnimating(L) || (L.previewOpen && L.prevBand.busy())) wake = std::min(wake, now + std::chrono::milliseconds(frameStepMs(app)));
    if (launcherWaitsForRates(L)) wake = std::min(wake, L.convPoll);
    return wake;
}

void launcherEnterGrid(App& app) {
    Launcher& L = app.launcher;
    if (L.gridMode && !L.gridClosing) return;
    if (L.previewOpen) launcherPreviewClose(app);
    L.gridMode = true;
    L.gridClosing = false;
    L.gridStart = std::chrono::steady_clock::now();
    L.gridT = 0;
    updateLauncherResults(app);
    drawLauncher(app);
}

void launcherToggleGrid(App& app) {
    Launcher& L = app.launcher;
    if (!L.gridMode || L.gridClosing) { launcherEnterGrid(app); return; }
    L.gridClosing = true;
    L.gridStart = std::chrono::steady_clock::now();
    L.gridT = 0;
    L.gridHover = -1;
    drawLauncher(app);
}

void launcherTextChanged(App& app) {
    if (app.launcher.previewOpen) launcherPreviewClose(app);
    app.launcher.anchor = app.launcher.cursor;
    updateLauncherResults(app);
    drawLauncher(app);
}

// UTF-8 aware caret steps.
size_t prevChar(const std::string& s, size_t pos) {
    if (pos == 0) return 0;
    pos--;
    while (pos > 0 && (static_cast<unsigned char>(s[pos]) & 0xC0) == 0x80) pos--;
    return pos;
}
void launcherMoveSelection(App& app, int delta) {
    Launcher& L = app.launcher;
    if (L.results.empty()) return;
    const LaunLayout g = launcherLayout(app);
    L.selected = std::clamp(L.selected + delta, 0, static_cast<int>(L.results.size()) - 1);
    if (L.selected < g.nMain) {
        if (L.selected < L.scroll) L.scroll = L.selected;
        else if (L.selected >= L.scroll + g.mainVisible) L.scroll = L.selected - g.mainVisible + 1;
    }
    drawLauncher(app);
}

// One key press (or repeat). Returns true when it did something. Text comes from xkbcommon, so any layout works.
bool launcherKey(App& app, uint32_t key) {
    Launcher& L = app.launcher;
    if (!app.xkbState || popIsOut(L.anim)) return false;
    const xkb_keycode_t code = key + 8;  // evdev -> xkb
    const xkb_keysym_t sym = xkb_state_key_get_one_sym(app.xkbState, code);
    const bool ctrl = xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
    const bool shift = xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
    if (L.qrOpen) {  // a key puts the code away; Escape only does that, the next one closes the launcher
        L.qrOpen = false;
        drawLauncher(app);
        if (sym == XKB_KEY_Escape) return true;
    }
    if (sym == XKB_KEY_Tab || sym == XKB_KEY_ISO_Left_Tab) {
        launcherToggleGrid(app);
        return true;
    }
    if (L.gridMode) {
        if (L.gridClosing) return false;
        const int total = static_cast<int>(L.gridShown.size());
        auto moveGrid = [&](int delta) {
            if (total == 0) return;
            const auto at = std::find(L.gridShown.begin(), L.gridShown.end(), L.gridHover);
            const int from = at == L.gridShown.end() ? (delta > 0 ? -delta : 0) : static_cast<int>(at - L.gridShown.begin());
            const int pos = std::clamp(from + delta, 0, total - 1);
            L.gridHover = L.gridShown[pos];
            const int row = pos / kGridCols;
            if (row < L.gridScroll) L.gridScroll = row;
            else if (row >= L.gridScroll + kGridRows) L.gridScroll = row - kGridRows + 1;
            drawLauncher(app);
        };
        switch (sym) {
            case XKB_KEY_Escape:
                retractLauncher(app);
                return true;
            case XKB_KEY_Return:
            case XKB_KEY_KP_Enter: {
                int pick = -1;
                if (L.gridHover >= 0 && std::find(L.gridShown.begin(), L.gridShown.end(), L.gridHover) != L.gridShown.end()) pick = L.gridHover;
                else if (total > 0) pick = L.gridShown[0];
                if (pick >= 0) gridLaunch(app, pick);
                return true;
            }
            case XKB_KEY_Left: moveGrid(-1); return true;
            case XKB_KEY_Right: moveGrid(1); return true;
            case XKB_KEY_Up: moveGrid(-kGridCols); return true;
            case XKB_KEY_Down: moveGrid(kGridCols); return true;
            default: break;
        }
    }
    auto clipDeleteSelected = [&]() {
        if (!launcherPreviewable(L)) return false;
        const std::string line = L.results[L.selected].payload;
        runDetached({"sh", "-c", "printf '%s\\n' \"$1\" | cliphist delete", "sh", line.c_str()});
        L.clipLines.erase(std::remove(L.clipLines.begin(), L.clipLines.end(), line), L.clipLines.end());
        auto pins = loadClipPins();
        pins.erase(std::remove_if(pins.begin(), pins.end(), [&](const auto& pin2) { return pin2.first == clipId(line); }), pins.end());
        saveClipPins(pins);
        L.previewOpen = false;
        updateLauncherResults(app, true);
        drawLauncher(app);
        return true;
    };
    auto clipWipeAll = [&]() {
        if (L.text.empty() || L.text[0] != kPfxClipboard) return false;
        runDetached({"sh", "-c", "cliphist wipe"});
        L.clipLines.clear();
        saveClipPins({});
        L.previewOpen = false;
        updateLauncherResults(app, true);
        drawLauncher(app);
        return true;
    };
    if (ctrl && shift && sym == XKB_KEY_Delete) { if (clipWipeAll()) return true; }
    if (sym == XKB_KEY_Delete && launcherPreviewable(L)) { if (clipDeleteSelected()) return true; }
    if (L.previewOpen) {  // the preview: Space closes it, the arrows move it to the next entry, Enter copies; any other key closes it and acts as usual
        if (sym == XKB_KEY_space) { launcherPreviewClose(app); return true; }
        if (!L.prevImage && (sym == XKB_KEY_Page_Down || sym == XKB_KEY_Page_Up)) {  // (the long text scrolls)
            elasticWheel(L.prevBand, L.prevScroll, L.prevMax, sym == XKB_KEY_Page_Down ? 220 : -220);
            drawLauncher(app);
            return true;
        }
        if (sym == XKB_KEY_Down || sym == XKB_KEY_Up || sym == XKB_KEY_Page_Down || sym == XKB_KEY_Page_Up) {
            const int step = sym == XKB_KEY_Down ? 1 : sym == XKB_KEY_Up ? -1 : sym == XKB_KEY_Page_Down ? 5 : -5;
            const int before = L.selected;
            L.selected = std::clamp(L.selected + step, 0, static_cast<int>(L.results.size()) - 1);
            if (L.selected != before) {
                launcherPreviewLoad(L);
            }
            drawLauncher(app);
            return true;
        }
        if (sym != XKB_KEY_Return && sym != XKB_KEY_KP_Enter && !(ctrl && (sym == XKB_KEY_c || sym == XKB_KEY_a))) launcherPreviewClose(app);
        else if (sym != XKB_KEY_Return && sym != XKB_KEY_KP_Enter) { drawLauncher(app); }
    } else if (sym == XKB_KEY_space && !L.text.empty() && L.text[0] == kPfxClipboard && launcherPreviewable(L) &&
               (ctrl || (trimmed(cleanPrefix(L.text, kPfxClipboard)).empty() && L.cursor == L.text.size()))) {
        launcherPreviewOpen(app);  // (with something typed, Space is a space: Ctrl+Space previews)
        return true;
    }
    {
        textsel::Key k = textsel::Key::None;
        const xkb_keysym_t low = xkb_keysym_to_lower(sym);
        if (sym == XKB_KEY_Left) k = textsel::Key::Left;
        else if (sym == XKB_KEY_Right) k = textsel::Key::Right;
        else if (sym == XKB_KEY_Home) k = textsel::Key::Home;
        else if (sym == XKB_KEY_End) k = textsel::Key::End;
        else if (sym == XKB_KEY_BackSpace) k = textsel::Key::Backspace;
        else if (sym == XKB_KEY_Delete) k = textsel::Key::Delete;
        else if (ctrl && low == XKB_KEY_a) k = textsel::Key::SelectAll;
        else if (ctrl && low == XKB_KEY_c) k = textsel::Key::Copy;
        else if (ctrl && low == XKB_KEY_x) k = textsel::Key::Cut;
        else if (ctrl && low == XKB_KEY_v) k = textsel::Key::Paste;
        if (k != textsel::Key::None) {
            textsel::Field f(L.text, L.cursor, L.anchor);
            textsel::Result r = textsel::handleKey(f, k, ctrl, shift);
            if (r.wantCopy) clipboard::copy(r.copyText);
            if (r.wantPaste) {
                std::string clip;
                if (clipboard::paste(clip)) {
                    if (clip.size() > 4096) {  // cut at 4096 bytes, but not in the middle of a UTF-8 character
                        clip.resize(4096);
                        while (!clip.empty() && textsel::isContinuation(clip.back())) clip.pop_back();
                        if (!clip.empty() && (static_cast<unsigned char>(clip.back()) & 0xC0) == 0xC0) clip.pop_back();
                    }
                    r.changed = f.insert(clip);
                }
            }
            if (r.changed) launcherTextChanged(app);
            else drawLauncher(app);
            return true;
        }
    }
    switch (sym) {
        case XKB_KEY_Return:
        case XKB_KEY_KP_Enter: launcherActivate(app, L.selected); return true;
        case XKB_KEY_Down: launcherMoveSelection(app, 1); return true;
        case XKB_KEY_Up: launcherMoveSelection(app, -1); return true;
        case XKB_KEY_Page_Down: launcherMoveSelection(app, 5); return true;
        case XKB_KEY_Page_Up: launcherMoveSelection(app, -5); return true;
        default: break;
    }
    if (ctrl && (sym == XKB_KEY_p || sym == XKB_KEY_P)) {
        if (L.selected >= 0 && L.selected < static_cast<int>(L.results.size()) && L.results[L.selected].kind == ResClip) {
            clipTogglePin(L.results[L.selected].payload);
            updateLauncherResults(app, true);
            drawLauncher(app);
        }
        return true;
    }
    if (ctrl) return false;
    char buf[16];
    const int n = xkb_state_key_get_utf8(app.xkbState, code, buf, sizeof buf);
    if (n <= 0 || static_cast<unsigned char>(buf[0]) < 0x20 || buf[0] == 0x7f) return false;
    textsel::Field typed(L.text, L.cursor, L.anchor);
    typed.insert(std::string(buf, static_cast<size_t>(n)));
    launcherTextChanged(app);
    return true;
}

bool launcherRepeatable(uint32_t key) {
    constexpr uint32_t kTab = 15;
    return key != 28 && key != 96 && key != kTab && key != 1;
}

int launcherButtonAt(const App& app, double x, double y) {
    if (!app.launcher.gridMode && !app.launcher.text.empty()) return -1;
    const LaunLayout g = launcherLayout(app);
    for (int i = 0; i < kLaunButtonCount; i++)
        if (launcherButtonRect(g.px, g.pw, i).contains(x, y)) return i;
    return -1;
}

void launcherMotion(App& app) {
    Launcher& L = app.launcher;
    if (popIsOut(L.anim)) return;
    if (L.selDrag) {
        textsel::Field f(L.text, L.cursor, L.anchor);
        const double left = L.fieldX, right = L.fieldX + L.fieldW;
        const double x = std::clamp(app.pointerX, left, right);
        size_t at = launcherIndexAtX(L.text, x - (L.fieldX - L.scrollX));
        if (app.pointerX < left - 4) at = std::min(at, textsel::prevChar(L.text, f.caret));
        else if (app.pointerX > right + 4) at = std::max(at, textsel::nextChar(L.text, f.caret));
        textsel::drag(f, at, L.dragInfo);
        drawLauncher(app);
        return;
    }
    if (L.previewOpen) {
        int hot = -1;
        for (int i = 0; i < 2; i++)
            if (Rect{L.prevBtn[i][0], L.prevBtn[i][1], L.prevBtn[i][2], L.prevBtn[i][3]}.contains(app.pointerX, launcherPy(app))) hot = i;
        if (hot != L.prevHover) { L.prevHover = hot; drawLauncher(app); }
        return;
    }
    const LaunLayout g = launcherLayout(app);
    const int btn = launcherButtonAt(app, app.pointerX, launcherPy(app));
    if (btn != L.btnHover) { L.btnHover = btn; drawLauncher(app); updateCursor(app); }
    if (L.gridMode) {
        const int hover = btn >= 0 ? -1 : gridCellAt(app);
        if (hover == L.gridHover) return;
        L.gridHover = hover;
        drawLauncher(app);
        updateCursor(app);
        return;
    }
    int hover = -1;
    for (int row = 0; row < g.totalRows; row++) {
        const int idx = launcherRowIndex(g, L, row);
        if (idx >= static_cast<int>(L.results.size())) break;
        if (launcherItemRect(g, row).contains(app.pointerX, launcherPy(app))) hover = idx;
    }
    if (hover == L.hover) return;
    L.hover = hover;
    drawLauncher(app);
    updateCursor(app);
}

void launcherClick(App& app) {
    Launcher& L = app.launcher;
    const LaunLayout g = launcherLayout(app);
    if (popIsOut(L.anim)) return;
    if (!Rect{g.px, 0, g.pw, g.ph}.contains(app.pointerX, launcherPy(app))) { retractLauncher(app); return; }
    if (L.qrOpen) {  // any click in the pill puts the code away; the launcher stays
        L.qrOpen = false;
        drawLauncher(app);
        return;
    }
    if (L.previewOpen) {
        for (int i = 0; i < 2; i++)
            if (Rect{L.prevBtn[i][0], L.prevBtn[i][1], L.prevBtn[i][2], L.prevBtn[i][3]}.contains(app.pointerX, launcherPy(app))) {
                if (i == 0) launcherPreviewClose(app);
                else launcherActivate(app, L.selected);
                return;
            }
        return;
    }
    if (const int btn = launcherButtonAt(app, app.pointerX, launcherPy(app)); btn >= 0) {
        (void)btn;
        launcherToggleGrid(app);
        return;
    }
    if ((L.gridMode || !L.text.empty()) && launcherPy(app) >= 0 && launcherPy(app) <= kLaunBarH && app.pointerX >= L.fieldX && app.pointerX <= L.fieldX + L.fieldW + 8) {
        textsel::Field f(L.text, L.cursor, L.anchor);
        const bool shift = app.xkbState && xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
        const int n = L.clicks.press(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(), app.pointerX, app.pointerY);
        textsel::applyClick(f, launcherIndexAtX(L.text, app.pointerX - (L.fieldX - L.scrollX)), n, shift);
        L.dragInfo = textsel::beginDrag(f, n);
        L.selDrag = true;
        drawLauncher(app);
        return;
    }
    if (L.gridMode) {
        if (L.gridClosing) return;
        if (const int appIdx = gridCellAt(app); appIdx >= 0) gridLaunch(app, appIdx);
        return;
    }
    if (translateMode(L)) { if (launcherPy(app) > g.listTop) launcherActivate(app, 0); return; }
    if (L.hover < 0) return;
    const LauncherResult& r = L.results[L.hover];
    if (r.kind == ResClip) {
        const int row = L.hover < g.nMain ? L.hover - L.scroll : g.mainVisible + (L.hover - g.nMain);
        const Rect it = launcherItemRect(g, row), right{it.x + it.w - 10, 0, 0, 0};
        const Rect del{right.x - 30, it.y + (it.h - 30) / 2.0, 30, 30}, pin{right.x - 64, it.y + (it.h - 30) / 2.0, 30, 30}, qrb{right.x - 98, it.y + (it.h - 30) / 2.0, 30, 30};
        const bool canQr = clipCharCount(L, r.payload) <= kClipQrMax;
        if (canQr && qrb.contains(app.pointerX, launcherPy(app))) {
            L.qrCode = qrEncode(r.image ? clipLabel(r.payload) : clipFullText(r.payload));
            L.qrOpen = true;
            drawLauncher(app);
            return;
        }
        if (pin.contains(app.pointerX, launcherPy(app))) {
            clipTogglePin(r.payload);
            updateLauncherResults(app, true);
            drawLauncher(app);
            return;
        }
        if (del.contains(app.pointerX, launcherPy(app))) {
            const std::string line = r.payload;
            runDetached({"sh", "-c", "printf '%s\\n' \"$1\" | cliphist delete", "sh", line.c_str()});
            L.clipLines.erase(std::remove(L.clipLines.begin(), L.clipLines.end(), line), L.clipLines.end());
            auto pins = loadClipPins();
            pins.erase(std::remove_if(pins.begin(), pins.end(), [&](const auto& pin2) { return pin2.first == clipId(line); }), pins.end());
            saveClipPins(pins);
            updateLauncherResults(app, true);
            drawLauncher(app);
            return;
        }
    }
    launcherActivate(app, L.hover);
}

void launcherScroll(App& app, int rows) {
    Launcher& L = app.launcher;
    if (L.previewOpen) {
        if (!L.prevImage) { elasticWheel(L.prevBand, L.prevScroll, L.prevMax, rows * 48.0); drawLauncher(app); }
        return;
    }
    if (L.gridMode) {
        if (L.gridClosing) return;
        const int maxScroll = std::max(0, gridTotalRows(L) - kGridRows);
        const int next = std::clamp(L.gridScroll + rows, 0, maxScroll);
        if (next == L.gridScroll) return;
        L.gridScroll = next;
        L.gridHover = gridCellAt(app);
        drawLauncher(app);
        return;
    }
    const LaunLayout g = launcherLayout(app);
    const int maxScroll = std::max(0, g.nMain - g.mainVisible);
    const int next = std::clamp(L.scroll + rows, 0, maxScroll);
    if (next == L.scroll) return;
    L.scroll = next;
    launcherMotion(app);
    drawLauncher(app);
}
