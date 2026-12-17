// ------------------------------------------------------------- compositor backends (MangoWC only)
// The shell talks to the compositor only through the functions below: MangoWC's own tools (`mmsg`) and jq, turned into the same tab
// separated lines the callers already parse. Workspaces are MangoWC's tags of the focused monitor (1..tag_num). There is no other
// supported compositor: every function is an explicit no-op (or returns nothing) when Wm::None, never a fallback to another WM.
// Included by main.cpp inside its anonymous namespace, after 08_shapes_selector.inc (captureArgv) and 02_layout_data.inc (runDetached,
// wmKind: the enum is there because the parts before this one check it too).

// ---- MangoWC helpers. mmsg prints one JSON object; the shell below uses jq.
// The focused monitor is the one with "active": true.
std::string mangoClientsJq(const std::string& program) {
    return "mon=$(mmsg get all-monitors 2>/dev/null | jq -r '.monitors[] | select(.active) | .name' 2>/dev/null); "
           "mmsg get all-clients 2>/dev/null | jq -r --arg mon \"$mon\" '" + program + "'";
}

// A config line (`xkb_rules_layout=us,de` or `xkb_rules_layout = "us,de"`) from MangoWC's files, in the order MangoWC itself looks
// them up (its .conf before its .toml); the first file that sets the key wins.
std::string mangoConfigValue(const char* key) {
    const std::string home = std::getenv("HOME") ? std::getenv("HOME") : "";
    const std::vector<std::string> paths = {home + "/.config/mango/config.conf", home + "/.config/mango/config.toml",
                                            "/etc/mango/config.conf", "/etc/mango/config.toml"};
    for (const std::string& path : paths) {
        std::ifstream f(path);
        std::string line, found;
        while (std::getline(f, line)) {
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string name = line.substr(0, eq);
            const size_t b = name.find_first_not_of(" \t"), e = name.find_last_not_of(" \t");
            if (b == std::string::npos || name.substr(b, e - b + 1) != key) continue;
            std::string value = line.substr(eq + 1);
            const size_t vb = value.find_first_not_of(" \t"), ve = value.find_last_not_of(" \t");
            if (vb == std::string::npos) continue;
            value = value.substr(vb, ve - vb + 1);
            if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
            if (!value.empty()) found = value;
        }
        if (!found.empty()) return found;
    }
    return "";
}

const std::map<std::string, std::string>& kbdRuleNames() {
    static const std::map<std::string, std::string> names = [] {
        std::map<std::string, std::string> out;
        std::ifstream f("/usr/share/X11/xkb/rules/base.lst");
        std::string line, section;
        while (std::getline(f, line)) {
            if (line.empty()) continue;
            if (line[0] == '!') { section = line.substr(line.find_first_not_of("! ")); continue; }
            std::istringstream in(line);
            std::string key;
            in >> key;
            std::string rest;
            std::getline(in, rest);
            const size_t b = rest.find_first_not_of(' ');
            if (key.empty() || b == std::string::npos) continue;
            rest = rest.substr(b);
            if (section == "layout") out[key] = rest;
            else if (section == "variant") {
                const size_t colon = rest.find(": ");
                if (colon != std::string::npos) out[rest.substr(0, colon) + "/" + key] = rest.substr(colon + 2);
            }
        }
        return out;
    }();
    return names;
}

// A layout's xkb code and variant, from its name as the compositor gives it.
struct XkbLayout { std::string code, variant; };

XkbLayout xkbForName(const std::string& name) {
    static const std::map<std::string, XkbLayout> byName = [] {
        std::map<std::string, XkbLayout> out;
        for (const auto& [key, value] : kbdRuleNames()) {
            const size_t slash = key.find('/');
            out.emplace(value, slash == std::string::npos ? XkbLayout{key, ""} : XkbLayout{key.substr(0, slash), key.substr(slash + 1)});
        }
        return out;
    }();
    if (const auto it = byName.find(name); it != byName.end()) return it->second;
    std::string code = name.substr(0, name.find(' '));
    for (char& ch : code) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return {code, ""};
}

std::string wmActiveWindowTsv() {
    if (wmKind() != Wm::Mango) return "";
    return captureArgv({"bash", "-c", "mmsg get focusing-client 2>/dev/null | jq -r '[.appid // \"\", .title // \"\"] | @tsv'"});
}

