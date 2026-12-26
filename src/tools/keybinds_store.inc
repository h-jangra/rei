// Tools > Keybinds, the data: default binds read from ~/.config/mango/config.toml, edits written to rei.toml (user overrides).
// Included by src/tools.cpp (inside its anonymous namespace), before the page.

struct Kb {
    std::string cat, keys, kind, arg, desc, flags, rng;  // cat = key mode; flags = Mango bind flags (s,l,r,p,c,n); rng kept for page compat (unused)
    bool has(char c) const { return flags.find(c) != std::string::npos; }
    void set(char c, bool on) {
        const size_t p = flags.find(c);
        if (on && p == std::string::npos) flags += c;
        else if (!on && p != std::string::npos) flags.erase(p, 1);
    }
};

struct KbKind {
    const char* id;
    const char* label;
    const char* icon;
    const char* argLabel;                 // null: the action takes no argument
    bool textArg;                         // a text field for the argument (else only the picks)
    bool listed;                          // offered in the editor (the rest are only read from the table)
    std::vector<std::pair<const char*, const char*>> picks;  // (argument, label)
};

const std::vector<KbKind>& kbKinds() {
    static const std::vector<KbKind> k = {
        {"spawn", "Run a command", "code", "Command", true, true, {}},
        {"spawn_shell", "Run in a shell", "code", "Shell command", true, true, {}},
        {"spawn_on_empty", "Run on empty tag", "code", "Command,tag", true, false, {}},
        {"quit", "Quit MangoWC", "logout-2", nullptr, false, true, {}},
        {"reload_config", "Reload config", "refresh-circle", nullptr, false, true, {}},
        {"killclient", "Close window", "close-circle", "force (optional)", true, true, {{"", "Normal"}, {"force", "Force"}}},
        {"smartkillclient", "Close or untag window", "close-circle", nullptr, false, true, {}},
        {"togglefloating", "Float / tile", "layers", nullptr, false, true, {}},
        {"togglefullscreen", "Fullscreen", "full-screen", nullptr, false, true, {}},
        {"togglemaximizescreen", "Maximize", "maximize-square-2", nullptr, false, true, {}},
        {"toggleoverview", "Overview", "widget-2", "1 = current tag only (optional)", true, true, {{"", "All tags"}, {"1", "Current tag only"}}},
        {"toggle_scratchpad", "Toggle scratchpad", "layers-minimalistic", nullptr, false, true, {}},
        {"toggle_named_scratchpad", "Toggle named scratchpad", "layers-minimalistic", "appid,title,cmd", true, true, {}},
        {"minimized", "Minimize", "minus-circle", nullptr, false, true, {}},
        {"restore_minimized", "Restore minimized", "restart-circle", nullptr, false, true, {}},
        {"focusdir", "Focus a window", "cursor", "Direction", false, true, {{"left", "Left"}, {"right", "Right"}, {"up", "Up"}, {"down", "Down"}}},
        {"focusstack", "Focus in stack", "cursor", "Which", false, true, {{"next", "Next"}, {"prev", "Previous"}}},
        {"exchange_client", "Swap with neighbour", "cursor", "Direction", false, true, {{"left", "Left"}, {"right", "Right"}, {"up", "Up"}, {"down", "Down"}}},
        {"move_client", "Move the window", "cursor", "Direction", false, true, {{"left", "Left"}, {"right", "Right"}, {"up", "Up"}, {"down", "Down"}}},
        {"view", "Go to tag", "home", "Tag mask (1-9, 1|3, 00, -1)", true, true, {}},
        {"tag", "Send window to tag", "arrow-right-up", "Tag mask (1-9)", true, true, {}},
        {"viewtoleft", "Previous tag", "alt-arrow-left", nullptr, false, true, {}},
        {"viewtoright", "Next tag", "alt-arrow-right", nullptr, false, true, {}},
        {"tagtoleft", "Send to previous tag", "arrow-left-up", nullptr, false, true, {}},
        {"tagtoright", "Send to next tag", "arrow-right-up", nullptr, false, true, {}},
        {"focusmon", "Focus monitor", "monitor", "left/right/up/down/next/prev", true, true, {{"left","Left"},{"right","Right"},{"next","Next"},{"prev","Previous"}}},
        {"tagmon", "Send to monitor", "monitor", "Direction[,keeptag]", true, true, {{"left","Left"},{"right","Right"},{"next","Next"},{"prev","Previous"}}},
        {"setlayout", "Set layout", "widget-2", "Layout name", true, true, {{"tile","Tile"},{"scroller","Scroller"},{"monocle","Monocle"},{"grid","Grid"},{"deck","Deck"},{"center_tile","Center tile"}, {"vertical_tile","Vertical tile"},{"vertical_scroller","Vertical scroller"},{"vertical_grid","Vertical grid"},{"vertical_deck","Vertical deck"}}},
        {"switch_layout", "Cycle layout", "widget-2", nullptr, false, true, {}},
        {"set_proportion", "Set proportion", "ruler", "0.1 - 1.0", true, false, {}},
        {"switch_proportion_preset", "Cycle proportion", "ruler", nullptr, false, true, {}},
        {"setkeymode", "Switch key mode", "keyboard", "Mode name", true, false, {{"default","default"}}},
        {"switch_keyboard_layout", "Switch keyboard layout", "keyboard", "Index (optional)", true, true, {}},
    };
    return k;
}
const KbKind* kbKind(const std::string& id) {
    for (const KbKind& k : kbKinds()) if (id == k.id) return &k;
    return nullptr;
}

