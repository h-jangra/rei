// Software: the pieces that need no window (so they can be tested alone): what the package tools print turned into lists of packages, a small JSON
// how well a package matches what was typed, and the checks on names before they are given to a program.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace sw {

enum class Source { Flatpak = 0, Xbps = 1 };

struct Pkg {
    Source src = Source::Flatpak;
    std::string id;       // flatpak: the application id; xbps: the package name
    std::string name, summary, version, newVersion;
    std::string origin;   // flatpak: the remote; xbps: the repository
    std::string inst;     // flatpak: the installation (system, user...)
    std::string maintainer, url, downloadSize, installedSize, license;
    std::vector<std::string> depends;
    bool installed = false, update = false;
};

inline std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
inline std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}
inline double sizeBytes(const std::string& s) {
    if (s.empty()) return -1;
    char* end = nullptr;
    const double n = std::strtod(s.c_str(), &end);
    if (end == s.c_str()) return -1;
    const std::string u = lower(trim(end));
    double m = 1;
    if (u == "b" || u.empty()) m = 1;
    else if (u == "kib" || u == "kb" || u == "k") m = 1024;
    else if (u == "mib" || u == "mb" || u == "m") m = 1024.0 * 1024;
    else if (u == "gib" || u == "gb" || u == "g") m = 1024.0 * 1024 * 1024;
    else if (u == "tib" || u == "tb" || u == "t") m = 1024.0 * 1024 * 1024 * 1024;
    else m = 1; // bare number (xbps gives bytes)
    return n * m;
}
inline std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string l; std::getline(in, l);) { if (!l.empty() && l.back() == '\r') l.pop_back(); out.push_back(l); }
    return out;
}
inline std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    size_t from = 0;
    while (true) {
        const size_t t = line.find('\t', from);
        if (t == std::string::npos) { out.push_back(line.substr(from)); break; }
        out.push_back(line.substr(from, t - from));
        from = t + 1;
    }
    return out;
}

// ---- names given to programs -------------------------------------------------------------------------------------------------------------
// A package name: letters, digits and @ . _ + -, never starting with a dash (so it cannot be taken for an option).
inline bool validPackageName(const std::string& n) {
    if (n.empty() || n.size() > 200 || n[0] == '-' || n[0] == '.') return false;
    for (unsigned char c : n) if (!(std::isalnum(c) || c == '@' || c == '.' || c == '_' || c == '+' || c == '-')) return false;
    return true;
}
// A flatpak application id: dotted words (letters, digits, _ and -), at least two parts.
inline bool validFlatpakId(const std::string& id) {
    if (id.empty() || id.size() > 255 || id[0] == '-' || id[0] == '.') return false;
    int dots = 0;
    for (unsigned char c : id) {
        if (c == '.') dots++;
        else if (!(std::isalnum(c) || c == '_' || c == '-')) return false;
    }
    return dots >= 1 && id.back() != '.';
}
// A remote name of flatpak.
inline bool validRemote(const std::string& r) {
    if (r.empty() || r.size() > 100 || r[0] == '-') return false;
    for (unsigned char c : r) if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.')) return false;
    return true;
}

// ---- what the tools print ----------------------------------------------------------------------------------------------------------------
// `flatpak remote-ls` / `flatpak list` with --columns=application,name,description,version,origin (tab separated when it is not a terminal).
inline std::vector<Pkg> parseFlatpakTable(const std::string& out, bool installed) {
    std::vector<Pkg> v;
    std::map<std::string, bool> seen;
    for (const std::string& l : lines(out)) {
        const auto f = splitTabs(l);
        if (f.size() < 3 || !validFlatpakId(trim(f[0])) || seen[trim(f[0])]) continue;
        Pkg p;
        p.src = Source::Flatpak;
        p.id = trim(f[0]);
        p.name = trim(f[1]).empty() ? p.id : trim(f[1]);
        p.summary = trim(f[2]);
        if (f.size() > 3) p.version = trim(f[3]);
        if (f.size() > 4) p.origin = trim(f[4]);
        if (f.size() > 5 && validRemote(trim(f[5]))) p.inst = trim(f[5]);
        p.installed = installed;
        seen[p.id] = true;
        v.push_back(std::move(p));
    }
    return v;
}

