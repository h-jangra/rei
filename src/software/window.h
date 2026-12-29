// What Software does and its Wayland window: asking the package tools (in threads), the jobs, the keys, the mouse, the loop.
// Included once by software.cpp, inside its anonymous namespace (after ui.h).
#pragma once

void say(const std::string& msg) { g.toast = msg; g.toastAt = Clock::now(); g.dirty = true; }
void wake() { const char c = 1; if (g_wakeFd >= 0 && write(g_wakeFd, &c, 1) < 0) {} }
// What a thread has to tell is done by the loop (everything that is drawn belongs to it).
void post(std::function<void()> fn) {
    { std::lock_guard<std::mutex> lock(g.postMutex); g.posted.push_back(std::move(fn)); }
    wake();
}

bool haveTool(const std::string& name) {
    const char* path = std::getenv("PATH");
    std::istringstream in(path ? path : "/usr/bin");
    for (std::string dir; std::getline(in, dir, ':');) if (!dir.empty() && access((dir + "/" + name).c_str(), X_OK) == 0) return true;
    return false;
}

// Starts a program that goes on by itself (a terminal): twice forked, so it is nobody's child and leaves no zombie.
void spawn(const std::vector<std::string>& argv) {
    if (argv.empty()) return;
    const pid_t pid = fork();
    if (pid < 0) return;
    if (pid == 0) {
        if (fork() != 0) _exit(0);
        setsid();
        const int null = open("/dev/null", O_RDWR);
        if (null >= 0) { dup2(null, 0); dup2(null, 1); dup2(null, 2); if (null > 2) close(null); }
        std::vector<char*> args;
        for (const std::string& a : argv) args.push_back(const_cast<char*>(a.c_str()));
        args.push_back(nullptr);
        execvp(args[0], args.data());
        _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
}

// ---- the settings kept between runs ----------------------------------------------------------------------------------------------------
std::string settingsPath() { return dataDir() + "/software.txt"; }
void loadSettings() {
    std::ifstream f(settingsPath());
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("flatpak=", 0) == 0) g.useFlatpak = line != "flatpak=0";
        else if (line.rfind("xbps=", 0) == 0) g.useXbps = line != "xbps=0";
        else if (line.rfind("showFeatured=", 0) == 0) g.showFeatured = line != "showFeatured=0";
    }
}
void saveSettings() {
    std::error_code ec;
    fs::create_directories(dataDir(), ec);
    std::ofstream f(settingsPath(), std::ios::trunc);
    f << "flatpak=" << (g.useFlatpak ? 1 : 0) << "\nxbps=" << (g.useXbps ? 1 : 0)
      << "\nshowFeatured=" << (g.showFeatured ? 1 : 0) << '\n';
}

// ---- asking the tools ------------------------------------------------------------------------------------------------------------------
const char* kFlatpakColumns = "--columns=application,name,description,version,origin";

void loadFlatpak() {
    if (!g.haveFlatpak || !g.useFlatpak || g.loadingFlatpak) return;
    g.loadingFlatpak = true;
    g.loadedFlatpak = false;
    std::thread([] {
        bool ok = false;
        std::map<std::string, std::string> inst;
        for (const std::string& l : sw::lines(runCapture({"flatpak", "remotes", "--columns=name,options"}, 15000, ok))) {
            const auto f = sw::splitTabs(l);
            if (f.size() >= 2 && sw::validRemote(sw::trim(f[0]))) inst[sw::trim(f[0])] = f[1].find("user") != std::string::npos ? "user" : "system";
        }
        std::vector<Pkg> catalog = sw::parseFlatpakTable(runCapture({"flatpak", "remote-ls", "--app", "--cached", kFlatpakColumns}, 60000, ok), false);
        if (catalog.empty()) catalog = sw::parseFlatpakTable(runCapture({"flatpak", "remote-ls", "--app", kFlatpakColumns}, 90000, ok), false);
        std::vector<Pkg> installed = sw::parseFlatpakTable(runCapture({"flatpak", "list", "--app", "--columns=application,name,description,version,origin,installation"}, 30000, ok), true);
        // The size of what is installed, when this flatpak knows the column (so Size sorting has something to sort).
        std::map<std::string, std::string> sizes;
        for (const std::string& l : sw::lines(runCapture({"flatpak", "list", "--app", "--columns=application,size"}, 30000, ok))) {
            const auto f = sw::splitTabs(l);
            if (f.size() >= 2 && sw::validFlatpakId(sw::trim(f[0]))) sizes[sw::trim(f[0])] = sw::trim(f[1]);
        }
        for (Pkg& p : installed) if (const auto it = sizes.find(p.id); it != sizes.end()) p.installedSize = it->second;
        std::vector<Pkg> updates = sw::parseFlatpakTable(runCapture({"flatpak", "remote-ls", "--app", "--updates", kFlatpakColumns}, 90000, ok), true);
        std::map<std::string, std::string> have;
        for (const Pkg& p : installed) have[p.id] = p.version;
        for (Pkg& p : updates) { p.newVersion = p.version; p.version = have.count(p.id) ? have[p.id] : ""; p.update = true; }
        for (Pkg& p : catalog) if (p.inst.empty() && inst.count(p.origin)) p.inst = inst[p.origin];
        for (Pkg& p : installed) if (p.inst.empty() && inst.count(p.origin)) p.inst = inst[p.origin];
        for (Pkg& p : updates) if (p.inst.empty() && inst.count(p.origin)) p.inst = inst[p.origin];
        post([catalog = std::move(catalog), installed = std::move(installed), updates = std::move(updates), inst]() mutable {
            g.catalog = std::move(catalog);
            g.flatpakInstalled = std::move(installed);
            g.updFlatpak = std::move(updates);
            g.remoteInst = inst;
            g.loadingFlatpak = false;
            g.loadedFlatpak = true;
            rebuildIndex();
            g.dirty = true;
        });
    }).detach();
}

