#include "core/process.h"
#include "core/filesystem.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

namespace rei::core {

static void resetChildSignals() {
    sigset_t empty;
    sigemptyset(&empty);
    sigprocmask(SIG_SETMASK, &empty, nullptr);
    signal(SIGPIPE, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);
    signal(SIGHUP, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
}

std::string findInPath(const std::string& name) {
    if (name.empty()) return "";
    if (name.find('/') != std::string::npos) {
        return ::access(name.c_str(), X_OK) == 0 ? name : "";
    }
    const char* pathEnv = std::getenv("PATH");
    const std::string path = (pathEnv && *pathEnv) ? pathEnv : "/usr/local/bin:/usr/bin:/bin";
    size_t start = 0;
    while (start <= path.size()) {
        const size_t colon = path.find(':', start);
        const std::string dir = path.substr(start, colon == std::string::npos ? std::string::npos : colon - start);
        if (!dir.empty()) {
            const std::string candidate = dir + "/" + name;
            if (::access(candidate.c_str(), X_OK) == 0) return candidate;
        }
        if (colon == std::string::npos) break;
        start = colon + 1;
    }
    return "";
}

ProcResult runCapture(const std::vector<std::string>& argv,
                      int timeoutMs,
                      const std::string& stdinData,
                      size_t maxBytes) {
    ProcResult res;
    if (argv.empty()) return res;

    int inPipe[2]{-1, -1}, outPipe[2]{-1, -1}, errPipe[2]{-1, -1};
    if (::pipe2(outPipe, O_CLOEXEC | O_NONBLOCK) != 0) return res;
    if (::pipe2(errPipe, O_CLOEXEC | O_NONBLOCK) != 0) {
        ::close(outPipe[0]); ::close(outPipe[1]);
        return res;
    }
    if (!stdinData.empty()) {
        if (::pipe2(inPipe, O_CLOEXEC | O_NONBLOCK) != 0) {
            ::close(outPipe[0]); ::close(outPipe[1]);
            ::close(errPipe[0]); ::close(errPipe[1]);
            return res;
        }
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        if (inPipe[0] >= 0) { ::close(inPipe[0]); ::close(inPipe[1]); }
        ::close(outPipe[0]); ::close(outPipe[1]);
        ::close(errPipe[0]); ::close(errPipe[1]);
        return res;
    }

    if (pid == 0) {
        resetChildSignals();
        if (inPipe[0] >= 0) {
            const int flags = ::fcntl(inPipe[0], F_GETFL, 0);
            if (flags >= 0) ::fcntl(inPipe[0], F_SETFL, flags & ~O_NONBLOCK);
            ::dup2(inPipe[0], STDIN_FILENO);
        } else {
            const int nul = ::open("/dev/null", O_RDONLY);
            if (nul >= 0) { ::dup2(nul, STDIN_FILENO); if (nul > 2) ::close(nul); }
        }
        {
            const int fo = ::fcntl(outPipe[1], F_GETFL, 0);
            if (fo >= 0) ::fcntl(outPipe[1], F_SETFL, fo & ~O_NONBLOCK);
            const int fe = ::fcntl(errPipe[1], F_GETFL, 0);
            if (fe >= 0) ::fcntl(errPipe[1], F_SETFL, fe & ~O_NONBLOCK);
        }
        ::dup2(outPipe[1], STDOUT_FILENO);
        ::dup2(errPipe[1], STDERR_FILENO);
        std::vector<char*> cargs;
        cargs.reserve(argv.size() + 1);
        for (const auto& s : argv) cargs.push_back(const_cast<char*>(s.c_str()));
        cargs.push_back(nullptr);
        ::execvp(cargs[0], cargs.data());
        _exit(127);
    }

    if (inPipe[0] >= 0) ::close(inPipe[0]);
    ::close(outPipe[1]);
    ::close(errPipe[1]);

    size_t inWritten = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs > 0 ? timeoutMs : 600000);
    int outFd = outPipe[0], errFd = errPipe[0], inFd = inPipe[1];

    while (outFd >= 0 || errFd >= 0 || inFd >= 0) {
        const auto now = std::chrono::steady_clock::now();
        if (timeoutMs > 0 && now >= deadline) {
            res.timedOut = true;
            ::kill(pid, SIGTERM);
            break;
        }
        const int waitMs = timeoutMs > 0
            ? static_cast<int>(std::min<long long>(200, std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count()))
            : 200;

        pollfd fds[3];
        int nfds = 0;
        if (outFd >= 0) fds[nfds++] = {outFd, POLLIN, 0};
        if (errFd >= 0) fds[nfds++] = {errFd, POLLIN, 0};
        if (inFd >= 0) fds[nfds++] = {inFd, POLLOUT, 0};

        const int pr = ::poll(fds, static_cast<nfds_t>(nfds), std::max(1, waitMs));
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        for (int i = 0; i < nfds; ++i) {
            if (fds[i].fd == outFd && (fds[i].revents & (POLLIN | POLLHUP | POLLERR))) {
                char buf[8192];
                const ssize_t n = ::read(outFd, buf, sizeof(buf));
                if (n > 0) {
                    if (res.stdoutData.size() < maxBytes)
                        res.stdoutData.append(buf, std::min(static_cast<size_t>(n), maxBytes - res.stdoutData.size()));
                } else if (n == 0 || (errno != EAGAIN && errno != EINTR)) {
                    ::close(outFd); outFd = -1;
                }
            } else if (fds[i].fd == errFd && (fds[i].revents & (POLLIN | POLLHUP | POLLERR))) {
                char buf[8192];
                const ssize_t n = ::read(errFd, buf, sizeof(buf));
                if (n > 0) {
                    if (res.stderrData.size() < maxBytes)
                        res.stderrData.append(buf, std::min(static_cast<size_t>(n), maxBytes - res.stderrData.size()));
                } else if (n == 0 || (errno != EAGAIN && errno != EINTR)) {
                    ::close(errFd); errFd = -1;
                }
            } else if (fds[i].fd == inFd && (fds[i].revents & (POLLOUT | POLLHUP | POLLERR))) {
                if (inWritten < stdinData.size()) {
                    const ssize_t n = ::write(inFd, stdinData.data() + inWritten, stdinData.size() - inWritten);
                    if (n > 0) inWritten += static_cast<size_t>(n);
                    else if (errno != EAGAIN && errno != EINTR) { ::close(inFd); inFd = -1; }
                }
                if (inFd >= 0 && inWritten >= stdinData.size()) { ::close(inFd); inFd = -1; }
            }
        }
    }

    if (outFd >= 0) ::close(outFd);
    if (errFd >= 0) ::close(errFd);
    if (inFd >= 0) ::close(inFd);

    int status = 0;
    if (res.timedOut) {
        for (int i = 0; i < 10; ++i) {
            if (::waitpid(pid, &status, WNOHANG) == pid) {
                res.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
                return res;
            }
            usleep(20000);
        }
        ::kill(pid, SIGKILL);
    }
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (WIFEXITED(status)) res.exitCode = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) res.exitCode = 128 + WTERMSIG(status);
    return res;
}