// ---- xbps (Void Linux) ---------------------------------------------------------------------------------------------------------------
// An xbps pkgver is "name-version_revision" ("libsigc++-2.12.1_1"): the version is what follows the last dash that is
// followed by a digit (a name may itself contain dashes and digits, like ntfs-3g).
inline bool xbpsNameVersion(const std::string& pkgver, std::string& name, std::string& version) {
    for (size_t i = pkgver.size(); i-- > 0;)
        if (pkgver[i] == '-' && i + 1 < pkgver.size() && std::isdigit(static_cast<unsigned char>(pkgver[i + 1]))) {
            name = pkgver.substr(0, i);
            version = pkgver.substr(i + 1);
            return validPackageName(name) && !version.empty();
        }
    return false;
}
// The repository of an xbps package is a URL ("https://repo-default.voidlinux.org/current/multilib"): the last part is its name.
inline std::string xbpsRepoName(std::string url) {
    while (!url.empty() && url.back() == '/') url.pop_back();
    const size_t slash = url.find_last_of('/');
    return slash == std::string::npos ? url : url.substr(slash + 1);
}

// `xbps-query -R -s word`:   [*] firefox-115.0_1 Mozilla Firefox web browser   ([-] when not installed)
inline std::vector<Pkg> parseXbpsSearch(const std::string& out) {
    std::vector<Pkg> v;
    for (const std::string& l : lines(out)) {
        std::istringstream in(l);
        std::string mark, pkgver;
        if (!(in >> mark >> pkgver) || (mark != "[*]" && mark != "[-]")) continue;
        Pkg p;
        p.src = Source::Xbps;
        if (!xbpsNameVersion(pkgver, p.id, p.version)) continue;
        p.name = p.id;
        p.installed = mark == "[*]";
        std::getline(in, p.summary);
        p.summary = trim(p.summary);
        v.push_back(std::move(p));
    }
    return v;
}

// `xbps-query -l`:   ii firefox-115.0_1 Mozilla Firefox web browser   (state ii installed, uu unpacked)
inline std::vector<Pkg> parseXbpsInstalled(const std::string& out) {
    std::vector<Pkg> v;
    for (const std::string& l : lines(out)) {
        std::istringstream in(l);
        std::string state, pkgver;
        if (!(in >> state >> pkgver) || (state != "ii" && state != "uu")) continue;
        Pkg p;
        p.src = Source::Xbps;
        if (!xbpsNameVersion(pkgver, p.id, p.version)) continue;
        p.name = p.id;
        p.installed = true;
        std::getline(in, p.summary);
        p.summary = trim(p.summary);
        v.push_back(std::move(p));
    }
    return v;
}

// `xbps-query -s '' -p installed_size`: one line "pkgver: size" for every installed package (the whole package
// database in one call; the size comes from the installed package's metadata).
inline std::map<std::string, std::string> parseXbpsInstalledSizes(const std::string& out) {
    std::map<std::string, std::string> sizes;
    for (const std::string& l : lines(out)) {
        const size_t c = l.find(": ");
        if (c == std::string::npos) continue;
        std::string name, version;
        if (xbpsNameVersion(trim(l.substr(0, c)), name, version)) sizes[name] = trim(l.substr(c + 2));
    }
    return sizes;
}

// `xhog` (xtools): every installed package and its size in one fast pass, "pkgver size" per line
// ("firefox-115.0_1  273MB"). It has no summary: the package page reads that when one is opened.
inline std::vector<Pkg> parseXhog(const std::string& out) {
    std::vector<Pkg> v;
    for (const std::string& l : lines(out)) {
        std::istringstream in(l);
        std::string pkgver, size;
        if (!(in >> pkgver >> size)) continue;
        Pkg p;
        p.src = Source::Xbps;
        if (!xbpsNameVersion(pkgver, p.id, p.version)) continue;
        p.name = p.id;
        p.installed = true;
        p.installedSize = size;
        v.push_back(std::move(p));
    }
    return v;
}