void loadXbps() {
    if (!g.haveXbps || !g.useXbps || g.loadingXbps) return;
    g.loadingXbps = true;
    g.loadedXbps = false;
    std::thread([] {
        bool ok = false;
        // xhog (xtools) lists every installed package and its size in one fast pass; xbps-query when it is not there.
        std::vector<Pkg> all = haveTool("xhog") ? sw::parseXhog(runCapture({"xhog"}, 30000, ok)) : std::vector<Pkg>();
        if (all.empty()) {
            all = sw::parseXbpsInstalled(runCapture({"env", "LC_ALL=C", "xbps-query", "-l"}, 30000, ok));
            // The size of what is installed (the package database in one call), so Size sorting has something to sort.
            const auto sizes = sw::parseXbpsInstalledSizes(runCapture({"env", "LC_ALL=C", "xbps-query", "-s", "", "-p", "installed_size"}, 30000, ok));
            for (Pkg& p : all) if (const auto it = sizes.find(p.id); it != sizes.end()) p.installedSize = it->second;
        }
        std::set<std::string> manual;
        for (const std::string& l : sw::lines(runCapture({"env", "LC_ALL=C", "xbps-query", "-m"}, 15000, ok))) {
            std::istringstream in(l);
            std::string pkgver, name, version;
            if ((in >> pkgver) && sw::xbpsNameVersion(pkgver, name, version)) manual.insert(name);
        }
        std::map<std::string, const Pkg*> byName;
        std::vector<Pkg> installed;
        for (const Pkg& p : all) { byName[p.id] = &p; if (manual.empty() || manual.count(p.id)) installed.push_back(p); }
        // The list shows before the updates are looked for: that check fetches the repository index and can be slow.
        post([installed = std::move(installed)]() mutable {
            g.xbpsInstalled = std::move(installed);
            g.loadedXbps = true;
            rebuildIndex();
            g.dirty = true;
        });
        // updates against a freshly fetched index (in memory only); fall back to the cached one when offline
        auto updates = sw::parseXbpsUpdates(runCapture({"xbps-install", "-Mun"}, 120000, ok));
        if (!ok && updates.empty()) updates = sw::parseXbpsUpdates(runCapture({"xbps-install", "-un"}, 120000, ok));
        for (Pkg& p : updates) {
            if (const auto it = byName.find(p.id); it != byName.end()) {
                if (p.version.empty()) p.version = it->second->version;
                p.summary = it->second->summary;
                if (p.origin.empty()) p.origin = it->second->origin;
            }
        }
        post([updates = std::move(updates)]() mutable {
            g.updXbps = std::move(updates);
            g.loadingXbps = false;
            rebuildIndex();
            g.dirty = true;
        });
    }).detach();
}

// ---- searching -------------------------------------------------------------------------------------------------------------------------
std::string regexEscape(const std::string& w) {
    std::string out;
    for (char c : w) { if (std::strchr(".^$*+?()[]{}|\\", c)) out += '\\'; out += c; }
    return out;
}
void loadDiscoverCatalog(Source source) {
    if (!sourceOn(source) || g.loadingXbpsCatalog) return;
    g.loadingXbpsCatalog = true;
    std::thread([] {
        std::set<std::string> ids;
        for (const Category& category : categories()) {
            const auto& names = categoryIds(category, Source::Xbps);
            ids.insert(names.begin(), names.end());
        }
        // one regex search over the local repository index; keep only exact names
        std::string pattern = "^(";
        for (const std::string& id : ids) {
            if (pattern.size() > 2) pattern += '|';
            pattern += regexEscape(id);
        }
        pattern += ")-";
        bool ok = false;
        std::vector<Pkg> packages = sw::parseXbpsSearch(runCapture({"env", "LC_ALL=C", "xbps-query", "-R", "--regex", "-s", pattern}, 20000, ok));
        std::erase_if(packages, [&](const Pkg& p) { return !ids.count(p.id); });
        post([ok, packages = std::move(packages)]() mutable {
            if (sourceOn(Source::Xbps) && (ok || !packages.empty())) g.xbpsCatalog = std::move(packages);
            g.loadingXbpsCatalog = false;
            g.dirty = true;
        });
    }).detach();
}

void loadAll() {
    loadFlatpak();
    loadXbps();
    loadDiscoverCatalog(Source::Xbps);
}

void startSearch() {
    g.queryPending = false;
    const std::string q = sw::trim(g.query);
    const uint64_t serial = ++g.searchSerial;
    g.searchXbps.clear();
    g.searchedQuery = q;
    if (q.size() < 2) { g.searchingXbps = false; g.dirty = true; return; }
    if (g.useXbps && g.haveXbps) {
        g.searchingXbps = true;
        std::thread([q, serial] {
            std::istringstream in(q);
            std::string word;
            in >> word;  // (xbps-search takes one pattern; the rest is matched in the GUI)
            bool ok = false;
            std::vector<Pkg> found = sw::parseXbpsSearch(runCapture({"env", "LC_ALL=C", "xbps-query", "-R", "-s", word}, 20000, ok));
            if (found.size() > 70) found.resize(70);
            post([found = std::move(found), serial]() mutable {
                if (serial != g.searchSerial) return;
                g.searchXbps = std::move(found);
                g.searchingXbps = false;
                g.dirty = true;
            });
        }).detach();
    } else g.searchingXbps = false;
    g.dirty = true;
}
void queryChanged() {
    g.slide.reset();
    g.queryPending = true;
    g.queryAt = Clock::now();
    g.band.reset();
    if (g.tab == Tab::Settings) g.tab = Tab::Discover;
    g.dirty = true;
}

// ---- one package -----------------------------------------------------------------------------------------------------------------------

void openDetail(const Pkg& p) {
    g.detail = p;
    g.detailInstalledVersion.clear();
    const uint64_t serial = ++g.detailSerial;
    g.detailOpen = true;
    g.detailLoading = false;
    if (p.src == Source::Xbps) {
        if (!sw::validPackageName(p.id)) return;
        g.detailLoading = true;
        std::thread([p, serial] {
            bool ok = false;
            auto local = sw::parseXbpsInfo(runCapture({"env", "LC_ALL=C", "xbps-query", "-S", p.id}, 12000, ok), true);
            auto remote = sw::parseXbpsInfo(runCapture({"env", "LC_ALL=C", "xbps-query", "-R", "-S", p.id}, 12000, ok), false);
            post([local = std::move(local), remote = std::move(remote), serial] {
                if (!g.detailOpen || serial != g.detailSerial) return;
                if (!remote.empty()) g.detail = remote.front();
                else if (!local.empty()) g.detail = local.front();
                g.detail.installed = !local.empty();
                if (!local.empty()) {
                    g.detailInstalledVersion = local.front().version;
                    g.detail.installedSize = local.front().installedSize;
                }
                g.detailLoading = false;
                g.dirty = true;
            });
        }).detach();
        g.dirty = true;
        return;
    }
}