// ---- the config on disk (MangoWC's own TOML) -------------------------------------------------------------------------------------------
static std::string kbMangoPath() {
    const char* x = std::getenv("XDG_CONFIG_HOME");
    return std::string(x && *x ? x : homeDir() + "/.config") + "/mango/config.toml";
}
static std::string kbReiPath() {
    const char* x = std::getenv("XDG_CONFIG_HOME");
    return std::string(x && *x ? x : homeDir() + "/.config") + "/mango/rei.toml";
}

static std::string kbTrim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
    return s.substr(a, b - a);
}

static std::string kbTomlUnescape(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '\\' || i + 1 >= s.size()) { out += s[i]; continue; }
        const char c = s[++i];
        switch (c) {
            case 'b': out += '\b'; break;
            case 't': out += '\t'; break;
            case 'n': out += '\n'; break;
            case 'f': out += '\f'; break;
            case 'r': out += '\r'; break;
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case 'u': case 'U': {
                const size_t n = c == 'u' ? 4 : 8;
                uint32_t cp = 0;
                bool ok = i + n < s.size();
                for (size_t k = 0; ok && k < n; k++) {
                    const char h = s[i + 1 + k];
                    const int d = h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1;
                    if (d < 0) ok = false;
                    else cp = (cp << 4) | static_cast<uint32_t>(d);
                }
                if (ok && cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF)) {
                    i += n;
                    if (cp < 0x80) out += static_cast<char>(cp);
                    else if (cp < 0x800) {
                        out += static_cast<char>(0xC0 | (cp >> 6));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    } else if (cp < 0x10000) {
                        out += static_cast<char>(0xE0 | (cp >> 12));
                        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    } else {
                        out += static_cast<char>(0xF0 | (cp >> 18));
                        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    }
                    break;
                }
                out += '\\'; out += c;
                break;
            }
            default: out += '\\'; out += c; break;
        }
    }
    return out;
}

static std::string kbTomlString(const std::string& s) {  // the text of a TOML string value (quotes stripped, escapes decoded)
    const std::string t = kbTrim(s);
    if (t.size() >= 2 && t.front() == '\'' && t.back() == '\'') return t.substr(1, t.size() - 2);
    if (t.size() >= 2 && t.front() == '"' && t.back() == '"') return kbTomlUnescape(t.substr(1, t.size() - 2));
    return t;
}

static std::string kbQuote(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == '"') o += "\\\"";
        else if (c == '\n') o += "\\n";
        else if (c == '\t') o += "\\t";
        else if (c == '\r') o += "\\r";
        else if (c == '\b') o += "\\b";
        else if (c == '\f') o += "\\f";
        else o += c;
    }
    o += '"';
    return o;
}