std::string wmWindowsTsv() {
    if (wmKind() != Wm::Mango) return "";
    return captureArgv({"bash", "-c", mangoClientsJq(
        "(.clients | map(select($mon == \"\" or .monitor == $mon))"
        " | sort_by([if .is_focused then 0 else 1 end, if .is_visible then 0 else 1 end, .id]) | to_entries[] | .key as $r | .value as $w"
        " | [($w.id|tostring), ($w.appid // \"\"), ($r|tostring), ($w.foreign_toplevel_id // ($w.id|tostring)),"
        "    (($w.tags[0] // 0)|tostring), ($w.title // \"\")] | @tsv)")});
}

std::string wmWorkspaceAppsTsv() {
    if (wmKind() != Wm::Mango) return "";
    return captureArgv({"bash", "-c", mangoClientsJq(
        ".clients[] | select($mon == \"\" or .monitor == $mon) | . as $c"
        " | select(($c.tags[0] // 0) > 0)"
        " | [(($c.tags[0])|tostring), ($c.appid // \"\"),"
        "    (if $c.is_focused then 1e15 else (($c.width // 0) * ($c.height // 0)) end)] | @tsv")});
}

std::set<int> wmOccupiedWorkspaces() {
    std::set<int> occ;
    if (wmKind() != Wm::Mango) return occ;
    const std::string out = captureArgv({"bash", "-c",
        "mmsg get all-monitors 2>/dev/null | jq -r '.monitors[] | select(.active) | .tags[] | select(.client_count > 0) | .index' 2>/dev/null"});
    std::istringstream in(out);
    for (int id; in >> id;) occ.insert(id);
    return occ;
}

int wmActiveWorkspace() {
    if (wmKind() != Wm::Mango) return 0;
    return std::atoi(captureArgv({"bash", "-c",
        "mmsg get all-monitors 2>/dev/null | jq -r '.monitors[] | select(.active) | .active_tags[0] // 0' 2>/dev/null"}).c_str());
}

void wmFocusWindow(const std::string& addr) {
    if (wmKind() != Wm::Mango) return;  // Wm::None: nothing to focus, and never another WM's command
    const std::string c = "client," + addr;
    runDetached({"mmsg", "dispatch", "focusid", c.c_str()});
}

void wmCloseWindow(const std::string& addr) {
    if (wmKind() != Wm::Mango) return;
    const std::string c = "client," + addr;
    runDetached({"mmsg", "dispatch", "killclient", c.c_str()});
}

std::string wmKillWindowsCommand() {
    if (wmKind() != Wm::Mango) return "";
    return "mmsg get all-clients 2>/dev/null | jq -r '.clients[].pid' | xargs -r kill; sleep 0.4; ";
}

std::string wmQuitCommand() {
    if (wmKind() != Wm::Mango) return "";
    return "mmsg dispatch quit";
}

// The overview is the compositor's own (mango's `toggleoverview`): the shell only asks for it. The output argument stays for the hot corner,
// which names the screen it belongs to; MangoWC shows the overview on the monitor the pointer is on.
void openOverview(App&, const std::string&) {
    if (wmKind() != Wm::Mango) return;
    runDetached({"mmsg", "dispatch", "toggleoverview"});
}

void closeOverview(App&) {
    if (wmKind() != Wm::Mango) return;
    runDetached({"mmsg", "dispatch", "leaveoverview"});
}

// Workspaces: the bar's numbers. MangoWC's tags of the focused monitor.
void focusWorkspace(App& app, int id) {
    if (wmKind() != Wm::Mango) return;
    const std::string c = "view," + std::to_string(id);
    if (app.workspace != id) runDetached({"mmsg", "dispatch", c.c_str()});  // app.workspace is kept current by the watch-events: no round trip to ask first
}

int wmWorkspaceCount();  // (defined below; focusWorkspaceRelative needs it)

// The wheel over the workspaces of the bar: the next or the previous one.
void focusWorkspaceRelative(App& app, int dir) {
    if (wmKind() != Wm::Mango) return;
    const int count = app.tagNum > 0 ? app.tagNum : wmWorkspaceCount();
    if (count <= 0) return;
    const int cur = app.workspace > 0 ? app.workspace : wmActiveWorkspace();
    focusWorkspace(app, (cur - 1 + dir + count) % count + 1);
}

