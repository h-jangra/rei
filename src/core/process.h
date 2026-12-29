#pragma once

#include <string>
#include <vector>

namespace rei::core {

struct ProcResult {
    int exitCode = -1;
    std::string stdoutData;
    std::string stderrData;
    bool timedOut = false;
};

ProcResult runCapture(const std::vector<std::string>& argv,
                      int timeoutMs = 15000,
                      const std::string& stdinData = "",
                      size_t maxBytes = 4 * 1024 * 1024);

bool runDetached(const std::vector<std::string>& argv);
std::string findInPath(const std::string& name);

bool sendIpc(const std::string& command, std::string* reply = nullptr, int timeoutSecs = 2);
void notify(const std::string& summary, const std::string& body, const std::string& icon = "", const std::string& urgency = "");

} // namespace rei::core
