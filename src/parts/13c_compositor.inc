// ------------------------------------------------------------- compositor backends (MangoWC only)
// The shell talks to the compositor only through the functions below: MangoWC's own tools (`mmsg`) and jq, turned into the same tab
// separated lines the callers already parse. Workspaces are MangoWC's tags of the focused monitor (1..tag_num). There is no other
// supported compositor: every function is an explicit no-op (or returns nothing) when Wm::None, never a fallback to another WM.
// Included by main.cpp inside its anonymous namespace, after 08_shapes_selector.inc (captureArgv) and 02_layout_data.inc (runDetached,
// wmKind: the enum is there because the parts before this one check it too).

// ---- MangoWC helpers. mmsg prints JSON; parsed in C++ with zero shell/jq subprocesses.
// The focused monitor is the one with "active": true.
const std::vector<std::string>& mangoConfigPaths() {
    static std::string cachedHome;
    static std::vector<std::string> paths;
    const std::string home = std::getenv("HOME") ? std::getenv("HOME") : "";
    if (paths.empty() || home != cachedHome) {
        cachedHome = home;
        paths = {home + "/.config/mango/config.conf", home + "/.config/mango/config.toml",
                 "/etc/mango/config.conf", "/etc/mango/config.toml"};
    }
    return paths;
}

struct MangoCfgFileStamp {
    long long mtime = -1, size = -1;
    bool operator==(const MangoCfgFileStamp&) const = default;
};

std::vector<MangoCfgFileStamp> mangoConfigStamps() {
    std::vector<MangoCfgFileStamp> out;
    const auto& paths = mangoConfigPaths();
    out.reserve(paths.size());
    for (const std::string& p : paths) {
        struct stat st{};
        if (stat(p.c_str(), &st) == 0) out.push_back({static_cast<long long>(st.st_mtime), static_cast<long long>(st.st_size)});
        else out.push_back({-1, -1});
    }
    return out;
}

long long mangoConfigSig() {
    const auto stamps = mangoConfigStamps();
    uint64_t h = 14695981039346656037ULL;
    for (const auto& s : stamps) {
        for (uint64_t v : {static_cast<uint64_t>(s.mtime), static_cast<uint64_t>(s.size)}) {
            h ^= v;
            h *= 1099511628211ULL;
        }
    }
    return static_cast<long long>(h & 0x7fffffffffffffffULL);
}