// MangoWC's tag_num is its configured count.
int wmWorkspaceCount() {
    if (wmKind() != Wm::Mango) return 0;
    return std::atoi(captureArgv({"bash", "-c",
        "mmsg get all-monitors 2>/dev/null | jq -r '.monitors[] | select(.active) | .tag_num // 0' 2>/dev/null"}).c_str());
}

// Keep MangoWC's tag count (its overview lists one workspace per tag) on the shell's configured count.
void syncMangoWorkspaceCount(const App& app, bool force = false) {
    if (wmKind() != Wm::Mango || (!force && app.tagNum == app.cfg.workspaces)) return;
    const std::string mscript = assetsDir() + "/../scripts/mangoconf.py";
    runDetached({"python3", mscript.c_str(), "--set", "tag_num", std::to_string(app.cfg.workspaces).c_str()});
}

// One string field of a JSON object (spaces around the colon allowed).
std::string wmJsonField(const std::string& obj, const char* key) {
    const std::string pat = std::string("\"") + key + "\"";
    size_t p = obj.find(pat);
    if (p == std::string::npos) return "";
    p += pat.size();
    while (p < obj.size() && std::isspace(static_cast<unsigned char>(obj[p]))) p++;
    if (p >= obj.size() || obj[p] != ':') return "";
    p++;
    while (p < obj.size() && std::isspace(static_cast<unsigned char>(obj[p]))) p++;
    if (p >= obj.size() || obj[p] != '"') return "";
    std::string out;
    for (p++; p < obj.size() && obj[p] != '"'; p++) {
        if (obj[p] == '\\' && p + 1 < obj.size()) p++;
        out += obj[p];
    }
    return out;
}

// MangoWC's layouts as {symbol, name} (`mmsg get layouts`: {"layouts":[{"symbol":"T","name":"tile"},...]}). The list is the
// compositor's, never a fixed set of the shell: new layouts of a newer MangoWC show up on their own.
std::vector<std::pair<std::string, std::string>> wmLayouts() {
    std::vector<std::pair<std::string, std::string>> v;
    if (wmKind() != Wm::Mango) return v;
    const std::string out = captureArgv({"mmsg", "get", "layouts"});
    const size_t list = out.find("\"layouts\"");
    for (size_t b = out.find('{', list == std::string::npos ? 0 : list); b != std::string::npos;) {
        const size_t e = out.find('}', b);
        if (e == std::string::npos) break;
        const std::string obj = out.substr(b, e - b + 1);
        const std::string sym = wmJsonField(obj, "symbol"), name = wmJsonField(obj, "name");
        if (!sym.empty() || !name.empty()) v.push_back({sym.empty() ? name : sym, name.empty() ? sym : name});
        b = out.find('{', e);
    }
    return v;
}

void refreshOccupied(App& app) {
    app.occupied = wmOccupiedWorkspaces();
    app.tagNum = wmWorkspaceCount();
    app.wsCount = std::clamp(app.cfg.workspaces, 1, 20);
    if (wmKind() == Wm::Mango) {
        const std::string out = captureArgv({"bash", "-c", "mmsg get all-monitors 2>/dev/null"});
        for (size_t p = 0; (p = out.find("\"name\":\"", p)) != std::string::npos; p++) {
            const size_t vs = p + 8, ve = out.find('"', vs);
            if (ve == std::string::npos) break;
            const std::string name = out.substr(vs, ve - vs);
            const size_t lim = out.find("\"name\":\"", ve);
            const size_t ls = out.find("\"layout_symbol\":\"", ve);
            if (ls != std::string::npos && (lim == std::string::npos || ls < lim)) {
                const size_t lvs = ls + 17, lve = out.find('"', lvs);
                if (lve != std::string::npos) app.monitorLayout[name] = out.substr(lvs, lve - lvs);
            }
        }
    }
}

void refreshActiveWorkspace(App& app) {
    if (const int id = wmActiveWorkspace(); id > 0) app.workspace = id;
}

