// Turning a typed custom command into an argument list: quotes and backslashes are read the way a shell reads
// them, %f (or %F, %u, %U, as desktop Exec lines write it) stands for the file, and the file is added at the end
// when the command has none. No shell is ever run.
#pragma once

#include <cctype>
#include <string>
#include <vector>

namespace openwith {

struct Parsed {
    std::vector<std::string> argv;
    std::string error;  // empty when the command could be read
};

inline Parsed parse(const std::string& command, const std::string& path) {
    Parsed out;
    std::vector<std::string> words;
    std::string word;
    bool started = false;
    char quote = 0;
    for (size_t i = 0; i < command.size(); ++i) {
        const char c = command[i];
        if (c == '\0' || c == '\n' || c == '\r') { out.error = "The command has an invalid character"; return out; }
        if (quote) {
            if (c == quote) { quote = 0; started = true; }
            else if (c == '\\' && quote == '"' && i + 1 < command.size()) { word += command[++i]; started = true; }
            else { word += c; started = true; }
        } else if (c == '\'' || c == '"') {
            quote = c;
            started = true;
        } else if (c == '\\') {
            if (i + 1 >= command.size()) { out.error = "The command ends with a backslash"; return out; }
            word += command[++i];
            started = true;
        } else if (std::isspace(static_cast<unsigned char>(c))) {
            if (started) { words.push_back(std::move(word)); word.clear(); started = false; }
        } else {
            word += c;
            started = true;
        }
    }
    if (quote) { out.error = "A quote is not closed"; return out; }
    if (started) words.push_back(std::move(word));
    if (words.empty()) { out.error = "The command is empty"; return out; }
    bool used = false;
    for (std::string& w : words) {
        std::string replaced;
        for (size_t i = 0; i < w.size();) {
            const bool file = w.compare(i, 2, "%f") == 0 || w.compare(i, 2, "%F") == 0 ||
                              w.compare(i, 2, "%u") == 0 || w.compare(i, 2, "%U") == 0;
            if (file) { replaced += path; i += 2; used = true; }
            else replaced += w[i++];
        }
        w = std::move(replaced);
    }
    if (!used) words.push_back(path);
    out.argv = std::move(words);
    return out;
}

}  // namespace openwith
