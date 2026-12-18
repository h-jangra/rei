#ifndef REI_SESSION_BUS_H
#define REI_SESSION_BUS_H

/* Discovers and exports DBUS_SESSION_BUS_ADDRESS for sd-bus clients on systems
 * where the session bus is started by dbus-launch (--autolaunch / ~/.dbus/session-bus/)
 * rather than systemd --user ($XDG_RUNTIME_DIR/bus). */

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

extern char** environ;

#ifdef __cplusplus
extern "C" {
#endif

static inline int rei_dbus_parse_session_env(const char* text, char* addr_out, size_t addr_cap, pid_t* pid_out) {
    if (!text || !addr_out || addr_cap == 0) return -EINVAL;
    addr_out[0] = '\0';
    if (pid_out) *pid_out = 0;

    const char* p = text;
    while (*p) {
        const char* eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == ';')) len--;

        const char* eq = NULL;
        for (size_t i = 0; i < len; i++) {
            if (p[i] == '=') { eq = p + i; break; }
        }
        if (eq) {
            const char* k = p;
            size_t klen = (size_t)(eq - k);
            if (klen >= 7 && !strncmp(k, "export ", 7)) {
                k += 7;
                klen -= 7;
            }
            while (klen > 0 && (*k == ' ' || *k == '\t')) { k++; klen--; }
            const char* v = eq + 1;
            size_t vlen = len - (size_t)(v - p);
            while (vlen > 0 && (v[vlen - 1] == ';')) vlen--;
            if (vlen >= 2 && ((v[0] == '\'' && v[vlen - 1] == '\'') || (v[0] == '"' && v[vlen - 1] == '"'))) {
                v++;
                vlen -= 2;
            }
            if (klen == 24 && !strncmp(k, "DBUS_SESSION_BUS_ADDRESS", 24) && vlen > 0 && vlen < addr_cap) {
                memcpy(addr_out, v, vlen);
                addr_out[vlen] = '\0';
            } else if (pid_out && klen == 20 && !strncmp(k, "DBUS_SESSION_BUS_PID", 20) && vlen > 0 && vlen < 32) {
                char buf[32];
                memcpy(buf, v, vlen);
                buf[vlen] = '\0';
                long parsed = strtol(buf, NULL, 10);
                if (parsed > 1) *pid_out = (pid_t)parsed;
            }
        }
        if (!eol) break;
        p = eol + 1;
    }
    return addr_out[0] ? 0 : -ENOENT;
}

static inline int rei_dbus_read_machine_id(char* out, size_t cap) {
    if (!out || cap < 33) return -EINVAL;
    const char* paths[2] = {"/etc/machine-id", "/var/lib/dbus/machine-id"};
    for (int i = 0; i < 2; i++) {
        FILE* f = fopen(paths[i], "r");
        if (!f) continue;
        char buf[64];
        size_t n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[n] = '\0';
        size_t j = 0;
        for (size_t k = 0; k < n && j + 1 < cap; k++) {
            if (isxdigit((unsigned char)buf[k])) out[j++] = (char)tolower((unsigned char)buf[k]);
        }
        out[j] = '\0';
        if (j >= 32) return 0;
    }
    out[0] = '\0';
    return -ENOENT;
}

static inline void rei_dbus_display_num(const char* display, char* out, size_t cap) {
    if (!out || cap < 2) return;
    snprintf(out, cap, "0");
    if (!display || !*display) return;
    const char* colon = strrchr(display, ':');
    if (!colon || !isdigit((unsigned char)colon[1])) return;
    size_t i = 0;
    colon++;
    while (isdigit((unsigned char)colon[i]) && i + 1 < cap) {
        out[i] = colon[i];
        i++;
    }
    if (i > 0) out[i] = '\0';
}

static inline int rei_dbus_unix_socket_alive(const char* addr) {
    if (!addr) return 0;
    if (strncmp(addr, "unix:path=", 10) != 0) return 1;
    const char* p = addr + 10;
    const char* comma = strchr(p, ',');
    size_t len = comma ? (size_t)(comma - p) : strlen(p);
    struct sockaddr_un sa;
    if (len == 0 || len >= sizeof sa.sun_path) return 0;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    memcpy(sa.sun_path, p, len);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return 0;
    int ok = connect(fd, (const struct sockaddr*)&sa, sizeof sa) == 0;
    close(fd);
    return ok;
}