// ---- jobs: install, remove and update one at a time --------------------------------------------------------------------------------------
std::string instFlag(const Pkg& p) {
    std::string inst = p.inst;
    if (inst.empty() && g.remoteInst.count(p.origin)) inst = g.remoteInst[p.origin];
    if (inst.empty() || inst == "system") return "--system";
    if (inst == "user") return "--user";
    return sw::validRemote(inst) ? "--installation=" + inst : "--system";
}
// The command of a job, or nothing when the names are not what a program should be given.
std::vector<std::string> jobArgv(const Job& j) {
    const Pkg& p = j.pkg;
    if (p.src == Source::Flatpak) {
        if (!sw::validFlatpakId(p.id)) return {};
        if (j.kind == "install") return sw::validRemote(p.origin) ? std::vector<std::string>{"flatpak", "install", instFlag(p), p.origin, p.id} : std::vector<std::string>();
        if (j.kind == "remove") return {"flatpak", "uninstall", instFlag(p), p.id};
        if (j.kind == "update") return {"flatpak", "update", instFlag(p), p.id};
        return {};
    }
    if (!sw::validPackageName(p.id)) return {};
    if (p.src == Source::Xbps) {
        if (j.kind == "install") return {"pkexec", "--disable-internal-agent", "/usr/bin/xbps-install", p.id};
        if (j.kind == "update") return {"pkexec", "--disable-internal-agent", "/usr/bin/xbps-install", "-u", p.id};
        if (j.kind == "remove") return {"pkexec", "--disable-internal-agent", "/usr/bin/xbps-remove", "-R", p.id};
        return {};
    }
    return {};
}

// Keep the package tools' normal confirmation prompts while logging output in the app.
// Authentication stays with Polkit. Input is limited to package confirmations and numeric choices.
bool runTransactionCommand(const std::vector<std::string>& command) {
    std::vector<std::string> env = {"env", "TERM=dumb", "LC_ALL=C", "PAGER=/usr/bin/cat",
        "GIT_PAGER=/usr/bin/cat"};
    env.insert(env.end(), command.begin(), command.end());
    std::vector<char*> argv;
    for (std::string& arg : env) argv.push_back(arg.data());
    argv.push_back(nullptr);
    int fd = -1;
    winsize size{30, 100, 0, 0};
    const pid_t child = forkpty(&fd, nullptr, nullptr, &size);
    if (child < 0) return false;
    if (child == 0) {
        execvp(argv.front(), argv.data());
        _exit(127);
    }
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    {
        std::lock_guard<std::mutex> lock(g.jobMutex);
        g.transactionFd = fd;
        g.transactionPid = child;  // forkpty made it a session (and process group) leader
    }
    std::string line;
    bool carriage = false;
    enum class Escape { None, Start, Csi, Osc, OscEnd } escape = Escape::None;
    char buf[4096];
    while (true) {
        const ssize_t len = read(fd, buf, sizeof buf);
        if (len < 0 && errno == EINTR) continue;
        if (len <= 0) break;
        std::vector<std::string> lines;
        for (ssize_t i = 0; i < len; ++i) {
            const unsigned char ch = buf[i];
            if (escape == Escape::Start) {
                escape = ch == '[' ? Escape::Csi : ch == ']' ? Escape::Osc : Escape::None;
                continue;
            }
            if (escape == Escape::Csi) { if (ch >= 0x40 && ch <= 0x7e) escape = Escape::None; continue; }
            if (escape == Escape::Osc) { if (ch == 7) escape = Escape::None; else if (ch == 27) escape = Escape::OscEnd; continue; }
            if (escape == Escape::OscEnd) { escape = ch == '\\' ? Escape::None : Escape::Osc; continue; }
            if (ch == 27) { escape = Escape::Start; continue; }
            if (ch == '\r') { carriage = true; continue; }
            if (ch == '\n') {
                if (!sw::trim(line).empty()) lines.push_back(std::move(line));
                line.clear();
                carriage = false;
                continue;
            }
            if (carriage) { line.clear(); carriage = false; }
            if (ch == '\t' || ch >= 32) {
                if (line.size() < 600) line += static_cast<char>(ch);
            }
        }
        post([lines = std::move(lines), partial = line]() mutable {
            for (auto& entry : lines) {
                g.jobText = entry;
                g.txn.feed(entry);
                g.transactionLog.push_back(std::move(entry));
                if (g.transactionLog.size() > 2000) g.transactionLog.pop_front();
            }
            if (g.transactionPartial != partial) g.transactionInput.clear();
            g.transactionPartial = std::move(partial);
            g.txn.live(g.transactionPartial);
            g.dirty = true;
        });
    }
    {
        std::lock_guard<std::mutex> lock(g.jobMutex);
        g.transactionFd = -1;
        g.transactionPid = -1;
        close(fd);
    }
    int status = 0;
    pid_t waited;
    do { waited = waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
    return waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

void startTransaction(std::string title, std::vector<std::vector<std::string>> commands, std::string key = {}) {
    if (g.jobRunning || commands.empty()) return;
    if (!key.empty()) g.busyKeys.insert(key);
    g.jobRunning = true;
    g.transactionOpen = true;
    g.transactionLogMode = 0;
    g.transactionScroll = 0;
    g.transactionLog.clear();
    g.transactionPartial.clear();
    g.transactionInput.clear();
    g.txn = {};
    g.txnStart = Clock::now();
    g.jobName = std::move(title);
    g.jobText.clear();
    g.dirty = true;
    std::thread([commands = std::move(commands), key = std::move(key)] {
        bool ok = true;
        for (const auto& command : commands) {
            if (!(ok = runTransactionCommand(command))) break;
        }
        post([ok, key] {
            if (!g.transactionPartial.empty()) g.transactionLog.push_back(g.transactionPartial);
            g.transactionPartial.clear();
            g.transactionInput.clear();
            g.busyKeys.erase(key);
            g.jobRunning = false;
            g.transactionOk = ok;
            g.txn.finish(ok);
            if (!ok) g.transactionLogMode = 1;
            g.dirty = true;
            if (ok && sourceOn(Source::Xbps)) spawn({assetsDir() + "/../scripts/updates.sh"});  // (the bar/control-center count follows the file: recount after a change)
            if (!g.popup && !g.closeWhenIdle) loadAll();  // (closing or a popup: no new background reads)
        });
    }).detach();
}

void sendTransactionReply(const std::string& reply) {
    const auto prompt = sw::packagePrompt(g.transactionPartial);
    if (!g.jobRunning || prompt == sw::Prompt::None) return;
    if (prompt == sw::Prompt::YesNo ? reply != "y" && reply != "n" && !reply.empty()
        : !sw::validPackageSelection(reply)) return;
    std::lock_guard<std::mutex> lock(g.jobMutex);
    if (g.transactionFd < 0) return;
    termios tty{};
    if (tcgetattr(g.transactionFd, &tty) != 0 || !(tty.c_lflag & ECHO)) return;
    const std::string input = reply + "\n";
    if (write(g.transactionFd, input.data(), input.size()) == static_cast<ssize_t>(input.size())) {
        g.transactionPartial.clear();
        g.transactionInput.clear();
    }
}

void enqueue(const std::string& kind, const Pkg& p) {
    auto command = jobArgv({kind, p});
    if (command.empty()) { say(("That package name is not valid")); return; }
    const char* verb = kind == "install" ? ("Installing") : kind == "remove" ? ("Removing") : ("Updating");
    startTransaction(std::string(verb) + " " + p.name, {std::move(command)}, pkgKey(p));
}

void updateAll() {
    std::vector<std::vector<std::string>> commands;
    if (sourceOn(Source::Xbps)) commands.push_back({"pkexec", "--disable-internal-agent", "/usr/bin/xbps-install", "-Su"});  // sync the repo index, then upgrade; -u alone never fetches the lists
    if (sourceOn(Source::Flatpak)) commands.push_back({"flatpak", "update"});
    startTransaction(("Update the system"), std::move(commands));
}

// ---- the keys --------------------------------------------------------------------------------------------------------------------------
bool modActive(const char* name) { return g.xkbState && xkb_state_mod_name_is_active(g.xkbState, name, XKB_STATE_MODS_EFFECTIVE) > 0; }

std::string keyText(uint32_t key, xkb_keysym_t sym, bool& consumed) {
    consumed = false;
    if (g.composeState && !modActive(XKB_MOD_NAME_CTRL) && !modActive(XKB_MOD_NAME_ALT)) {
        xkb_compose_state_feed(g.composeState, sym);
        switch (xkb_compose_state_get_status(g.composeState)) {
            case XKB_COMPOSE_COMPOSING: consumed = true; return "";
            case XKB_COMPOSE_CANCELLED: xkb_compose_state_reset(g.composeState); consumed = true; return "";
            case XKB_COMPOSE_COMPOSED: {
                char buf[64];
                const int n = xkb_compose_state_get_utf8(g.composeState, buf, sizeof buf);
                xkb_compose_state_reset(g.composeState);
                return n > 0 ? std::string(buf, static_cast<size_t>(n)) : "";
            }
            default: break;
        }
    }
    char buf[16];
    const int n = xkb_state_key_get_utf8(g.xkbState, key + 8, buf, sizeof buf);
    if (n <= 0 || static_cast<unsigned char>(buf[0]) < 0x20 || buf[0] == 0x7f) return "";
    return std::string(buf, static_cast<size_t>(n));
}
size_t prevChar(const std::string& s, size_t i) { if (i == 0) return 0; i--; while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) i--; return i; }
size_t nextChar(const std::string& s, size_t i) { if (i >= s.size()) return s.size(); i++; while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) i++; return i; }