// MangoWC's keyboard lines from a layout name (as `mmsg get keyboardlayout` or a Mango watch line gives it).
std::string wmKeyboardsTsvFromName(const std::string& current) {
    if (current.empty()) return "";
    std::string codes = mangoConfigValue("xkb_rules_layout"), variants = mangoConfigValue("xkb_rules_variant");
    if (codes.empty()) {
        codes = xkbForName(current).code;
    } else {
        std::vector<std::string> codeList, variantList;
        std::stringstream sc(codes), sv(variants);
        for (std::string c; std::getline(sc, c, ',');) codeList.push_back(c);
        for (std::string v; std::getline(sv, v, ',');) variantList.push_back(v);
        variants.clear();
        const XkbLayout cur = xkbForName(current);
        int active = -1, byCode = 0;
        for (size_t i = 0; i < codeList.size(); i++) {
            if (i) variants += ",";
            const std::string var = i < variantList.size() ? variantList[i] : "";
            variants += var;
            if (codeList[i] == cur.code) {
                byCode = static_cast<int>(i);
                if (var == cur.variant) active = static_cast<int>(i);
            }
        }
        if (active < 0) active = byCode;
        codes = "";
        for (size_t i = 0; i < codeList.size(); i++) codes += (i ? "," : "") + codeList[i];
        if (codes.empty()) return "";
        return "mango\t" + codes + "\t" + variants + "\t" + std::to_string(active) + "\t" + current;
    }
    return "mango\t" + codes + "\t\t0\t" + current;
}

std::string wmKeyboardsTsv() {
    if (wmKind() != Wm::Mango) return "";
    std::string current = captureArgv({"bash", "-c", "mmsg get keyboardlayout 2>/dev/null | jq -r '.layout // empty' 2>/dev/null"});
    current = current.substr(0, current.find('\n'));
    return wmKeyboardsTsvFromName(current);
}

void wmSwitchKeyboard(const std::string& device, int idx) {
    if (wmKind() != Wm::Mango) return;  // (device is MangoWC's single keyboard rule: the switch goes through its dispatcher)
    // mmsg counts the layouts from 1
    runDetached({"mmsg", "dispatch", ("switch_keyboard_layout," + std::to_string(idx + 1)).c_str()});
}

std::string wmFocusedOutputInfo() {
    if (wmKind() != Wm::Mango) return "";
    return captureArgv({"bash", "-c",
        "mmsg get all-monitors 2>/dev/null | jq -r '.monitors[] | select(.active) | \"\\(.name) \\(.x) \\(.y)\"' 2>/dev/null"});
}

struct WmEvents {
    bool occupied = false;
    bool window = false;
    std::optional<std::pair<std::string, std::string>> activeTitle;
    bool title = false;     // the title changed without changing the dock window list
    bool focus = false;
    bool keyboard = false;
    bool covered = false;   // a window may have gone fullscreen or left it
    bool reread = false;    // the workspace in use must be asked again (the events do not name it)
    bool monitors = false;  // a screen came, went, or got another workspace: what each bar shows may change
    int workspace = 0;
    // Read out of the watch line itself (mangoParseWatch): the shell need not ask `mmsg` again for what the line already says.
    bool hasOccupied = false;
    std::set<int> occupiedSet;
    int tagNum = 0;
    std::string keyboardName;
    std::map<std::string, std::string> monitorLayout;  // connector -> layout symbol
    bool layout = false;
};

// One `"key":"value"` string in a JSON line, with the small escapes undone. False when the value uses a \u escape (the caller then asks the tool, which prints the real text).
bool mangoJsonString(const std::string& s, const char* key, size_t from, std::string& out) {
    std::string pat = "\"";
    pat += key;
    pat += "\":\"";
    size_t p = s.find(pat, from);
    if (p == std::string::npos) return false;
    out.clear();
    for (size_t i = p + pat.size(); i < s.size(); i++) {
        const char c = s[i];
        if (c == '"') return true;
        if (c != '\\') { out += c; continue; }
        if (++i >= s.size()) return false;
        switch (s[i]) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            default: return false;
        }
    }
    return false;
}

int mangoJsonInt(const std::string& s, const char* key, size_t from = 0) {
    std::string pat = "\"";
    pat += key;
    pat += "\":";
    const size_t p = s.find(pat, from);
    return p == std::string::npos ? -1 : std::atoi(s.c_str() + p + pat.size());
}

