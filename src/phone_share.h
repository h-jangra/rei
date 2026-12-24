// Phone Share: the files a phone sends over the local network, and the small HTTP server that receives them.
// The name rules and the multipart reader are pure, so they are tested alone (tests/phone/).
// The server is one listening socket on a LAN address, a thread per connection, and a session token required in every path.
#pragma once

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace phone_share {

// The name an uploaded file may be saved under: the base name only, no control characters, never "." or ".." or empty.
inline std::string safeName(const std::string& raw) {
    const size_t slash = raw.find_last_of("/\\");
    const std::string base = slash == std::string::npos ? raw : raw.substr(slash + 1);
    std::string out;
    for (const char c : base) {
        const unsigned char ch = static_cast<unsigned char>(c);
        if (ch >= 0x20 && ch != 0x7f) out += c;
    }
    const size_t first = out.find_first_not_of(' '), last = out.find_last_not_of(' ');
    out = first == std::string::npos ? "" : out.substr(first, last - first + 1);
    if (out.empty() || out == "." || out == "..") return "file";
    if (out.size() <= 200) return out;
    // Too long for a file system: keep the extension and whole UTF-8 characters.
    const size_t dot = out.find_last_of('.');
    const std::string ext = dot != std::string::npos && dot > 0 && out.size() - dot <= 16 ? out.substr(dot) : "";
    std::string cut = out.substr(0, 200 - ext.size());
    while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xc0) == 0x80) cut.pop_back();
    if (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xc0) == 0xc0) cut.pop_back();
    return cut + ext;
}

// The n-th name tried for a file, so a second upload never overwrites the first:
// "photo.jpg", "photo (1).jpg", "photo (2).jpg" (the extension stays at the end; a dotfile has none).
inline std::string candidateName(const std::string& name, int attempt) {
    if (attempt <= 0) return name;
    const std::string suffix = " (" + std::to_string(attempt) + ")";
    const size_t dot = name.find_last_of('.');
    if (dot == std::string::npos || dot == 0) return name + suffix;
    return name.substr(0, dot) + suffix + name.substr(dot);
}

// The boundary of a multipart/form-data Content-Type ("multipart/form-data; boundary=----abc"), or "" if it is not one.
inline std::string boundaryFromType(const std::string& type) {
    std::string lower = type;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.rfind("multipart/form-data", 0) != 0) return "";
    const size_t at = lower.find("boundary=");
    if (at == std::string::npos) return "";
    std::string value = type.substr(at + 9);
    if (const size_t semi = value.find(';'); semi != std::string::npos) value.resize(semi);
    const size_t first = value.find_first_not_of(" \""), last = value.find_last_not_of(" \"");
    return first == std::string::npos ? "" : value.substr(first, last - first + 1);
}

// Reads a multipart/form-data body as it arrives, in pieces of any size (a boundary may be split across two reads):
// part() with the file name of each part, data() with its bytes, end() when the part is complete.
class Multipart {
public:
    using PartFn = std::function<void(const std::string& filename)>;
    using DataFn = std::function<void(const char* bytes, size_t size)>;
    using EndFn = std::function<void()>;

    Multipart(std::string boundary, PartFn part, DataFn data, EndFn end)
        : delim_("\r\n--" + boundary), buf_("\r\n"), part_(std::move(part)), data_(std::move(data)), end_(std::move(end)) {}

    bool feed(const char* bytes, size_t size) {
        if (failed_ || done_) return !failed_;
        buf_.append(bytes, size);
        return step();
    }
    // True when the closing boundary was read: every part is complete.
    bool finish() const { return !failed_ && done_; }

private:
    enum State { Headers, Body, After };
    bool fail() { failed_ = true; return false; }
    void emit(const char* p, size_t n) { if (n > 0 && data_) data_(p, n); }