void closeTopDialog() {
    if (g.transactionOpen) { if (!g.jobRunning) { if (g.popup) g.running = false; else g.transactionOpen = false; } }
    else if (g.detailOpen) g.detailOpen = false;
    g.dirty = true;
}
bool dialogsOpen() { return g.transactionOpen || g.detailOpen; }

// Closing during a job stops the package manager first (its process group), then leaves once it is gone.
void requestClose() {
    if (!g.jobRunning) { g.running = false; return; }
    g.closeWhenIdle = true;
    g.closeKillAt = Clock::now() + std::chrono::seconds(2);
    std::lock_guard<std::mutex> lock(g.jobMutex);
    if (g.transactionPid > 0) kill(-g.transactionPid, SIGTERM);
}

void scrollContentBy(double pixels) {
    g.slide.reset();
    g.band.max = g.contentMax;
    g.band.by(pixels);
}

bool handleKey(uint32_t key) {
    if (!g.xkbState) return false;
    const xkb_keysym_t sym = xkb_state_key_get_one_sym(g.xkbState, key + 8);
    const bool ctrl = modActive(XKB_MOD_NAME_CTRL), super = modActive(XKB_MOD_NAME_LOGO);
    g.dirty = true;
    if ((ctrl || super) && (sym == XKB_KEY_q || sym == XKB_KEY_Q)) { requestClose(); return false; }
    if (sym == XKB_KEY_Escape) {
        if (dialogsOpen()) closeTopDialog();
        else if (!g.query.empty()) { g.query.clear(); g.cursor = 0; queryChanged(); }
        return false;
    }
    if (g.transactionOpen) {
        if (!g.jobRunning && (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter)) { closeTopDialog(); return false; }
        const auto prompt = sw::packagePrompt(g.transactionPartial);
        if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) sendTransactionReply(g.transactionInput);
        else if (prompt == sw::Prompt::YesNo && (sym == XKB_KEY_y || sym == XKB_KEY_n)) {
            sendTransactionReply(sym == XKB_KEY_y ? "y" : "n");
        } else if (prompt == sw::Prompt::Selection) {
            if (sym == XKB_KEY_BackSpace && !g.transactionInput.empty()) g.transactionInput.pop_back();
            const uint32_t ch = xkb_keysym_to_utf32(sym);
            if (ch && ch < 128 && sw::selectionCharacters.find(static_cast<char>(ch)) != std::string_view::npos
                && g.transactionInput.size() < 80) g.transactionInput += static_cast<char>(ch);
        }
        return false;
    }
    if (dialogsOpen()) return false;
    if (ctrl) {
        if (sym == XKB_KEY_v || sym == XKB_KEY_V) {
            bool ok = false;
            std::string p = runCapture({"wl-paste", "--no-newline"}, 800, ok);
            p.erase(std::remove(p.begin(), p.end(), '\n'), p.end());
            if (ok && !p.empty() && p.size() < 200) { g.query.insert(g.cursor, p); g.cursor += p.size(); queryChanged(); }
        } else if (sym == XKB_KEY_w || sym == XKB_KEY_W) g.running = false;
        else if (sym == XKB_KEY_r || sym == XKB_KEY_R) { loadAll(); }
        return false;
    }
    g.cursor = std::min(g.cursor, g.query.size());
    switch (sym) {
        case XKB_KEY_BackSpace: if (g.cursor > 0) { const size_t p = prevChar(g.query, g.cursor); g.query.erase(p, g.cursor - p); g.cursor = p; queryChanged(); } return true;
        case XKB_KEY_Delete: if (g.cursor < g.query.size()) { g.query.erase(g.cursor, nextChar(g.query, g.cursor) - g.cursor); queryChanged(); } return true;
        case XKB_KEY_Left: g.cursor = prevChar(g.query, g.cursor); return true;
        case XKB_KEY_Right: g.cursor = nextChar(g.query, g.cursor); return true;
        case XKB_KEY_Home: g.cursor = 0; return false;
        case XKB_KEY_End: g.cursor = g.query.size(); return false;
        case XKB_KEY_Down: scrollContentBy(60); return true;
        case XKB_KEY_Up: scrollContentBy(-60); return true;
        case XKB_KEY_Page_Down: scrollContentBy(g.height - 200); return true;
        case XKB_KEY_Page_Up: scrollContentBy(-(g.height - 200)); return true;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_Tab: return false;
        case XKB_KEY_F5: loadAll(); return false;
        default: break;
    }
    bool consumed;
    const std::string t = keyText(key, sym, consumed);
    if (t.empty() || g.query.size() > 120) return consumed;
    g.query.insert(g.cursor, t);
    g.cursor += t.size();
    queryChanged();
    return true;
}

