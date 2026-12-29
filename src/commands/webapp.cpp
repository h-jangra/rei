#include "commands/webapp.h"
#include "core/filesystem.h"
#include "core/http.h"
#include "core/json.h"
#include "core/process.h"
#include "fileutil.h"

#include <gdk-pixbuf/gdk-pixbuf.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <unistd.h>

namespace fs = std::filesystem;

namespace rei::commands::webapp {

namespace {

constexpr const char* kPrefix = "shell-webapp-";
constexpr const char* kUserAgent = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/150.0 Safari/537.36";

std::string appsDir() { return core::xdgDataHome() + "/applications"; }
std::string iconsDir() { return core::xdgDataHome() + "/shell-webapps/icons"; }

std::string findBrowser() {
    static const char* kCandidates[] = {"chromium", "google-chrome-stable", "google-chrome", "chrome", "helium"};
    for (const char* name : kCandidates) {
        const std::string path = core::findInPath(name);
        if (!path.empty()) return path;
    }
    return "";
}

bool validWebappId(const std::string& id) {
    const std::string pfx(kPrefix);
    if (id.rfind(pfx, 0) != 0 || id.size() <= pfx.size()) return false;
    for (size_t i = pfx.size(); i < id.size(); ++i) {
        const char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    }
    return true;
}

std::string normalizeUrl(const std::string& raw) {
    std::string url;
    for (unsigned char c : raw) {
        if (!std::isspace(c)) url += static_cast<char>(c);
    }
    if (url.empty()) return "";
    if (!core::isHttpUrl(url)) url = "https://" + url;
    return url;
}

struct ParsedUrl {
    std::string host;
    std::string slug;
    std::string label;
    std::string appId;
};

bool parseUrl(const std::string& url, ParsedUrl& out) {
    const size_t schemeEnd = url.find("://");
    if (schemeEnd == std::string::npos) return false;
    const size_t authStart = schemeEnd + 3;
    const size_t pathStart = url.find_first_of("/?#", authStart);
    std::string authority = pathStart == std::string::npos ? url.substr(authStart) : url.substr(authStart, pathStart - authStart);
    const size_t at = authority.rfind('@');
    if (at != std::string::npos) authority = authority.substr(at + 1);
    const size_t colon = authority.find(':');
    std::string host = core::toLower(colon == std::string::npos ? authority : authority.substr(0, colon));
    if (host.empty() || (host.find('.') == std::string::npos && host != "localhost")) return false;

    std::string path = "/";
    if (pathStart != std::string::npos && url[pathStart] == '/') {
        const size_t q = url.find_first_of("?#", pathStart);
        path = q == std::string::npos ? url.substr(pathStart) : url.substr(pathStart, q - pathStart);
    }

    std::string bare = host.rfind("www.", 0) == 0 ? host.substr(4) : host;
    out.host = host;
    out.slug = core::sanitizeSlug(bare + path, 80);

    std::vector<std::string> parts;
    std::istringstream ss(bare);
    std::string part;
    while (std::getline(ss, part, '.')) parts.push_back(part);

    static const std::set<std::string> kSecondLevel = {"co", "com", "org", "net", "gov", "edu", "ac"};
    std::string label = bare;
    if (bare == "localhost" || parts.size() < 2) {
        label = parts.empty() ? bare : parts[0];
    } else if (parts.size() >= 3 && parts.back().size() == 2 && kSecondLevel.count(parts[parts.size() - 2])) {
        label = parts[parts.size() - 3];
    } else {
        label = parts[parts.size() - 2];
    }
    if (!label.empty()) label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
    out.label = label;

    std::string flatPath = path;
    std::replace(flatPath.begin(), flatPath.end(), '/', '_');
    out.appId = host + "_" + flatPath;
    return !out.slug.empty();
}

std::map<std::string, std::string> parseTagAttrs(const std::string& tag) {
    static const std::regex attrRe(R"(([\w:-]+)\s*=\s*(["'])(.*?)\2)");
    std::map<std::string, std::string> out;
    for (std::sregex_iterator it(tag.begin(), tag.end(), attrRe), end; it != end; ++it) {
        out[core::toLower((*it)[1].str())] = (*it)[3].str();
    }
    return out;
}

int parseIconSize(const std::string& sizes) {
    static const std::regex szRe(R"((\d+)x\d+)");
    std::smatch m;
    if (std::regex_search(sizes, m, szRe)) return std::atoi(m[1].str().c_str());
    return 0;
}

struct PageInfo {
    std::string siteName;
    std::vector<std::string> iconUrls;
};

PageInfo fetchPageInfo(const std::string& url) {
    PageInfo info;
    const auto resp = core::httpGet(url, kUserAgent, 10, 400000);
    if (!resp.ok) return info;
    const std::string base = resp.finalUrl.empty() ? url : resp.finalUrl;

    static const std::regex metaRe(R"(<meta\b[^>]*>)", std::regex::icase);
    for (std::sregex_iterator it(resp.body.begin(), resp.body.end(), metaRe), end; it != end; ++it) {
        auto attrs = parseTagAttrs(it->str());
        const std::string key = attrs.count("property") ? core::toLower(attrs["property"])
                              : attrs.count("name") ? core::toLower(attrs["name"]) : "";
        if ((key == "og:site_name" || key == "application-name") && attrs.count("content") && info.siteName.empty()) {
            info.siteName = core::stripControlChars(attrs["content"]);
        }
    }

    std::vector<std::pair<int, std::string>> cands;
    std::string manifestUrl;
    static const std::regex linkRe(R"(<link\b[^>]*>)", std::regex::icase);
    for (std::sregex_iterator it(resp.body.begin(), resp.body.end(), linkRe), end; it != end; ++it) {
        auto attrs = parseTagAttrs(it->str());
        if (!attrs.count("href") || attrs["href"].empty()) continue;
        const std::string rel = attrs.count("rel") ? core::toLower(attrs["rel"]) : "";
        if (rel.find("manifest") != std::string::npos) {
            manifestUrl = core::urlJoin(base, attrs["href"]);
        } else if (rel.find("icon") != std::string::npos) {
            int sz = attrs.count("sizes") ? parseIconSize(attrs["sizes"]) : 0;
            if (sz == 0 && rel.find("apple-touch") != std::string::npos) sz = 180;
            cands.emplace_back(sz, core::urlJoin(base, attrs["href"]));
        }
    }

    if (!manifestUrl.empty()) {
        const auto mresp = core::httpGet(manifestUrl, kUserAgent, 10, 200000);
        core::json::Value mjson;
        if (mresp.ok && core::json::parse(mresp.body, mjson) && mjson.isObject()) {
            const std::string mbase = mresp.finalUrl.empty() ? manifestUrl : mresp.finalUrl;
            if (info.siteName.empty()) {
                info.siteName = core::stripControlChars(mjson.getString("short_name"));
                if (info.siteName.empty()) info.siteName = core::stripControlChars(mjson.getString("name"));
            }
            if (const auto* icons = mjson.get("icons"); icons && icons->isArray()) {
                for (const auto& ic : icons->asArray()) {
                    const std::string src = ic.getString("src");
                    if (src.empty()) continue;
                    const int sz = parseIconSize(ic.getString("sizes"));
                    cands.emplace_back(sz, core::urlJoin(mbase, src));
                }
            }
        }
    }

    std::stable_sort(cands.begin(), cands.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::set<std::string> seen;
    for (const auto& [_, u] : cands) {
        if (core::isHttpUrl(u) && seen.insert(u).second) {
            info.iconUrls.push_back(core::stripControlChars(u));
        }
    }
    return info;
}

bool saveScaledIcon(const std::string& bytes, const std::string& outPath, int minWidth) {
    GError* err = nullptr;
    GdkPixbufLoader* loader = gdk_pixbuf_loader_new();
    const bool wrote = gdk_pixbuf_loader_write(loader, reinterpret_cast<const guchar*>(bytes.data()), bytes.size(), &err);
    if (!wrote) {
        if (err) g_error_free(err);
        g_object_unref(loader);
        return false;
    }
    if (!gdk_pixbuf_loader_close(loader, &err)) {
        if (err) g_error_free(err);
        g_object_unref(loader);
        return false;
    }
    GdkPixbuf* pb = gdk_pixbuf_loader_get_pixbuf(loader);
    if (!pb) {
        g_object_unref(loader);
        return false;
    }
    const int w = gdk_pixbuf_get_width(pb);
    const int h = gdk_pixbuf_get_height(pb);
    if (w < minWidth || h <= 0) {
        g_object_unref(loader);
        return false;
    }

    GdkPixbuf* scaled = nullptr;
    const int target = 256;
    if (w != target || h != target) {
        const double scale = std::min(static_cast<double>(target) / w, static_cast<double>(target) / h);
        const int nw = std::max(1, static_cast<int>(w * scale + 0.5));
        const int nh = std::max(1, static_cast<int>(h * scale + 0.5));
        scaled = gdk_pixbuf_scale_simple(pb, nw, nh, GDK_INTERP_BILINEAR);
    } else {
        scaled = GDK_PIXBUF(g_object_ref(pb));
    }
    g_object_unref(loader);

    if (!scaled) return false;
    core::mkdirp(fs::path(outPath).parent_path().string());
    const std::string part = outPath + ".part";
    const gboolean saved = gdk_pixbuf_save(scaled, part.c_str(), "png", &err, nullptr);
    g_object_unref(scaled);
    if (!saved) {
        if (err) g_error_free(err);
        ::unlink(part.c_str());
        return false;
    }
    return ::rename(part.c_str(), outPath.c_str()) == 0;
}

bool fetchIcon(const std::vector<std::string>& pageIcons, const std::string& host, const std::string& outPath) {
    for (const auto& candidate : pageIcons) {
        if (!core::isHttpUrl(candidate)) continue;
        const auto resp = core::httpGet(candidate, "Mozilla/5.0", 12, 8 * 1024 * 1024);
        if (resp.ok && saveScaledIcon(resp.body, outPath, 96)) return true;
    }

    const std::string bare = host.rfind("www.", 0) == 0 ? host.substr(4) : host;
    const size_t dot = bare.find('.');
    const std::string parent = dot != std::string::npos ? bare.substr(dot + 1) : "";
    for (const std::string& cand : {host, bare, parent}) {
        if (cand.empty() || cand.find('.') == std::string::npos) continue;
        const std::string url = "https://t3.gstatic.com/faviconV2?client=SOCIAL&type=FAVICON&fallback_opts=TYPE,SIZE,URL&url=https://" + cand + "&size=256";
        const auto resp = core::httpGet(url, "Mozilla/5.0", 12, 8 * 1024 * 1024);
        if (resp.ok && saveScaledIcon(resp.body, outPath, 32)) return true;
    }
    return false;
}

std::string desktopField(const std::string& content, const std::string& prefix) {
    std::istringstream ss(content);
    std::string line;
    while (std::getline(ss, line)) {
        if (line.rfind(prefix, 0) == 0) return core::trim(line.substr(prefix.size()));
    }
    return "";
}

int createOne(const std::string& raw) {
    const std::string browser = findBrowser();
    if (browser.empty()) { std::puts("ERR no chromium or chrome found"); return 1; }

    const std::string url = normalizeUrl(raw);
    if (url.empty()) { std::puts("ERR empty url"); return 1; }

    ParsedUrl p;
    if (!parseUrl(url, p) || !core::isHttpUrl(url)) {
        std::printf("ERR invalid url: %s\n", raw.c_str());
        return 1;
    }

    const PageInfo info = fetchPageInfo(url);
    const std::string name = core::stripControlChars(info.siteName.empty() ? p.label : info.siteName);
    const std::string cleanUrl = core::stripControlChars(url);
    const std::string iconPath = iconsDir() + "/" + p.slug + ".png";
    const std::string icon = fetchIcon(info.iconUrls, p.host, iconPath) ? iconPath : "applications-internet";

    std::ostringstream desktop;
    desktop << "[Desktop Entry]\n"
            << "Type=Application\n"
            << "Name=" << name << "\n"
            << "Exec=" << browser << " --app=" << cleanUrl << "\n"
            << "Icon=" << icon << "\n"
            << "Terminal=false\n"
            << "Categories=Network;\n"
            << "StartupWMClass=chrome-" << p.appId << "-Default\n"
            << "X-Shell-Webapp=true\n"
            << "X-Shell-Webapp-Url=" << cleanUrl << "\n";

    const std::string desktopFile = appsDir() + "/" + kPrefix + p.slug + ".desktop";
    std::string err;
    if (!core::atomicWrite(desktopFile, desktop.str(), 0644, &err)) {
        std::printf("ERR %s\n", err.c_str());
        return 1;
    }
    std::printf("OK %s\n", p.slug.c_str());
    return 0;
}

} // namespace

int cmdCreate(const std::vector<std::string>& urls) {
    int rc = 0;
    for (const auto& u : urls) {
        if (createOne(u) != 0) rc = 1;
    }
    return rc;
}

int cmdList() {
    std::error_code ec;
    const std::string dir = appsDir();
    struct Entry { std::string id, name, url, icon; };
    std::vector<Entry> items;
    if (fs::is_directory(dir, ec)) {
        for (const auto& e : fs::directory_iterator(dir, ec)) {
            if (!e.is_regular_file(ec)) continue;
            const std::string fn = e.path().filename().string();
            if (fn.rfind(kPrefix, 0) != 0 || e.path().extension() != ".desktop") continue;
            const std::string text = readFile(e.path().string());
            if (text.find("\nX-Shell-Webapp=true") == std::string::npos &&
                text.rfind("X-Shell-Webapp=true", 0) != 0) continue;
            Entry item;
            item.id = e.path().stem().string();
            item.name = desktopField(text, "Name=");
            item.url = desktopField(text, "X-Shell-Webapp-Url=");
            item.icon = desktopField(text, "Icon=");
            items.push_back(std::move(item));
        }
    }
    std::sort(items.begin(), items.end(), [](const Entry& a, const Entry& b) {
        return core::toLower(a.name) < core::toLower(b.name);
    });
    core::json::Array arr;
    for (const auto& it : items) {
        core::json::Object obj;
        obj["id"] = it.id;
        obj["name"] = it.name;
        obj["url"] = it.url;
        obj["icon"] = it.icon;
        arr.emplace_back(std::move(obj));
    }
    std::puts(core::json::stringify(core::json::Value(std::move(arr)), false).c_str());
    return 0;
}

int cmdRemove(const std::string& id) {
    if (!validWebappId(id)) { std::puts("ERR not a shell webapp"); return 1; }
    const std::string file = appsDir() + "/" + id + ".desktop";
    const std::string text = readFile(file);
    if (text.empty() || text.find("X-Shell-Webapp=true") == std::string::npos) {
        std::puts("ERR not found");
        return 1;
    }
    ::unlink(file.c_str());
    const std::string slug = id.substr(std::string(kPrefix).size());
    ::unlink((iconsDir() + "/" + slug + ".png").c_str());
    std::printf("OK %s\n", id.c_str());
    return 0;
}

int cmdOpen(const std::string& id) {
    if (!validWebappId(id)) { std::puts("ERR not a shell webapp"); return 1; }
    const std::string file = appsDir() + "/" + id + ".desktop";
    const std::string text = readFile(file);
    if (text.empty()) { std::puts("ERR not found"); return 1; }
    const std::string url = desktopField(text, "X-Shell-Webapp-Url=");
    if (!core::isHttpUrl(url) || url.find('\n') != std::string::npos || url.find('\r') != std::string::npos) {
        std::puts("ERR invalid url");
        return 1;
    }
    const std::string browser = findBrowser();
    if (browser.empty()) { std::puts("ERR no chromium or chrome found"); return 1; }
    core::runDetached({browser, "--app=" + url});
    return 0;
}

int runCli(int argc, char** argv) {
    if (argc < 1) {
        std::fputs("usage: rei webapp create <url>... | list | remove <id> | open <id>\n", stderr);
        return 2;
    }
    const std::string sub = argv[0];
    if (sub == "create") {
        std::vector<std::string> urls;
        for (int i = 1; i < argc; ++i) urls.emplace_back(argv[i]);
        return cmdCreate(urls);
    }
    if (sub == "list") return cmdList();
    if (sub == "remove" && argc > 1) return cmdRemove(argv[1]);
    if (sub == "open" && argc > 1) return cmdOpen(argv[1]);
    std::fputs("usage: rei webapp create <url>... | list | remove <id> | open <id>\n", stderr);
    return 2;
}

} // namespace rei::commands::webapp