bool runDetached(const std::vector<std::string>& argv) {
    if (argv.empty()) return false;
    const pid_t pid = ::fork();
    if (pid < 0) return false;
    if (pid == 0) {
        resetChildSignals();
        ::setsid();
        const pid_t grand = ::fork();
        if (grand > 0) _exit(0);
        const int nul = ::open("/dev/null", O_RDWR);
        if (nul >= 0) {
            ::dup2(nul, STDIN_FILENO);
            ::dup2(nul, STDOUT_FILENO);
            ::dup2(nul, STDERR_FILENO);
            if (nul > 2) ::close(nul);
        }
        std::vector<char*> cargs;
        cargs.reserve(argv.size() + 1);
        for (const auto& s : argv) cargs.push_back(const_cast<char*>(s.c_str()));
        cargs.push_back(nullptr);
        ::execvp(cargs[0], cargs.data());
        _exit(127);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return true;
}

bool sendIpc(const std::string& command, std::string* reply, int timeoutSecs) {
    const std::string path = xdgRuntimeDir() + "/rei.sock";
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof(addr.sun_path)) return false;
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    timeval tv{timeoutSecs, 0};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return false;
    }
    const std::string msg = command + "\n";
    size_t sent = 0;
    while (sent < msg.size()) {
        const ssize_t n = ::write(fd, msg.data() + sent, msg.size() - sent);
        if (n <= 0) { ::close(fd); return false; }
        sent += static_cast<size_t>(n);
    }
    if (reply) {
        reply->clear();
        char buf[1024];
        ssize_t n;
        while ((n = ::read(fd, buf, sizeof(buf))) > 0) reply->append(buf, static_cast<size_t>(n));
    }
    ::close(fd);
    return true;
}

void notify(const std::string& summary, const std::string& body, const std::string& icon, const std::string& urgency) {
    if (findInPath("notify-send").empty()) return;
    std::vector<std::string> args = {"notify-send", "-a", "rei"};
    if (!icon.empty()) { args.push_back("-i"); args.push_back(icon); }
    if (!urgency.empty()) { args.push_back("-u"); args.push_back(urgency); }
    args.push_back(summary);
    args.push_back(body);
    runDetached(args);
}

} // namespace rei::core
