#include "commands/privacy.h"
#include "core/json.h"

#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <map>
#include <set>
#include <signal.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace rei::commands::privacy {

namespace {

constexpr const char* kNodeType = "PipeWire:Interface:Node";
constexpr const char* kLinkType = "PipeWire:Interface:Link";
constexpr size_t kMaxPendingBytes = 4 * 1024 * 1024;
constexpr size_t kShrinkPendingBytes = 64 * 1024;

// Compact per-object state: retains only fields needed for capture classification,
// discarding params/formats/extra props right after each pw-dump frame is parsed.
struct GraphObj {
    bool isLink = false;
    // Node fields
    bool captureSink = false;
    std::string mediaClass;
    std::string appName;
    std::string nodeName;
    std::string deviceApi;
    std::string deviceClass;
    // Link fields
    bool active = false;
    int64_t srcId = -1;
    int64_t dstId = -1;
};

using Graph = std::map<int64_t, GraphObj>;

volatile sig_atomic_t g_stop = 0;
void onSignal(int) { g_stop = 1; }

std::string cleanName(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    }
    return out;
}

bool isAudioSource(const std::string& mediaClass) {
    return mediaClass == "Audio/Source" ||
           mediaClass == "Audio/Source/Virtual" ||
           mediaClass == "Audio/Duplex";
}

bool isCaptureSinkTrue(const core::json::Object& props) {
    auto it = props.find("stream.capture.sink");
    if (it == props.end()) return false;
    return (it->second.isBool() && it->second.asBool()) ||
           (it->second.isString() && it->second.asString() == "true");
}

void assignIfPresent(const core::json::Object& obj, const char* key, std::string& dst) {
    auto it = obj.find(key);
    if (it != obj.end()) dst = it->second.isString() ? it->second.asString() : "";
}

void updateGraph(Graph& graph, const core::json::Array& changes) {
    for (const auto& entry : changes) {
        if (!entry.isObject()) continue;
        const auto* idVal = entry.get("id");
        if (!idVal || !idVal->isNumber()) continue;
        const int64_t id = idVal->asInt();

        const auto* infoVal = entry.get("info");
        const auto* typeVal = entry.get("type");
        if ((infoVal && infoVal->isNull()) || (typeVal && typeVal->isNull())) {
            graph.erase(id);
            continue;
        }

        auto existing = graph.find(id);
        std::string kind;
        if (typeVal && typeVal->isString()) kind = typeVal->asString();
        else if (existing != graph.end()) kind = existing->second.isLink ? kLinkType : kNodeType;
        if (kind != kNodeType && kind != kLinkType) {
            if (existing != graph.end()) graph.erase(existing);
            continue;
        }

        const bool isLink = (kind == kLinkType);
        auto& obj = (existing != graph.end()) ? existing->second : graph[id];
        if (obj.isLink != isLink) obj = GraphObj{};
        obj.isLink = isLink;

        if (!infoVal || !infoVal->isObject()) continue;
        const auto& info = infoVal->asObject();
        if (isLink) {
            if (auto it = info.find("state"); it != info.end())
                obj.active = it->second.isString() && it->second.asString() == "active";
            if (auto it = info.find("output-node-id"); it != info.end() && it->second.isNumber())
                obj.srcId = it->second.asInt();
            if (auto it = info.find("input-node-id"); it != info.end() && it->second.isNumber())
                obj.dstId = it->second.asInt();
        } else {
            if (auto it = info.find("props"); it != info.end() && it->second.isObject()) {
                const auto& props = it->second.asObject();
                obj.captureSink = isCaptureSinkTrue(props);
                assignIfPresent(props, "media.class", obj.mediaClass);
                assignIfPresent(props, "application.name", obj.appName);
                assignIfPresent(props, "node.name", obj.nodeName);
                assignIfPresent(props, "device.api", obj.deviceApi);
                assignIfPresent(props, "device.class", obj.deviceClass);
            }
        }
    }
}