// ---- the mouse -------------------------------------------------------------------------------------------------------------------------
void setHoverImpl() {
    int id = None, arg = 0;
    if (g.inside) for (auto it = g.hits.rbegin(); it != g.hits.rend(); ++it) if (it->r.contains(g.px, g.py)) { id = it->id; arg = it->arg; break; }
    if (id != g.hoverId || arg != g.hoverArg) { g.hoverId = id; g.hoverArg = arg; g.dirty = true; }
}
void updateCursor() {
    if (!g.cursorMgr || !g.pointer || !g.inside) return;
    if (!g.cursorDev) g.cursorDev = wp_cursor_shape_manager_v1_get_pointer(g.cursorMgr, g.pointer);
    int shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
    if (g.hoverId == SearchBox) shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT;
    else if (g.hoverId != None && g.hoverId != Scrim && g.hoverId != Content) shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER;
    if (shape == g.cursorShape) return;
    g.cursorShape = shape;
    wp_cursor_shape_device_v1_set_shape(g.cursorDev, g.enterSerial, shape);
}
void setHover() { setHoverImpl(); updateCursor(); }

void onClick(uint32_t button) {
    if (button != 0x110) return;
    setHoverImpl();  // (what is under the pointer now, not what was there at the last motion: a click can come right after the window gets the pointer)
    const int id = g.hoverId, arg = g.hoverArg;
    if (g.transactionOpen) {
        if (id == TransactionDetails) g.transactionLogMode = g.transactionLogShown ? -1 : 1;
        else if (id == TransactionClose && !g.jobRunning) { if (g.popup) g.running = false; else g.transactionOpen = false; }
        else if (id == TransactionYes) sendTransactionReply("y");
        else if (id == TransactionNo) sendTransactionReply("n");
        else if (id == TransactionSend) sendTransactionReply(g.transactionInput);
        g.dirty = true;
        return;
    }
    // the dialogs
    if (id == DialogClose) { closeTopDialog(); return; }
    if (id == Scrim) { if (arg == 0) closeTopDialog(); return; }

    if (g.detailOpen) {
        const Pkg p = g.detail;
        if (id == BtnClose) g.running = false;
        else if (id == PackageWebsite && hasPackageWebsite(p)) {
            spawn({"xdg-open", p.url});
        } else if (id == DialogMain) {
            if (!isInstalled(p) || !updateOf(p).empty()) {
                const bool update = p.src == Source::Flatpak && !updateOf(p).empty();
                enqueue(update ? "update" : "install", p);
                g.detailOpen = false;
            }
        } else if (id == DialogSecond) { enqueue("remove", p); g.detailOpen = false; }
        else if (id == DialogThird) { if (sw::validFlatpakId(p.id)) spawn({"flatpak", "run", p.id}); g.detailOpen = false; }
        g.dirty = true;
        return;
    }
    switch (id) {
        case BtnClose: g.running = false; break;
        case BtnSettings: goToTab(g.tab == Tab::Settings ? Tab::Discover : Tab::Settings); break;
        case SearchClear: g.query.clear(); g.cursor = 0; queryChanged(); break;
        case SearchBox: break;
        case TabBtn: goToTab(static_cast<Tab>(arg)); break;
        case FilterBtn: g.slide.reset(); g.filter = arg; g.band.reset(); break;
        case SortBtn: g.sortMode = arg; g.band.reset(); break;
        case CatBtn: g.category = arg; g.band.reset(); break;
        case Card: {
            if (arg >= 0 && arg < static_cast<int>(g.shown.size())) {
                const Pkg& p = g.shown[static_cast<size_t>(arg)];
                const std::string key = pkgKey(p);
                if (g.expandedKey == key) { g.expandedKey.clear(); openDetail(p); }  // second click: open the full page
                else { g.expandedKey = key; fetchExpandedSize(p); }  // first click: fetch sizes, then reveal
            }
            break;
        }
        case CardMore: {
            if (arg >= 0 && arg < static_cast<int>(g.shown.size())) openDetail(g.shown[static_cast<size_t>(arg)]);
            break;
        }
        case CardAction: {
            if (arg >= 0 && arg < static_cast<int>(g.shown.size())) {
                const Pkg& p = g.shown[static_cast<size_t>(arg)];
                if (!isBusy(p)) {
                    const bool inst = isInstalled(p);
                    const std::string kind = !updateOf(p).empty() ? std::string("update") : (inst ? std::string("remove") : std::string("install"));
                    enqueue(kind, p);
                }
            }
            break;
        }
        case HeroCard: if (const Pkg* f = featured()) openDetail(*f); break;
        case UpdateAll: updateAll(); break;
        case Refresh: loadAll(); say(("Looking for updates…")); break;
        case SyncBtn: startTransaction(("Syncing package lists"), {{"pkexec", "--disable-internal-agent", "/usr/bin/xbps-install", "-S"}}); break;
        case ToggleBtn:
            if (arg == 3) {
                g.showFeatured = !g.showFeatured;
                saveSettings();
                break;
            }
            if (arg == 0 && g.haveFlatpak) { g.useFlatpak = !g.useFlatpak; if (g.useFlatpak) loadFlatpak(); else { g.catalog.clear(); g.flatpakInstalled.clear(); g.updFlatpak.clear(); } }
            else if (arg == 2 && g.haveXbps) { g.useXbps = !g.useXbps; if (g.useXbps) { loadXbps(); loadDiscoverCatalog(Source::Xbps); } else { g.xbpsInstalled.clear(); g.updXbps.clear(); } }
            rebuildIndex();
            saveSettings();
            if (!g.query.empty()) startSearch();
            break;
        default: break;
    }
    g.dirty = true;
}
void onWheel(double v) {
    if (g.transactionOpen) {
        if (g.transactionLogShown) {
            const int bound = std::max(0, static_cast<int>(g.transactionLog.size()) - g.txnLogRows);
            g.transactionScroll = std::clamp(g.transactionScroll + (v > 0 ? -3 : 3), 0, bound);
            g.dirty = true;
        }
        return;
    }
    if (dialogsOpen()) return;
    scrollContentBy(wheel::pixels(v, 60));
    g.dirty = true;
}

// ---- Wayland ---------------------------------------------------------------------------------------------------------------------------
void onFrameDone(void*, wl_callback* cb, uint32_t) { wl_callback_destroy(cb); g.frameCallback = nullptr; }
const wl_callback_listener kFrameListener = {onFrameDone};
void onBufferRelease(void* data, wl_buffer*) { static_cast<Buffer*>(data)->busy = false; }
const wl_buffer_listener kBufferListener = {onBufferRelease};

