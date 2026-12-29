#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace rei::commands::scheme {

struct ApplyOptions {
    std::string wallpaper;
    std::string mode = "dark";          // dark | light | smart
    std::string schemeType = "scheme-neutral";
    std::string accent;                 // optional #rrggbb
    std::string theme;                  // optional named theme id
    std::string picks[3];               // optional primary/secondary/tertiary accent names
    std::string sourceImage;            // optional palette image override (defaults to wallpaper)
    std::string action = "external";    // external | record | palette-only
};

bool generateFromArgb(uint32_t sourceArgb,
                      const std::string& schemeType,
                      bool isDark,
                      std::map<std::string, std::string>& outRoles);

bool extractSourceColor(const std::string& imagePath,
                        uint32_t& outArgb,
                        std::string& smartSchemeOut,
                        bool& smartIsDarkOut,
                        std::string& err);

int applyPalette(const ApplyOptions& opts);
int generatePreviews(const std::string& mode, const std::string& accent);
int pickAccent(bool asPatternBackground);

// Entry point for `rei scheme ...`
int runCli(int argc, char** argv);

} // namespace rei::commands::scheme