// "SUPER+Return" / "ctrl+shift+tab" -> "SUPER + Return" (display) / normalised for compare
std::string kbKeyDisplay(const std::string& raw) {
    std::string out, tok;
    auto flush = [&]() {
        if (tok.empty()) return;
        if (!out.empty()) out += " + ";
        std::string t = tok;
        for (char& c : t) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (t == "SUPER" || t == "CTRL" || t == "ALT" || t == "SHIFT" || t == "NONE") out += t;
        else if (t.size() == 1) out += t;
        else { // Title-case a key name like Return/Tab
            std::string nice = tok;
            if (!nice.empty()) nice[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(nice[0])));
            for (size_t i = 1; i < nice.size(); i++) nice[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(nice[i])));
            out += nice;
        }
        tok.clear();
    };
    for (char c : raw) { if (c == '+') flush(); else tok += c; }
    flush();
    return out.empty() ? raw : out;
}
static std::string kbKeyRaw(const std::string& display) { // "SUPER + Return" -> "SUPER+Return"
    std::string out; std::string tok;
    auto flush = [&]() {
        if (tok.empty()) return;
        if (!out.empty()) out += "+";
        out += tok;
        tok.clear();
    };
    for (size_t i = 0; i < display.size(); i++) {
        char c = display[i];
        if (c == '+') { flush(); continue; }
        if (c == ' ' || c == '\t') continue;
        tok += c;
    }
    flush();
    return out;
}
std::string kbNorm(std::string s) {
    std::string out; bool lastSpace = true;
    for (char c : s) {
        if (c == ' ' || c == '\t' || c == '+') { if (!lastSpace && !out.empty()) out += '+'; lastSpace = true; }
        else { out += static_cast<char>(std::toupper(static_cast<unsigned char>(c))); lastSpace = false; }
    }
    while (!out.empty() && out.back() == '+') out.pop_back();
    return out;
}

// "dispatcher,arg1,arg2" -> kind/arg
static void kbSplitDispatch(const std::string& v, std::string& kind, std::string& arg) {
    const size_t c = v.find(',');
    if (c == std::string::npos) { kind = kbTrim(v); arg.clear(); }
    else { kind = kbTrim(v.substr(0, c)); arg = kbTrim(v.substr(c + 1)); }
}

static std::string kbJoinDispatch(const std::string& kind, const std::string& arg) {
    return arg.empty() ? kind : kind + "," + arg;
}

static bool kbIsBindHeader(const std::string& header, std::string& mode, std::string& flags) {
    // header like "bind.default" or "bind.default.release.conflict" or "bind.resize"
    if (header.rfind("bind.", 0) != 0 && header != "bind") return false;
    mode = "default"; flags.clear();
    std::string rest = header.size() > 5 ? header.substr(5) : "";
    if (rest.empty()) return true;
    // first segment is mode, rest are flag words
    size_t dot = rest.find('.');
    mode = rest.substr(0, dot == std::string::npos ? rest.size() : dot);
    std::string tail = dot == std::string::npos ? std::string() : rest.substr(dot + 1);
    auto has = [&](const char* w) { return (tail == w) || tail.find(std::string(w) + ".") == 0 || tail.find(std::string(".") + w + ".") != std::string::npos || (tail.size() >= strlen(w) && tail.rfind(std::string(".") + w) == tail.size() - (strlen(w) + 1)); };
    if (has("sym")) flags += 's';
    if (has("lock")) flags += 'l';
    if (has("release")) flags += 'r';
    if (has("pass")) flags += 'p';
    if (has("conflict")) flags += 'c';
    if (has("norepeat")) flags += 'n';
    return true;
}

static std::string kbBindHeader(const std::string& mode, const std::string& flags) {
    std::string h = "bind." + (mode.empty() ? std::string("default") : mode);
    // canonical order
    if (flags.find('s') != std::string::npos) h += ".sym";
    if (flags.find('l') != std::string::npos) h += ".lock";
    if (flags.find('r') != std::string::npos) h += ".release";
    if (flags.find('p') != std::string::npos) h += ".pass";
    if (flags.find('c') != std::string::npos) h += ".conflict";
    if (flags.find('n') != std::string::npos) h += ".norepeat";
    return h;
}

