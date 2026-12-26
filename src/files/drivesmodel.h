// The removable drives `lsblk -P` reports: pure parsing, so the grouping can be checked without lsblk or udisks running.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace drivesm {

struct Drive {
    std::string label, device;  // device: the disk itself (/dev/sda), partitions: its filesystems
    std::vector<std::string> partitions;
    std::vector<std::pair<std::string, std::string>> mounts;  // block device -> mount point
    std::string mountpoint() const { return mounts.empty() ? std::string{} : mounts.front().second; }
};

std::string unescape(const std::string& s) {  // lsblk -P writes \xNN for spaces and quotes
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 3 < s.size() && s[i + 1] == 'x') { out += static_cast<char>(std::strtol(s.substr(i + 2, 2).c_str(), nullptr, 16)); i += 3; }
        else out += s[i];
    }
    return out;
}

// One drive per disk: a stick with three partitions is one drive (like the drives of the shell).
std::vector<Drive> parse(const std::string& text) {
    std::vector<std::map<std::string, std::string>> rows;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        std::map<std::string, std::string> kv;
        size_t i = 0;
        while (i < line.size()) {
            const size_t eq = line.find("=\"", i);
            if (eq == std::string::npos) break;
            const size_t end = line.find('"', eq + 2);
            if (end == std::string::npos) break;
            size_t ks = line.rfind(' ', eq);
            ks = ks == std::string::npos || ks < i ? i : ks + 1;
            kv[line.substr(ks, eq - ks)] = unescape(line.substr(eq + 2, end - eq - 2));
            i = end + 1;
        }
        if (!kv.empty()) rows.push_back(std::move(kv));
    }
    std::map<std::string, std::string> modelOf;  // disk path -> model, for drives without a volume label
    for (const auto& kv : rows) {
        const auto type = kv.find("TYPE");
        if (type != kv.end() && type->second == "disk") {
            const auto model = kv.find("MODEL");
            modelOf[kv.at("PATH")] = model != kv.end() ? model->second : "";
        }
    }
    std::vector<Drive> out;
    std::map<std::string, unsigned long long> biggest;  // the biggest partition names the drive
    for (const auto& kv : rows) {
        const auto get = [&](const char* k) { const auto it = kv.find(k); return it == kv.end() ? std::string{} : it->second; };
        const std::string type = get("TYPE"), fs = get("FSTYPE");
        if ((type != "part" && type != "disk") || fs.empty() || fs == "swap" || fs == "crypto_LUKS" ||
            (fs.size() > 7 && fs.compare(fs.size() - 7, 7, "_member") == 0))
            continue;
        if (get("RM") != "1" && get("HOTPLUG") != "1") continue;  // fixed disks are not listed
        std::string partType = get("PARTTYPE");
        for (char& c : partType) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (partType == "c12a7328-f81f-11d2-ba4b-00a0c93ec93b" || partType == "0xef" || partType == "ef") continue;  // the EFI system partition (GPT or MBR)
        const std::string disk = type == "part" && !get("PKNAME").empty() ? get("PKNAME") : get("PATH");
        auto it = std::find_if(out.begin(), out.end(), [&](const Drive& d) { return d.device == disk; });
        if (it == out.end()) { out.push_back(Drive{{}, disk, {}, {}}); it = out.end() - 1; }
        it->partitions.push_back(get("PATH"));
        const std::string mount = get("MOUNTPOINT");
        if (!mount.empty() && mount != "[SWAP]") it->mounts.emplace_back(get("PATH"), mount);
        const unsigned long long size = std::strtoull(get("SIZE").c_str(), nullptr, 10);
        if (size >= biggest[disk]) {
            biggest[disk] = size;
            if (!get("LABEL").empty()) it->label = get("LABEL");
        }
    }
    for (Drive& d : out) {
        if (!d.label.empty()) continue;
        const auto model = modelOf.find(d.device);
        d.label = model != modelOf.end() && !model->second.empty() ? model->second : d.device.substr(d.device.rfind('/') + 1);
    }
    return out;
}

}  // namespace drivesm