// `xbps-query -S pkg` / `xbps-query -R -S pkg`: lines "key: value" with the property names (pkgname, pkgver, short_desc,
// homepage, license, maintainer, repository, installed_size, filename-size); run_depends is a list on the lines after it.
inline std::vector<Pkg> parseXbpsInfo(const std::string& out, bool installed) {
    Pkg p;
    p.src = Source::Xbps;
    p.installed = installed;
    std::string listKey;
    for (const std::string& l : lines(out)) {
        if (!l.empty() && (l[0] == ' ' || l[0] == '\t')) {  // an item of the list above
            if (listKey == "run_depends") p.depends.push_back(trim(l));
            continue;
        }
        listKey.clear();
        const size_t c = l.find(':');
        if (c == std::string::npos) continue;
        const std::string key = trim(l.substr(0, c)), val = trim(l.substr(c + 1));
        if (key == "pkgname") p.id = p.name = val;
        else if (key == "pkgver") { std::string n, v; if (xbpsNameVersion(val, n, v)) { if (p.id.empty()) p.id = p.name = n; p.version = v; } }
        else if (key == "short_desc") p.summary = val;
        else if (key == "homepage") p.url = val;
        else if (key == "license") p.license = val;
        else if (key == "maintainer") p.maintainer = val;
        else if (key == "repository") p.origin = xbpsRepoName(val);
        else if (key == "installed_size") p.installedSize = val;
        else if (key == "filename-size") p.downloadSize = val;
        else if (key == "run_depends") listKey = key;
    }
    return validPackageName(p.id) ? std::vector<Pkg>{std::move(p)} : std::vector<Pkg>();
}

// What `xbps-install -Mun` (a dry run update) prints, in both spellings xbps has used:
//   new (>= 0.60):  firefox-115.0_1 update x86_64 https://repo-default.voidlinux.org/current 12345 6789
//   old:            Name Action Version New version Download size / firefox update 114.0_1 115.0_1 812KiB
inline std::vector<Pkg> parseXbpsUpdates(const std::string& out) {
    std::vector<Pkg> v;
    std::map<std::string, bool> seen;
    auto digits = [](const std::string& s) { return !s.empty() && s.find_first_not_of("0123456789") == std::string::npos; };
    for (const std::string& l : lines(out)) {
        std::istringstream in(l);
        std::vector<std::string> w;
        for (std::string t; in >> t;) w.push_back(t);
        if (w.size() < 4 || w[1] != "update") continue;
        Pkg p;
        p.src = Source::Xbps;
        p.installed = p.update = true;
        if (w.size() >= 6 && digits(w[4]) && digits(w[5]) && xbpsNameVersion(w[0], p.id, p.newVersion)) {
            p.origin = xbpsRepoName(w[3]);
        } else if (validPackageName(w[0])) {
            p.id = p.name = w[0];
            p.version = w[2];
            p.newVersion = w[3];
        } else continue;
        p.name = p.id;
        if (seen[p.id]) continue;
        seen[p.id] = true;
        v.push_back(std::move(p));
    }
    return v;
}


enum class Prompt { None, YesNo, Selection };

inline Prompt packagePrompt(const std::string& text) {
    const std::string line = lower(trim(text));
    const std::string question = line.ends_with(':') ? trim(line.substr(0, line.size() - 1)) : line;
    if (question.ends_with("[y/n]") || question.ends_with("(y/n)")) return Prompt::YesNo;
    if (line.ends_with(':') && (line.find("enter a selection") != std::string::npos
        || line.find("enter a number") != std::string::npos
        || line.find("which do you want") != std::string::npos
        || line.find("which installation") != std::string::npos)) return Prompt::Selection;
    return Prompt::None;
}

inline constexpr std::string_view selectionCharacters = "0123456789,- ^abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
inline bool validPackageSelection(const std::string& reply) {
    const std::string value = lower(trim(reply));
    return value.find_first_not_of("0123456789,- ^") == std::string::npos
        || value == "a" || value == "all" || value == "n" || value == "none"
        || value == "ab" || value == "abort" || value == "i" || value == "installed"
        || value == "no" || value == "notinstalled";
}

// ---- searching ---------------------------------------------------------------------------------------------------------------------------
// How well a package matches the words typed: 0 when it does not (every word must be found), more for the name than for the summary.
inline int matchScore(const Pkg& p, const std::string& query) {
    std::istringstream in(lower(query));
    const std::string name = lower(p.name), id = lower(p.id), summary = lower(p.summary);
    int score = 0, words = 0;
    for (std::string w; in >> w;) {
        words++;
        int s = 0;
        if (name == w || id == w) s = 100;
        else if (name.rfind(w, 0) == 0) s = 70;
        else if (name.find(w) != std::string::npos) s = 50;
        else if (id.find(w) != std::string::npos) s = 35;
        else if (summary.find(w) != std::string::npos) s = 15;
        if (s == 0) return 0;
        score += s;
    }
    return words ? score : 0;
}

}  // namespace sw
