#pragma once

#include <string>
#include <vector>

namespace rei::commands::webapp {

int cmdCreate(const std::vector<std::string>& urls);
int cmdList();
int cmdRemove(const std::string& id);
int cmdOpen(const std::string& id);

// Entry point for `rei webapp ...`
int runCli(int argc, char** argv);

} // namespace rei::commands::webapp