static std::vector<std::string> kbSplitTomlArray(const std::string& v) {
    std::vector<std::string> out;
    std::string t = kbTrim(v);
    if (t.size() < 2 || t.front() != '[' || t.back() != ']') { out.push_back(kbTomlString(t)); return out; }
    std::string inner = t.substr(1, t.size() - 2);
    size_t i = 0;
    while (i < inner.size()) {
        while (i < inner.size() && (inner[i] == ' ' || inner[i] == '\t' || inner[i] == ',' || inner[i] == '\n' || inner[i] == '\r')) i++;
        if (i >= inner.size()) break;
        if (inner[i] == '"' || inner[i] == '\'') {
            const char q = inner[i++];
            std::string raw;
            if (q == '\'') {
                while (i < inner.size() && inner[i] != q) raw += inner[i++];
                if (i < inner.size()) i++;
                out.push_back(raw);
            } else {
                bool esc = false;
                while (i < inner.size()) {
                    const char c = inner[i++];
                    if (esc) { raw += '\\'; raw += c; esc = false; continue; }
                    if (c == '\\') { esc = true; continue; }
                    if (c == q) break;
                    raw += c;
                }
                if (esc) raw += '\\';
                out.push_back(kbTomlUnescape(raw));
            }
        } else {
            size_t j = i; while (j < inner.size() && inner[j] != ',') j++; out.push_back(kbTrim(inner.substr(i, j - i))); i = j;
        }
    }
    return out;
}

std::vector<Kb> kbParseConfig(const std::string& text) {
    std::vector<Kb> out;
    std::istringstream in(text);
    std::string line, mode, flags;
    bool inBind = false;
    while (std::getline(in, line)) {
        std::string t = kbTrim(line);
        if (t.empty()) continue;
        if (t.front() == '[' && t.back() == ']') {
            std::string header = t.substr(1, t.size() - 2);
            inBind = kbIsBindHeader(header, mode, flags);
            continue;
        }
        if (!inBind || t[0] == '#') continue;
        // "KEY" = "value"  or "KEY" = ["a","b"]
        const size_t q1 = t.find('"');
        if (q1 == std::string::npos) continue;
        const size_t q2 = t.find('"', q1 + 1);
        if (q2 == std::string::npos) continue;
        const std::string key = t.substr(q1 + 1, q2 - q1 - 1);
        const size_t eq = t.find('=', q2 + 1);
        if (eq == std::string::npos) continue;
        std::string rhs = kbTrim(t.substr(eq + 1));
        std::string comment;
        // trailing comment: look for # outside quotes (simple case: value is quoted string)
        if (!rhs.empty() && rhs.front() == '[') {
            // array: find matching ] then comment
            size_t end = rhs.find(']');
            if (end != std::string::npos) { comment = kbTrim(rhs.substr(end + 1)); rhs = rhs.substr(0, end + 1); }
        } else if (!rhs.empty() && (rhs.front() == '"' || rhs.front() == '\'')) {
            char q = rhs.front(); size_t i = 1; bool esc = false; for (; i < rhs.size(); i++) { if (esc) { esc = false; continue; } if (rhs[i] == '\\') { esc = true; continue; } if (rhs[i] == q) { i++; break; } }
            comment = kbTrim(rhs.substr(i)); rhs = rhs.substr(0, i);
        }
        if (!comment.empty() && comment[0] == '#') comment = kbTrim(comment.substr(1));
        std::vector<std::string> vals = kbSplitTomlArray(rhs);
        for (const std::string& v : vals) {
            Kb b; b.cat = mode; b.keys = kbKeyDisplay(key); b.flags = flags;
            kbSplitDispatch(v, b.kind, b.arg);
            b.desc = comment;
            out.push_back(b);
        }
    }
    return out;
}