    bool step() {
        for (;;) {
            if (state_ == Headers) {
                const size_t h = buf_.find("\r\n\r\n");
                if (h == std::string::npos) {
                    if (buf_.size() > 16384) return fail();  // headers that never end
                    return true;
                }
                const std::string head = buf_.substr(0, h);
                buf_.erase(0, h + 4);
                std::string name;
                for (size_t at = 0; at < head.size();) {
                    const size_t eol = head.find("\r\n", at);
                    const std::string line = head.substr(at, eol == std::string::npos ? std::string::npos : eol - at);
                    if (const size_t f = line.find("filename=\""); f != std::string::npos) {
                        const size_t b = f + 10, e = line.find('"', b);
                        if (e != std::string::npos) name = line.substr(b, e - b);
                    }
                    if (eol == std::string::npos) break;
                    at = eol + 2;
                }
                if (part_) part_(name);
                state_ = Body;
            } else if (state_ == Body) {
                const size_t at = buf_.find(delim_);
                if (at == std::string::npos) {
                    const size_t keep = delim_.size() - 1;  // the last bytes may be the start of a boundary
                    if (buf_.size() > keep) {
                        emit(buf_.data(), buf_.size() - keep);
                        buf_.erase(0, buf_.size() - keep);
                    }
                    return true;
                }
                emit(buf_.data(), at);
                buf_.erase(0, at + delim_.size());
                state_ = After;
            } else {
                if (buf_.size() < 2) return true;
                if (end_) end_();
                state_ = Headers;
                if (buf_[0] == '-' && buf_[1] == '-') {
                    done_ = true;
                    buf_.clear();
                    return true;
                }
                if (buf_[0] != '\r' || buf_[1] != '\n') return fail();
                buf_.erase(0, 2);
            }
        }
    }

    std::string delim_, buf_;
    PartFn part_;
    DataFn data_;
    EndFn end_;
    State state_ = Headers;
    bool failed_ = false, done_ = false;
};

// The input-hook chain of an nftables ruleset - the text of /etc/nftables.conf (which the nftables service loads
// at boot and anyone can read, unlike the live ruleset, which needs root). found is false when no chain hooks
// input; portAccepted says that chain already accepts the sharing port. The allow command for the user is built
// from this, so it names the chain that actually exists instead of assuming "inet filter input".
struct NftInput {
    bool found = false;
    std::string family, table, chain;
    bool portAccepted = false;
};

inline NftInput nftInput(const std::string& ruleset, int port) {
    NftInput out;
    std::string family, table, chain;
    bool inInput = false;
    auto word = [](const std::string& s, size_t i) {  // the i-th word of s, trailing braces stripped
        std::istringstream ss(s);
        for (std::string w; ss >> w;)
            if (i-- == 0) { while (!w.empty() && (w.back() == '{' || w.back() == '}')) w.pop_back(); return w; }
        return std::string();
    };
    auto acceptsPort = [&](const std::string& s) {
        if (port <= 0) return false;
        const std::string needle = "dport " + std::to_string(port);
        for (size_t at = s.find(needle); at != std::string::npos; at = s.find(needle, at + 1)) {
            const size_t e = at + needle.size();
            if ((e >= s.size() || !std::isdigit(static_cast<unsigned char>(s[e]))) && s.find("accept", e) != std::string::npos) return true;
        }
        return false;
    };
    std::istringstream in(ruleset);
    for (std::string raw; std::getline(in, raw);) {
        const size_t b = raw.find_first_not_of(" \t");
        const std::string t = b == std::string::npos ? "" : raw.substr(b);
        if (t.rfind("table ", 0) == 0) { family = word(t, 1); table = word(t, 2); chain.clear(); inInput = false; }
        else if (t.rfind("chain ", 0) == 0) { chain = word(t, 1); inInput = false; }
        if (!chain.empty() && t.find("hook input") != std::string::npos && !out.found) {
            out = {true, family, table, chain, false};
            inInput = true;
        }
        if (inInput && acceptsPort(t)) out.portAccepted = true;
        if (t == "}") { chain.clear(); inInput = false; }
    }
    return out;
}

