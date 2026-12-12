#pragma once
// What the login screen knows without Wayland: users, sessions and host configs.
// Pure text in, data out, so tests/greet covers it without a compositor or a greetd socket.

#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace greetdata {

inline std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

inline bool okChars(const std::string& s, const std::string& extra, size_t maxLen) {
    if (s.empty() || s.size() > maxLen) return false;
    for (const char c : s) {
        const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (!alnum && extra.find(c) == std::string::npos) return false;
    }
    return true;
}

struct User {
    std::string name;
    std::string real;  // the GECOS name, empty when there is none
};

inline std::pair<uint32_t, uint32_t> loginDefs(const std::string& text) {
    uint32_t lo = 1000, hi = 60000;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        const auto num = [&line](const char* key, uint32_t& out) {
            const std::string k(key);
            if (line.rfind(k, 0) != 0) return;
            std::istringstream ss(line.substr(k.size()));
            uint32_t v = 0;
            if (ss >> v) out = v;
        };
        num("UID_MIN", lo);
        num("UID_MAX", hi);
    }
    return {lo, hi};
}

inline std::vector<User> parseUsers(const std::string& passwd, uint32_t lo, uint32_t hi) {
    std::vector<std::pair<uint32_t, User>> rows;
    std::istringstream in(passwd);
    std::string line;
    while (std::getline(in, line)) {
        std::vector<std::string> f;
        std::stringstream ss(line);
        std::string cell;
        while (std::getline(ss, cell, ':')) f.push_back(cell);
        if (f.size() < 7 || f[0].empty()) continue;
        uint32_t uid = 0;
        try { uid = static_cast<uint32_t>(std::stoul(f[2])); } catch (...) { continue; }
        if (uid < lo || uid > hi) continue;
        const std::string shell = trim(f[6]);
        if (shell.empty() || shell.ends_with("nologin") || shell.ends_with("/false")) continue;
        std::string real = f[4].substr(0, f[4].find(','));
        rows.push_back({uid, {f[0], trim(real)}});
    }
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<User> out;
    for (auto& [uid, u] : rows) {
        (void)uid;
        out.push_back(u);
        if (out.size() >= 64) break;
    }
    return out;
}

// Exec of a .desktop entry into argv: quotes and backslash honoured, field codes (%U, %f…) dropped.
inline std::vector<std::string> splitExec(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    bool quote = false, have = false;
    for (size_t i = 0; i < s.size(); i++) {
        const char c = s[i];
        if (c == '"') { quote = !quote; have = true; continue; }
        if (c == '\\' && i + 1 < s.size()) { cur += s[++i]; have = true; continue; }
        if ((c == ' ' || c == '\t') && !quote) {
            if (have || !cur.empty()) { out.push_back(cur); cur.clear(); have = false; }
            continue;
        }
        cur += c;
        have = true;
    }
    if (have || !cur.empty()) out.push_back(cur);
    std::vector<std::string> kept;
    for (const std::string& a : out)
        if (!(a.size() == 2 && a[0] == '%')) kept.push_back(a);
    return kept;
}

struct Session {
    std::string id;         // the .desktop file stem (XDG_SESSION_DESKTOP)
    std::string name;
    std::vector<std::string> cmd;
    std::string desktops;   // DesktopNames with ':' separators (XDG_CURRENT_DESKTOP)

    std::vector<std::string> env() const {
        std::vector<std::string> e{"XDG_SESSION_TYPE=wayland", "XDG_SESSION_DESKTOP=" + id};
        if (!desktops.empty()) e.push_back("XDG_CURRENT_DESKTOP=" + desktops);
        return e;
    }
};