std::string kbSerializeConfig(const std::string& original, const std::vector<Kb>& rows) {
    // drop old [bind.*] sections, keep everything else; insert new bind sections at first bind position (or end)
    std::vector<std::string> lines;
    { std::istringstream in(original); std::string line; while (std::getline(in, line)) lines.push_back(line); }
    std::vector<std::string> out;
    out.reserve(lines.size() + rows.size() + 8);
    bool skipping = false; int firstBindAt = -1;
    for (size_t i = 0; i < lines.size(); i++) {
        std::string t = kbTrim(lines[i]);
        if (!t.empty() && t.front() == '[' && t.back() == ']') {
            std::string header = t.substr(1, t.size() - 2);
            std::string m, f; const bool isBind = kbIsBindHeader(header, m, f);
            if (isBind) { if (firstBindAt < 0) firstBindAt = static_cast<int>(out.size()); skipping = true; continue; }
            skipping = false;
        }
        if (!skipping) out.push_back(lines[i]);
    }
    // build bind block
    std::vector<std::string> block;
    // group by (mode, flags)
    std::vector<std::pair<std::string, std::vector<const Kb*>>> groups;
    for (const Kb& b : rows) {
        if (b.has('d')) continue; // disabled: not written
        const std::string h = kbBindHeader(b.cat, b.flags);
        auto it = std::find_if(groups.begin(), groups.end(), [&](const auto& g) { return g.first == h; });
        if (it == groups.end()) { groups.push_back({h, {&b}}); }
        else it->second.push_back(&b);
    }
    // stable order: keep first-seen order of groups (already is)
    for (auto& g : groups) {
        if (!block.empty()) block.push_back("");
        block.push_back("[" + g.first + "]");
        for (const Kb* b : g.second) {
            std::string line = kbQuote(kbKeyRaw(b->keys)) + " = " + kbQuote(kbJoinDispatch(b->kind, b->arg));
            if (!b->desc.empty()) line += " # " + b->desc;
            block.push_back(line);
        }
    }
    if (block.empty()) {
        // keep an empty default table so the editor has a home and capture mode can reference default
        block.push_back("[bind.default]");
    }
    // insert
    if (firstBindAt < 0) {
        if (!out.empty() && !out.back().empty()) out.push_back("");
        out.insert(out.end(), block.begin(), block.end());
    } else {
        out.insert(out.begin() + firstBindAt, block.begin(), block.end());
    }
    std::string s;
    for (size_t i = 0; i < out.size(); i++) { s += out[i]; s += "\n"; }
    return s;
}

static std::string kbBindId(const Kb& b) { return kbBindHeader(b.cat, b.flags) + "\n" + kbNorm(b.keys); }
std::vector<Kb> kbLoad() {
    std::vector<Kb> rows = kbParseConfig(readFile(kbMangoPath()));
    for (const Kb& rb : kbParseConfig(readFile(kbReiPath()))) {
        const std::string id = kbBindId(rb);
        int idx = -1;
        for (size_t i = 0; i < rows.size(); i++) if (kbBindId(rows[i]) == id) { idx = static_cast<int>(i); break; }
        if (idx < 0) {
            if (rb.kind.empty()) continue; // tombstone for a bind the defaults do not have: nothing to disable
            rows.push_back(rb);
        } else if (rb.kind.empty() || (rb.kind == "spawn" && rb.arg == "true" && !(rows[static_cast<size_t>(idx)].kind == "spawn" && rows[static_cast<size_t>(idx)].arg == "true"))) {
            rows[static_cast<size_t>(idx)].set('d', true); // tombstone (empty, or spawn,true): keep the default action, show it off
        } else {
            Kb& cur = rows[static_cast<size_t>(idx)];
            cur.kind = rb.kind; cur.arg = rb.arg; cur.desc = rb.desc;
        }
    }
    return rows;
}