// The HTTP server of Phone Share: the page, its files and colors (GET) and one upload (POST), all under /<token>/.
class ShareServer {
public:
    struct Active {
        std::string name;
        uint64_t received = 0, total = 0;
    };
    struct Snapshot {
        bool running = false;
        std::string url, error, token;
        uint16_t port = 0;
        int saved = 0;
        unsigned long revision = 0;  // changes on every upload byte or file: the page redraws when it differs
        std::vector<Active> active;
        std::vector<std::pair<std::string, uint64_t>> recent;              // the last files saved, newest first
        std::vector<std::pair<uint64_t, std::string>> files;              // the files offered to the phone (id, path)
        std::string clipFromPhone;                                        // text the phone sent to this computer's clipboard
        unsigned long clipSeq = 0;                                        // grows on every clipFromPhone: the page applies each new one once
        unsigned long pageViews = 0;                                      // times the phone opened the page (a blocked port shows as none)
    };

    ShareServer() = default;
    ~ShareServer() { stop(); }
    ShareServer(const ShareServer&) = delete;
    ShareServer& operator=(const ShareServer&) = delete;

    // page: the HTML the phone opens; every "{{TOKEN}}" in it becomes the session token.
    // bindAddr: empty listens on every interface (the URL shows the LAN address), the tests pass 127.0.0.1.
    // port 0: any free port.
    bool start(const std::string& destDir, const std::string& page, const std::string& bindAddr = "", uint16_t port = 0) {
        stop();
        auto st = std::make_shared<State>();
        st->dest = destDir;
        st->page = page;
        state_ = st;
        const std::string host = bindAddr.empty() ? lanAddress() : bindAddr;  // the address the URL names
        if (host.empty()) return fail(st, "Not on a local network");
        mkdir(destDir.c_str(), 0755);  // (it exists in practice: the shell's Files expect it)
        const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) return fail(st, std::strerror(errno));
        const int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        sockaddr_in sa{};
        sa.sin_family = AF_INET;
        sa.sin_port = htons(port);  // 0: a free port of its own, printed in the QR code
        if (bindAddr.empty()) sa.sin_addr.s_addr = htonl(INADDR_ANY);  // every interface: the phone may reach another one than the first
        else if (inet_pton(AF_INET, bindAddr.c_str(), &sa.sin_addr) != 1) {
            close(fd);
            return fail(st, "Bad address");
        }
        if (bind(fd, reinterpret_cast<sockaddr*>(&sa), sizeof sa) != 0 || listen(fd, 16) != 0) {
            const int e = errno;
            const std::string why = e == EADDRINUSE ? "Port in use" : std::strerror(e);
            close(fd);
            return fail(st, why);
        }
        socklen_t len = sizeof sa;
        getsockname(fd, reinterpret_cast<sockaddr*>(&sa), &len);
        std::string token;
        if (!randomToken(token)) {
            close(fd);
            return fail(st, "No random numbers");
        }
        st->listenFd = fd;
        st->token = token;
        st->port = ntohs(sa.sin_port);
        st->url = "http://" + host + ":" + std::to_string(st->port) + "/" + token + "/";
        try {
            accept_ = std::thread([st] { acceptLoop(st); });
        } catch (const std::system_error&) {
            close(fd);
            st->listenFd = -1;
            return fail(st, "Could not start");
        }
        return true;
    }

    void stop() {
        // shortcut: an upload in flight is not waited for; if the shell exits mid upload its hidden temp file stays in the
        // destination folder. Upgrade to joining the handlers with a deadline if that ever matters.
        if (!state_) return;
        state_->running = false;
        if (const int fd = state_->listenFd; fd >= 0) {
            shutdown(fd, SHUT_RDWR);  // wakes the accept()
            if (accept_.joinable()) accept_.join();
            close(fd);
            state_->listenFd = -1;
        } else if (accept_.joinable()) {
            accept_.join();
        }
        state_.reset();
    }

    bool running() const { return state_ && state_->running; }

    Snapshot snapshot() const {
        Snapshot s;
        if (!state_) return s;
        std::lock_guard lock(state_->m);
        s.running = state_->running;
        s.url = state_->url;
        s.error = state_->error;
        s.token = state_->token;
        s.port = state_->port;
        s.saved = state_->saved;
        s.revision = state_->revision;
        for (const auto& [id, a] : state_->active) s.active.push_back(a);
        for (const auto& [id, path] : state_->files) s.files.emplace_back(id, path);
        s.recent = state_->recent;
        s.clipFromPhone = state_->clipFromPhone;
        s.clipSeq = state_->clipSeq;
        s.pageViews = state_->pageViews;
        return s;
    }

    // The files offered to the phone: the page adds them, the phone downloads them by id (never by path).
    uint64_t addFile(const std::string& path) {
        if (!state_ || !state_->running) return 0;
        std::lock_guard lock(state_->m);
        const uint64_t id = state_->nextFile++;
        state_->files[id] = path;
        state_->revision++;
        return id;
    }
    bool removeFile(uint64_t id) {
        if (!state_ || !state_->running) return false;
        std::lock_guard lock(state_->m);
        const bool gone = state_->files.erase(id) > 0;
        if (gone) state_->revision++;
        return gone;
    }
    void clearFiles() {
        if (!state_ || !state_->running) return;
        std::lock_guard lock(state_->m);
        state_->files.clear();
        state_->revision++;
    }

    // This computer's clipboard text, for the phone page to show (GET /<token>/clip). The page sets it from the
    // real clipboard on its own thread; the server only stores and serves it.
    void setClip(std::string text) {
        if (!state_ || !state_->running) return;
        std::lock_guard lock(state_->m);
        if (text != state_->clip) state_->clip = std::move(text);
    }

    // The page's colors as JSON: the page reads them again (GET /<token>/theme) so it follows the shell theme.
    // The text is the caller's (built on the main thread), stored as is and sent back untouched.
    void setTheme(std::string json) {
        if (!state_) return;
        std::lock_guard lock(state_->m);
        state_->theme = std::move(json);
    }

    // Every IPv4 address a phone could try, the interface of the default route first, then the others.
    static std::vector<std::string> localAddresses() {
        std::string best;
        if (FILE* f = std::fopen("/proc/net/route", "r")) {
            char line[256];
            std::fgets(line, sizeof line, f);  // header
            while (std::fgets(line, sizeof line, f)) {
                char name[64];
                unsigned dest = 0, gw = 0;
                if (std::sscanf(line, "%63s %x %x", name, &dest, &gw) == 3 && dest == 0 && gw != 0) {
                    best = name;
                    break;
                }
            }
            std::fclose(f);
        }
        std::vector<std::string> first, rest;
        if (ifaddrs* ifa = nullptr; getifaddrs(&ifa) == 0) {
            for (ifaddrs* p = ifa; p; p = p->ifa_next) {
                if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET) continue;
                if (!(p->ifa_flags & IFF_UP) || (p->ifa_flags & IFF_LOOPBACK)) continue;
                char buf[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(p->ifa_addr)->sin_addr, buf, sizeof buf);
                const std::string ip = buf;
                if (ip.rfind("169.254.", 0) == 0) continue;  // link-local: no phone can reach it
                auto& out = p->ifa_name && best == p->ifa_name ? first : rest;
                if (std::find(first.begin(), first.end(), ip) == first.end() && std::find(rest.begin(), rest.end(), ip) == rest.end())
                    out.push_back(ip);
            }
            freeifaddrs(ifa);
        }
        first.insert(first.end(), rest.begin(), rest.end());
        return first;
    }
    static std::string lanAddress() {
        const std::vector<std::string> all = localAddresses();
        return all.empty() ? "" : all.front();
    }