static inline int rei_dbus_try_session_file(const char* path, char* addr_out, size_t addr_cap) {
    FILE* f = fopen(path, "r");
    if (!f) return -errno;
    char buf[2048];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    pid_t pid = 0;
    if (rei_dbus_parse_session_env(buf, addr_out, addr_cap, &pid) < 0) return -ENOENT;
    if (pid > 1 && kill(pid, 0) != 0 && errno == ESRCH) return -ESRCH;
    if (!rei_dbus_unix_socket_alive(addr_out)) return -ECONNREFUSED;
    return 0;
}

static inline int rei_dbus_autolaunch(const char* machine_id, char* addr_out, size_t addr_cap) {
    if (!machine_id || !*machine_id) return -EINVAL;
    int pfd[2];
    if (pipe(pfd) != 0) return -errno;
    fcntl(pfd[0], F_SETFD, FD_CLOEXEC);
    fcntl(pfd[1], F_SETFD, FD_CLOEXEC);

    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, pfd[1], STDOUT_FILENO);
    posix_spawn_file_actions_addopen(&fa, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addclose(&fa, pfd[0]);
    posix_spawn_file_actions_addclose(&fa, pfd[1]);

    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    sigset_t dflt;
    sigemptyset(&dflt);
    sigaddset(&dflt, SIGCHLD);
    posix_spawnattr_setsigdefault(&attr, &dflt);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGDEF);

    char* const argv[] = {(char*)"dbus-launch", (char*)"--autolaunch", (char*)machine_id, (char*)"--sh-syntax", NULL};
    pid_t pid = 0;
    int sr = posix_spawnp(&pid, "dbus-launch", &fa, &attr, argv, environ);
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&fa);
    close(pfd[1]);
    if (sr != 0) {
        close(pfd[0]);
        return -sr;
    }

    char buf[2048];
    size_t total = 0;
    while (total + 1 < sizeof buf) {
        ssize_t r = read(pfd[0], buf + total, sizeof buf - 1 - total);
        if (r > 0) total += (size_t)r;
        else if (r == 0 || errno != EINTR) break;
    }
    close(pfd[0]);
    buf[total] = '\0';

    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) return -EIO;
    return rei_dbus_parse_session_env(buf, addr_out, addr_cap, NULL);
}

static inline int rei_ensure_session_bus_env(void) {
    const char* cur = getenv("DBUS_SESSION_BUS_ADDRESS");
    if (cur && *cur) return 0;

    const char* rt = getenv("XDG_RUNTIME_DIR");
    if (rt && *rt) {
        char rt_bus[512];
        struct stat st;
        snprintf(rt_bus, sizeof rt_bus, "%s/bus", rt);
        if (stat(rt_bus, &st) == 0 && S_ISSOCK(st.st_mode)) {
            char addr[544];
            snprintf(addr, sizeof addr, "unix:path=%s", rt_bus);
            setenv("DBUS_SESSION_BUS_ADDRESS", addr, 1);
            return 0;
        }
    }

    char mid[64];
    if (rei_dbus_read_machine_id(mid, sizeof mid) < 0) return -ENOENT;

    char disp[16];
    rei_dbus_display_num(getenv("DISPLAY"), disp, sizeof disp);

    char addr[512];
    const char* home = getenv("HOME");
    if (home && *home) {
        char path[512];
        snprintf(path, sizeof path, "%s/.dbus/session-bus/%s-%s", home, mid, disp);
        if (rei_dbus_try_session_file(path, addr, sizeof addr) == 0) {
            setenv("DBUS_SESSION_BUS_ADDRESS", addr, 1);
            return 0;
        }
        if (strcmp(disp, "0") != 0) {
            snprintf(path, sizeof path, "%s/.dbus/session-bus/%s-0", home, mid);
            if (rei_dbus_try_session_file(path, addr, sizeof addr) == 0) {
                setenv("DBUS_SESSION_BUS_ADDRESS", addr, 1);
                return 0;
            }
        }
    }

    if (rei_dbus_autolaunch(mid, addr, sizeof addr) == 0) {
        setenv("DBUS_SESSION_BUS_ADDRESS", addr, 1);
        return 0;
    }
    return -ENOENT;
}

static inline int rei_open_session_bus(sd_bus** out) {
    if (!out) return -EINVAL;
    rei_ensure_session_bus_env();
    return sd_bus_open_user(out);
}

#ifdef __cplusplus
}
#endif

#endif