static std::string kbRunCapture(const char* cmd) {
    std::string out; FILE* f = popen(cmd, "r"); if (!f) return out;
    char buf[256]; while (fgets(buf, sizeof buf, f)) out += buf; pclose(f); return out;
}
static void kbRunDetached(const std::vector<const char*>& argv) {
    pid_t pid = fork(); if (pid != 0) { if (pid > 0) waitpid(pid, nullptr, WNOHANG); return; }
    setsid();
    pid_t p2 = fork(); if (p2 != 0) _exit(0);
    int fd = open("/dev/null", O_RDWR); if (fd >= 0) { dup2(fd, 0); dup2(fd, 1); dup2(fd, 2); if (fd > 2) close(fd); }
    std::vector<char*> a; a.reserve(argv.size() + 1); for (auto* s : argv) a.push_back(const_cast<char*>(s)); a.push_back(nullptr);
    execvp(a[0], a.data()); _exit(127);
}
static bool kbWriteAtomicFile(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".tmp";
    bool ok = false;
    {
        std::ofstream f(tmp, std::ios::trunc);
        f << text;
        f.flush();
        f.close();
        ok = f.good();
    }
    if (!ok) { unlink(tmp.c_str()); return false; }
    if (const int fd = open(tmp.c_str(), O_RDONLY); fd >= 0) { fsync(fd); close(fd); }
    if (rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}

bool kbSave(const std::vector<Kb>& rows) {
    const std::string path = kbReiPath();
    // rei.toml must be sourced last ([global] at the end of config.toml) or its binds lose to the defaults.
    kbRunCapture(("python3 -I '" + assetsDir() + "/../scripts/mangoconf.py' --ensure-source 2>/dev/null").c_str());
    std::string original = readFile(path);
    if (original.empty()) original = "[global]\n";
    // Full current bind set plus tombstones (spawn,true; an empty bind is ignored by MangoWC) for defaults that are off or deleted, so the
    // defaults in config.toml do not come back. config.toml itself is never written here.
    std::vector<Kb> out = rows;
    const std::vector<Kb> defaults = kbParseConfig(readFile(kbMangoPath()));
    for (const Kb& d : defaults) {
        const std::string id = kbBindId(d);
        bool enabled = false;
        for (const Kb& b : rows) if (!b.has('d') && kbBindId(b) == id) { enabled = true; break; }
        if (enabled) continue;
        bool tomb = false;
        for (const Kb& b : out) if (kbBindId(b) == id && b.kind == "spawn" && b.arg == "true") tomb = true;
        if (!tomb) { Kb t; t.cat = d.cat; t.keys = d.keys; t.flags = d.flags; t.kind = "spawn"; t.arg = "true"; out.push_back(t); }
    }
    const std::string text = kbSerializeConfig(original, out);
    const std::string cand = path + ".rei-check";
    if (!kbWriteAtomicFile(cand, text)) return false;
    std::string cmd = "mango -c '" + cand + "' -d -p 2>&1; echo __RC__$?";
    std::string outtxt = kbRunCapture(cmd.c_str());
    const bool ok = outtxt.find("__RC__0") != std::string::npos && outtxt.find("[ERROR]") == std::string::npos;
    std::remove(cand.c_str());
    if (!ok) return false;
    return kbWriteAtomicFile(path, text);
}

void kbApply() { kbRunDetached({"mmsg", "dispatch", "reload_config"}); }

// ---- the names of the keys (for the editor UI) ----------------------------------------------------------------------------------------
std::string kbUpper(std::string s) { for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c))); return s; }
std::string kbLower(std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; }

std::vector<std::string> kbSplitKeys(const std::string& keys) {
    std::vector<std::string> out; std::string cur;
    for (size_t i = 0; i < keys.size(); i++) {
        if (keys[i] == '+') { std::string t = kbTrim(cur); if (!t.empty()) out.push_back(t); cur.clear(); }
        else cur += keys[i];
    }
    std::string t = kbTrim(cur); if (!t.empty()) out.push_back(t);
    return out;
}