// The focused monitor's tags, active tag, tag count, active window and keyboard layout, out of one `mmsg watch all-monitors` line.
void mangoParseWatch(const std::string& line, WmEvents& e) {
    for (size_t p = 0; (p = line.find("\"name\":\"", p)) != std::string::npos; p++) {
        const size_t vs = p + 8, ve = line.find('"', vs);
        if (ve == std::string::npos) break;
        const std::string name = line.substr(vs, ve - vs);
        const size_t nextName = line.find("\"name\":\"", ve);
        const size_t lim = nextName == std::string::npos ? line.size() : nextName;
        const std::string pat = "\"layout_symbol\":\"";
        const size_t ls = line.find(pat, ve);
        if (ls != std::string::npos && ls < lim) {
            const size_t lvs = ls + pat.size(), lve = line.find('"', lvs);
            if (lve != std::string::npos) { e.monitorLayout[name] = line.substr(lvs, lve - lvs); e.layout = true; }
        }
    }
    const size_t act = line.find("\"active\":true");
    if (act == std::string::npos) return;
    if (const int tag = mangoJsonInt(line, "tag_num", act); tag > 0) e.tagNum = tag;
    const size_t tags = line.find("\"tags\":[", act);
    const size_t activeTags = line.find("\"active_tags\":[", act);
    if (activeTags != std::string::npos) {
        const int ws = std::atoi(line.c_str() + activeTags + std::strlen("\"active_tags\":["));
        if (ws > 0) e.workspace = ws;
    }
    if (tags != std::string::npos && activeTags != std::string::npos && tags < activeTags) {
        e.hasOccupied = true;
        for (size_t p = line.find("\"index\":", tags); p != std::string::npos && p < activeTags;) {
            const int id = std::atoi(line.c_str() + p + std::strlen("\"index\":"));
            const size_t cnt = line.find("\"client_count\":", p);
            if (cnt == std::string::npos || cnt >= activeTags) break;
            if (id > 0 && std::atoi(line.c_str() + cnt + std::strlen("\"client_count\":")) > 0) e.occupiedSet.insert(id);
            p = line.find("\"index\":", cnt);
        }
    }
    if (const size_t ac = line.find("\"active_client\":{", act); ac != std::string::npos) {
        std::string appid, title;
        if (mangoJsonString(line, "appid", ac, appid) && mangoJsonString(line, "title", ac, title)) e.activeTitle = std::pair{appid, title};
    }
    mangoJsonString(line, "keyboardlayout", act, e.keyboardName);
}

void wmClassifyEvent(const std::string& line, WmEvents& e) {
    if (wmKind() != Wm::Mango) return;
    // `mmsg watch all-monitors` sends the whole state after every change: tags, the active client and the keyboard layout.
    if (line.rfind("{\"monitors\":", 0) == 0) {
        e.occupied = e.window = e.focus = e.reread = e.keyboard = e.monitors = true;
        e.covered = true;
        mangoParseWatch(line, e);
    }
}

// ---- A tray icon's window: a left click on the tray goes to the app's window when it has one
// Many tray apps (Discord, Telegram, ...) ignore the StatusNotifierItem Activate call under Wayland (no activation token, so the
// compositor refuses the focus), so the shell finds the app's window itself and focuses it.

std::string wmWindowsPidTsv() {
    if (wmKind() != Wm::Mango) return "";
    return captureArgv({"bash", "-c", mangoClientsJq(
        "(.clients | map(select($mon == \"\" or .monitor == $mon))"
        " | sort_by([if .is_focused then 0 else 1 end, if .is_visible then 0 else 1 end, .id]) | to_entries[] | .key as $r | .value as $w"
        " | [($w.id|tostring), ($w.appid // \"\"), (($w.pid // 0)|tostring), ($r|tostring), ($w.title // \"\"), ($w.appid // \"\")] | @tsv)")});
}

std::string trayNorm(const std::string& s) {
    std::string out;
    for (const unsigned char c : s) if (std::isalnum(c)) out += static_cast<char>(std::tolower(c));
    return out;
}

