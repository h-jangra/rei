#pragma once

#include <string>

namespace rei::commands::wallpaper {

int onlineSearch(const std::string& provider,
                 const std::string& query,
                 int page,
                 int width,
                 const std::string& thumbDir,
                 const std::string& sort = "toplist",
                 const std::string& seed = "");

int onlineDownload(const std::string& provider,
                   const std::string& id,
                   const std::string& url,
                   const std::string& destWithoutExt);

// Entry point for `rei wallpaper-online ...`
int runOnlineCli(int argc, char** argv);

} // namespace rei::commands::wallpaper
