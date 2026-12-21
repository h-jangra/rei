
constexpr double kPkW = 450, kPkPad = 28;

static const char* pkHelperPath() {
    // Void Linux ships the setuid helper here; keep common fallbacks.
    static const char* k[] = {
        "/usr/lib/polkit-1/polkit-agent-helper-1",
        "/usr/libexec/polkit-agent-helper-1",
        "/usr/lib/polkit-1/libexec/polkit-agent-helper-1",
    };
    for (const char* p : k) if (access(p, X_OK) == 0) return p;
    return nullptr;
}

static void pkStopHelper(PolkitDlg& P) {
    if (P.fd >= 0) { close(P.fd); P.fd = -1; }
    if (P.wfd >= 0) { close(P.wfd); P.wfd = -1; }
    if (P.helperPid > 0) {
        kill(P.helperPid, SIGTERM);
        int st = 0;
        // Non-blocking reap first; if it already exited this returns immediately.
        if (waitpid(P.helperPid, &st, WNOHANG) == 0) {
            // Helper should exit quickly after stdin closes/SIGTERM; reap briefly.
            for (int i = 0; i < 20 && waitpid(P.helperPid, &st, WNOHANG) == 0; i++)
                usleep(1000);
            if (waitpid(P.helperPid, &st, WNOHANG) == 0) {
                kill(P.helperPid, SIGKILL);
                waitpid(P.helperPid, &st, 0);
            }
        }
        P.helperPid = 0;
    }
}