Buffer* acquireBuffer(int width, int height, double scale) {
    Buffer* spare = nullptr;
    for (auto& slot : g.buffers) {
        if (slot.busy) continue;
        if (slot.buffer && slot.frame.lw == width && slot.frame.lh == height && slot.frame.scale == scale) return &slot;
        if (!spare) spare = &slot;
    }
    if (!spare) return nullptr;
    spare->clear();
    auto& frame = spare->frame;
    if (!hidpi::begin(frame, width, height, scale, "rei-software")) return nullptr;
    wl_shm_pool* pool = wl_shm_create_pool(g.shm, frame.fd, static_cast<int32_t>(frame.size));
    if (pool) {
        spare->buffer = wl_shm_pool_create_buffer(pool, 0, frame.pw, frame.ph, frame.stride, WL_SHM_FORMAT_ARGB8888);
        wl_shm_pool_destroy(pool);
    }
    close(frame.fd);
    frame.fd = -1;
    if (!spare->buffer) { spare->clear(); return nullptr; }
    wl_buffer_add_listener(spare->buffer, &kBufferListener, spare);
    return spare;
}

void render() {
    if (!g.configured || !g.surface || g.frameCallback) return;
    Buffer* slot = acquireBuffer(g.width, g.height, g.scale.factor());
    if (!slot) return;
    g_scale = g.scale.factor();
    hidpi::Frame& f = slot->frame;
    cairo_t* cr = mkcr(f.surface);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    drawWindow(cr, g.width, g.height);
    cairo_destroy(cr);
    cairo_surface_flush(f.surface);
    g.frameCallback = wl_surface_frame(g.surface);
    if (g.frameCallback) wl_callback_add_listener(g.frameCallback, &kFrameListener, nullptr);
    slot->busy = true;
    hidpi::present(g.surface, slot->buffer, f, g.scale);
    g.dirty = false;
    setHover();
}

void onWmPing(void*, xdg_wm_base* wm, uint32_t serial) { xdg_wm_base_pong(wm, serial); }
const xdg_wm_base_listener kWmListener = {onWmPing};
void onXdgConfigure(void*, xdg_surface* s, uint32_t serial) { xdg_surface_ack_configure(s, serial); g.configured = true; g.dirty = true; }
const xdg_surface_listener kXdgSurfaceListener = {onXdgConfigure};
void onTopConfigure(void*, xdg_toplevel*, int32_t w, int32_t h, wl_array*) {
    if (w > 0 && h > 0) {
        const int width = g.popup ? w : std::max(kMinW, w), height = g.popup ? h : std::max(kMinH, h);
        if (width != g.width || height != g.height) g.slide.reset();
        g.width = width;
        g.height = height;
    }
    g.dirty = true;
}
void onTopClose(void*, xdg_toplevel*) { if (g.popup) requestClose(); else if (!g.jobRunning) g.running = false; }
const xdg_toplevel_listener kToplevelListener = {onTopConfigure, onTopClose, nullptr, nullptr};

void onPEnter(void*, wl_pointer*, uint32_t serial, wl_surface*, wl_fixed_t x, wl_fixed_t y) { g.enterSerial = serial; g.cursorShape = -1; g.inside = true; g.px = wl_fixed_to_double(x); g.py = wl_fixed_to_double(y); setHover(); }
void onPLeave(void*, wl_pointer*, uint32_t, wl_surface*) { g.inside = false; setHover(); }
void onPMotion(void*, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) { g.px = wl_fixed_to_double(x); g.py = wl_fixed_to_double(y); setHover(); }
void onPButton(void*, wl_pointer*, uint32_t, uint32_t, uint32_t button, uint32_t state) { if (state == WL_POINTER_BUTTON_STATE_PRESSED) onClick(button); }
void onPAxis(void*, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t value) { if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) onWheel(wl_fixed_to_double(value)); }
const wl_pointer_listener kPointerListener = {onPEnter, onPLeave, onPMotion, onPButton, onPAxis, [](void*, wl_pointer*) {}, [](void*, wl_pointer*, uint32_t) {},
                                              [](void*, wl_pointer*, uint32_t, uint32_t) {}, [](void*, wl_pointer*, uint32_t, int32_t) {}, nullptr, nullptr, nullptr};

Clock::time_point g_lastReload = Clock::now();
bool g_focusReload = false;
void onKKeymap(void*, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
    if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
        void* map = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (map != MAP_FAILED) {
            if (!g.xkbCtx) g.xkbCtx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
            xkb_keymap* km = xkb_keymap_new_from_string(g.xkbCtx, static_cast<const char*>(map), XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
            munmap(map, size);
            if (km) {
                if (g.xkbState) xkb_state_unref(g.xkbState);
                if (g.xkbMap) xkb_keymap_unref(g.xkbMap);
                g.xkbMap = km;
                g.xkbState = xkb_state_new(km);
            }
        }
    }
    close(fd);
}
void onKKey(void*, wl_keyboard*, uint32_t, uint32_t, uint32_t key, uint32_t state) {
    if (state == WL_KEYBOARD_KEY_STATE_RELEASED) { if (key == g.repeatKey) g.repeatKey = 0; return; }
    if (handleKey(key) && g.kbRate > 0) { g.repeatKey = key; g.repeatAt = Clock::now() + std::chrono::milliseconds(g.kbDelay); }
    else g.repeatKey = 0;
}
void onKMods(void*, wl_keyboard*, uint32_t, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t group) { if (g.xkbState) xkb_state_update_mask(g.xkbState, dep, lat, lock, 0, 0, group); }
void onKRepeat(void*, wl_keyboard*, int32_t rate, int32_t delay) { g.kbRate = rate; g.kbDelay = delay; }
// (coming back to the window, e.g. when the terminal of an install is closed: the lists are read again)
const wl_keyboard_listener kKeyboardListener = {onKKeymap, [](void*, wl_keyboard*, uint32_t, wl_surface*, wl_array*) { g_focusReload = true; }, [](void*, wl_keyboard*, uint32_t, wl_surface*) { g.repeatKey = 0; },
                                                onKKey, onKMods, onKRepeat};

void onSeatCaps(void*, wl_seat* seat, uint32_t caps) {
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !g.pointer) { g.pointer = wl_seat_get_pointer(seat); wl_pointer_add_listener(g.pointer, &kPointerListener, nullptr); }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !g.keyboard) { g.keyboard = wl_seat_get_keyboard(seat); wl_keyboard_add_listener(g.keyboard, &kKeyboardListener, nullptr); }
}
const wl_seat_listener kSeatListener = {onSeatCaps, [](void*, wl_seat*, const char*) {}};

