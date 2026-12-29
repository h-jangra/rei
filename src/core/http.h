#pragma once

#include <cstddef>
#include <string>

namespace rei::core {

struct HttpResponse {
    bool ok = false;
    long status = 0;
    std::string body;
    std::string contentType;
    std::string finalUrl;
    std::string error;
    bool tooLarge = false;
};

HttpResponse httpGet(const std::string& url,
                     const std::string& userAgent = "rei/1.0",
                     long timeoutSecs = 15,
                     size_t maxBytes = 0);

std::string urlEncode(const std::string& value);
std::string urlJoin(const std::string& base, const std::string& ref);
bool isHttpUrl(const std::string& url);

} // namespace rei::core