std::string captureApps(const Graph& graph) {
    static const GraphObj kEmptyNode;
    std::map<int64_t, std::vector<const GraphObj*>> peers;
    for (const auto& [_, obj] : graph) {
        if (!obj.isLink || !obj.active || obj.srcId < 0 || obj.dstId < 0) continue;
        auto srcIt = graph.find(obj.srcId);
        auto dstIt = graph.find(obj.dstId);
        const GraphObj* srcNode = (srcIt != graph.end() && !srcIt->second.isLink) ? &srcIt->second : &kEmptyNode;
        const GraphObj* dstNode = (dstIt != graph.end() && !dstIt->second.isLink) ? &dstIt->second : &kEmptyNode;
        peers[obj.srcId].push_back(dstNode);
        peers[obj.dstId].push_back(srcNode);
    }

    std::set<std::string> apps[3]; // 0=mic, 1=cam, 2=screen
    for (const auto& [id, node] : graph) {
        if (node.isLink || node.captureSink || node.nodeName == "rei") continue;

        auto pIt = peers.find(id);
        std::string name = !node.appName.empty() ? node.appName : node.nodeName;
        if (name.empty()) name = "?";
        name = cleanName(name);

        if (node.mediaClass == "Stream/Input/Audio" && pIt != peers.end()) {
            bool hasAudioSrc = false;
            bool hasMonitor = false;
            for (const GraphObj* peer : pIt->second) {
                if (isAudioSource(peer->mediaClass)) hasAudioSrc = true;
                if (peer->deviceClass == "monitor") hasMonitor = true;
            }
            if (hasAudioSrc && !hasMonitor) apps[0].insert(name);
        } else if (node.mediaClass == "Stream/Input/Video" && pIt != peers.end()) {
            bool hasVideoSrc = false;
            bool isCamera = false;
            for (const GraphObj* peer : pIt->second) {
                if (peer->mediaClass != "Video/Source") continue;
                hasVideoSrc = true;
                if (peer->deviceApi == "v4l2" || peer->deviceApi == "libcamera" ||
                    peer->nodeName.rfind("v4l2_input", 0) == 0 ||
                    peer->nodeName.rfind("libcamera_input", 0) == 0) {
                    isCamera = true;
                }
            }
            if (hasVideoSrc) apps[isCamera ? 1 : 2].insert(name);
        } else if (node.mediaClass == "Stream/Output/Video") {
            apps[2].insert(name);
        }
    }

    std::string out;
    for (int i = 0; i < 3; ++i) {
        if (i > 0) out += '\t';
        bool first = true;
        for (const auto& name : apps[i]) {
            if (!first) out += ", ";
            first = false;
            out += name;
        }
    }
    return out;
}

} // namespace

struct Monitor::Impl {
    Graph graph;
    std::string pending;
    std::string previous;
    bool hasPrevious = false;
};

Monitor::Monitor() = default;
Monitor::~Monitor() = default;
Monitor::Monitor(Monitor&&) noexcept = default;
Monitor& Monitor::operator=(Monitor&&) noexcept = default;

bool Monitor::feed(const char* data, size_t len, std::string& outRow) {
    if (!data || len == 0) return false;
    if (!impl_) impl_ = std::make_unique<Impl>();
    auto& st = *impl_;

    st.pending.append(data, len);
    if (st.pending.size() > kMaxPendingBytes) {
        // Guard against unbounded growth on malformed/stalled pw-dump output.
        st.pending.clear();
        st.pending.shrink_to_fit();
        return false;
    }

    bool changed = false;
    while (!st.pending.empty()) {
        const size_t first = st.pending.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) { st.pending.clear(); break; }
        if (first > 0) st.pending.erase(0, first);

        core::json::Value frame;
        size_t consumed = 0;
        if (!core::json::parsePrefix(st.pending, frame, consumed)) break;
        if (frame.isArray()) {
            updateGraph(st.graph, frame.asArray());
            std::string current = captureApps(st.graph);
            if (!st.hasPrevious || current != st.previous) {
                st.previous = std::move(current);
                st.hasPrevious = true;
                outRow = st.previous;
                changed = true;
            }
        }
        st.pending.erase(0, consumed);
    }
    if (st.pending.empty() && st.pending.capacity() > kShrinkPendingBytes) {
        st.pending.shrink_to_fit();
    }
    return changed;
}

void Monitor::reset() {
    impl_.reset();
}

namespace {

void watchFd(int fd) {
    Monitor mon;
    std::string row;
    char buf[65536];
    while (!g_stop) {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n <= 0) break;
        if (mon.feed(buf, static_cast<size_t>(n), row)) {
            std::puts(row.c_str());
            std::fflush(stdout);
        }
    }
}

} // namespace

int monitor(bool readStdin) {
    g_stop = 0;
    signal(SIGTERM, onSignal);
    signal(SIGINT, onSignal);

    if (readStdin) {
        watchFd(STDIN_FILENO);
        return 0;
    }

    int p[2];
    if (::pipe2(p, O_CLOEXEC) != 0) return 1;
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(p[0]);
        ::close(p[1]);
        return 1;
    }
    if (pid == 0) {
        signal(SIGTERM, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        ::dup2(p[1], STDOUT_FILENO);
        const int nul = ::open("/dev/null", O_WRONLY);
        if (nul >= 0) { ::dup2(nul, STDERR_FILENO); if (nul > 2) ::close(nul); }
        ::close(p[0]);
        ::close(p[1]);
        execlp("pw-dump", "pw-dump", "--monitor", "--no-colors", static_cast<char*>(nullptr));
        _exit(127);
    }
    ::close(p[1]);
    watchFd(p[0]);
    ::close(p[0]);
    ::kill(pid, SIGTERM);
    int status = 0;
    ::waitpid(pid, &status, 0);
    return 0;
}

int runCli(int argc, char** argv) {
    const bool useStdin = (argc > 1 && std::string(argv[1]) == "--stdin");
    return monitor(useStdin);
}

} // namespace rei::commands::privacy
