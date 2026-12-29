#include "commands/wallpaper.h"
#include "core/filesystem.h"
#include "core/http.h"
#include "core/json.h"
#include "fileutil.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <future>
#include <string>
#include <vector>

namespace rei::commands::wallpaper {

namespace {

constexpr const char* kUserAgent = "rei-wallpapers/1.0";

bool isSafeId(const std::string& id) {
    if (id.empty() || id.size() > 64) return false;
    for (unsigned char c : id) {
        if (!(std::isalnum(c) || c == '_' || c == '-')) return false;
    }
    return true;
}

std::string cleanField(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    }
    return out;
}

struct OnlineItem {
    std::string id;
    std::string thumb;
    std::string full;
    std::string author;
    std::string title;
    int64_t w = 0;
    int64_t h = 0;
};

bool isValidSort(const std::string& s) {
    static const char* kSorts[] = {"toplist", "hot", "date_added", "random", "views", "favorites", "relevance"};
    for (const char* k : kSorts) if (s == k) return true;
    return false;
}

} // namespace

int onlineSearch(const std::string& provider,
                 const std::string& query,
                 int page,
                 int width,
                 const std::string& thumbDir,
                 const std::string& sort,
                 const std::string& seed) {
    if (provider != "wallhaven") {
        std::puts("error\t0\tUnknown provider.");
        return 0;
    }
    const std::string useSort = isValidSort(sort) ? sort : "toplist";
    const int minH = static_cast<int>(std::llround(width * 9.0 / 16.0));
    std::string url = "https://wallhaven.cc/api/v1/search?categories=111&purity=100"
                      "&page=" + std::to_string(std::max(1, page)) +
                      "&atleast=" + std::to_string(width) + "x" + std::to_string(minH) +
                      "&ratios=16x9,16x10&sorting=" + core::urlEncode(useSort);
    if (!query.empty()) url += "&q=" + core::urlEncode(query);
    if (useSort == "toplist") url += "&topRange=1y";
    if (useSort == "random" && !seed.empty()) url += "&seed=" + core::urlEncode(seed);

    const auto resp = core::httpGet(url, kUserAgent, 25);
    if (!resp.ok) {
        const bool auth = (resp.status == 401 || resp.status == 403);
        const std::string msg = auth ? "The service rejected the key."
                              : resp.status == 429 ? "Too many requests: the free limit was reached. Try again in a while."
                              : resp.error;
        std::printf("error\t%d\t%s\n", auth ? 1 : 0, msg.c_str());
        return 0;
    }

    core::json::Value root;
    if (!core::json::parse(resp.body, root) || !root.isObject()) {
        std::puts("error\t0\tThe service sent something unexpected.");
        return 0;
    }

    std::vector<OnlineItem> items;
    if (const auto* data = root.get("data"); data && data->isArray()) {
        for (const auto& x : data->asArray()) {
            const auto* thumbs = x.get("thumbs");
            if (!thumbs || !thumbs->isObject()) continue;
            OnlineItem it;
            it.id = x.getString("id");
            it.thumb = thumbs->getString("large");
            it.full = x.getString("path");
            it.w = x.getInt("dimension_x");
            it.h = x.getInt("dimension_y");
            if (!it.id.empty() && !it.thumb.empty() && !it.full.empty() && isSafeId(it.id)) {
                items.push_back(std::move(it));
            }
        }
    }

    int64_t pages = 1;
    std::string seedOut;
    if (const auto* meta = root.get("meta"); meta && meta->isObject()) {
        pages = std::max<int64_t>(1, meta->getInt("last_page", 1));
        seedOut = meta->getString("seed");
    }

    core::mkdirp(thumbDir);

    // Download thumbnails concurrently in small batches.
    std::vector<std::future<bool>> futs;
    futs.reserve(items.size());
    for (auto& it : items) {
        futs.push_back(std::async(std::launch::async, [&it, &provider, &thumbDir]() {
            const std::string path = thumbDir + "/" + provider + "_" + it.id + ".jpg";
            if (!core::isReadableFile(path)) {
                const auto r = core::httpGet(it.thumb, kUserAgent, 25, 8 * 1024 * 1024);
                if (!r.ok || !core::atomicWrite(path, r.body)) return false;
            }
            it.thumb = path;
            return true;
        }));
    }

    std::printf("pages\t%lld\t%s\n", static_cast<long long>(pages), cleanField(seedOut).c_str());
    for (size_t i = 0; i < items.size(); ++i) {
        if (!futs[i].get()) continue;
        const auto& it = items[i];
        std::printf("%s\t%s\t%s\t%lld\t%lld\t%s\t%s\n",
                    cleanField(it.id).c_str(),
                    cleanField(it.thumb).c_str(),
                    cleanField(it.full).c_str(),
                    static_cast<long long>(it.w),
                    static_cast<long long>(it.h),
                    cleanField(it.author).c_str(),
                    cleanField(it.title).c_str());
    }
    pruneCacheFiles(thumbDir, 500);
    return 0;
}

int onlineDownload(const std::string& provider,
                   const std::string& id,
                   const std::string& url,
                   const std::string& destWithoutExt) {
    (void)provider;
    if (!isSafeId(id)) {
        std::puts("error: bad id");
        return 1;
    }
    const auto resp = core::httpGet(url, kUserAgent, 25, 64 * 1024 * 1024);
    if (!resp.ok) {
        std::printf("error: %s\n", resp.error.c_str());
        return 1;
    }
    const std::string ct = core::toLower(resp.contentType);
    const std::string ext = ct.find("png") != std::string::npos ? ".png"
                          : ct.find("webp") != std::string::npos ? ".webp" : ".jpg";
    const std::string path = destWithoutExt + ext;
    std::string err;
    if (!core::atomicWrite(path, resp.body, 0644, &err)) {
        std::printf("error: %s\n", err.c_str());
        return 1;
    }
    std::puts(path.c_str());
    return 0;
}

int runOnlineCli(int argc, char** argv) {
    if (argc < 1) {
        std::fputs("usage: rei wallpaper-online --search PROVIDER QUERY PAGE WIDTH THUMBDIR [SORT [SEED]]\n"
                   "       rei wallpaper-online --download PROVIDER ID URL DEST_WITHOUT_EXTENSION\n", stderr);
        return 1;
    }
    const std::string sub = argv[0];
    if ((sub == "--search" || sub == "search") && argc >= 6) {
        const int page = std::atoi(argv[3]) > 0 ? std::atoi(argv[3]) : 1;
        const int width = std::atoi(argv[4]) > 0 ? std::atoi(argv[4]) : 1920;
        const std::string sort = argc > 6 ? argv[6] : "toplist";
        const std::string seed = argc > 7 ? argv[7] : "";
        return onlineSearch(argv[1], argv[2], page, width, argv[5], sort, seed);
    }
    if ((sub == "--download" || sub == "download") && argc >= 5) {
        return onlineDownload(argv[1], argv[2], argv[3], argv[4]);
    }
    std::fputs("usage: rei wallpaper-online --search PROVIDER QUERY PAGE WIDTH THUMBDIR [SORT [SEED]]\n"
               "       rei wallpaper-online --download PROVIDER ID URL DEST_WITHOUT_EXTENSION\n", stderr);
    return 1;
}

} // namespace rei::commands::wallpaper
