#pragma once

#include <map>
#include <string>
#include <vector>

namespace rei::commands::named_scheme {

struct ThemeData {
    std::string id;
    std::string name;
    std::string source; // "builtin" or "user"
    std::string filePath;
    std::map<std::string, std::string> surface[2]; // 0 = dark, 1 = light
    std::map<std::string, std::string> accents[2];
    std::string defaults[3]; // primary, secondary, tertiary
};

bool validateFile(const std::string& path, ThemeData* outData, std::vector<std::string>& errors);
std::map<std::string, ThemeData> discover();
std::map<std::string, std::string> computeRoles(const ThemeData& theme,
                                                const std::string& mode,
                                                const std::vector<std::string>& picks = {});
std::string formatColorsJson(const std::map<std::string, std::string>& roles);

// CLI handlers (return process exit code).
int cmdList(const std::string& mode);
int cmdValidate(const std::string& filePath);
int cmdImport(const std::string& filePath);
int cmdAccents(const std::string& id, const std::string& mode);
int cmdApply(const std::string& id,
             const std::string& mode,
             const std::vector<std::string>& picks,
             const std::string& outOverride = "");

// Entry point for `rei named-scheme ...`
int runCli(int argc, char** argv);

} // namespace rei::commands::named_scheme