void updateRefreshHz() {
    int best = 0;
    for (const auto& o : g.outputs) best = std::max(best, o->hz);
    g.refreshHz = best;
}
const wl_output_listener kOutputListener = {
    [](void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {},
    [](void* data, wl_output*, uint32_t flags, int32_t, int32_t, int32_t refresh) {
        if ((flags & WL_OUTPUT_MODE_CURRENT) && refresh > 0) {
            static_cast<App::OutputInfo*>(data)->hz = (refresh + 500) / 1000;
            updateRefreshHz();
        }
    },
    [](void*, wl_output*) {},
    [](void*, wl_output*, int32_t) {},
    [](void*, wl_output*, const char*) {},
    [](void*, wl_output*, const char*) {},
};
void onGlobal(void*, wl_registry* reg, uint32_t name, const char* iface, uint32_t version) {
    if (!std::strcmp(iface, wl_compositor_interface.name)) g.compositor = static_cast<wl_compositor*>(wl_registry_bind(reg, name, &wl_compositor_interface, std::min(version, 4u)));
    else if (!std::strcmp(iface, wl_shm_interface.name)) g.shm = static_cast<wl_shm*>(wl_registry_bind(reg, name, &wl_shm_interface, 1));
    else if (!std::strcmp(iface, wp_viewporter_interface.name) && !hidpi::disabled()) g.viewporter = static_cast<wp_viewporter*>(wl_registry_bind(reg, name, &wp_viewporter_interface, 1));
    else if (!std::strcmp(iface, wp_fractional_scale_manager_v1_interface.name) && !hidpi::disabled())
        g.fscaleMgr = static_cast<wp_fractional_scale_manager_v1*>(wl_registry_bind(reg, name, &wp_fractional_scale_manager_v1_interface, 1));
    else if (!std::strcmp(iface, wp_cursor_shape_manager_v1_interface.name)) g.cursorMgr = static_cast<wp_cursor_shape_manager_v1*>(wl_registry_bind(reg, name, &wp_cursor_shape_manager_v1_interface, 1));
    else if (!std::strcmp(iface, wl_seat_interface.name)) {
        g.seat = static_cast<wl_seat*>(wl_registry_bind(reg, name, &wl_seat_interface, std::min(version, 5u)));
        wl_seat_add_listener(g.seat, &kSeatListener, nullptr);
    } else if (!std::strcmp(iface, wl_output_interface.name)) {
        auto* out = static_cast<wl_output*>(wl_registry_bind(reg, name, &wl_output_interface, std::min(version, 4u)));
        auto info = std::make_unique<App::OutputInfo>(App::OutputInfo{out, name, 0});
        wl_output_add_listener(out, &kOutputListener, info.get());
        g.outputs.push_back(std::move(info));
    } else if (!std::strcmp(iface, xdg_wm_base_interface.name)) {
        g.wm = static_cast<xdg_wm_base*>(wl_registry_bind(reg, name, &xdg_wm_base_interface, 1));
        xdg_wm_base_add_listener(g.wm, &kWmListener, nullptr);
    }
}
void onGlobalRemove(void*, wl_registry*, uint32_t name) {
    for (auto it = g.outputs.begin(); it != g.outputs.end(); ++it) {
        if ((*it)->name == name) {
            if ((*it)->output) wl_output_destroy((*it)->output);
            g.outputs.erase(it);
            updateRefreshHz();
            return;
        }
    }
}
const wl_registry_listener kRegistryListener = {onGlobal, onGlobalRemove};

bool connectWayland() {
    g.display = wl_display_connect(nullptr);
    if (!g.display) { std::fprintf(stderr, "rei-software: no Wayland display\n"); return false; }
    g.registry = wl_display_get_registry(g.display);
    wl_registry_add_listener(g.registry, &kRegistryListener, nullptr);
    if (wl_display_roundtrip(g.display) < 0 || !g.compositor || !g.shm || !g.wm) { std::fprintf(stderr, "rei-software: missing Wayland globals\n"); return false; }
    wl_display_roundtrip(g.display);
    g.surface = wl_compositor_create_surface(g.compositor);
    hidpi::attach(g.scale, g.surface, g.viewporter, g.fscaleMgr, [] { g.slide.reset(); g.dirty = true; });
    g.xsurface = xdg_wm_base_get_xdg_surface(g.wm, g.surface);
    xdg_surface_add_listener(g.xsurface, &kXdgSurfaceListener, nullptr);
    g.toplevel = xdg_surface_get_toplevel(g.xsurface);
    xdg_toplevel_add_listener(g.toplevel, &kToplevelListener, nullptr);
    xdg_toplevel_set_title(g.toplevel, g.popup ? "System Update" : "Software");
    // Its own app id: the MangoWC rule for rei-* windows gives every one of them the store's size,
    // and this window is sized by the dialog (min == max makes it floating and centered).
    xdg_toplevel_set_app_id(g.toplevel, g.popup ? "system-update" : "rei-software");
    if (g.popup) {
        xdg_toplevel_set_min_size(g.toplevel, g.width, g.height);
        xdg_toplevel_set_max_size(g.toplevel, g.width, g.height);
    } else xdg_toplevel_set_min_size(g.toplevel, kMinW, kMinH);
    wl_surface_commit(g.surface);
    return true;
}

void tick() {
    const auto now = Clock::now();
    {  // what the threads have to tell
        std::vector<std::function<void()>> todo;
        { std::lock_guard<std::mutex> lock(g.postMutex); todo.swap(g.posted); }
        for (auto& fn : todo) fn();
    }
    if (g.queryPending && now - g.queryAt > std::chrono::milliseconds(280)) startSearch();
    if (g_focusReload && now - g_lastReload > std::chrono::seconds(25)) { g_focusReload = false; g_lastReload = now; if (!g.jobRunning) loadAll(); }
    g_focusReload = false;
    if (g.autoUpdatePending && !g.jobRunning) {
        g.autoUpdatePending = false;
        updateAll();
    }
    if (g.closeWhenIdle) {
        if (!g.jobRunning) g.running = false;
        else if (now >= g.closeKillAt) {  // it did not go on SIGTERM: take it down
            std::lock_guard<std::mutex> lock(g.jobMutex);
            if (g.transactionPid > 0) kill(-g.transactionPid, SIGKILL);
            g.closeKillAt = now + std::chrono::seconds(10);
        }
    }
    if (g.repeatKey && now >= g.repeatAt) {
        if (!handleKey(g.repeatKey)) g.repeatKey = 0;
        g.repeatAt = now + std::chrono::milliseconds(std::max(1, 1000 / std::max(1, g.kbRate)));
    }
    if (mtimeOf(colorsPath()) != g_colorsStamp) { loadColors(); g.dirty = true; }
    if (g.band.step()) g.dirty = true;
    if (!g.toast.empty() || g.jobRunning || g.loadingFlatpak || g.loadingXbps || g.searchingXbps || g.queryPending || g.detailLoading) g.dirty = true;
    {  // the caret blinks
        static bool lastOn = true;
        const bool on = std::chrono::duration_cast<std::chrono::milliseconds>(now - g.start).count() / 530 % 2 == 0;
        if (on != lastOn) { lastOn = on; g.dirty = true; }
    }
}

int pollTimeout() {
    if (g.slide.active) g.dirty = true;  // the change of page moves every frame
    int t = g.jobRunning || g.loadingFlatpak || g.loadingXbps || g.searchingXbps || g.detailLoading ? 40 : g.band.busy() || g.slide.active ? rei::anim::frameStepMs(g.refreshHz) : 260;
    if (g.repeatKey) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(g.repeatAt - Clock::now()).count();
        t = std::min<int>(t, static_cast<int>(std::max<long long>(1, left)));
    }
    return t;
}

