#pragma once

#include <string>

namespace rei::commands::screenshot {

int run(const std::string& mode,
        const std::string& accent = "#ffffff",
        const std::string& folder = "-",
        bool copyToClipboard = true);

// Entry point for `rei screenshot-run ...`
int runCli(int argc, char** argv);

} // namespace rei::commands::screenshot