private:
    static constexpr uint64_t kMaxUpload = 32ull << 30;  // a request larger than this is refused
    static constexpr uint64_t kMaxClip = 1u << 20;       // clipboard text is small; a plain field never needs more

    struct State {
        std::atomic<bool> running{true};
        std::atomic<int> live{0};  // connections handled now: a LAN peer cannot make the shell start threads without end
        int listenFd = -1;
        std::string dest, token, page;
        std::string theme;  // the page's colors as JSON, served at /<token>/theme
        uint16_t port = 0;
        mutable std::mutex m;
        std::string url, error;
        int saved = 0;
        unsigned long revision = 0;
        uint64_t nextId = 0, nextFile = 1;
        std::map<uint64_t, Active> active;
        std::map<uint64_t, std::string> files;  // what the phone may download: id -> path on this computer
        std::vector<std::pair<std::string, uint64_t>> recent;
        std::string clip;           // this computer's clipboard text, served at /<token>/clip
        std::string clipFromPhone;  // what the phone posted there, for the page to put on the real clipboard
        unsigned long clipSeq = 0;
        unsigned long pageViews = 0;
    };

    std::shared_ptr<State> state_;
    std::thread accept_;

    static bool fail(const std::shared_ptr<State>& st, const std::string& why) {
        std::lock_guard lock(st->m);
        st->error = why;
        st->running = false;
        return false;
    }

    static bool randomToken(std::string& out) {
        unsigned char bytes[16] = {};
        const int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
        if (fd < 0) return false;
        size_t got = 0;
        while (got < sizeof bytes) {
            const ssize_t n = read(fd, bytes + got, sizeof bytes - got);
            if (n <= 0) {
                if (n < 0 && errno == EINTR) continue;
                close(fd);
                return false;
            }
            got += static_cast<size_t>(n);
        }
        close(fd);
        static const char* hex = "0123456789abcdef";
        out.clear();
        for (const unsigned char b : bytes) {
            out += hex[b >> 4];
            out += hex[b & 15];
        }
        return true;
    }

    static constexpr int kMaxLive = 32;  // a phone sends a few files at a time; beyond this the LAN is flooding, not sharing

    static void acceptLoop(std::shared_ptr<State> st) {
        while (st->running) {
            sockaddr_in peer{};
            socklen_t len = sizeof peer;
            const int fd = accept4(st->listenFd, reinterpret_cast<sockaddr*>(&peer), &len, SOCK_CLOEXEC);
            if (fd < 0) {
                if (errno == EINTR) continue;
                break;  // the listener was shut down by stop()
            }
            if (st->live.fetch_add(1) >= kMaxLive) {  // no thread past the cap: the extra connection is simply dropped
                st->live.fetch_sub(1);
                close(fd);
                continue;
            }
            try {
                std::thread([st, fd] { handle(st, fd); st->live.fetch_sub(1); }).detach();
            } catch (const std::system_error&) {  // out of threads: this connection is dropped, the shell is not
                st->live.fetch_sub(1);
                close(fd);
            }
        }
    }

    static bool sendAll(int fd, const char* data, size_t size) {
        size_t off = 0;
        while (off < size) {
            const ssize_t n = send(fd, data + off, size - off, MSG_NOSIGNAL);  // (no SIGPIPE when the phone drops)
            if (n < 0) {
                if (errno == EINTR) continue;
                return false;
            }
            off += static_cast<size_t>(n);
        }
        return true;
    }
    static bool sendAll(int fd, const std::string& data) { return sendAll(fd, data.data(), data.size()); }

    static std::string jsonEsc(const std::string& s) {
        std::string o;
        for (const char ch : s) {
            const unsigned char c = static_cast<unsigned char>(ch);
            if (c == '"' || c == '\\') { o += '\\'; o += ch; }
            else if (c < 0x20) { char t[8]; std::snprintf(t, sizeof t, "\\u%04x", c); o += t; }
            else o += ch;
        }
        return o;
    }
    static std::string baseName(const std::string& path) {
        const size_t slash = path.find_last_of('/');
        return slash == std::string::npos ? path : path.substr(slash + 1);
    }

    static void reply(int fd, int code, const std::string& body, const char* type = "text/plain; charset=utf-8") {
        const char* reason = code == 200 ? "OK" : code == 400 ? "Bad Request" : code == 403 ? "Forbidden"
                           : code == 404 ? "Not Found" : code == 411 ? "Length Required" : code == 413 ? "Payload Too Large"
                           : code == 415 ? "Unsupported Media Type" : code == 431 ? "Request Header Fields Too Large" : "Error";
        sendAll(fd, "HTTP/1.1 " + std::to_string(code) + " " + reason + "\r\nContent-Type: " + type +
                        "\r\nContent-Length: " + std::to_string(body.size()) +
                        "\r\nConnection: close\r\nCache-Control: no-store\r\n\r\n" + body);
    }

    static void lower(std::string& s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    }
    static void trim(std::string& s) {
        const size_t first = s.find_first_not_of(" \t"), last = s.find_last_not_of(" \t");
        s = first == std::string::npos ? "" : s.substr(first, last - first + 1);
    }

    static void handle(std::shared_ptr<State> st, int fd) {
        timeval tv{60, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        std::string head;
        char buf[65536];
        while (head.find("\r\n\r\n") == std::string::npos) {
            if (head.size() > 16384) {
                reply(fd, 431, "Too many headers");
                close(fd);
                return;
            }
            const ssize_t n = recv(fd, buf, sizeof buf, 0);
            if (n <= 0) {
                close(fd);
                return;
            }
            head.append(buf, static_cast<size_t>(n));
        }
        const size_t end = head.find("\r\n\r\n");
        std::string rest = head.substr(end + 4);
        head.resize(end);
        const size_t eol = head.find("\r\n");
        const std::string line = head.substr(0, eol);
        const size_t sp1 = line.find(' '), sp2 = sp1 == std::string::npos ? sp1 : line.find(' ', sp1 + 1);
        if (sp1 == std::string::npos || sp2 == std::string::npos) {
            reply(fd, 400, "Bad request");
            close(fd);
            return;
        }
        const std::string method = line.substr(0, sp1), path = line.substr(sp1 + 1, sp2 - sp1 - 1);
        std::map<std::string, std::string> headers;
        for (size_t at = eol + 2; at < head.size();) {
            const size_t next = head.find("\r\n", at);
            const std::string l = head.substr(at, next == std::string::npos ? std::string::npos : next - at);
            if (const size_t colon = l.find(':'); colon != std::string::npos) {
                std::string k = l.substr(0, colon), v = l.substr(colon + 1);
                lower(k);
                trim(v);
                headers[k] = v;
            }
            if (next == std::string::npos) break;
            at = next + 2;
        }
        const std::string prefix = "/" + st->token + "/";
        if (path.rfind(prefix, 0) != 0) {  // the token is the only key: a wrong path gets nothing
            reply(fd, 403, "Wrong address");
            close(fd);
            return;
        }
        const std::string route = path.substr(prefix.size());
        if (method == "GET" && (route.empty() || route == "index.html")) {
            { std::lock_guard lock(st->m); st->pageViews++; }
            std::string page = st->page;
            for (size_t at = page.find("{{TOKEN}}"); at != std::string::npos; at = page.find("{{TOKEN}}", at + st->token.size()))
                page.replace(at, 9, st->token);
            reply(fd, 200, page, "text/html; charset=utf-8");
        } else if (method == "GET" && route == "list") {
            std::string json = "[";
            bool first = true;
            std::lock_guard lock(st->m);
            for (const auto& [id, path] : st->files) {
                struct stat sb{};
                if (stat(path.c_str(), &sb) != 0 || !S_ISREG(sb.st_mode)) continue;
                if (!first) json += ',';
                first = false;
                json += "{\"id\":" + std::to_string(id) + ",\"name\":\"" + jsonEsc(baseName(path)) +
                        "\",\"size\":" + std::to_string(static_cast<uint64_t>(sb.st_size)) + "}";
            }
            json += "]";
            reply(fd, 200, json, "application/json");
        } else if (method == "GET" && route == "theme") {
            std::string theme;
            {
                std::lock_guard lock(st->m);
                theme = st->theme;
            }
            reply(fd, 200, theme.empty() ? "{}" : theme, "application/json");
        } else if (method == "GET" && route == "clip") {
            std::string clip;
            {
                std::lock_guard lock(st->m);
                clip = st->clip;
            }
            reply(fd, 200, "{\"text\":\"" + jsonEsc(clip) + "\"}", "application/json");
        } else if (method == "POST" && route == "clip") {
            const auto lengthAt = headers.find("content-length");
            if (lengthAt == headers.end()) {
                reply(fd, 411, "Expected a length");
            } else {
                const uint64_t length = std::strtoull(lengthAt->second.c_str(), nullptr, 10);
                if (length > kMaxClip) {
                    reply(fd, 413, "Too large");
                } else {
                    std::string text = rest.substr(0, static_cast<size_t>(length));
                    while (text.size() < length) {
                        const ssize_t n = recv(fd, buf, static_cast<size_t>(std::min<uint64_t>(sizeof buf, length - text.size())), 0);
                        if (n <= 0) break;
                        text.append(buf, static_cast<size_t>(n));
                    }
                    if (text.size() == length) {
                        std::lock_guard lock(st->m);
                        st->clipFromPhone = std::move(text);
                        st->clipSeq++;
                        reply(fd, 200, "OK");
                    } else reply(fd, 400, "Incomplete");
                }
            }
        } else if (method == "GET" && route.rfind("file/", 0) == 0) {
            serveFile(st, fd, route.substr(5));
        } else if (method == "POST" && route.rfind("upload", 0) == 0) {
            upload(st, fd, path, headers, rest, buf, sizeof buf);
        } else {
            reply(fd, 404, "Not found");
        }
        close(fd);
    }

    // A file offered to the phone, by id: the path never comes from the request, so it cannot walk outside the list.
    static void serveFile(const std::shared_ptr<State>& st, int fd, const std::string& idText) {
        const uint64_t id = std::strtoull(idText.c_str(), nullptr, 10);
        std::string path;
        {
            std::lock_guard lock(st->m);
            if (const auto it = st->files.find(id); it != st->files.end()) path = it->second;
        }
        struct stat sb{};
        const int in = path.empty() ? -1 : open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (in < 0 || fstat(in, &sb) != 0 || !S_ISREG(sb.st_mode)) {
            if (in >= 0) close(in);
            reply(fd, 404, "Not found");
            return;
        }
        std::string name = baseName(path);
        for (char& ch : name)
            if (ch == '"' || ch == '\r' || ch == '\n') ch = '_';  // it goes into a header
        std::string ext = name.find_last_of('.') == std::string::npos ? "" : name.substr(name.find_last_of('.') + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        static const std::map<std::string, std::string> types = {
            {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"png", "image/png"}, {"gif", "image/gif"}, {"webp", "image/webp"},
            {"pdf", "application/pdf"}, {"mp4", "video/mp4"}, {"mp3", "audio/mpeg"},
            {"txt", "text/plain; charset=utf-8"}, {"md", "text/markdown; charset=utf-8"}, {"zip", "application/zip"}};
        const auto type = types.find(ext);
        if (!sendAll(fd, "HTTP/1.1 200 OK\r\nContent-Type: " + (type == types.end() ? "application/octet-stream" : type->second) +
                              "\r\nContent-Length: " + std::to_string(static_cast<uint64_t>(sb.st_size)) +
                              "\r\nContent-Disposition: attachment; filename=\"" + name +
                              "\"\r\nConnection: close\r\nCache-Control: no-store\r\n\r\n")) {
            close(in);
            return;
        }
        char buf[65536];
        for (;;) {
            const ssize_t n = read(in, buf, sizeof buf);
            if (n == 0) break;
            if (n < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (!sendAll(fd, buf, static_cast<size_t>(n))) break;
        }
        close(in);
    }

    static void upload(const std::shared_ptr<State>& st, int fd, const std::string& path,
                       const std::map<std::string, std::string>& headers, std::string rest,
                       char* buf, size_t bufsize) {
        const auto type = headers.find("content-type"), lengthAt = headers.find("content-length");
        const std::string boundary = type == headers.end() ? "" : boundaryFromType(type->second);
        if (boundary.empty()) {
            reply(fd, 415, "Expected multipart/form-data");
            return;
        }
        if (lengthAt == headers.end()) {
            reply(fd, 411, "Expected a length");
            return;
        }
        const uint64_t length = std::strtoull(lengthAt->second.c_str(), nullptr, 10);
        if (length == 0 || length > kMaxUpload) {
            reply(fd, 413, "Too large");
            return;
        }
        uint64_t expected = 0;  // the file size the page says (only for the progress bar: never trusted)
        if (const size_t q = path.find("?size="); q != std::string::npos)
            expected = std::strtoull(path.c_str() + q + 6, nullptr, 10);

        int out = -1;
        std::string temp, partName, savedName;
        uint64_t partBytes = 0, activeId = 0;
        bool ioError = false;

        auto part = [&](const std::string& name) {
            partName = safeName(name);
            partBytes = 0;
            activeId = 0;
            if (name.empty()) return;  // a plain field: its bytes are read and dropped
            std::string tpl = st->dest + "/.rei-upload-XXXXXX";
            std::vector<char> t(tpl.begin(), tpl.end());
            t.push_back(0);
            out = mkstemp(t.data());
            if (out < 0) {
                ioError = true;
                return;
            }
            temp = t.data();
            std::lock_guard lock(st->m);
            activeId = ++st->nextId;
            st->active[activeId] = {partName, 0, expected};
            st->revision++;
        };
        auto data = [&](const char* p, size_t n) {
            if (out < 0 || ioError) return;
            size_t off = 0;
            while (off < n) {
                const ssize_t w = write(out, p + off, n - off);
                if (w < 0) {
                    if (errno == EINTR) continue;
                    ioError = true;
                    return;
                }
                off += static_cast<size_t>(w);
            }
            partBytes += n;
            std::lock_guard lock(st->m);
            if (const auto it = st->active.find(activeId); it != st->active.end()) {
                it->second.received = partBytes;
                st->revision++;
            }
        };
        auto end = [&] {
            if (out < 0) return;
            close(out);
            out = -1;
            std::string target;
            if (!ioError) {
                for (int attempt = 0; attempt < 10000; attempt++) {  // link: never overwrites, no race between uploads
                    const std::string t = st->dest + "/" + candidateName(partName, attempt);
                    if (link(temp.c_str(), t.c_str()) == 0) {
                        target = t;
                        break;
                    }
                    if (errno != EEXIST) break;
                }
            }
            unlink(temp.c_str());
            if (target.empty()) ioError = true;
            std::lock_guard lock(st->m);
            st->active.erase(activeId);
            st->revision++;
            if (!target.empty()) {
                savedName = target.substr(st->dest.size() + 1);
                st->saved++;
                st->recent.insert(st->recent.begin(), {savedName, partBytes});
                if (st->recent.size() > 8) st->recent.resize(8);
            }
        };

        Multipart mp(boundary, part, data, end);
        uint64_t got = 0;
        bool ok = true;
        if (!rest.empty()) {
            const size_t take = static_cast<size_t>(std::min<uint64_t>(rest.size(), length));
            ok = mp.feed(rest.data(), take);
            got = take;
            rest.clear();
        }
        while (ok && got < length) {
            const ssize_t n = recv(fd, buf, bufsize, 0);
            if (n <= 0) {
                if (n < 0 && errno == EINTR) continue;
                break;
            }
            const size_t take = static_cast<size_t>(std::min<uint64_t>(static_cast<uint64_t>(n), length - got));
            ok = mp.feed(buf, take);
            got += take;
        }
        if (out >= 0) {  // a broken body: the half file goes away
            close(out);
            unlink(temp.c_str());
            out = -1;
            std::lock_guard lock(st->m);
            st->active.erase(activeId);
            st->revision++;
        }
        if (ok && got == length && mp.finish() && !ioError) {
            reply(fd, 200, savedName.empty() ? "OK" : "Saved " + savedName);
            return;
        }
        if (ioError) {
            std::lock_guard lock(st->m);
            st->error = "Could not save the file";
        }
        reply(fd, 400, "Upload incomplete");
    }
};

}  // namespace phone_share