void teardown() {
    for (auto& o : g.outputs) if (o->output) wl_output_destroy(o->output);
    g.outputs.clear();
    g.slide.reset();
    for (auto& kv : g.icons) if (kv.second) cairo_surface_destroy(kv.second);
    if (g.cursorDev) wp_cursor_shape_device_v1_destroy(g.cursorDev);
    if (g.frameCallback) wl_callback_destroy(g.frameCallback);
    if (g.toplevel) xdg_toplevel_destroy(g.toplevel);
    if (g.xsurface) xdg_surface_destroy(g.xsurface);
    hidpi::detach(g.scale);
    if (g.surface) wl_surface_destroy(g.surface);
    for (auto& b : g.buffers) b.clear();
    if (g.display) { wl_display_flush(g.display); wl_display_disconnect(g.display); }
    if (g.composeState) xkb_compose_state_unref(g.composeState);
    if (g.composeTable) xkb_compose_table_unref(g.composeTable);
    if (g.xkbState) xkb_state_unref(g.xkbState);
    if (g.xkbMap) xkb_keymap_unref(g.xkbMap);
    if (g.xkbCtx) xkb_context_unref(g.xkbCtx);
}

volatile sig_atomic_t g_term = 0;
void onTermSignal(int) { g_term = 1; }

int run() {
    std::signal(SIGCHLD, SIG_DFL);  // started by the shell it inherits SIGCHLD ignored, which breaks waitpid here and in the package managers (their scripts)
    g.popup = std::getenv("REI_SOFTWARE_POPUP") != nullptr;
    const std::string cfg = readFile(configPath());
    std::string mat, style, scale;
    if (jsonValue(cfg, "iconScale", scale) && !scale.empty()) g_iconScale = std::clamp(std::atoi(scale.c_str()), 60, 150);
    if (jsonValue(cfg, "iconStyle", style)) g_iconStyle = style == "line-duotone" ? "line-duotone" : "filled-color";
    std::string animEn, animSp;
    rei::anim::setConfig(!(jsonValue(cfg, "animEnabled", animEn) && animEn == "0"),
                         jsonValue(cfg, "animSpeed", animSp) && !animSp.empty() ? std::atof(animSp.c_str()) : 100.0);
    applyShellFont(fontFamilyFromConfig(dataDir() + "/config.json"), fontWeightFromConfig(dataDir() + "/config.json", "fontWeightText", 450), fontWeightFromConfig(dataDir() + "/config.json", "fontWeightTitle", 550));
    loadColors();
    loadSettings();
    g.haveFlatpak = haveTool("flatpak");
    g.haveXbps = haveTool("xbps-query") && haveTool("xbps-install");
    if (g.popup) {  // the window fits the dialog it will show: the transaction when the update runs, else the update dialog
        const bool updating = std::getenv("REI_SOFTWARE_AUTOUPDATE") && std::getenv("REI_SOFTWARE_UPDATES") && anySourceOn();
        g.width = updating ? kTxnPopupW : kPopupW;
        g.height = updating ? kTxnPopupH : kPopupH;
    }
    if (!connectWayland()) return 1;
    g.xkbCtx = g.xkbCtx ? g.xkbCtx : xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    {
        const char* loc = std::getenv("LC_ALL");
        if (!loc || !*loc) loc = std::getenv("LC_CTYPE");
        if (!loc || !*loc) loc = std::getenv("LANG");
        g.composeTable = xkb_compose_table_new_from_locale(g.xkbCtx, loc && *loc ? loc : "C", XKB_COMPOSE_COMPILE_NO_FLAGS);
        if (g.composeTable) g.composeState = xkb_compose_state_new(g.composeTable, XKB_COMPOSE_STATE_NO_FLAGS);
    }
    cairo_surface_t* dummy = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    cairo_t* dcr = mkcr(dummy);
    g_measure = pango_cairo_create_layout(dcr);

    int wakePipe[2];
    if (pipe2(wakePipe, O_CLOEXEC | O_NONBLOCK) < 0) return 1;
    g_wakeFd = wakePipe[1];
    if (!g.popup) loadAll();  // (the popup only runs the update: nothing to list behind it)
    if (g.popup || std::getenv("REI_SOFTWARE_UPDATES")) g.tab = Tab::Updates;
    if (std::getenv("REI_SOFTWARE_AUTOUPDATE") && std::getenv("REI_SOFTWARE_UPDATES")) g.autoUpdatePending = true;

    std::signal(SIGTERM, onTermSignal);
    std::signal(SIGINT, onTermSignal);
    std::signal(SIGHUP, onTermSignal);
    std::signal(SIGPIPE, SIG_IGN);
    while (g.running && !g_term) {
        while (wl_display_prepare_read(g.display) != 0) wl_display_dispatch_pending(g.display);
        wl_display_flush(g.display);
        pollfd fds[] = {{wl_display_get_fd(g.display), POLLIN, 0}, {wakePipe[0], POLLIN, 0}};
        if (poll(fds, 2, pollTimeout()) < 0 && errno != EINTR) { wl_display_cancel_read(g.display); break; }
        if (fds[0].revents & POLLIN) wl_display_read_events(g.display);
        else wl_display_cancel_read(g.display);
        wl_display_dispatch_pending(g.display);
        if (fds[0].revents & (POLLERR | POLLHUP)) break;
        if (fds[1].revents & POLLIN) {
            char junk[64];
            while (read(wakePipe[0], junk, sizeof junk) > 0) {}
            g.dirty = true;
        }
        tick();
        if (g.dirty) render();
    }
    teardown();
    g_object_unref(g_measure);
    cairo_destroy(dcr);
    cairo_surface_destroy(dummy);
    return 0;
}
