#pragma once
// greetd conversation: thread <-> UI over two pipes. Header-only so tests can drive it over a socketpair.
#include "fileutil.h"
#include "greetproto.h"
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

void stamp(const char* what);  // defined by the program (greet.cpp logs it; tests stub it)

struct Ask {
    enum Kind { Login, Answer, Cancel } kind = Login;
    std::string user;
    std::optional<std::string> pass;
    std::vector<std::string> cmd, env;
    std::optional<std::string> answer;
};
struct Ev {
    enum Kind { Prompt, Info, Failed, Error, Started, Lost } kind = Failed;
    bool hidden = true;
    bool error = false;
    std::string text{};
};
inline std::mutex g_chanMx;
inline std::deque<Ask> g_asks;
inline std::deque<Ev> g_evs;
inline int g_askPipe[2] = {-1, -1};
inline int g_evPipe[2] = {-1, -1};

inline void pushEv(Ev e) {
    { std::lock_guard<std::mutex> lk(g_chanMx); g_evs.push_back(std::move(e)); }
    const char b = 'e';
    if (g_evPipe[1] >= 0) (void)!write(g_evPipe[1], &b, 1);
}
inline void pushAsk(Ask a) {
    { std::lock_guard<std::mutex> lk(g_chanMx); g_asks.push_back(std::move(a)); }
    const char b = 'a';
    if (g_askPipe[1] >= 0) (void)!write(g_askPipe[1], &b, 1);
}
inline std::optional<Ask> popAskBlocking() {
    char b;
    while (read(g_askPipe[0], &b, 1) <= 0) if (errno != EINTR) return std::nullopt;
    std::lock_guard<std::mutex> lk(g_chanMx);
    if (g_asks.empty()) return std::nullopt;
    Ask a = std::move(g_asks.front());
    g_asks.pop_front();
    return a;
}

inline bool writeAllFd(int fd, const void* data, size_t n) {
    const auto* p = static_cast<const unsigned char*>(data);
    while (n) {
        const ssize_t w = write(fd, p, n);
        if (w <= 0) { if (errno == EINTR) continue; return false; }
        p += w;
        n -= static_cast<size_t>(w);
    }
    return true;
}
inline bool readAllFd(int fd, void* data, size_t n) {
    auto* p = static_cast<unsigned char*>(data);
    while (n) {
        const ssize_t r = read(fd, p, n);
        if (r <= 0) { if (errno == EINTR && r < 0) continue; return false; }
        p += r;
        n -= static_cast<size_t>(r);
    }
    return true;
}
struct GreetdConn {
    int fd = -1;
    bool sendJson(std::string body) {
        std::vector<unsigned char> msg(4 + body.size());
        const uint32_t len = static_cast<uint32_t>(body.size());
        memcpy(msg.data(), &len, 4);
        memcpy(msg.data() + 4, body.data(), body.size());
        if (!body.empty()) explicit_bzero(body.data(), body.size());
        const bool ok = writeAllFd(fd, msg.data(), msg.size());
        if (!msg.empty()) explicit_bzero(msg.data(), msg.size());
        return ok;
    }
    std::optional<greetproto::Reply> recvReply() {
        uint32_t len = 0;
        if (!readAllFd(fd, &len, 4) || len > (1u << 20)) return std::nullopt;
        std::string body(len, '\0');
        if (!readAllFd(fd, body.data(), len)) return std::nullopt;
        return greetproto::parseReply(body);
    }
    void cancel() {
        if (sendJson(greetproto::buildCancelSession())) (void)recvReply();
    }
};

inline bool greetdLogin(GreetdConn& c, Ask& login) {
    stamp("create-session");
    if (!c.sendJson(greetproto::buildCreateSession(login.user))) return false;
    bool started = false;
    for (;;) {
        const auto reply = c.recvReply();
        if (!reply) return false;
        if (reply->type == "success") {
            if (started) { stamp("session-scheduled"); pushEv({Ev::Started}); return true; }
            if (!c.sendJson(greetproto::buildStartSession(login.cmd, login.env))) return false;
            started = true;
        } else if (reply->type == "error") {
            c.cancel();
            if (reply->errorType == "auth_error") pushEv({Ev::Failed});
            else pushEv({Ev::Error, true, true, reply->description});
            return true;
        } else if (reply->type == "auth_message") {
            const std::string& t = reply->authMessageType;
            if (t == "secret" && login.pass) {
                std::string p = std::move(*login.pass);
                login.pass.reset();
                const bool ok = c.sendJson(greetproto::buildAnswer(p));
                wipeStr(p);
                if (!ok) return false;
            } else if (t == "secret" || t == "visible") {
                pushEv({Ev::Prompt, t == "secret", false, reply->authMessage});
                auto a = popAskBlocking();
                if (!a || a->kind == Ask::Cancel) { c.cancel(); return true; }
                std::string ans = a->answer ? std::move(*a->answer) : std::string();
                a->answer.reset();
                const bool ok = c.sendJson(greetproto::buildAnswer(a->kind == Ask::Answer ? std::optional<std::string>(ans) : std::nullopt));
                wipeStr(ans);
                if (!ok) return false;
            } else {
                pushEv({Ev::Info, false, t == "error", reply->authMessage});
                if (!c.sendJson(greetproto::buildAnswer(std::nullopt))) return false;
            }
        } else {
            c.cancel();
            pushEv({Ev::Error, true, true, ""});
            return true;
        }
    }
}

inline void greetdThread() {
    const char* sock = std::getenv("GREETD_SOCK");
    if (!sock || !*sock) { pushEv({Ev::Lost, true, true, "GREETD_SOCK"}); return; }
    GreetdConn c;
    c.fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (c.fd < 0 || strlen(sock) >= sizeof addr.sun_path ||
        (memcpy(addr.sun_path, sock, strlen(sock) + 1), connect(c.fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0)) {
        if (c.fd >= 0) close(c.fd);
        pushEv({Ev::Lost, true, true, "connect"});
        return;
    }
    {
        timeval tv{5, 0};
        setsockopt(c.fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(c.fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    }
    for (;;) {
        auto a = popAskBlocking();
        if (!a) { close(c.fd); return; }
        if (a->kind != Ask::Login) continue;
        Ask login = std::move(*a);
        const bool alive = greetdLogin(c, login);
        if (login.pass) wipeStr(*login.pass);
        if (!alive) { close(c.fd); pushEv({Ev::Lost, true, true, "greetd"}); return; }
    }
}
