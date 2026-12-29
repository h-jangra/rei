#include "core/http.h"
#include "core/filesystem.h"
#include "core/process.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace rei::core {

namespace {

constexpr const char* kMetaMarker = "\n__REI_HTTP_META__:";
constexpr size_t kMetaSlack = 4096;

} // namespace

bool isHttpUrl(const std::string& url) {
    const std::string lower = toLower(url);
    return lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0;
}

HttpResponse httpGet(const std::string& url, const std::string& userAgent, long timeoutSecs, size_t maxBytes) {
    HttpResponse res;
    if (!isHttpUrl(url)) {
        res.error = "Unsupported address.";
        return res;
    }

    const long effTimeout = timeoutSecs > 0 ? timeoutSecs : 15;
    const long connectTimeout = std::min<long>(effTimeout, 10);
    // Avoid linking libcurl/OpenSSL into the idle rei shell; curl is already a runtime dep.
    std::vector<std::string> args = {
        "curl", "-sS", "-L", "--compressed",
        "--max-redirs", "8",
        "--proto", "=http,https",
        "--proto-redir", "=http,https",
        "--max-time", std::to_string(effTimeout),
        "--connect-timeout", std::to_string(connectTimeout),
        "-A", userAgent,
        "-w", std::string(kMetaMarker) + "%{http_code}\t%{content_type}\t%{url_effective}",
    };
    if (maxBytes > 0) {
        args.push_back("--max-filesize");
        args.push_back(std::to_string(maxBytes));
    }
    args.push_back("--");
    args.push_back(url);

    const size_t captureLimit = maxBytes > 0 ? maxBytes + kMetaSlack : 64 * 1024 * 1024;
    ProcResult proc = runCapture(args, static_cast<int>((effTimeout + 2) * 1000), "", captureLimit);

    if (proc.stdoutData.size() >= captureLimit && maxBytes > 0) {
        res.tooLarge = true;
        res.error = "The file is too large.";
        return res;
    }

    const size_t marker = proc.stdoutData.rfind(kMetaMarker);
    if (marker != std::string::npos) {
        const std::string meta = proc.stdoutData.substr(marker + std::strlen(kMetaMarker));
        res.body = proc.stdoutData.substr(0, marker);
        const size_t t1 = meta.find('\t');
        const size_t t2 = t1 == std::string::npos ? std::string::npos : meta.find('\t', t1 + 1);
        res.status = std::strtol(meta.c_str(), nullptr, 10);
        if (t1 != std::string::npos) {
            res.contentType = meta.substr(t1 + 1, t2 == std::string::npos ? std::string::npos : t2 - t1 - 1);
            if (t2 != std::string::npos) res.finalUrl = meta.substr(t2 + 1);
        }
    } else {
        res.body = std::move(proc.stdoutData);
    }

    if (proc.exitCode == 63 || (maxBytes > 0 && res.body.size() > maxBytes)) {
        res.tooLarge = true;
        res.error = "The file is too large.";
        return res;
    }
    if (proc.timedOut || proc.exitCode != 0) {
        res.error = "No connection to the service.";
        return res;
    }
    if (res.status >= 400) {
        res.error = "The service answered with an error (" + std::to_string(res.status) + ").";
        return res;
    }
    res.ok = true;
    return res;
}

std::string urlEncode(const std::string& value) {
    std::string out;
    out.reserve(value.size());
    char buf[4];
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') {
            out += static_cast<char>(c);
        } else {
            std::snprintf(buf, sizeof(buf), "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

std::string urlJoin(const std::string& base, const std::string& ref) {
    if (ref.empty()) return base;
    if (isHttpUrl(ref)) return ref;
    const size_t schemeEnd = base.find("://");
    if (schemeEnd == std::string::npos) return ref;
    const std::string scheme = base.substr(0, schemeEnd);
    const size_t authStart = schemeEnd + 3;
    if (ref.rfind("//", 0) == 0) return scheme + ":" + ref;
    const size_t pathStart = base.find('/', authStart);
    const std::string origin = pathStart == std::string::npos ? base : base.substr(0, pathStart);
    if (ref[0] == '/') return origin + ref;
    std::string basePath = pathStart == std::string::npos ? "/" : base.substr(pathStart);
    const size_t q = basePath.find_first_of("?#");
    if (q != std::string::npos) basePath.resize(q);
    const size_t lastSlash = basePath.rfind('/');
    const std::string dir = lastSlash == std::string::npos ? "/" : basePath.substr(0, lastSlash + 1);
    return origin + dir + ref;
}

} // namespace rei::core