// A config line (`xkb_rules_layout=us,de` or `xkb_rules_layout = "us,de"`) from MangoWC's files, in the order MangoWC itself looks
// them up (its .conf before its .toml); the first file that sets the key wins.
std::string mangoConfigValue(const char* key) {
    if (!key || !*key) return "";
    static std::string cachedHome;
    static std::vector<MangoCfgFileStamp> cachedStamps;
    static std::unordered_map<std::string, std::string> cachedValues;
    const auto& paths = mangoConfigPaths();
    const std::string home = std::getenv("HOME") ? std::getenv("HOME") : "";
    const auto stamps = mangoConfigStamps();
    if (stamps != cachedStamps || home != cachedHome) {
        cachedHome = home;
        cachedStamps = stamps;
        cachedValues.clear();
        for (const std::string& path : paths) {
            std::ifstream f(path);
            if (!f.good()) continue;
            std::unordered_map<std::string, std::string> fileValues;
            std::string line;
            while (std::getline(f, line)) {
                const size_t eq = line.find('=');
                if (eq == std::string::npos) continue;
                const size_t b = line.find_first_not_of(" \t", 0);
                if (b == std::string::npos || b >= eq) continue;
                size_t e = eq;
                while (e > b && (line[e - 1] == ' ' || line[e - 1] == '\t')) e--;
                const size_t vb = line.find_first_not_of(" \t", eq + 1);
                if (vb == std::string::npos) continue;
                size_t ve = line.find_last_not_of(" \t\r");
                if (ve == std::string::npos || ve < vb) continue;
                std::string value = line.substr(vb, ve - vb + 1);
                if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
                if (!value.empty()) fileValues[line.substr(b, e - b)] = std::move(value);
            }
            for (auto& [k, v] : fileValues) cachedValues.emplace(k, std::move(v));
        }
    }
    const auto it = cachedValues.find(key);
    return it != cachedValues.end() ? it->second : "";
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

struct MangoMonitorTag { int index = 0; int clientCount = 0; };

struct MangoMonitorInfo {
    std::string name, layoutSymbol, keyboardLayout;
    int x = 0, y = 0, tagNum = 0;
    bool active = false;
    std::vector<int> activeTags;
    std::vector<MangoMonitorTag> tags;
    bool hasActiveClient = false;
    long long activeClientId = -1;
    std::string activeAppid, activeTitle;
    bool hasActiveFullscreen = false, activeFullscreen = false;
};

struct MangoClientInfo {
    std::string idStr, appid, title, monitor, foreignToplevelId;
    long long idNum = 0, pid = 0;
    int firstTag = 0, width = 0, height = 0;
    bool focused = false, visible = false, fullscreen = false, minimized = false;
    bool tag0 = false, scratchpad = false, namedScratchpad = false;
};

void mangoSkipWs(const std::string& s, size_t& i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
}

bool mangoReadStr(const std::string& s, size_t& i, std::string& out) {
    size_t end = i;
    if (jsonmini::readString(s, i, out, end)) { i = end; return true; }
    return false;
}

void mangoSkipValue(const std::string& s, size_t& i) {
    mangoSkipWs(s, i);
    if (i >= s.size()) return;
    const char c = s[i];
    if (c == '"') {
        std::string tmp;
        if (mangoReadStr(s, i, tmp)) return;
        i++;
        while (i < s.size()) {
            if (s[i] == '\\' && i + 1 < s.size()) { i += 2; continue; }
            if (s[i] == '"') { i++; return; }
            i++;
        }
        return;
    }
    if (c == '{' || c == '[') {
        const char open = c, close = c == '{' ? '}' : ']';
        int depth = 0;
        bool inStr = false;
        while (i < s.size()) {
            const char ch = s[i++];
            if (inStr) {
                if (ch == '\\' && i < s.size()) { i++; continue; }
                if (ch == '"') inStr = false;
            } else {
                if (ch == '"') inStr = true;
                else if (ch == open) depth++;
                else if (ch == close && --depth <= 0) return;
            }
        }
        return;
    }
    while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']' &&
           s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n') i++;
}

bool mangoReadInt64(const std::string& s, size_t& i, long long& out) {
    mangoSkipWs(s, i);
    if (i >= s.size()) return false;
    char* end = nullptr;
    const char* start = s.c_str() + i;
    if (*start != '-' && (*start < '0' || *start > '9')) return false;
    out = std::strtoll(start, &end, 10);
    if (end == start) return false;
    i += static_cast<size_t>(end - start);
    while (i < s.size() && (s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-' || (s[i] >= '0' && s[i] <= '9'))) {
        if (s[i] == ',' || s[i] == '}' || s[i] == ']') break;
        i++;
    }
    return true;
}

bool mangoReadBool(const std::string& s, size_t& i, bool& out) {
    mangoSkipWs(s, i);
    if (s.compare(i, 4, "true") == 0) { out = true; i += 4; return true; }
    if (s.compare(i, 5, "false") == 0) { out = false; i += 5; return true; }
    return false;
}

template <class Fn>
void mangoWalkObject(const std::string& s, size_t& i, Fn&& onField) {
    mangoSkipWs(s, i);
    if (i >= s.size() || s[i] != '{') { mangoSkipValue(s, i); return; }
    i++;
    while (i < s.size()) {
        mangoSkipWs(s, i);
        if (i < s.size() && s[i] == '}') { i++; return; }
        if (i < s.size() && s[i] == ',') { i++; continue; }
        std::string key;
        if (i >= s.size() || s[i] != '"' || !mangoReadStr(s, i, key)) {
            while (i < s.size() && s[i] != ',' && s[i] != '}') i++;
            continue;
        }
        mangoSkipWs(s, i);
        if (i >= s.size() || s[i] != ':') continue;
        i++;
        mangoSkipWs(s, i);
        if (!onField(key, i)) mangoSkipValue(s, i);
    }
}

template <class Fn>
void mangoWalkArray(const std::string& s, size_t& i, Fn&& onElem) {
    mangoSkipWs(s, i);
    if (i >= s.size() || s[i] != '[') { mangoSkipValue(s, i); return; }
    i++;
    while (i < s.size()) {
        mangoSkipWs(s, i);
        if (i < s.size() && s[i] == ']') { i++; return; }
        if (i < s.size() && s[i] == ',') { i++; continue; }
        if (!onElem(i)) mangoSkipValue(s, i);
    }
}

std::vector<MangoMonitorInfo> parseMangoMonitorsJson(const std::string& json) {
    std::vector<MangoMonitorInfo> out;
    size_t i = 0;
    mangoWalkObject(json, i, [&](const std::string& key, size_t& pos) {
        if (key != "monitors") return false;
        mangoWalkArray(json, pos, [&](size_t& ep) {
            MangoMonitorInfo m;
            mangoWalkObject(json, ep, [&](const std::string& mk, size_t& vp) {
                if (mk == "name") return mangoReadStr(json, vp, m.name);
                if (mk == "layout_symbol") return mangoReadStr(json, vp, m.layoutSymbol);
                if (mk == "keyboardlayout") return mangoReadStr(json, vp, m.keyboardLayout);
                if (mk == "x") { long long v = 0; if (mangoReadInt64(json, vp, v)) { m.x = static_cast<int>(v); return true; } return false; }
                if (mk == "y") { long long v = 0; if (mangoReadInt64(json, vp, v)) { m.y = static_cast<int>(v); return true; } return false; }
                if (mk == "tag_num") { long long v = 0; if (mangoReadInt64(json, vp, v)) { m.tagNum = static_cast<int>(v); return true; } return false; }
                if (mk == "active") return mangoReadBool(json, vp, m.active);
                if (mk == "active_tags") {
                    mangoWalkArray(json, vp, [&](size_t& tp) {
                        long long v = 0;
                        if (mangoReadInt64(json, tp, v)) { m.activeTags.push_back(static_cast<int>(v)); return true; }
                        return false;
                    });
                    return true;
                }
                if (mk == "tags") {
                    mangoWalkArray(json, vp, [&](size_t& tp) {
                        MangoMonitorTag t;
                        mangoWalkObject(json, tp, [&](const std::string& tk, size_t& tvp) {
                            long long v = 0;
                            if (tk == "index" && mangoReadInt64(json, tvp, v)) { t.index = static_cast<int>(v); return true; }
                            if (tk == "client_count" && mangoReadInt64(json, tvp, v)) { t.clientCount = static_cast<int>(v); return true; }
                            return false;
                        });
                        if (t.index > 0) m.tags.push_back(t);
                        return true;
                    });
                    return true;
                }
                if (mk == "active_client" && vp < json.size() && json[vp] == '{') {
                    m.hasActiveClient = true;
                    mangoWalkObject(json, vp, [&](const std::string& ack, size_t& acp) {
                        if (ack == "appid") return mangoReadStr(json, acp, m.activeAppid);
                        if (ack == "title") return mangoReadStr(json, acp, m.activeTitle);
                        if (ack == "id") {
                            long long v = -1;
                            std::string s;
                            if (mangoReadInt64(json, acp, v)) { m.activeClientId = v; return true; }
                            if (mangoReadStr(json, acp, s)) { m.activeClientId = std::strtoll(s.c_str(), nullptr, 0); return true; }
                            return false;
                        }
                        if (ack == "is_fullscreen") {
                            bool fs = false;
                            if (mangoReadBool(json, acp, fs)) { m.hasActiveFullscreen = true; m.activeFullscreen = fs; return true; }
                            return false;
                        }
                        return false;
                    });
                    return true;
                }
                return false;
            });
            out.push_back(std::move(m));
            return true;
        });
        return true;
    });
    return out;
}

std::vector<MangoClientInfo> parseMangoClientsJson(const std::string& json) {
    std::vector<MangoClientInfo> out;
    size_t i = 0;
    mangoWalkObject(json, i, [&](const std::string& key, size_t& pos) {
        if (key != "clients") return false;
        mangoWalkArray(json, pos, [&](size_t& ep) {
            MangoClientInfo c;
            mangoWalkObject(json, ep, [&](const std::string& ck, size_t& vp) {
                if (ck == "id") {
                    long long v = 0;
                    if (vp < json.size() && json[vp] == '"' && mangoReadStr(json, vp, c.idStr)) {
                        c.idNum = std::strtoll(c.idStr.c_str(), nullptr, 0);
                        return true;
                    }
                    if (mangoReadInt64(json, vp, v)) { c.idNum = v; c.idStr = std::to_string(v); return true; }
                    return false;
                }
                if (ck == "foreign_toplevel_id") {
                    long long v = 0;
                    if (vp < json.size() && json[vp] == '"') return mangoReadStr(json, vp, c.foreignToplevelId);
                    if (mangoReadInt64(json, vp, v)) { c.foreignToplevelId = std::to_string(v); return true; }
                    return false;
                }
                if (ck == "appid") return mangoReadStr(json, vp, c.appid);
                if (ck == "title") return mangoReadStr(json, vp, c.title);
                if (ck == "monitor") return mangoReadStr(json, vp, c.monitor);
                if (ck == "is_focused") return mangoReadBool(json, vp, c.focused);
                if (ck == "is_visible") return mangoReadBool(json, vp, c.visible);
                if (ck == "is_fullscreen") return mangoReadBool(json, vp, c.fullscreen);
                if (ck == "is_minimized") return mangoReadBool(json, vp, c.minimized);
                if (ck == "is_scratchpad") return mangoReadBool(json, vp, c.scratchpad);
                if (ck == "is_namedscratchpad") return mangoReadBool(json, vp, c.namedScratchpad);
                if (ck == "width") { long long v = 0; if (mangoReadInt64(json, vp, v)) { c.width = static_cast<int>(v); return true; } return false; }
                if (ck == "height") { long long v = 0; if (mangoReadInt64(json, vp, v)) { c.height = static_cast<int>(v); return true; } return false; }
                if (ck == "pid") { long long v = 0; if (mangoReadInt64(json, vp, v)) { c.pid = v; return true; } return false; }
                if (ck == "tags") {
                    bool first = true;
                    mangoWalkArray(json, vp, [&](size_t& tp) {
                        long long v = 0;
                        if (mangoReadInt64(json, tp, v)) {
                            if (v == 0) c.tag0 = true;  // Tag 0 is the special workspace
                            if (first) { c.firstTag = static_cast<int>(v); first = false; }
                            return true;
                        }
                        return false;
                    });
                    return true;
                }
                return false;
            });
            out.push_back(std::move(c));
            return true;
        });
        return true;
    });
    return out;
}

bool parseMangoFocusingJson(const std::string& json, std::string& appid, std::string& title) {
    appid.clear();
    title.clear();
    size_t i = 0;
    bool any = false;
    mangoWalkObject(json, i, [&](const std::string& key, size_t& vp) {
        if (key == "appid" && mangoReadStr(json, vp, appid)) { any = true; return true; }
        if (key == "title" && mangoReadStr(json, vp, title)) { any = true; return true; }
        return false;
    });
    return any;
}

std::string parseMangoKeyboardLayoutJson(const std::string& json) {
    std::string layout;
    size_t i = 0;
    mangoWalkObject(json, i, [&](const std::string& key, size_t& vp) {
        return key == "layout" && mangoReadStr(json, vp, layout);
    });
    return layout;
}

struct MangoBatchState {
    int depth = 0;
    bool hasMonitors = false;
    std::vector<MangoMonitorInfo> monitors;
    bool hasClients = false;
    std::vector<MangoClientInfo> clients;
};

MangoBatchState& mangoBatchState() {
    thread_local MangoBatchState s;
    return s;
}

struct MangoBatchGuard {
    explicit MangoBatchGuard(const std::vector<MangoMonitorInfo>* preMonitors = nullptr) {
        auto& st = mangoBatchState();
        if (st.depth++ == 0) {
            st.hasClients = false;
            st.clients.clear();
            if (preMonitors) {
                st.monitors = *preMonitors;
                st.hasMonitors = true;
            } else {
                st.hasMonitors = false;
                st.monitors.clear();
            }
        } else if (preMonitors) {
            st.monitors = *preMonitors;
            st.hasMonitors = true;
        }
    }
    ~MangoBatchGuard() {
        auto& st = mangoBatchState();
        if (--st.depth <= 0) {
            st.depth = 0;
            st.hasMonitors = false;
            st.hasClients = false;
            st.monitors.clear();
            st.clients.clear();
        }
    }
};

std::vector<MangoMonitorInfo> mangoMonitorsNow() {
    auto& st = mangoBatchState();
    if (st.depth > 0 && st.hasMonitors) return st.monitors;
    auto parsed = parseMangoMonitorsJson(captureArgv({"mmsg", "get", "all-monitors"}));
    if (st.depth > 0) { st.monitors = parsed; st.hasMonitors = true; }
    return parsed;
}

std::vector<MangoClientInfo> mangoClientsNow() {
    auto& st = mangoBatchState();
    if (st.depth > 0 && st.hasClients) return st.clients;
    auto parsed = parseMangoClientsJson(captureArgv({"mmsg", "get", "all-clients"}));
    if (st.depth > 0) { st.clients = parsed; st.hasClients = true; }
    return parsed;
}

const MangoMonitorInfo* mangoActiveMonitor(const std::vector<MangoMonitorInfo>& mons) {
    for (const auto& m : mons) if (m.active) return &m;
    return nullptr;
}

std::vector<MangoClientInfo> mangoSortedMonitorClients(const std::string& mon, const std::vector<MangoClientInfo>& all) {
    std::vector<MangoClientInfo> filtered;
    filtered.reserve(all.size());
    for (const auto& c : all) if (mon.empty() || c.monitor == mon) filtered.push_back(c);
    std::stable_sort(filtered.begin(), filtered.end(), [](const MangoClientInfo& a, const MangoClientInfo& b) {
        if (a.focused != b.focused) return a.focused;
        if (a.visible != b.visible) return a.visible;
        if (a.idNum != b.idNum) return a.idNum < b.idNum;
        return a.idStr < b.idStr;
    });
    return filtered;
}

std::string wmActiveWindowTsv() {
    if (wmKind() != Wm::Mango) return "";
    std::string appid, title;
    if (!parseMangoFocusingJson(captureArgv({"mmsg", "get", "focusing-client"}), appid, title)) return "";
    return appid + "\t" + title + "\n";
}

std::string wmWindowsTsv() {
    if (wmKind() != Wm::Mango) return "";
    const auto mons = mangoMonitorsNow();
    const auto* act = mangoActiveMonitor(mons);
    const std::string mon = act ? act->name : "";
    const auto sorted = mangoSortedMonitorClients(mon, mangoClientsNow());
    std::string out;
    for (size_t r = 0; r < sorted.size(); r++) {
        const auto& w = sorted[r];
        const std::string& ft = w.foreignToplevelId.empty() ? w.idStr : w.foreignToplevelId;
        const std::string& cls = w.appid.empty() ? w.title : w.appid;
        out += w.idStr + "\t" + cls + "\t" + std::to_string(r) + "\t" + ft + "\t" + std::to_string(w.firstTag) + "\t" + w.title + "\n";
    }
    return out;
}

std::string wmWorkspaceAppsTsv() {
    if (wmKind() != Wm::Mango) return "";
    const auto mons = mangoMonitorsNow();
    const auto* act = mangoActiveMonitor(mons);
    const std::string mon = act ? act->name : "";
    const auto clients = mangoClientsNow();
    std::string out;
    for (const auto& c : clients) {
        if ((!mon.empty() && c.monitor != mon) || c.firstTag <= 0) continue;
        const long long area = c.focused ? 1000000000000000LL : static_cast<long long>(c.width) * c.height;
        out += std::to_string(c.firstTag) + "\t" + c.appid + "\t" + std::to_string(area) + "\n";
    }
    return out;
}

std::set<int> wmOccupiedWorkspaces() {
    std::set<int> occ;
    if (wmKind() != Wm::Mango) return occ;
    const auto mons = mangoMonitorsNow();
    if (const auto* act = mangoActiveMonitor(mons)) {
        for (const auto& t : act->tags) if (t.clientCount > 0 && t.index > 0) occ.insert(t.index);
    }
    return occ;
}

int wmActiveWorkspace() {
    if (wmKind() != Wm::Mango) return 0;
    const auto mons = mangoMonitorsNow();
    const auto* act = mangoActiveMonitor(mons);
    return act && !act->activeTags.empty() ? act->activeTags[0] : 0;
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

// A right click on a workspace adds it to (or removes it from) the view: its windows then show together with the current
// ones, as MangoBar's tags do (MangoWC's `toggleview`).
void toggleWorkspace(App&, int id) {
    if (wmKind() != Wm::Mango || id <= 0) return;
    const std::string c = "toggleview," + std::to_string(id);
    runDetached({"mmsg", "dispatch", c.c_str()});
}// Workspaces: the bar's numbers. MangoWC's tags of the focused monitor.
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
    const auto mons = mangoMonitorsNow();
    const auto* act = mangoActiveMonitor(mons);
    return act ? act->tagNum : 0;
}

bool wmAllMonitorsCoveredByFullscreen() {
    if (wmKind() != Wm::Mango) return false;
    const auto mons = mangoMonitorsNow();
    if (mons.empty()) return false;
    const auto clients = mangoClientsNow();
    for (const auto& m : mons) {
        bool covered = false;
        for (const auto& c : clients) {
            if (c.monitor == m.name && c.fullscreen && c.visible) { covered = true; break; }
        }
        if (!covered) return false;
    }
    return true;
}

bool wmMonitorCoveredByFullscreen(const std::string& conn) {
    if (wmKind() != Wm::Mango) return false;
    for (const auto& c : mangoClientsNow()) {
        if ((conn.empty() || c.monitor == conn) && c.fullscreen && c.visible) return true;
    }
    return false;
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
    app.wsCount = std::clamp(app.cfg.workspaces, 1, 20);
    if (wmKind() != Wm::Mango) {
        app.occupied.clear();
        app.tagNum = 0;
        return;
    }
    const auto mons = mangoMonitorsNow();
    app.occupied.clear();
    app.tagNum = 0;
    for (const auto& m : mons) {
        if (!m.name.empty() && !m.layoutSymbol.empty()) app.monitorLayout[m.name] = m.layoutSymbol;
        if (m.active) {
            app.tagNum = m.tagNum;
            app.activeWorkspaces.clear();
            for (const int t : m.activeTags) if (t > 0) app.activeWorkspaces.insert(t);
            for (const auto& t : m.tags) if (t.clientCount > 0 && t.index > 0) app.occupied.insert(t.index);
        }
    }
}

void refreshActiveWorkspace(App& app) {
    if (const int id = wmActiveWorkspace(); id > 0) app.workspace = id;
}

// MangoWC's special workspace: Tag 0, and the scratchpad windows (hidden, Mango minimizes them and clears their tags).
std::string mangoSpecialName(const MangoClientInfo& c) {
    if (c.tag0) return "special";
    return c.namedScratchpad && !c.appid.empty() ? c.appid : "scratchpad";
}

// The bar's special workspace state out of MangoWC's client list. True when anything visible changed.
bool applyMangoSpecial(App& app, const std::vector<MangoClientInfo>& clients) {
    wsmon::MonitorWorkspaces mw;
    mw.focusedConnector = app.wmActiveMonitor;
    std::vector<wsmon::SpecialWindow> windows;
    for (const auto& c : clients) {
        if (!c.tag0 && !c.scratchpad) continue;
        windows.push_back({c.monitor, mangoSpecialName(c), c.minimized, c.visible});
    }
    std::set<std::string> occupied;
    wsmon::addSpecialWindows(mw, occupied, windows);
    const size_t closed = wsmon::closedSpecialCount(mw, occupied);
    if (mw == app.monitorWorkspaces && occupied == app.occupiedSpecial && closed == app.closedSpecial) return false;
    app.monitorWorkspaces = std::move(mw);
    app.occupiedSpecial = std::move(occupied);
    app.closedSpecial = closed;
    return true;
}

void refreshSpecial(App& app) {
    if (wmKind() != Wm::Mango) return;
    const auto mons = mangoMonitorsNow();
    if (const auto* act = mangoActiveMonitor(mons)) app.wmActiveMonitor = act->name;
    applyMangoSpecial(app, mangoClientsNow());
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
    const std::string current = parseMangoKeyboardLayoutJson(captureArgv({"mmsg", "get", "keyboardlayout"}));
    return wmKeyboardsTsvFromName(current);
}

void wmSwitchKeyboard(const std::string& device, int idx) {
    if (wmKind() != Wm::Mango) return;  // (device is MangoWC's single keyboard rule: the switch goes through its dispatcher)
    // mmsg counts the layouts from 1
    runDetached({"mmsg", "dispatch", ("switch_keyboard_layout," + std::to_string(idx + 1)).c_str()});
}

std::string wmFocusedOutputInfo() {
    if (wmKind() != Wm::Mango) return "";
    const auto mons = mangoMonitorsNow();
    const auto* act = mangoActiveMonitor(mons);
    if (!act || act->name.empty()) return "";
    return act->name + " " + std::to_string(act->x) + " " + std::to_string(act->y) + "\n";
}

struct WmEvents {
    bool occupied = false;
    bool window = false;
    std::optional<std::pair<std::string, std::string>> activeTitle;
    bool title = false;     // the title changed without changing the window list
    bool focus = false;
    bool keyboard = false;
    bool covered = false;   // a window may have gone fullscreen or left it
    bool reread = false;    // the workspace in use must be asked again (the events do not name it)
    bool monitors = false;  // a screen came, went, or got another workspace: what each bar shows may change
    int workspace = 0;
    // Read out of the watch line itself (mangoParseWatch): the shell need not ask `mmsg` again for what the line already says.
    bool hasOccupied = false;
    std::set<int> occupiedSet;
    std::set<int> activeWorkspaces;
    int tagNum = 0;
    std::string keyboardName;
    std::map<std::string, std::string> monitorLayout;  // connector -> layout symbol
    bool layout = false;
    std::string activeMonitor, tagsSig;
    long long activeClientId = -1;
    bool hasActiveFullscreen = false, activeFullscreen = false;
    std::vector<MangoMonitorInfo> parsedMonitors;
};

// The focused monitor's tags, active tag, tag count, active window and keyboard layout, out of one `mmsg watch all-monitors` line.
void mangoParseWatch(const std::string& line, WmEvents& e) {
    e.parsedMonitors = parseMangoMonitorsJson(line);
    e.occupiedSet.clear();
    e.activeWorkspaces.clear();
    e.tagsSig.clear();
    e.activeMonitor.clear();
    e.activeClientId = -1;
    e.hasActiveFullscreen = false;
    e.activeFullscreen = false;
    for (const auto& m : e.parsedMonitors) {
        if (!m.name.empty() && !m.layoutSymbol.empty()) {
            e.monitorLayout[m.name] = m.layoutSymbol;
            e.layout = true;
        }
        e.tagsSig += m.name;
        e.tagsSig += ':';
        e.tagsSig += m.active ? '1' : '0';
        e.tagsSig += ':';
        e.tagsSig += std::to_string(m.tagNum);
        e.tagsSig += ':';
        for (size_t i = 0; i < m.activeTags.size(); i++) {
            if (i) e.tagsSig += ',';
            e.tagsSig += std::to_string(m.activeTags[i]);
        }
        e.tagsSig += ':';
        for (const auto& t : m.tags) {
            if (t.clientCount <= 0) continue;
            e.tagsSig += std::to_string(t.index);
            e.tagsSig += '=';
            e.tagsSig += std::to_string(t.clientCount);
            e.tagsSig += ',';
        }
        e.tagsSig += '|';
        if (!m.active) continue;
        e.activeMonitor = m.name;
        if (m.tagNum > 0) e.tagNum = m.tagNum;
        for (const int t : m.activeTags) if (t > 0) e.activeWorkspaces.insert(t);
        if (!m.activeTags.empty() && m.activeTags[0] > 0) e.workspace = m.activeTags[0];
        if (!m.tags.empty()) {
            e.hasOccupied = true;
            for (const auto& t : m.tags) if (t.clientCount > 0 && t.index > 0) e.occupiedSet.insert(t.index);
        }
        if (m.hasActiveClient) {
            e.activeTitle = std::pair{m.activeAppid, m.activeTitle};
            e.activeClientId = m.activeClientId;
            e.hasActiveFullscreen = m.hasActiveFullscreen;
            e.activeFullscreen = m.activeFullscreen;
        } else {
            e.activeTitle.reset();
        }
        if (!m.keyboardLayout.empty()) e.keyboardName = m.keyboardLayout;
    }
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
    const auto mons = mangoMonitorsNow();
    const auto* act = mangoActiveMonitor(mons);
    const std::string mon = act ? act->name : "";
    auto sorted = mangoClientsNow();
    std::stable_sort(sorted.begin(), sorted.end(), [&](const MangoClientInfo& a, const MangoClientInfo& b) {
        if (a.focused != b.focused) return a.focused;
        const bool aAct = mon.empty() || a.monitor == mon;
        const bool bAct = mon.empty() || b.monitor == mon;
        if (aAct != bAct) return aAct;
        if (a.visible != b.visible) return a.visible;
        if (a.minimized != b.minimized) return !a.minimized;
        if (a.idNum != b.idNum) return a.idNum < b.idNum;
        return a.idStr < b.idStr;
    });
    std::string out;
    for (size_t r = 0; r < sorted.size(); r++) {
        const auto& w = sorted[r];
        const std::string& cls = w.appid.empty() ? w.title : w.appid;
        out += w.idStr + "\t" + cls + "\t" + std::to_string(w.pid) + "\t" + std::to_string(r) + "\t" + w.title + "\t" + w.appid +
               "\t" + (w.focused ? "1" : "0") + "\t" + (w.visible ? "1" : "0") + "\t" + (w.minimized ? "1" : "0") + "\n";
    }
    return out;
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
    bool focused = false, visible = false, minimized = false;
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
        const bool wFocused = f.size() > 6 && f[6] == "1";
        const bool wVisible = f.size() <= 7 || f[7] == "1";
        const bool wMinimized = f.size() > 8 && f[8] == "1";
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
            if (score < 1 && (title == w || (w.size() >= 5 && title.find(w) != std::string::npos))) { score = 1; how = "title"; }
        }
        if (score > bestScore || (score == bestScore && score > 0 && rank < best.rank)) {
            bestScore = score;
            best = {f[0], f[1], rank, how, wFocused, wVisible, wMinimized};
        }
    }
    return best;
}

bool trayFocusWindow(App& app, const TrayIcon& t) {
    const TrayWindow w = trayFindWindow(app, t);
    if (w.rank < 0) return false;
    // Already focused & unminimized on screen: let StatusNotifierItem.Activate toggle/raise natively.
    if (w.focused && w.visible && !w.minimized) return false;
    wmFocusWindow(w.id);
    return true;
}