std::vector<std::string> trayWords(const TrayIcon& t) {
    static const std::set<std::string> common = {"status", "icon", "tray", "panel", "indicator", "symbolic", "systray", "notifier", "item", "client", "app", "active", "attention", "passive", "desktop", "linux"};
    std::vector<std::string> words;
    for (const std::string* src : {&t.id, &t.iconName, &t.title}) {
        std::string cur;
        auto flush = [&] {
            while (!cur.empty() && std::isdigit(static_cast<unsigned char>(cur.back()))) cur.pop_back();
            if (cur.size() >= 4 && !common.count(cur) && std::find(words.begin(), words.end(), cur) == words.end()) words.push_back(cur);
            cur.clear();
        };
        for (const unsigned char c : *src) {
            if (std::isalnum(c)) cur += static_cast<char>(std::tolower(c)); else flush();
        }
        flush();
    }
    return words;
}

int trayParentPid(int pid) {
    std::ifstream f("/proc/" + std::to_string(pid) + "/stat");
    std::string line;
    std::getline(f, line);
    const size_t close = line.rfind(')');
    if (close == std::string::npos) return 0;
    int ppid = 0;
    std::istringstream rest(line.substr(close + 1));
    std::string state;
    rest >> state >> ppid;
    return ppid;
}

bool trayPidIsAbove(int a, int b) {
    for (int i = 0, p = b; i <= 3 && p > 1; i++, p = trayParentPid(p)) if (p == a) return true;
    return false;
}

int trayItemPid(App& app, const TrayIcon& t) {
    if (!app.bus) return 0;
    sd_bus_message* reply = nullptr;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    uint32_t pid = 0;
    if (sd_bus_call_method(app.bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "GetConnectionUnixProcessID", &err, &reply, "s", t.bus.c_str()) >= 0)
        sd_bus_message_read(reply, "u", &pid);
    sd_bus_message_unref(reply);
    sd_bus_error_free(&err);
    return static_cast<int>(pid);
}

struct TrayWindow {
    std::string id, cls;
    int rank = -1;
    const char* how = "none";
};

TrayWindow trayFindWindow(App& app, const TrayIcon& t) {
    TrayWindow best;
    int bestScore = 0;
    const int pid = trayItemPid(app, t);
    const std::vector<std::string> words = trayWords(t);
    std::istringstream in(wmWindowsPidTsv());
    std::string line;
    while (std::getline(in, line)) {
        std::vector<std::string> f;
        size_t from = 0;
        for (;;) {
            const size_t tab = line.find('\t', from);
            f.push_back(line.substr(from, tab == std::string::npos ? std::string::npos : tab - from));
            if (tab == std::string::npos) break;
            from = tab + 1;
        }
        if (f.size() < 5) continue;
        const int wpid = std::atoi(f[2].c_str()), rank = std::atoi(f[3].c_str());
        std::vector<std::string> keys = {trayNorm(f[1])};
        if (f.size() > 5) keys.push_back(trayNorm(f[5]));
        const size_t dot = f[1].rfind('.');
        if (dot != std::string::npos) keys.push_back(trayNorm(f[1].substr(dot + 1)));
        const std::string title = trayNorm(f[4]);
        int score = 0;
        const char* how = "none";
        if (pid > 1 && wpid > 1 && (wpid == pid || trayPidIsAbove(pid, wpid) || trayPidIsAbove(wpid, pid))) { score = 3; how = "pid"; }
        for (const std::string& w : words) {
            for (const std::string& k : keys) {
                if (k.empty()) continue;
                const bool same = k == w || (w.size() >= 5 && k.find(w) != std::string::npos) || (k.size() >= 5 && w.find(k) != std::string::npos);
                if (same && score < 2) { score = 2; how = "class"; }
            }
            if (score < 1 && w.size() >= 5 && title.find(w) != std::string::npos) { score = 1; how = "title"; }
        }
        if (score > bestScore || (score == bestScore && score > 0 && rank < best.rank)) {
            bestScore = score;
            best = {f[0], f[1], rank, how};
        }
    }
    return best;
}

bool trayFocusWindow(App& app, const TrayIcon& t) {
    const TrayWindow w = trayFindWindow(app, t);
    if (w.rank < 0) return false;
    if (w.rank != 0) wmFocusWindow(w.id);
    return true;
}
