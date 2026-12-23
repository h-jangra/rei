// Making an application the default for a file type: GIO writes it to the user's mimeapps.list and updates its own
// cache, so the next Open With sees the choice at once.
#pragma once

#include <gio/gdesktopappinfo.h>
#include <gio/gio.h>

#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "openwith.h"

// The associations Settings made from Files, so Settings can show and reset them (scripts/file_defaults.py).
inline void rememberFileDefault(const std::string& type, const std::string& appId) {
    if (type.empty() || appId.empty()) return;
    const std::string dir = std::string(g_get_user_data_dir()) + "/rei";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::string path = dir + "/file-defaults.txt";
    std::vector<std::string> lines;
    {
        std::ifstream in(path);
        for (std::string line; std::getline(in, line);)
            if (line.rfind(type + "\t", 0) != 0 && !line.empty()) lines.push_back(line);
    }
    lines.push_back(type + "\t" + appId);
    std::ofstream out(path, std::ios::trunc);
    for (const std::string& line : lines) out << line << "\n";
}

inline bool setDefaultForType(GAppInfo* app, const std::string& type, std::string& error) {
    if (!app || type.empty()) { error = "That file type is not known"; return false; }
    GError* err = nullptr;
    if (!g_app_info_set_as_default_for_type(app, type.c_str(), &err)) {
        error = err ? err->message : "Could not set the default application";
        g_clear_error(&err);
        return false;
    }
    if (const char* id = g_app_info_get_id(app)) rememberFileDefault(type, id);
    return true;
}

namespace appdefault {

// One argument of a desktop Exec line: quoted, with the characters the spec reserves escaped and a literal % doubled
// (an Exec line reads %f and the like as field codes).
inline std::string execArgument(const std::string& arg) {
    std::string out = "\"";
    for (const char c : arg) {
        if (c == '%') out += "%%";
        else {
            if (c == '"' || c == '\\' || c == '`' || c == '$') out += '\\';
            out += c;
        }
    }
    return out + "\"";
}

// A stable short name for the desktop entry of a command (the id of an entry is its file name).
inline std::string commandHash(const std::string& command) {
    uint32_t hash = 2166136261u;
    for (const unsigned char c : command) { hash ^= c; hash *= 16777619u; }
    return std::to_string(hash);
}

inline bool isSafeMimeType(const std::string& type) {
    if (type.empty() || type.find("..") != std::string::npos) return false;
    const size_t slash = type.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= type.size() || type.find('/', slash + 1) != std::string::npos) return false;
    for (const unsigned char c : type) {
        if (!(std::isalnum(c) || c == '-' || c == '+' || c == '.' || c == '_' || c == '/')) return false;
    }
    return true;
}

// A typed command made the default of a type: a hidden desktop entry of its own (a default has to be one), with %f
// where the command had the file, and then setDefaultForType. Open With lists it by the command itself.
inline bool setCustomDefaultForType(const std::string& command, const std::string& type, std::string& error) {
    if (!isSafeMimeType(type)) { error = "That file type is not known"; return false; }
    const std::string fileMark = "\x01";  // where the file goes: it becomes %f
    const auto parsed = openwith::parse(command, fileMark);
    if (!parsed.error.empty()) { error = parsed.error; return false; }
    std::string exec;
    for (const std::string& arg : parsed.argv) {
        if (!exec.empty()) exec += ' ';
        size_t from = 0, at = 0;
        while ((at = arg.find(fileMark, from)) != std::string::npos) {
            if (at > from) exec += execArgument(arg.substr(from, at - from));
            exec += "%f";
            from = at + fileMark.size();
        }
        if (from < arg.size()) exec += execArgument(arg.substr(from));
        else if (arg.empty()) exec += execArgument("");
    }
    std::string typeName;
    for (const char c : type) typeName += (c == '/' || c == '+' || c == '.' || c == '-') ? '-' : c;
    const std::string id = "rei-custom-" + typeName + "-" + commandHash(command) + ".desktop";
    const std::string dir = std::string(g_get_user_data_dir()) + "/applications";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::string name;
    for (const char c : command) name += c == '\\' ? std::string("\\\\") : std::string(1, c);
    const std::string entry = "[Desktop Entry]\nType=Application\nName=" + name + "\nExec=" + exec +
                              "\nNoDisplay=true\nMimeType=" + type + ";\n";
    const std::string path = dir + "/" + id;
    if (!g_file_set_contents(path.c_str(), entry.c_str(), static_cast<gssize>(entry.size()), nullptr)) {
        error = "Could not write the desktop entry";
        return false;
    }
    GDesktopAppInfo* app = g_desktop_app_info_new_from_filename(path.c_str());
    if (!app) { error = "Could not read the desktop entry"; return false; }
    const bool ok = setDefaultForType(G_APP_INFO(app), type, error);
    g_object_unref(app);
    // The entry of an older custom command of the same type would only clutter Open With.
    for (std::filesystem::directory_iterator it(dir, ec), end; ok && !ec && it != end; it.increment(ec)) {
        const std::string other = it->path().filename().string();
        if (other != id && other.starts_with("rei-custom-" + typeName + "-") && other.ends_with(".desktop"))
            std::filesystem::remove(it->path(), ec);
    }
    return ok;
}

}  // namespace appdefault