std::string kbCap(const std::string& token, const std::string& /*rng*/) {
    const std::string low = kbLower(token);
    if (low == "super") return "SUPER";
    if (low == "ctrl" || low == "control") return "CTRL";
    if (low == "alt" || low == "mod1") return "ALT";
    if (low == "shift") return "SHIFT";
    if (low == "none") return "NONE";
    if (low == "comma") return ",";
    if (low == "period" || low == "dot") return ".";
    if (low == "slash") return "/";
    if (low == "minus") return "-";
    if (low == "equal") return "=";
    if (low == "semicolon") return ";";
    if (low == "apostrophe") return "'";
    if (low == "grave") return "`";
    if (low == "bracketleft") return "[";
    if (low == "bracketright") return "]";
    if (low == "backslash") return "\\";
    if (low == "return" || low == "enter") return "Enter";
    if (low == "escape" || low == "esc") return "Esc";
    if (low == "space") return "Space";
    if (low == "tab") return "Tab";
    if (low == "backspace") return "Backspace";
    if (low == "delete") return "Delete";
    if (low == "print") return "Print";
    if (low == "left") return "Left";
    if (low == "right") return "Right";
    if (low == "up") return "Up";
    if (low == "down") return "Down";
    if (low == "page_up" || low == "prior") return "PgUp";
    if (low == "page_down" || low == "next") return "PgDn";
    if (low == "home") return "Home";
    if (low == "end") return "End";
    if (low.rfind("mouse:", 0) == 0) return "Mouse " + token.substr(6);
    if (low.rfind("code:", 0) == 0) return "Key " + token.substr(5);
    if (low.rfind("xf86", 0) == 0) {
        std::string o; for (size_t i = 4; i < token.size(); i++) { if (i > 4 && std::isupper(static_cast<unsigned char>(token[i])) && !std::isupper(static_cast<unsigned char>(token[i - 1]))) o += ' '; o += token[i]; } return o;
    }
    if (token.size() == 1) return kbUpper(token);
    if (!token.empty()) { std::string nice = token; nice[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(nice[0]))); for (size_t i = 1; i < nice.size(); i++) nice[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(nice[i]))); return nice; }
    return token;
}

// ---- capturing a shortcut -------------------------------------------------------------------------------------------------------------
static bool g_kbGrabbed = false;
static std::string g_kbPrevMode = "default";
void kbGrab(bool on) {
    if (on == g_kbGrabbed) return;
    g_kbGrabbed = on;
    if (on) {
        std::string cur = kbRunCapture("mmsg get keymode 2>/dev/null");
        // format: {"keymode":"default"}
        const size_t q = cur.find("\"keymode\"");
        if (q != std::string::npos) {
            const size_t a = cur.find('"', cur.find(':', q) + 1);
            const size_t b = a == std::string::npos ? std::string::npos : cur.find('"', a + 1);
            if (a != std::string::npos && b != std::string::npos) g_kbPrevMode = cur.substr(a + 1, b - a - 1);
        }
        if (g_kbPrevMode.empty()) g_kbPrevMode = "default";
        kbRunDetached({"mmsg", "dispatch", "setkeymode,capture"});
    } else {
        const std::string mode = "setkeymode," + (g_kbPrevMode.empty() ? std::string("default") : g_kbPrevMode);
        kbRunDetached({"mmsg", "dispatch", mode.c_str()});
        g_kbPrevMode = "default";
    }
}

bool kbIsModifierSym(xkb_keysym_t s) {
    return s == XKB_KEY_Shift_L || s == XKB_KEY_Shift_R || s == XKB_KEY_Control_L || s == XKB_KEY_Control_R || s == XKB_KEY_Alt_L || s == XKB_KEY_Alt_R ||
           s == XKB_KEY_Super_L || s == XKB_KEY_Super_R || s == XKB_KEY_Meta_L || s == XKB_KEY_Meta_R || s == XKB_KEY_Hyper_L || s == XKB_KEY_Hyper_R ||
           s == XKB_KEY_ISO_Level3_Shift || s == XKB_KEY_Caps_Lock || s == XKB_KEY_Num_Lock || s == XKB_KEY_Mode_switch;
}
std::string kbModsText(bool logo, bool ctrl, bool shift, bool alt) {
    std::string s;
    if (logo) s += "SUPER + ";
    if (ctrl) s += "CTRL + ";
    if (shift) s += "SHIFT + ";
    if (alt) s += "ALT + ";
    return s;
}
// MangoWC key name for the pressed key.
std::string kbKeyName(const std::string& base, uint32_t code) {
    if (base.empty() || base.rfind("KP_", 0) == 0) return "code:" + std::to_string(code + 8);
    return base.size() == 1 ? kbUpper(base) : base;
}