// One .desktop file's [Desktop Entry]. `runnable` decides TryExec and absolute Exec paths
// (the filesystem in greet.cpp, a constant in tests). nullopt: hidden, no Exec, or not runnable.
inline std::optional<Session> parseDesktop(const std::string& id, const std::string& text,
                                           const std::function<bool(const std::string&)>& runnable) {
    bool entry = false, hidden = false;
    std::string name, exec, desk, tryExec;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        const std::string l = trim(line);
        if (!l.empty() && l[0] == '[') { entry = l == "[Desktop Entry]"; continue; }
        if (!entry) continue;
        const size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(l.substr(0, eq)), val = trim(l.substr(eq + 1));
        if (key == "Name") name = val;
        else if (key == "Exec") exec = val;
        else if (key == "DesktopNames") desk = val;
        else if (key == "TryExec") tryExec = val;
        else if (key == "Hidden" || key == "NoDisplay") hidden = hidden || val == "true";
    }
    std::vector<std::string> cmd = splitExec(exec);
    if (hidden || cmd.empty()) return std::nullopt;
    if (!tryExec.empty() && !runnable(tryExec)) return std::nullopt;
    if (!cmd[0].empty() && cmd[0][0] == '/' && !runnable(cmd[0])) return std::nullopt;
    if (desk.ends_with(';')) desk.pop_back();
    for (char& c : desk) if (c == ';') c = ':';
    return Session{id, name.empty() ? id : name, std::move(cmd), desk};
}

inline std::string quoteToml(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"";
}

// Layout/options are charset-checked: a bad value drops its line, never reaches the host.
inline std::string buildMangoConfig(const std::string& layout, const std::string& options, bool numlock, bool plain) {
    std::string c = "[global]\nroot_color = 0x000000ff\nanimations = 0\ncursor_size = 24\n";
    if (!plain) {
        if (numlock) c += "numlock_on = 1\n";
        if (okChars(layout, ",_-()", 120)) c += "xkb_rules_layout = " + quoteToml(layout) + "\n";
        if (okChars(options, ",_-():", 200)) c += "xkb_rules_options = " + quoteToml(options) + "\n";
    }
    c += "tap_to_click = 1\n";
    return c;
}

// The niri counterpart (KDL strings escape like TOML).
inline std::string buildNiriConfig(const std::string& layout, const std::string& options, bool numlock, bool plain,
                                   const std::string& greeter) {
    const bool lay = okChars(layout, ",_-()", 120), opt = okChars(options, ",_-():", 200);
    std::string c = "input {\n";
    if (!plain) {
        c += "    keyboard {\n";
        if (numlock) c += "        numlock\n";
        if (lay || opt) {
            c += "        xkb {\n";
            if (lay) c += "            layout " + quoteToml(layout) + "\n";
            if (opt) c += "            options " + quoteToml(options) + "\n";
            c += "        }\n";
        }
        c += "    }\n";
    }
    c += "    touchpad {\n        tap\n    }\n}\nspawn-at-startup " + quoteToml(greeter) + "\n";
    return c;
}

// Hyprland counterpart: Lua config (the .conf syntax is not read since 0.57).
inline std::string buildHyprlandConfig(const std::string& layout, const std::string& options, bool numlock, bool plain,
                                       const std::string& greeter) {
    std::string c = "hl.monitor({ output = \"\", mode = \"preferred\", position = \"auto\", scale = \"auto\" })\n";
    c += "hl.config({\n    animations = { enabled = false },\n    misc = { disable_hyprland_logo = true, disable_splash_rendering = true },\n";
    if (!plain) {
        c += "    input = {";
        if (okChars(layout, ",_-()", 120)) c += " kb_layout = " + quoteToml(layout) + ",";
        if (okChars(options, ",_-():", 200)) c += " kb_options = " + quoteToml(options) + ",";
        if (numlock) c += " numlock_by_default = true,";
        c += " touchpad = { tap_to_click = true } },\n";
    }
    c += "})\n";
    c += "hl.on(\"hyprland.start\", function() hl.exec_cmd(" + quoteToml(greeter) + ") end)\n";
    return c;
}

// The sway counterpart.
inline std::string buildSwayConfig(const std::string& layout, const std::string& options, bool numlock, bool plain,
                                   const std::string& greeter) {
    std::string c = "input type:keyboard {\n";
    if (!plain && okChars(layout, ",_-()", 120)) c += "    xkb_layout \"" + layout + "\"\n";
    if (!plain && okChars(options, ",_-():", 200)) c += "    xkb_options \"" + options + "\"\n";
    if (!plain && numlock) c += "    numlock enabled\n";  // (sway reads this per keyboard; harmless on plain)
    c += "}\ninput type:touchpad {\n    tap enabled\n}\noutput * bg #000000 solid_color\nexec \"" + greeter + "\"\n";
    return c;
}

}  // namespace greetdata