bool pkStartSession(App& app) {
    PolkitDlg& P = app.pk;
    pkStopHelper(P);
    const char* helper = pkHelperPath();
    if (!helper) {
        std::fprintf(stderr, "polkit: polkit-agent-helper-1 not found\n");
        return false;
    }
    int inPipe[2] = {-1, -1};   // parent writes password -> helper stdin
    int outPipe[2] = {-1, -1};  // helper stdout -> parent reads prompts
    if (pipe(inPipe) < 0) return false;
    if (pipe(outPipe) < 0) { close(inPipe[0]); close(inPipe[1]); return false; }
    const pid_t pid = fork();
    if (pid < 0) {
        close(inPipe[0]); close(inPipe[1]); close(outPipe[0]); close(outPipe[1]);
        return false;
    }
    if (pid == 0) {
        // Child: run the setuid helper with a clean stdio.
        dup2(inPipe[0], STDIN_FILENO);
        dup2(outPipe[1], STDOUT_FILENO);
        dup2(outPipe[1], STDERR_FILENO);
        close(inPipe[0]); close(inPipe[1]); close(outPipe[0]); close(outPipe[1]);
        // Close unrelated fds (the Wayland/dbus fds) so the helper doesn't keep them.
#ifdef SYS_close_range
        if (syscall(SYS_close_range, 3u, ~0u, 0u) != 0)
#endif
        {
            if (DIR* fds = opendir("/proc/self/fd")) {
                const int dfd = dirfd(fds);
                while (dirent* e = readdir(fds)) {
                    const int fd = std::atoi(e->d_name);
                    if (fd >= 3 && fd != dfd) close(fd);
                }
                closedir(fds);
            }
        }
        execl(helper, helper, P.user.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    // Parent
    close(inPipe[0]);
    close(outPipe[1]);
    P.helperPid = pid;
    P.wfd = inPipe[1];
    P.fd = outPipe[0];
    // Non-blocking read end so pkRead behaves like before.
    const int flags = fcntl(P.fd, F_GETFL, 0);
    if (flags >= 0) fcntl(P.fd, F_SETFL, flags | O_NONBLOCK);

    // Helper protocol: write the cookie on stdin, then read PAM prompts from stdout.
    const std::string cookie = P.req.cookie + "\n";
    const ssize_t wn = write(P.wfd, cookie.data(), cookie.size());
    if (wn != static_cast<ssize_t>(cookie.size())) {
        pkStopHelper(P);
        return false;
    }
    P.rbuf.clear();
    P.gotAnything = false;
    P.prompting = false;
    P.busy = true;
    return true;
}

void drawPolkit(App& app);
void pkFinishRequest(App& app, bool ok);
void retractPolkitDialog(App& app);

void closePolkitDialog(App& app) {
    PolkitDlg& P = app.pk;
    pkStopHelper(P);
    if (P.layer) zwlr_layer_surface_v1_destroy(P.layer);
    releaseBlurSurface(P.blur);
    hidpi::detach(P.scale);
    P.rendering.clear();
    if (P.surface) wl_surface_destroy(P.surface);
    P.layer = nullptr;
    P.surface = nullptr;
    P.configured = false;
    P.anim = PopAnim{};
    app.onPk = false;
    app.cursorShape = -1;
    updateCursor(app);
}

void retractPolkitDialog(App& app) {
    PolkitDlg& P = app.pk;
    if (!P.open() || popIsOut(P.anim)) return;
    if (!P.configured) { closePolkitDialog(app); return; }
    popRetract(P.anim, std::chrono::steady_clock::now());
    P.hover = -1;
    drawPolkit(app);
}
void tickPolkit(App& app, std::chrono::steady_clock::time_point now) {
    PolkitDlg& P = app.pk;
    if (!P.open() || !P.configured) return;
    bool moving = false;
    if (popTick(P.anim, now, moving)) { closePolkitDialog(app); return; }
    if (moving) drawPolkit(app);
}
std::chrono::steady_clock::time_point polkitWake(const App& app) {
    const PolkitDlg& P = app.pk;
    if (!P.open() || !P.configured) return std::chrono::steady_clock::time_point::max();
    return popupAnimWake(P.rendering, P.anim.phase, P.anim.settleAt, false, app, std::chrono::steady_clock::now());
}

void drawPolkit(App& app);
void openPolkitDialog(App& app) {
    PolkitDlg& P = app.pk;
    if (P.open() && popIsOut(P.anim)) {
        popReverse(P.anim, std::chrono::steady_clock::now());
        drawPolkit(app);
        return;
    }
    if (P.open() || !app.compositor || !app.layerShell || !app.shm) return;
    if (anyPopupOpen(app)) { closeAllPopups(app); syncCatcher(app); drawAll(app); }
    P.anim = PopAnim{};
    popStartQuick(P.anim, 0.16, 0.11);
    P.surface = wl_compositor_create_surface(app.compositor);
    attachScale(app, P.scale, P.surface, [&app] { drawPolkit(app); });
    P.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, P.surface, nullptr, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "rei-polkit");
    zwlr_layer_surface_v1_set_anchor(P.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_size(P.layer, 0, 0);
    zwlr_layer_surface_v1_set_exclusive_zone(P.layer, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(P.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    static const zwlr_layer_surface_v1_listener kPkListener = {
        [](void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t w, uint32_t h) {
            auto* a = static_cast<App*>(d);
            zwlr_layer_surface_v1_ack_configure(layer, serial);
            a->pk.w = static_cast<int>(w);
            a->pk.h = static_cast<int>(h);
            if (!a->pk.configured) a->pk.anim.animStart = std::chrono::steady_clock::now();
            a->pk.configured = true;
            drawPolkit(*a);
        },
        [](void* d, zwlr_layer_surface_v1*) { pkFinishRequest(*static_cast<App*>(d), false); }};
    zwlr_layer_surface_v1_add_listener(P.layer, &kPkListener, &app);
    wl_surface_commit(P.surface);
}

void pkBeginNext(App& app) {
    PolkitDlg& P = app.pk;
    if (P.queue.empty()) { P.active = false; retractPolkitDialog(app); return; }
    P.req = std::move(P.queue.front());
    P.queue.erase(P.queue.begin());
    P.active = true;
    P.uid = P.req.uids.empty() ? 0 : P.req.uids[0];
    for (uint32_t u : P.req.uids) if (u == getuid()) P.uid = u;
    const passwd* pw = getpwuid(P.uid);
    P.user = pw ? pw->pw_name : std::to_string(P.uid);
    wipeStr(P.text);
    P.note.clear();
    P.noteErr = false;
    P.prompt = "Password";
    P.retries = 0;
    P.hover = -1;
    if (!pkStartSession(app)) {
        P.note = "Could not reach polkit's password helper.";
        P.noteErr = true;
    }
    openPolkitDialog(app);
    drawPolkit(app);
}

void pkFinishRequest(App& app, bool ok) {
    PolkitDlg& P = app.pk;
    wipeStr(P.text);
    if (!P.active) { closePolkitDialog(app); return; }
    pkStopHelper(P);
    polkitd_finish(P.req.handle, ok ? 1 : 0);
    P.req = PolkitReq{};
    P.active = false;
    pkBeginNext(app);
}

void pkSubmit(App& app) {
    PolkitDlg& P = app.pk;
    if (!P.active || !P.prompting || P.busy || P.wfd < 0) return;
    std::string line = P.text + "\n";
    wipeStr(P.text);
    size_t off = 0;
    while (off < line.size()) {
        const ssize_t n = write(P.wfd, line.data() + off, line.size() - off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            wipeStr(line);
            P.note = "Could not reach polkit's password helper.";
            P.noteErr = true;
            pkFinishRequest(app, false);
            return;
        }
        off += static_cast<size_t>(n);
    }
    wipeStr(line);
    P.prompting = false;
    P.busy = true;
    P.note.clear();
    drawPolkit(app);
}

void pkHandleLine(App& app, const std::string& line) {
    PolkitDlg& P = app.pk;
    P.gotAnything = true;
    auto rest = [&](size_t n) { return line.size() > n ? line.substr(n + 1) : std::string(); };
    if (line.rfind("PAM_PROMPT_ECHO_OFF", 0) == 0 || line.rfind("PAM_PROMPT_ECHO_ON", 0) == 0) {
        P.echo = line.rfind("PAM_PROMPT_ECHO_ON", 0) == 0;
        std::string p = rest(line.find(' ') == std::string::npos ? line.size() : line.find(' '));
        while (!p.empty() && (p.back() == ' ' || p.back() == ':')) p.pop_back();
        P.prompt = p.empty() ? "Password" : p;
        P.prompting = true;
        P.busy = false;
        wipeStr(P.text);
    } else if (line.rfind("PAM_ERROR_MSG", 0) == 0) {
        P.note = rest(13);
        P.noteErr = true;
    } else if (line.rfind("PAM_TEXT_INFO", 0) == 0) {
        P.note = rest(13);
        P.noteErr = false;
    } else if (line == "SUCCESS") {
        pkFinishRequest(app, true);
        return;
    } else if (line == "FAILURE") {
        if (++P.retries >= 3) {
            P.note = "Too many failed attempts.";
            P.noteErr = true;
            pkFinishRequest(app, false);
            return;
        }
        P.note = "Sorry, that didn't work. Please try again.";
        P.noteErr = true;
        if (!pkStartSession(app)) { pkFinishRequest(app, false); return; }
    }
    drawPolkit(app);
}

void pkRead(App& app) {
    PolkitDlg& P = app.pk;
    if (P.fd < 0) return;
    char buf[1024];
    for (;;) {
        const ssize_t n = read(P.fd, buf, sizeof buf);
        if (n > 0) { P.rbuf.append(buf, n); continue; }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) break;
        const int endedFd = P.fd;  // the helper whose output ended (a FAILURE line may start a new one)
        for (size_t nl; (nl = P.rbuf.find('\n')) != std::string::npos;) {
            const std::string line = P.rbuf.substr(0, nl);
            P.rbuf.erase(0, nl + 1);
            pkHandleLine(app, line);
            if (!P.active || P.fd < 0) return;
        }
        if (P.fd != endedFd) return;  // a FAILURE line already started the next try: do not stop it or fail it again
        pkStopHelper(P);
        if (!P.gotAnything) { P.note = "The password helper stopped."; P.noteErr = true; pkFinishRequest(app, false); }
        else pkHandleLine(app, "FAILURE");
        return;
    }
    for (size_t nl; (nl = P.rbuf.find('\n')) != std::string::npos;) {
        const std::string line = P.rbuf.substr(0, nl);
        P.rbuf.erase(0, nl + 1);
        pkHandleLine(app, line);
        if (!P.active || P.fd < 0) return;
    }
}

void pkOnBegin(void* d, const PolkitRequest* r) {
    App& app = *static_cast<App*>(d);
    PolkitReq q;
    q.action = r->action_id ? r->action_id : "";
    q.message = r->message ? r->message : "";
    q.icon = r->icon_name ? r->icon_name : "";
    q.cookie = r->cookie ? r->cookie : "";
    q.uids.assign(r->uids, r->uids + r->n_uids);
    q.handle = r->handle;
    app.pk.queue.push_back(std::move(q));
    if (!app.pk.active) pkBeginNext(app);
}

void pkOnCancel(void* d, const char* cookie) {
    App& app = *static_cast<App*>(d);
    PolkitDlg& P = app.pk;
    if (P.active && P.req.cookie == cookie) { pkFinishRequest(app, false); return; }
    for (auto it = P.queue.begin(); it != P.queue.end(); ++it)
        if (it->cookie == cookie) { polkitd_finish(it->handle, 0); P.queue.erase(it); return; }
}

void startPolkit(App& app) {
    static const PolkitHandlers handlers = {pkOnBegin, pkOnCancel, nullptr};
    static App* self = &app;
    PolkitHandlers h = handlers;
    h.userdata = self;
    const int r = polkitd_start(&app.pkBus, &h);
    if (r < 0) {
        std::fprintf(stderr, "polkit: could not register the authentication agent (%s); is another agent running?\n", std::strerror(-r));
        app.pkBus = nullptr;
    }
}

struct PkLayout {
    double x = 0, y = 0, w = kPkW, h = 0;
    double msgY = 0, msgH = 0, fieldY = 0, noteY = 0, noteH = 0, btnY = 0;
};

void drawPolkit(App& app) {
    PolkitDlg& P = app.pk;
    if (!P.open() || !P.configured || P.w <= 0 || P.h <= 0) return;
    if (P.rendering.defer([&app] { drawPolkit(app); })) return;
    const int W = P.w, H = P.h;
    hidpi::PopupBuffer hf;
    if (!hf.begin(&P.rendering, true, app.shm, W, H, P.scale.factor(), "rei-polkit")) return;
    cairo_surface_t* surface = hf.pixels().surface;
    cairo_t* cr = mkcr(surface);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    const double rev = std::clamp(P.anim.reveal, 0.0, 1.0);
    setSource(cr, app.color("scrim"), 0.45 * rev);
    cairo_paint(cr);

    PangoLayout* measureL = pango_cairo_create_layout(cr);
    auto setFont = [&](PangoLayout* L, const char* d) {
        PangoFontDescription* f = pango_font_description_from_string(d);
        pango_layout_set_font_description(L, f);
        pango_font_description_free(f);
    };
    const double inner = kPkW - 2 * kPkPad;
    std::string msg = P.req.message;
    if (msg.empty()) msg = "Authentication is required.";
    const bool other = P.uid != getuid();
    pango_layout_set_width(measureL, static_cast<int>(inner * PANGO_SCALE));
    pango_layout_set_wrap(measureL, PANGO_WRAP_WORD_CHAR);
    setFont(measureL, "Sans 11");
    pango_layout_set_text(measureL, msg.c_str(), -1);
    int mw = 0, mh = 0;
    pango_layout_get_pixel_size(measureL, &mw, &mh);
    int nh = 0;
    if (!P.note.empty()) {
        setFont(measureL, "Sans 10");
        pango_layout_set_text(measureL, P.note.c_str(), -1);
        int nw = 0;
        pango_layout_get_pixel_size(measureL, &nw, &nh);
    }
    g_object_unref(measureL);
    PkLayout l;
    double y = kPkPad;
    const double iconY = y;
    y += 30 + 10;
    const double titleY = y;
    y += 40;
    l.msgY = y;
    l.msgH = mh;
    y += mh + (other ? 20 : 0) + 18;
    l.fieldY = y;
    y += 52;
    if (nh > 0) { y += 8; l.noteY = y; l.noteH = nh; y += nh; }
    y += 18;
    l.btnY = y;
    y += 40 + 20;
    l.h = y;
    l.x = (W - l.w) / 2;
    l.y = (H - l.h) / 2;

    const std::string pkey = std::to_string(P.hover) + ":" + std::to_string(P.busy) + ":" + std::to_string(P.prompting) + ":" + std::to_string(P.echo) + ":" + P.text + ":" + P.note + ":" + msg + ":" + P.prompt;
    static std::string lastPkKey;
    if (pkey != lastPkKey) { lastPkKey = pkey; P.rendering.invalidateCache(); }
    const double scaleRev = g_animStyle == "boing" ? 0.97 + 0.03 * rev : rev;
    const double alpha = g_animStyle == "boing" ? rev : 1.0;
    const int bx = static_cast<int>(std::floor(l.x)) - 2, by = static_cast<int>(std::floor(l.y)) - 2;
    const int bw = static_cast<int>(std::ceil(l.w)) + 4, bh = static_cast<int>(std::ceil(l.h)) + 4;
    popPaintCached(P.rendering, cr, P.scale.factor(), P.anim.phase, scaleRev, W / 2.0, H / 2.0, alpha,
                   bx, by, bw, bh, W / 2.0, H / 2.0, [&](cairo_t* cr) {
    PangoLayout* layout = pango_cairo_create_layout(cr);
    auto font = [&](const char* d) { setFont(layout, d); };
    pango_layout_set_width(layout, static_cast<int>(inner * PANGO_SCALE));
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);

    roundedRect(cr, l.x, l.y, l.w, l.h, uimetric::kWindow);
    setSource(cr, app.color("surface_container_high"));
    cairo_fill(cr);

    drawIcon(cr, "shield-keyhole", l.x + (l.w - 30) / 2, l.y + iconY, 30, app.color("secondary"), true);
    pango_layout_set_width(layout, -1);
    font("Sans Bold 16");
    pango_layout_set_text(layout, "Authentication", -1);
    int tw = 0, th = 0;
    pango_layout_get_pixel_size(layout, &tw, &th);
    setSource(cr, app.color("on_surface"));
    cairo_move_to(cr, l.x + (l.w - tw) / 2.0, l.y + titleY);
    pango_cairo_show_layout(cr, layout);

    pango_layout_set_width(layout, static_cast<int>(inner * PANGO_SCALE));
    font("Sans 11");
    pango_layout_set_text(layout, msg.c_str(), -1);
    setSource(cr, app.color("on_surface_variant"));
    cairo_move_to(cr, l.x + kPkPad, l.y + l.msgY);
    pango_cairo_show_layout(cr, layout);
    if (other) {
        font("Sans Bold 10");
        pango_layout_set_text(layout, ("Authenticating as " + P.user).c_str(), -1);
        setSource(cr, app.color("primary"));
        cairo_move_to(cr, l.x + kPkPad, l.y + l.msgY + mh + 6);
        pango_cairo_show_layout(cr, layout);
    }

    const double fx = l.x + kPkPad, fy = l.y + l.fieldY;
    roundedRect(cr, fx, fy, inner, 52, uimetric::kControl);
    setSource(cr, app.color("surface_container_highest"));
    cairo_fill(cr);
    if (P.busy && !P.prompting) {
        font("Sans 11");
        pango_layout_set_width(layout, -1);
        pango_layout_set_text(layout, "Checking...", -1);
        int cw = 0, ch = 0;
        pango_layout_get_pixel_size(layout, &cw, &ch);
        setSource(cr, app.color("on_surface_variant"), 0.8);
        cairo_move_to(cr, fx + 22, fy + (52 - ch) / 2.0);
        pango_cairo_show_layout(cr, layout);
    } else if (P.text.empty()) {
        font("Sans 11");
        pango_layout_set_width(layout, -1);
        pango_layout_set_text(layout, P.prompt.c_str(), -1);
        int cw = 0, ch = 0;
        pango_layout_get_pixel_size(layout, &cw, &ch);
        setSource(cr, app.color("on_surface_variant"), 0.8);
        cairo_move_to(cr, fx + 22, fy + (52 - ch) / 2.0);
        pango_cairo_show_layout(cr, layout);
    } else if (P.echo) {
        font("Sans 12");
        pango_layout_set_width(layout, -1);
        pango_layout_set_text(layout, P.text.c_str(), -1);
        int cw = 0, ch = 0;
        pango_layout_get_pixel_size(layout, &cw, &ch);
        setSource(cr, app.color("on_surface"));
        cairo_move_to(cr, fx + 22, fy + (52 - ch) / 2.0);
        pango_cairo_show_layout(cr, layout);
    } else {
        size_t count = 0;
        for (unsigned char c : P.text) if ((c & 0xC0) != 0x80) count++;
        setSource(cr, app.color("on_surface"));
        const double maxDots = std::floor((inner - 44) / 14.0);
        for (size_t i = 0; i < count && i < static_cast<size_t>(maxDots); i++) {
            cairo_new_sub_path(cr);
            cairo_arc(cr, fx + 28 + i * 14.0, fy + 26, 4, 0, 2 * M_PI);
            cairo_fill(cr);
        }
    }
    if (!P.note.empty()) {
        font("Sans 10");
        pango_layout_set_width(layout, static_cast<int>(inner * PANGO_SCALE));
        pango_layout_set_text(layout, P.note.c_str(), -1);
        setSource(cr, app.color(P.noteErr ? "error" : "on_surface_variant"));
        cairo_move_to(cr, fx + 6, l.y + l.noteY);
        pango_cairo_show_layout(cr, layout);
    }

    font("Sans Bold 11");
    pango_layout_set_width(layout, -1);
    const double bh = 40, by = l.y + l.btnY;
    auto button = [&](const char* label, double right, bool filled, bool hot, double* out) {
        pango_layout_set_text(layout, label, -1);
        int bw = 0, bth = 0;
        pango_layout_get_pixel_size(layout, &bw, &bth);
        const double w = bw + 36, x = right - w;
        if (filled) { roundedRect(cr, x, by, w, bh, uimetric::kControl); setSource(cr, app.color("primary"), hot ? 0.88 : 1); cairo_fill(cr); }
        else if (hot) { roundedRect(cr, x, by, w, bh, uimetric::kControl); setSource(cr, app.color("primary"), 0.14); cairo_fill(cr); }
        setSource(cr, app.color(filled ? "on_primary" : "primary"));
        cairo_move_to(cr, x + 18, by + (bh - bth) / 2.0);
        pango_cairo_show_layout(cr, layout);
        out[0] = x; out[1] = by; out[2] = w; out[3] = bh;
        return x;
    };
    const double okX = button("OK", l.x + l.w - kPkPad, true, P.hover == 1, P.okR);
    button("Cancel", okX - 8, false, P.hover == 0, P.cancelR);

    g_object_unref(layout);
    });
    cairo_destroy(cr);
    wl_buffer* buffer = hf.finish(app.shm, &kBufferListener);
    if (!buffer) return;
    const bool blurOn = rev > 0.001;
    const std::string blurSig = (blurOn ? "pk:" : "pk0:") + std::to_string(W) + "x" + std::to_string(H);
    updateBlurRegionRect(app, P.surface, P.blur, blurSig, blurOn, 0, 0, W, H);  // the whole screen: the scrim is what is blurred
    hf.present(&P.rendering, P.surface, buffer, P.scale);
}

int pkButtonAt(const PolkitDlg& P, double x, double y) {
    auto in = [&](const double* r) { return x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3]; };
    return in(P.cancelR) ? 0 : in(P.okR) ? 1 : -1;
}

void polkitMotion(App& app) {
    PolkitDlg& P = app.pk;
    if (!P.open() || popIsOut(P.anim)) return;
    const int h = pkButtonAt(P, app.pointerX, app.pointerY);
    if (h != P.hover) { P.hover = h; drawPolkit(app); updateCursor(app); }
}

void polkitButton(App& app, uint32_t button, bool pressed) {
    PolkitDlg& P = app.pk;
    if (!P.open() || !pressed || button != 0x110 || popIsOut(P.anim)) return;
    const int b = pkButtonAt(P, app.pointerX, app.pointerY);
    if (b == 0) pkFinishRequest(app, false);
    else if (b == 1) pkSubmit(app);
}

bool polkitKey(App& app, uint32_t key) {
    constexpr uint32_t kEsc = 1, kBackspace = 14, kEnter = 28, kKpEnter = 96, kU = 22;
    PolkitDlg& P = app.pk;
    if (popIsOut(P.anim)) return false;
    if (key == kEsc) { pkFinishRequest(app, false); return false; }
    if (!P.prompting || P.busy) return false;
    const bool ctrl = app.xkbState && xkb_state_mod_name_is_active(app.xkbState, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
    if (key == kEnter || key == kKpEnter) { pkSubmit(app); return false; }
    if (key == kBackspace) {
        if (!P.text.empty()) {
            size_t n = P.text.size() - 1;
            while (n > 0 && (static_cast<unsigned char>(P.text[n]) & 0xC0) == 0x80) n--;  // a whole UTF-8 letter
            explicit_bzero(P.text.data() + n, P.text.size() - n);
            P.text.resize(n);
            drawPolkit(app);
        }
        return true;
    }
    if (ctrl && key == kU) { wipeStr(P.text); drawPolkit(app); return false; }
    if (!ctrl && app.xkbState) {
        char buf[16];
        const int n = xkb_state_key_get_utf8(app.xkbState, key + 8, buf, sizeof buf);
        if (n > 0 && static_cast<unsigned char>(buf[0]) >= 0x20 && buf[0] != 0x7f && P.text.size() < 256) {
            P.text.append(buf, n);
            if (!P.note.empty() && P.noteErr) P.note.clear();
            drawPolkit(app);
        }
    }
    return false;
}
