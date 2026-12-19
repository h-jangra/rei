

// The connector name of a screen (wl_output v4). A screen that appears while the shell runs gets its bar here, once the name is known.
void onOutputName(void* d, wl_output*, const char* name) {
    auto* info = static_cast<OutInfo*>(d);
    info->connector = name ? name : "";
    if (info->app->ready) {
        createBar(*info->app, info->output, info->name);
        syncWallpaperPalette(*info->app);
        drawSelector(*info->app);
    }
}
const wl_output_listener kOutputListener = {
    [](void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {},
    [](void* d, wl_output*, uint32_t flags, int32_t, int32_t height, int32_t refresh) {
        auto* info = static_cast<OutInfo*>(d);
        if ((flags & WL_OUTPUT_MODE_CURRENT) && height > info->app->screenH) info->app->screenH = height;
        if ((flags & WL_OUTPUT_MODE_CURRENT) && refresh > 0) info->app->refreshHz = std::max(info->app->refreshHz, (refresh + 500) / 1000);
    },
    [](void*, wl_output*) {},
    [](void*, wl_output*, int32_t) {},
    onOutputName,
    [](void*, wl_output*, const char*) {},
};

void onBlurCapabilities(void* d, ext_background_effect_manager_v1*, uint32_t flags) {
    static_cast<App*>(d)->blurCapable = (flags & EXT_BACKGROUND_EFFECT_MANAGER_V1_CAPABILITY_BLUR) != 0;
}
// Ctrl + Tab / Ctrl + Shift + Tab: the next / previous tab of the popup that is open (the clock, weather and resources popups, and the audio
// menu). MangoWC's binds are read from the config and cannot be added while the shell runs, so CTRL+Tab / CTRL+SHIFT+Tab are bound there to
// `rei 'popuptab next|prev'` for good; this ignores the command while no popup with tabs is open, so the bind never takes Ctrl + Tab from an app.
bool popupHasTabs(const App& app) {
    const ClockPanel& P = app.clockP;
    if (P.open() && P.phase < 2 && !(P.kind == 4 || P.kind == 5)) return true;
    return app.amenu.open() && app.amenu.configured;
}
void popupTabStep(App& app, int dir) {
    if (!popupHasTabs(app)) return;
    ClockPanel& P = app.clockP;
    const bool clockTabs = P.open() && P.phase < 2 && !(P.kind == 4 || P.kind == 5);
    if (clockTabs) {
        const int count = P.kind == 0 ? 3 : P.kind == 3 ? 4 : 2;
        clkSelectTab(P, (P.tab + dir + count) % count);
        P.adding = false;
        P.query.clear();
        drawClockPanel(app);
    } else if (app.amenu.open() && app.amenu.configured) {
        amSetTab(app, (app.amenu.tab + dir + 3) % 3);
    }
}
const ext_background_effect_manager_v1_listener kBlurManagerListener = {onBlurCapabilities};

void onGlobal(void* d, wl_registry* registry, uint32_t name, const char* interface, uint32_t version) {
    auto* app = static_cast<App*>(d);
    if (std::strcmp(interface, wl_compositor_interface.name) == 0) {
        app->compositor = static_cast<wl_compositor*>(wl_registry_bind(registry, name, &wl_compositor_interface, 4));
    } else if (std::strcmp(interface, wl_shm_interface.name) == 0) {
        app->shm = static_cast<wl_shm*>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
    } else if (std::strcmp(interface, wp_viewporter_interface.name) == 0 && !hidpi::disabled()) {
        app->viewporter = static_cast<wp_viewporter*>(wl_registry_bind(registry, name, &wp_viewporter_interface, 1));
    } else if (std::strcmp(interface, wp_fractional_scale_manager_v1_interface.name) == 0 && !hidpi::disabled()) {
        app->fscaleMgr = static_cast<wp_fractional_scale_manager_v1*>(wl_registry_bind(registry, name, &wp_fractional_scale_manager_v1_interface, 1));
    } else if (std::strcmp(interface, wl_seat_interface.name) == 0) {
        app->seat = static_cast<wl_seat*>(wl_registry_bind(registry, name, &wl_seat_interface, std::min(version, 5u)));
        wl_seat_add_listener(app->seat, &kSeatListener, app);
    } else if (std::strcmp(interface, wp_cursor_shape_manager_v1_interface.name) == 0) {
        app->cursorMgr = static_cast<wp_cursor_shape_manager_v1*>(
            wl_registry_bind(registry, name, &wp_cursor_shape_manager_v1_interface, 1));
    } else if (std::strcmp(interface, zwp_idle_inhibit_manager_v1_interface.name) == 0) {
        app->idleMgr = static_cast<zwp_idle_inhibit_manager_v1*>(wl_registry_bind(registry, name, &zwp_idle_inhibit_manager_v1_interface, 1));
    } else if (std::strcmp(interface, ext_background_effect_manager_v1_interface.name) == 0) {
        app->bgEffectManager = static_cast<ext_background_effect_manager_v1*>(
            wl_registry_bind(registry, name, &ext_background_effect_manager_v1_interface, std::min(version, 1u)));
        ext_background_effect_manager_v1_add_listener(app->bgEffectManager, &kBlurManagerListener, app);
    } else if (std::strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
        app->layerShell = static_cast<zwlr_layer_shell_v1*>(
            wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, std::min(version, 4u)));
    } else if (std::strcmp(interface, wl_output_interface.name) == 0) {
        const uint32_t ver = std::min(version, 4u);
        auto* output = static_cast<wl_output*>(wl_registry_bind(registry, name, &wl_output_interface, ver));
        auto info = std::make_unique<OutInfo>();
        info->app = app;
        info->output = output;
        info->name = name;
        wl_output_add_listener(output, &kOutputListener, info.get());
        app->outputs.push_back(std::move(info));
        // Outputs announced during the first roundtrip get their bar once layer-shell is bound. A screen that appears later waits for
        // its name (the bar needs it to know whether the screen is wanted); an old compositor never sends one.
        if (!app->ready) app->pendingOutputs.push_back({output, name});
        else if (ver < 4) createBar(*app, output, name);
    }
}

void onGlobalRemove(void* d, wl_registry*, uint32_t name) {
    auto* app = static_cast<App*>(d);
    for (auto& b : app->bars) {
        if (b->outputName == name) {
            Bar* bar = b.get();
            destroyBar(*bar);
            std::erase_if(app->bars, [&](const auto& x) { return x.get() == bar; });
            break;
        }
    }
    if (std::erase_if(app->outputs, [&](const auto& o) { return o->name == name; })) {
        applyCorners(*app);
        syncWallpaperPalette(*app);
        drawSelector(*app);
    }
}

const wl_registry_listener kRegistryListener = {onGlobal, onGlobalRemove};

std::string runtimeDir() {
    const char* d = std::getenv("XDG_RUNTIME_DIR");
    return d ? d : "/tmp";
}

int unixAddr(sockaddr_un& a, const std::string& path) {
    a = {};
    a.sun_family = AF_UNIX;
    if (path.size() >= sizeof a.sun_path) return -1;
    std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
    return 0;
}

int listenSocket(const std::string& path) {
    if (path.compare(0, 5, "/tmp/") == 0) return -1;  // no control socket in a world-readable place
    sockaddr_un a;
    if (unixAddr(a, path) < 0) return -1;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    unlink(path.c_str());
    if (bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0 || listen(fd, 4) < 0) {
        close(fd);
        return -1;
    }
    chmod(path.c_str(), 0600);  // only this user may talk to the shell (the runtime dir is not always 0700)
    return fd;
}

constexpr size_t kIpcRequestMax = 8192;

// `rei record region|screen|window`: MangoWM only. Toggles off when already recording, otherwise starts
// `rei record region|screen|window`: MangoWM only. `region` reuses the recording widget's own
// region capture (openCapture with record=true); window/screen start wf-recorder directly since
// their geometry is known. Toggles off when already recording.
static std::string recordTrim(const std::string& s) {
    size_t e = s.size();
    while (e > 0 && (s[e - 1] == '\n' || s[e - 1] == '\r' || s[e - 1] == ' ' || s[e - 1] == '\t')) --e;
    return s.substr(0, e);
}

void recordRegion(App& app) {
    if (wmKind() != Wm::Mango) return;
    if (app.recording) { stopRecording(app); return; }
    // Same path as the recording bar widget: opens the capture editor; Enter/Copy starts recording.
    openCapture(app, true);
}

void recordWindow(App& app) {
    if (wmKind() != Wm::Mango) return;
    if (app.recording) { stopRecording(app); return; }
    const std::string geometry = recordTrim(captureArgv({"sh", "-c", "mmsg get focusing-client | jq -r 'select(.id != null) | \"\\(.x),\\(.y) \\(.width)x\\(.height)\"'" }));
    if (geometry.empty()) { runDetached({"notify-send", "-a", "rei", "Recording", "No active window to record."}); return; }
    startRecording(app, geometry);
}

void recordScreen(App& app) {
    if (wmKind() != Wm::Mango) return;
    if (app.recording) { stopRecording(app); return; }
    std::string info = wmFocusedOutputInfo();
    while (!info.empty() && (info.back() == '\n' || info.back() == ' ')) info.pop_back();
    std::istringstream in(info);
    std::string mon;
    in >> mon;
    if (mon.empty()) { runDetached({"notify-send", "-a", "rei", "Recording", "No monitor to record."}); return; }
    startRecording(app, "", mon);
}

void handleClient(App& app, int listenFd) {
    int c = accept4(listenFd, nullptr, nullptr, SOCK_CLOEXEC);
    if (c < 0) return;
    {   // the socket carries full shell control (set/lock/quit/launch): only our own uid may use it
        ucred cred{};
        socklen_t clen = sizeof cred;
        if (getsockopt(c, SOL_SOCKET, SO_PEERCRED, &cred, &clen) == 0 && cred.uid != geteuid()) { close(c); return; }
    }
    timeval tv{0, 200000};
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char buf[kIpcRequestMax + 1];
    size_t len = 0;
    ssize_t n = 0;
    while (len < kIpcRequestMax && (n = read(c, buf + len, kIpcRequestMax - len)) > 0) {
        len += static_cast<size_t>(n);
        if (std::memchr(buf, '\n', len)) break;
    }
    std::string cmd(buf, len);
    while (!cmd.empty() && (cmd.back() == '\n' || cmd.back() == '\r')) cmd.pop_back();

    std::string reply;
    if (cmd == "ping") reply = "pong";
    else if (cmd == "volume" || cmd.rfind("volume ", 0) == 0) {
        // volume [get|up|down|set N|mute|unmute|toggle]: the default speakers; the reply is the volume it ends at
        const std::string a = cmd.size() > 7 ? cmd.substr(7) : "get";
        const bool digits = a.size() > 4 && a.rfind("set ", 0) == 0 && a.find_first_not_of("0123456789", 4) == std::string::npos && a.size() <= 7;
        if (a == "up" || a == "down") {
            app.volume = std::clamp(app.volume + (a == "up" ? app.cfg.volumeStep : -app.cfg.volumeStep), 0, app.cfg.volumeMax);
            runDetached({"wpctl", "set-volume", "-l", volLimit(app).c_str(), "@DEFAULT_AUDIO_SINK@", volStep(app, a == "down").c_str()});
            showOsd(app, OsdVolume);  // (app.volume is already the new one, so the audio event would find no change and show nothing)
        } else if (digits) {
            app.volume = std::clamp(std::atoi(a.c_str() + 4), 0, app.cfg.volumeMax);
            runDetached({"wpctl", "set-volume", "-l", volLimit(app).c_str(), "@DEFAULT_AUDIO_SINK@", (std::to_string(app.volume) + "%").c_str()});
            showOsd(app, OsdVolume);
        } else if (a == "mute" || a == "unmute" || a == "toggle") {
            app.muted = a == "toggle" ? !app.muted : a == "mute";
            runDetached({"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", a == "toggle" ? "toggle" : a == "mute" ? "1" : "0"});
            showOsd(app, OsdVolume);
        } else if (a != "get") {
            reply = "usage: volume [get|up|down|set N|mute|unmute|toggle]";
        }
        if (reply.empty()) reply = std::to_string(app.volume) + (app.muted ? " muted" : "");
    }
    else if (cmd == "usercard image" || cmd.rfind("usercard image ", 0) == 0) {
        std::string path = cmd.size() > 15 ? cmd.substr(15) : "";
        while (!path.empty() && path.back() == ' ') path.pop_back();
        if (path == "-") path.clear();
        if (!path.empty() && access(expandHome(path).c_str(), R_OK) != 0) reply = "no such file";
        else { userSetImage(app, path); reply = "ok"; }
    }
    else if (cmd.rfind("widget ", 0) == 0) {
        std::istringstream in(cmd.substr(7));
        std::string name, state;
        int w = 0, h = 0, l = 0, t = 0;
        in >> name >> state;
        const bool sized = static_cast<bool>(in >> w >> h >> l >> t);
        DeskWidget* found = nullptr;
        for (DeskWidget* d : deskList(app)) if (d->name == name) found = d;
        if (found && sized) {
            w = found->resizable ? std::clamp(w, found->minW, found->maxW) : std::clamp(w, 100, 1600);
            h = found->resizable ? std::clamp(h, found->minH, found->maxH) : std::clamp(h, 60, 1200);
        }
        if (found && state == "edit") { if (found->open()) deskToggleEdit(app, *found); reply = "ok"; }
        else if (found && state == "move" && sized && found->open() && deskGlideTo(app, *found, w, h, std::clamp(l, 0, 4000), std::clamp(t, 0, 4000))) reply = "ok";
        else if (!found || (state != "on" && state != "off" && state != "move")) reply = "usage: widget NAME on|off|edit|move [W H LEFT TOP]";
        else {
            if (found->open()) deskClose(app, *found);  // ("move" of a widget that cannot glide opens it at the new place, like "on")
            if (sized) {
                found->w = w;
                found->h = h;
                found->ml = std::clamp(l, -1, 4000);
                found->mt = std::clamp(t, 0, 4000);
                found->pinned = found->ml >= 0;
            }
            if (state == "on" || state == "move") deskOpen(app, *found); else found->enabled = false;
            deskSave(*found);
            reply = "ok";
        }
    }
    else if (cmd == "applytheme" || cmd.rfind("applytheme ", 0) == 0) {
        const std::string path = cmd.size() > 11 ? cmd.substr(11) : "";
        applyTheme(app, path.empty() ? app.wallpaper : path);
        reply = "ok";
    }
    else if (cmd == "videosync") { videoPauseSync(app, true); reply = "ok"; }
    else if (cmd == "tzsync") { timeZoneSync(app); reply = "ok"; }
    else if (cmd.rfind("wallpaper ", 0) == 0) {
        changeWallpaper(app, cmd.substr(10));
        app.paletteWallpaper = app.wallpaper;
        syncWallpaperPalette(app);
        reply = "ok";
    }
    else if (cmd.rfind("workspace ", 0) == 0) { focusWorkspace(app, std::atoi(cmd.c_str() + 10)); reply = "ok"; }
    else if (cmd == "workspace") reply = std::to_string(app.workspace);
    else if (cmd == "music") reply = app.musicStatus + " / " + app.musicArtist + " / " + app.musicTitle + " / art=" + (app.musicArt ? "yes" : "no");
    else if (cmd.rfind("notifications ", 0) == 0) { app.notifCount = std::max(0, std::atoi(cmd.c_str() + 14)); drawAll(app); reply = "ok"; }
    else if (cmd.rfind("quick ", 0) == 0) { quickAction(app, std::atoi(cmd.c_str() + 6)); drawAll(app); reply = "ok"; }
    else if (cmd == "screenshot" || cmd.rfind("screenshot ", 0) == 0) {
        const std::string mode = cmd.size() > 11 ? cmd.substr(11) : "region";
        if (mode == "region") { openCapture(app); reply = "ok"; }
        else if (mode == "ocr" || mode == "lens" || mode == "qr") { openCapture(app, false, mode == "ocr" ? 1 : mode == "lens" ? 2 : 3); reply = "ok"; }
        else if (mode == "qrcode") reply = "usage: qr <text>";
        else if (mode == "screen" || mode == "window") { runScreenshot(app, mode.c_str()); reply = "ok"; }
        else if (cmd == "screenshot edit") { openCaptureClipboard(app); reply = "ok"; }
        else if (cmd.rfind("screenshot edit ", 0) == 0) { openCaptureFile(app, cmd.substr(16)); reply = "ok"; }
        else reply = "usage: screenshot region|screen|window|edit|ocr|lens";
    }
    else if (cmd.rfind("network ", 0) == 0) {
        app.netKind = cmd.substr(8);
        drawAll(app);
        reply = "ok";
    }
    else if (cmd == "selector" || cmd.rfind("selector ", 0) == 0) {
        const std::string a = cmd.size() > 9 ? cmd.substr(9) : "toggle";
        if (a == "--all") openSelectorDestination(app, "");
        else if (a.starts_with("--monitor ")) {
            const std::string connector = a.substr(10);
            const bool connected = std::any_of(app.outputs.begin(), app.outputs.end(), [&](const auto& output) {
                return output->connector == connector;
            });
            if (!app.cfg.perMonitorWallpapers) reply = "Enable Per-monitor wallpapers in Settings first";
            else if (!connected || !wallpaperTargetAvailable(app, connector)) reply = "Monitor unavailable: " + connector;
            else openSelectorDestination(app, connector);
        } else if (a == "open") openSelector(app);
        else if (a == "close") retractSelector(app);
        else if (a == "toggle") toggleSelector(app);
        else reply = "usage: selector [toggle|open|close|--all|--monitor CONNECTOR]";
        if (reply.empty()) reply = app.sel.open() && !popIsOut(app.sel.anim) ? "open" : "closed";
    }
    else if (cmd == "identify" || cmd.rfind("identify ", 0) == 0) {
        openIdentify(app, cmd.size() > 9 ? cmd.substr(9) : "");
        reply = std::to_string(g_idSurfs.size());
    }
    else if (cmd == "desktopmenu" || cmd.rfind("desktopmenu ", 0) == 0) {
        const std::string a = cmd.size() > 12 ? cmd.substr(12) : "open";
        if (a.rfind("open", 0) == 0) {
            double x = -1, y = -1;
            if (std::sscanf(a.c_str(), "open %lf %lf", &x, &y) == 2) { app.pointerX = x; app.pointerY = y; }
            Bar* bar = app.wallBar ? app.wallBar : (app.bars.empty() ? nullptr : app.bars[0].get());
            if (bar && !app.dmenu.open()) openDesktopMenu(app, bar);
        } else retractDesktopMenu(app);
        reply = app.dmenu.open() && !popIsOut(app.dmenu.anim) ? "open" : "closed";
    }
    else if (cmd == "audiomenu" || cmd.rfind("audiomenu ", 0) == 0) {
        const std::string a = cmd.size() > 10 ? cmd.substr(10) : "open";
        AudioMenu& A = app.amenu;
        if (a.rfind("open", 0) == 0) {
            double x = 1635, y = 22;
            std::sscanf(a.c_str(), "open %lf %lf", &x, &y);
            app.pointerX = x;
            app.pointerY = y;
            Bar* bar = app.hoverBar ? app.hoverBar : (app.bars.empty() ? nullptr : app.bars[0].get());
            if (bar && !A.open()) openAudioMenu(app, bar);
        } else if (a.rfind("tab ", 0) == 0) {
            const std::string t = a.substr(4);
            amSetTab(app, t == "input" ? AudioMenu::TabInput : t == "apps" ? AudioMenu::TabApps : AudioMenu::TabOutput);
        } else retractAudioMenu(app);
        reply = A.open() && !popIsOut(A.anim) ? "open tab=" + std::to_string(A.tab) : "closed";
    }
    else if (cmd == "shapes") {
        for (const auto& [name, nums] : materialShapes()) reply += (reply.empty() ? "" : " ") + name;
    }
    else if (cmd == "launcher" || cmd.rfind("launcher ", 0) == 0) {
        const std::string a = cmd.size() > 9 ? cmd.substr(9) : "toggle";
        if (a == "open") openLauncherOrOverview(app);
        else if (a == "close") retractLauncher(app);
        else if (a == "grid") {
            Launcher& L = app.launcher;
            if (L.open() && L.gridMode && !L.gridClosing && !popIsOut(L.anim)) retractLauncher(app);
            else { openLauncherOrOverview(app); launcherEnterGrid(app); }
        } else if (a.rfind("query ", 0) == 0) {
            openLauncherOrOverview(app);
            launcherLeaveGrid(app);
            app.launcher.text = a.substr(6);
            app.launcher.cursor = app.launcher.anchor = app.launcher.text.size();
            updateLauncherResults(app);
            drawLauncher(app);
        } else if (a == "clipboard" || a == "emoji") {
            const char pfx = a == "clipboard" ? kPfxClipboard : kPfxEmoji;
            Launcher& L = app.launcher;
            if (L.open() && !L.gridMode && !popIsOut(L.anim) && !L.text.empty() && L.text[0] == pfx) retractLauncher(app);
            else {
                openLauncherOrOverview(app);
                launcherLeaveGrid(app);
                L.text = std::string(1, pfx);
                L.cursor = L.anchor = L.text.size();
                launcherTextChanged(app);
                drawLauncher(app);
            }
        } else if (a == "results") {
            for (const auto& r : app.launcher.results) reply += (reply.empty() ? "" : " | ") + r.type + ": " + r.name;
            if (reply.empty()) reply = "(none)";
            reply += '\n';
            (void)!write(c, reply.data(), reply.size());
            close(c);
            return;
        } else toggleLauncher(app);
        reply = app.launcher.open() && !popIsOut(app.launcher.anim) ? "open" : "closed";
    }
    else if (cmd.rfind("brightness", 0) == 0) {
        // brightness [up|down|set N] [output]: the monitor in focus, or the one named
        std::string a = cmd.size() > 11 ? cmd.substr(11) : "get", output;
        if (a.rfind("set ", 0) == 0) {
            const size_t sp = a.find(' ', 4);
            if (sp != std::string::npos) { output = a.substr(sp + 1); a.resize(sp); }
        } else if (const size_t sp = a.find(' '); sp != std::string::npos) { output = a.substr(sp + 1); a.resize(sp); }
        if (a == "up") changeBrightness(app, 5, -1, output);
        else if (a == "down") changeBrightness(app, -5, -1, output);
        else if (a.rfind("set ", 0) == 0) changeBrightness(app, 0, std::atoi(a.c_str() + 4), output);
        else brightnessFollowFocus(app);  // (get: reads the screen in focus when its value is not known yet; ask again a moment later)
        reply = app.brightFailed ? "the screen does not answer: install brightnessctl (laptop) or ddcutil (external monitor) and check you are in the video group"
                : app.brightness < 0 ? "unknown (asking the monitor)" : std::to_string(app.brightness);
    }
    else if (cmd == "conflicts") { const size_t n = openConflicts(app, true); reply = n ? std::to_string(n) + " conflicting program(s)" : "none"; }
    else if (cmd == "forcequit") { openForceQuit(app); reply = app.fq.surface ? "open" : "closed"; }
    else if (cmd == "osd volume") { showOsd(app, OsdVolume); reply = "ok"; }
    else if (cmd == "osd brightness") { showOsd(app, OsdBrightness); reply = "ok"; }
    else if (cmd == "notifs") {
        for (const auto& n : app.notifs)
            reply += "#" + std::to_string(n.id) + " app=[" + n.app + "] icon=[" + n.icon + "] entry=[" + n.desktopEntry + "] -> " + notifSolarIcon(n) + "\n";
        (void)!write(c, reply.data(), reply.size());
        close(c);
        return;
    }
    else if (cmd == "panel" || cmd.rfind("panel ", 0) == 0) {
        const std::string a = cmd.size() > 6 ? cmd.substr(6) : "toggle";
        if (a == "open") openNotifPanel(app);
        else if (a == "close") retractNotifPanel(app);
        else toggleNotifPanel(app);
        reply = app.panel.open() && !popIsOut(app.panel.anim) ? "open" : "closed";
    }
    else if (cmd == "clockpanel" || cmd.rfind("clockpanel ", 0) == 0) {
        const std::string a = cmd.size() > 11 ? cmd.substr(11) : "toggle";
        if (clkIpcTab(app, a)) {}
        else if (a == "open") openClockPanel(app, nullptr);
        else if (a == "close") retractClockPanel(app);
        else toggleClockPanel(app);
        reply = app.clockP.open() && app.clockP.phase < 2 ? "open" : "closed";
    }
    else if (cmd == "weatherpanel" || cmd.rfind("weatherpanel ", 0) == 0) {
        const std::string a = cmd.size() > 13 ? cmd.substr(13) : "toggle";
        if (clkIpcTab(app, a)) {}
        else if (a == "open") { if (app.clockP.open() && app.clockP.kind != 1) closeClockPanel(app); openClockPanel(app, nullptr, 1); }
        else if (a == "close") retractClockPanel(app);
        else toggleClockPanel(app, nullptr, 1);
        reply = app.clockP.open() && app.clockP.kind == 1 && app.clockP.phase < 2 ? "open" : "closed";
    }
    else if (cmd == "aipanel" || cmd.rfind("aipanel ", 0) == 0) {
        const std::string a = cmd.size() > 8 ? cmd.substr(8) : "toggle";
        if (clkIpcTab(app, a)) {}
        else if (a == "close") retractClockPanel(app);
        else if (a == "open") { if (app.clockP.open() && app.clockP.kind != 2) closeClockPanel(app); openClockPanel(app, nullptr, 2); }
        else toggleClockPanel(app, nullptr, 2);
        reply = app.clockP.open() && app.clockP.kind == 2 && app.clockP.phase < 2 ? "open" : "closed";
    }
    else if (cmd == "respanel" || cmd.rfind("respanel ", 0) == 0) {
        const std::string a = cmd.size() > 9 ? cmd.substr(9) : "toggle";
        if (clkIpcTab(app, a)) {}
        else if (a == "close") retractClockPanel(app);
        else if (a == "open") { if (app.clockP.open() && app.clockP.kind != 3) closeClockPanel(app); openClockPanel(app, nullptr, 3, 1); }
        else toggleClockPanel(app, nullptr, 3, 1);
        reply = app.clockP.open() && app.clockP.kind == 3 && app.clockP.phase < 2 ? "open" : "closed";
    }
    else if (cmd == "batterypanel" || cmd.rfind("batterypanel ", 0) == 0) {
        const std::string a = cmd.size() > 13 ? cmd.substr(13) : "toggle";
        if (a == "close") retractClockPanel(app);
        else if (a == "open") { if (app.clockP.open() && app.clockP.kind != 4) closeClockPanel(app); openClockPanel(app, nullptr, 4); }
        else toggleClockPanel(app, nullptr, 4);
        reply = app.clockP.open() && app.clockP.kind == 4 && app.clockP.phase < 2 ? "open" : "closed";
    }
    else if (cmd == "media" || cmd.rfind("media ", 0) == 0) {
        const std::string a = cmd.size() > 6 ? cmd.substr(6) : "toggle";
        if (a == "open") openMediaPanel(app);
        else if (a == "close") retractMediaPanel(app);
        else toggleMediaPanel(app);
        reply = app.media.open() && !popIsOut(app.media.anim) ? "open" : "closed";
    }
    else if ([&] { for (DeskWidget* w : deskList(app)) if (cmd == w->name || cmd.rfind(std::string(w->name) + " ", 0) == 0) return true; return false; }()) {  // the desktop widgets (todo, weather, player): show | hide | toggle
        DeskWidget* d = nullptr;
        for (DeskWidget* w : deskList(app)) if (cmd == w->name || cmd.rfind(std::string(w->name) + " ", 0) == 0) d = w;
        const size_t sp = cmd.find(' ');
        const std::string a = sp == std::string::npos ? "toggle" : cmd.substr(sp + 1);
        if (a == "show") deskOpen(app, *d);
        else if (a == "hide") deskClose(app, *d);
        else if (d->open()) deskClose(app, *d);
        else deskOpen(app, *d);
        reply = d->open() ? "shown" : "hidden";
    }
    else if (cmd == "widgets" || cmd.rfind("widgets ", 0) == 0) {
        const std::string a = cmd.size() > 8 ? cmd.substr(8) : "";
        const bool now = app.cfg.widgetsLocked != 0;
        const bool to = a == "lock" ? true : a == "unlock" ? false : !now;
        const std::string err = setConfig(app, "widgetsLocked", to ? "1" : "0");
        if (err.empty()) { applyConfig(app); drawAll(app); }
        reply = err.empty() ? (app.cfg.widgetsLocked ? "locked" : "unlocked") : err;
    }
    else if (cmd == "lock") { startLock(); reply = "ok"; }
    else if (cmd == "control" || cmd.rfind("control ", 0) == 0) {
        const std::string a = cmd.size() > 8 ? cmd.substr(8) : "toggle";
        if (a == "open") openControlCenter(app);
        else if (a == "close") retractControlCenter(app);
        else if (a == "wifi" || a == "bt") ccOpenPage(app, a == "wifi" ? CcPageWifi : CcPageBt);
        else toggleControlCenter(app);
        reply = app.cc.open() && !popIsOut(app.cc.anim) ? "open" : "closed";
    }
    else if (cmd == "switcher" || cmd.rfind("switcher ", 0) == 0) {
        // MangoWC's own switcher: it opens and cycles with these and closes itself when the modifier that opened it is released (or on a click
        // outside the panel), so IPC can start it but cannot close it.
        const std::string a = cmd.size() > 9 ? cmd.substr(9) : "open";
        if (a == "close" || a == "commit") reply = "unsupported";
        else {
            captureArgv({"mmsg", "dispatch", std::string("switcher,") + (a == "prev" ? "prev" : "next")});
            reply = "ok";
        }
    }
    else if (cmd == "power" || cmd.rfind("power ", 0) == 0) {
        const std::string a = cmd.size() > 6 ? cmd.substr(6) : "toggle";
        if (a == "open") openPowerMenu(app);
        else if (a == "close") retractPowerMenu(app);
        else togglePowerMenu(app);
        reply = (app.power.open() && !popIsOut(app.power.anim)) || (app.ic.open() && g_icPowerMode && !popIsOut(app.ic.anim)) ? "open" : "closed";
    }
    else if (cmd == "updates" || cmd == "updates check") {
        startUpdatesNow(app);
        reply = "ok";
    }
    else if (cmd == "settings" || cmd.rfind("settings ", 0) == 0) {
        toggleSettings();
        reply = "ok";
    }
    else if (cmd == "player" || cmd.rfind("player ", 0) == 0) {
        togglePlayer(cmd.size() > 7 ? cmd.substr(7) : "");
        reply = "ok";
    }
    else if (cmd == "files" || cmd.rfind("files ", 0) == 0) {
        openFiles(cmd.size() > 6 ? cmd.substr(6) : "");
        reply = "ok";
    }
    else if (cmd == "text" || cmd.rfind("text ", 0) == 0) {
        openText(cmd.size() > 5 ? cmd.substr(5) : "");
        reply = "ok";
    }
    else if (cmd == "software" || cmd.rfind("software ", 0) == 0) {
        openSoftware();
        reply = "ok";
    }
    else if (cmd == "videos" || cmd.rfind("videos ", 0) == 0) {
        openVideos(cmd.size() > 7 ? cmd.substr(7) : "");
        reply = "ok";
    }
    else if (cmd == "images" || cmd.rfind("images ", 0) == 0) {
        openImages(cmd.size() > 7 ? cmd.substr(7) : "");
        reply = "ok";
    }
    else if (cmd == "calculator" || cmd.rfind("calculator ", 0) == 0) {
        openCalculator(cmd.size() > 10 ? cmd.substr(10) : "");
        reply = "ok";
    }
    else if (cmd == "viewer" || cmd.rfind("viewer ", 0) == 0) {
        openViewer(cmd.size() > 7 ? cmd.substr(7) : "");
        reply = "ok";
    }
    else if (cmd == "tools" || cmd.rfind("tools ", 0) == 0) {
        toggleTools();
        reply = "ok";
    }
    else if (cmd == "tasks" || cmd.rfind("tasks ", 0) == 0) {
        toggleTasks();
        reply = "ok";
    }
    else if (cmd == "dnd" || cmd.rfind("dnd ", 0) == 0) {
        const std::string a = cmd.size() > 4 ? cmd.substr(4) : "toggle";
        setDoNotDisturb(app, a == "on" ? true : a == "off" ? false : !app.cfg.doNotDisturb);
        reply = app.cfg.doNotDisturb ? "on" : "off";
    }
    else if (cmd == "magnifier" || cmd.rfind("magnifier ", 0) == 0) reply = "unsupported";  // (MangoWC has no magnifier: see docs/features.md)
    else if (cmd.rfind("timer", 0) == 0 || cmd.rfind("stopwatch", 0) == 0 || cmd.rfind("reminder", 0) == 0) {
        const size_t sp = cmd.find(' ');
        reply = timersCommand(app, cmd.substr(0, sp), sp == std::string::npos ? "" : cmd.substr(sp + 1));
        timersCheck(app);
    }
    else if (cmd == "osk" || cmd.rfind("osk ", 0) == 0) {
        const std::string a = cmd.size() > 4 ? cmd.substr(4) : "toggle";
        if (a == "open") openOsk(app); else if (a == "close") closeOsk(app); else toggleOsk(app);
        drawAll(app);  // (the quick action lights while it is open)
        reply = app.osk.surface ? "open" : "closed";
    }
    else if (cmd.rfind("qr ", 0) == 0) { openQrCard(app, cmd.substr(3)); reply = app.qr.surface ? "open" : "failed"; }
    else if (cmd == "popuptab next" || cmd == "popuptab prev") { popupTabStep(app, cmd == "popuptab next" ? 1 : -1); reply = "ok"; }
    else if (cmd == "overview close") { closeOverview(app); reply = "ok"; }
    else if (cmd == "overview") { openOverview(app); reply = "ok"; }  // (MangoWC's own overview: the shell cannot ask it whether it is open)
    else if (cmd.rfind("privacy", 0) == 0) {  // privacy [mic|cam|screen ...|off]: preview the indicators by hand (no argument: the state now)
        PrivacyBar& P = app.privacy;
        std::string arg = cmd.size() > 8 ? cmd.substr(8) : "";
        if (!arg.empty()) {
            P.test = arg != "off";
            P.mic = P.test && arg.find("mic") != std::string::npos ? "preview" : "";
            P.cam = P.test && arg.find("cam") != std::string::npos ? "preview" : "";
            P.screen = P.test && arg.find("screen") != std::string::npos ? "preview" : "";
            if (!P.test) privacyApply(app);
            drawAll(app);
        }
        reply = (P.mic.empty() ? "" : "mic: " + P.mic + "\n") + (P.cam.empty() ? "" : "cam: " + P.cam + "\n") + (P.screen.empty() ? "" : "screen: " + P.screen + "\n");
        if (reply.empty()) reply = "nothing in use";
    }
    else if (cmd == "drives") {  // opens the removable drives popup at its bar button (for a key bind or a test)
        Bar* bar = mainBar(app);
        if (bar && !sideBar(app) && hasSlot(*bar, "drives") && drivesVisible(app)) {
            app.pointerX = slotX(*bar, "drives") + kQuickBox / 2.0 + app.cfg.frame;
            app.pointerY = bar->height / 2.0;
            toggleDrivesMenu(app, bar);
            reply = app.drivesMenu.open() ? "open" : "closed";
        } else reply = "no drives";
    }
    else if (cmd == "visualizer" || cmd.rfind("visualizer ", 0) == 0) deskVizToggle(app, cmd.size() > 11 ? cmd.substr(11) : "toggle", reply);
    else if (cmd == "game" || cmd.rfind("game ", 0) == 0) {
        const std::string a = cmd.size() > 5 ? cmd.substr(5) : "toggle";
        if (a == "open") openGame(app); else if (a == "close") retractGame(app); else toggleGame(app);
        reply = app.game.surface && !app.game.closing ? "open" : "closed";
    }
    else if (cmd == "recording") reply = app.recording ? "recording" : "idle";
    else if (cmd == "record" || cmd.rfind("record ", 0) == 0) {
        const std::string mode = cmd.size() > 6 ? cmd.substr(7) : "";
        if (mode == "region") { recordRegion(app); reply = "ok"; }
        else if (mode == "window") { recordWindow(app); reply = "ok"; }
        else if (mode == "screen") { recordScreen(app); reply = "ok"; }
        else reply = "usage: record region|screen|window";
    }
    else if (cmd == "config") reply = "workspaces=" + std::to_string(app.cfg.workspaces) + " frame=" + std::to_string(app.cfg.frame) + " doNotDisturb=" + std::to_string(app.cfg.doNotDisturb) + " notificationTimeout=" + std::to_string(app.cfg.notificationTimeout) + " networkAlways=" + std::to_string(app.cfg.networkAlways) + " barOpacity=" + std::to_string(app.cfg.barOpacity) + " left=" + joinQuoted(app.cfg.layoutLeft) + " center=" + joinQuoted(app.cfg.layoutCenter) + " right=" + joinQuoted(app.cfg.layoutRight) + " barPosition=" + app.cfg.barPosition + " barAutoHide=" + std::to_string(app.cfg.barAutoHide) + " barHidden=" + std::to_string(app.cfg.barHidden) + " barStyle=" + app.cfg.barStyle + " workspaceStyle=" + app.cfg.workspaceStyle + " colorScheme=" + app.cfg.colorScheme + " wallpaperTransition=" + app.cfg.wallpaperTransition + " wallpaperTransitionMs=" + std::to_string(app.cfg.wallpaperTransitionMs) + " colorMode=" + app.cfg.colorMode + " selectorShape=" + app.cfg.selectorShape + " notificationShape=" + app.cfg.notificationShape + " preferredPlayer=" + app.cfg.preferredPlayer + " iconStyle=" + app.cfg.iconStyle + " uiBackground=" + app.cfg.uiBackground;
    else if (cmd == "collage" || cmd.rfind("collage ", 0) == 0) reply = collageCommand(app, cmd.size() > 8 ? cmd.substr(8) : "");
    else if (cmd == "bar" || cmd.rfind("bar ", 0) == 0) {
        // bar [toggle|on|off]: hide and show the bar; the auto mode (barAutoHide) still decides when it is shown on its own
        const std::string a = cmd.size() > 4 ? cmd.substr(4) : "toggle";
        if (a == "toggle") {
            const std::string err = setConfig(app, "barHidden", app.cfg.barHidden ? "0" : "1");
            if (err.empty()) applyConfig(app);
            reply = err.empty() ? (app.cfg.barHidden ? "hidden" : "shown") : err;
        } else if (a == "on" || a == "off") {
            const std::string err = setConfig(app, "barHidden", a == "on" ? "0" : "1");
            if (err.empty()) applyConfig(app);
            reply = err.empty() ? (app.cfg.barHidden ? "hidden" : "shown") : err;
        } else reply = "usage: bar [toggle|on|off]";
    }
    else if (cmd.rfind("set ", 0) == 0) {
        const size_t sp = cmd.find(' ', 4);
        const std::string key = sp == std::string::npos ? "" : cmd.substr(4, sp - 4), val = sp == std::string::npos ? "" : cmd.substr(sp + 1);
        const std::string err = sp == std::string::npos ? "usage: set <key> <value>"
                              : (key == "selectorShape" || key == "notificationShape" || key == "centeredWallpaperShape") && !materialShapes().count(val) ? "unknown shape (try: shapes)"
                                                                                       : setConfig(app, key, val);
        if (err.empty()) applyConfig(app);
        if (err.empty() && key == "workspaces") {
            app.wsCount = app.cfg.workspaces;
            syncMangoWorkspaceCount(app, true);
            drawAll(app);
        }
        if (err.empty() && key == "hideEmptyWorkspaces") drawAll(app);
        if (err.empty() && key.compare(0, 6, "border") == 0) applyBorders(app);
        if (err.empty() && (key == "colorMode" || key == "colorScheme" || key == "accent" || key == "theme" || key.compare(0, 5, "theme") == 0))
            runPalette(app, app.wallpaper);
        reply = err.empty() ? "ok" : err;
    }
    else if (cmd == "tray") {
        reply = std::to_string(app.tray.size()) + " items:";
        for (const auto& t : app.tray) reply += " [" + t.id + " | " + t.title + " | " + t.status + " | " + t.iconName + (t.pw ? " +pixmap" : "") + (t.isMenu ? " menu" : "") + "]";
    }
    else if (cmd == "tray match") {
        for (const auto& t : app.tray) {
            const TrayWindow w = trayFindWindow(app, t);
            reply += "[" + t.id + " -> " + (w.rank < 0 ? std::string("no window") : w.cls + " " + w.id + " by " + w.how + (w.rank == 0 ? " (focused)" : "")) + "] ";
        }
    }
    else if (cmd.rfind("tray click ", 0) == 0) { trayClick(app, std::atoi(cmd.c_str() + 11), false); reply = "ok"; }
    else if (cmd == "tray open" || cmd == "tray close") { app.trayOpen = cmd == "tray open"; drawAll(app); reply = "ok"; }
    else if (cmd == "accentpick") { pickAccent(); reply = "ok"; }
    else if (cmd.rfind("periph ", 0) == 0) {
        App::Periph d;
        char st[32] = "", kd[32] = "";
        int n = std::sscanf(cmd.c_str() + 7, "%d %31s %31s", &d.pct, st, kd);
        app.periph.clear();
        if (n >= 3) { d.state = st; d.kind = kd; d.name = cmd.size() > 7 + 1 ? "Test device" : ""; app.periph.push_back(d); }
        drawAll(app);
        reply = app.periph.empty() ? "no devices" : "device " + std::to_string(d.pct) + "% " + d.state;
    }
    else if (cmd.rfind("battery", 0) == 0) {
        const std::string arg = cmd.size() > 8 ? cmd.substr(8) : "";
        app.batFake = arg == "off" ? "" : arg;
        updateBattery(app);
        drawAll(app);
        reply = app.batPresent ? "battery " + std::to_string(app.batPct) + (app.batCharging ? " charging" : "") : "no battery";
    }
    else if (cmd == "quit") { app.running = false; reply = "bye"; }
    else if (cmd == "restart") { restartShell(); reply = "restarting"; }
    else reply = "unknown command";
    reply += '\n';
    (void)!write(c, reply.data(), reply.size());
    close(c);
}

// ---- the video wallpaper stops when nobody sees it (scripts/video_wallpaper.sh, mpvpaper) -------------------------------------------------------
// A stopped mpvpaper (SIGSTOP) keeps its last picture on the screen and costs nothing. Stops: every screen has a fullscreen window (MangoWC),
// the computer runs on battery, the lock screen is up. askCovered: ask the compositor again (after the events that can change it).
bool videoWallpaperOn() { return access((stateDir() + "/video-wallpaper.txt").c_str(), F_OK) == 0; }
bool lockScreenUp() {
    const char* rt = std::getenv("XDG_RUNTIME_DIR");
    std::ifstream f(std::string(rt ? rt : "/tmp") + "/rei-locked");
    int pid = 0;
    return (f >> pid) && pid > 0 && kill(pid, 0) == 0;
}
// The time zone of the computer is what /etc/localtime points to (timedatectl swaps it). localtime_r keeps the zone it first read, so after a change
// tzset() has to be called: then the bar, the clocks of the desktop and the calendar show the new time without restarting the shell.
bool timeZoneSync(App& app) {
    static std::string last;
    char buf[PATH_MAX];
    const ssize_t n = readlink("/etc/localtime", buf, sizeof buf - 1);
    std::string now = n > 0 ? std::string(buf, static_cast<size_t>(n)) : "";
    if (n <= 0) {  // (a copy of the file instead of a link: its modification time says)
        struct stat st{};
        if (stat("/etc/localtime", &st) == 0) now = "file:" + std::to_string(static_cast<long long>(st.st_mtime));
    }
    if (last.empty()) { last = now; return false; }
    if (now == last) return false;
    last = now;
    tzset();
    app.clockTime.clear();
    updateClock(app);
    drawAll(app);
    return true;
}

void videoPauseSync(App& app, bool askCovered) {
    if (!videoWallpaperOn()) { app.videoPaused = false; return; }
    // covered: every screen has a fullscreen window (MangoWC's clients report it directly)
    if (askCovered && app.cfg.videoPauseFullscreen && wmKind() == Wm::Mango)
        app.videoCovered = wmAllMonitorsCoveredByFullscreen();
    const bool onBattery = app.cfg.videoPauseBattery && app.batPresent && !app.batCharging;
    const bool covered = app.cfg.videoPauseFullscreen && app.videoCovered;
    const bool want = onBattery || covered || lockScreenUp();
    if (want == app.videoPaused) return;
    app.videoPaused = want;
    videoWallpaper(want ? "pause" : "resume");
}

// MangoWC: a pipe from one of its watch streams (`mmsg watch all-monitors`, `all-clients`). One JSON line per change.
int mangoWatchFd(const char* stream) {
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK) < 0) return -1;
    if (fork() == 0) {
        childSignalReset();
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        dup2(p[1], STDOUT_FILENO);
        const int nul = open("/dev/null", O_WRONLY);
        dup2(nul, STDERR_FILENO);
        execlp("mmsg", "mmsg", "watch", stream, nullptr);
        _exit(127);
    }
    close(p[1]);
    return p[0];
}

// The all-monitors stream holds the tags, the active client and the keyboard layout.
int mangoEventFd() { return mangoWatchFd("all-monitors"); }
// The all-clients stream holds the special workspace state (Tag 0 and the scratchpad flags are in no tag list).
int mangoClientsEventFd() { return mangoWatchFd("all-clients"); }

// The event stream of the running compositor, or -1 when there is none.
int wmEventSocket() { return wmKind() == Wm::Mango ? mangoEventFd() : -1; }
int wmClientsEventSocket() { return wmKind() == Wm::Mango ? mangoClientsEventFd() : -1; }

// The client watch: the whole client list after every change, read for the special workspace state.
bool readMangoClients(App& app, int fd, std::string& pending) {
    char buf[4096];
    bool eof = false;
    for (;;) {
        const ssize_t n = read(fd, buf, sizeof buf);
        if (n > 0) {
            pending.append(buf, static_cast<size_t>(n));
            if (static_cast<size_t>(n) < sizeof buf) break;
            continue;
        }
        if (n == 0) { eof = true; break; }
        if (errno == EAGAIN || errno == EINTR) break;
        return false;
    }
    bool changed = false;
    size_t pos = 0, nl;
    while ((nl = pending.find('\n', pos)) != std::string::npos) {
        const std::string line = pending.substr(pos, nl - pos);
        pos = nl + 1;
        if (line.rfind("{\"clients\":", 0) == 0 && applyMangoSpecial(app, parseMangoClientsJson(line))) changed = true;
    }
    if (pos > 0) pending.erase(0, pos);
    if (changed) drawAll(app);
    return !eof;
}

bool readWmEvents(App& app, int fd, std::string& pending) {
    char buf[4096];
    bool eof = false;
    for (;;) {
        const ssize_t n = read(fd, buf, sizeof buf);
        if (n > 0) {
            pending.append(buf, static_cast<size_t>(n));
            if (static_cast<size_t>(n) < sizeof buf) break;
            continue;
        }
        if (n == 0) { eof = true; break; }
        if (errno == EAGAIN || errno == EINTR) break;
        return false;
    }
    bool changed = false, sawLine = false;
    WmEvents ev;
    size_t pos = 0, nl;
    while ((nl = pending.find('\n', pos)) != std::string::npos) {
        std::string line = pending.substr(pos, nl - pos);
        pos = nl + 1;
        if (line.empty()) continue;
        if (wmKind() == Wm::Mango && line == app.wmLastWatchLine) continue;
        app.wmLastWatchLine = line;
        wmClassifyEvent(line, ev);
        sawLine = true;
    }
    if (pos > 0) pending.erase(0, pos);
    if (!sawLine) return !eof;

    MangoBatchGuard wmBatch(wmKind() == Wm::Mango && !ev.parsedMonitors.empty() ? &ev.parsedMonitors : nullptr);

    if (wmKind() == Wm::Mango && app.wmHasWatch && !ev.tagsSig.empty()) {
        const std::string activeApp = ev.activeTitle ? ev.activeTitle->first : std::string();
        const bool clientSetChanged = ev.tagsSig != app.wmTagsSig ||
                                      ev.activeMonitor != app.wmActiveMonitor ||
                                      (ev.workspace > 0 && ev.workspace != app.workspace) ||
                                      (ev.hasOccupied && ev.occupiedSet != app.occupied) ||
                                      (app.wmActiveClientId >= 0 && ev.activeClientId >= 0 && ev.activeClientId != app.wmActiveClientId) ||
                                      activeApp != app.wmActiveAppid;
        const bool fullscreenChanged = ev.hasActiveFullscreen != app.wmHasActiveFullscreen ||
                                         ev.activeFullscreen != app.wmActiveFullscreen;
        if (!clientSetChanged && !fullscreenChanged) {
            ev.occupied = false;
            ev.window = false;
            ev.focus = false;
            ev.reread = false;
            ev.monitors = false;
            ev.covered = false;
            ev.title = ev.activeTitle.has_value();
        }
        ev.keyboard = ev.keyboardName != app.wmKeyboardName;
    }

    const int prevWorkspace = app.workspace;
    if (!ev.activeWorkspaces.empty()) {
        if (ev.activeWorkspaces != app.activeWorkspaces) { app.activeWorkspaces = std::move(ev.activeWorkspaces); changed = true; }
        // The current workspace stays current while it is still in the view; a toggled-in tag never takes over just because its number is lower.
        if (ev.workspace > 0 && !app.activeWorkspaces.count(app.workspace) && ev.workspace != app.workspace) { app.workspace = ev.workspace; changed = true; }
    } else if (ev.workspace > 0 && ev.workspace != app.workspace) { app.workspace = ev.workspace; changed = true; }
    if (ev.covered && app.dv.surface) deskVizCheckCovered(app);
    if (ev.covered) videoPauseSync(app, true);
    if (ev.reread && ev.workspace <= 0) {  // (MangoWC's watch line already named the active tag: nothing to ask)
        const int id = wmActiveWorkspace();
        if (id > 0 && id != app.workspace) { app.workspace = id; changed = true; }
    }
    if (ev.occupied) {
        const std::set<int> before = app.occupied;
        const int countBefore = app.wsCount;
        const size_t closedBefore = app.closedSpecial;
        if (ev.hasOccupied) {  // MangoWC: the watch line listed the occupied tags and the tag count: no `mmsg` round trips
            app.occupied = ev.occupiedSet;
            if (ev.tagNum > 0) app.tagNum = ev.tagNum;
            app.wsCount = std::clamp(app.cfg.workspaces, 1, 20);
        } else refreshOccupied(app);
        changed = changed || before != app.occupied || countBefore != app.wsCount || closedBefore != app.closedSpecial;
        // The per-workspace apps can only change when the occupied tags did, the active workspace did, or the focused app did.
        const bool wsAppsStale = !ev.hasOccupied || before != app.occupied || app.workspace != prevWorkspace || !ev.activeTitle || app.wsMainClass[app.workspace] != ev.activeTitle->first;
        if (wsAppsStale && refreshWsApps(app)) changed = true;
    }
    if (!ev.occupied && ev.focus && app.cfg.workspaceApps && refreshWsApps(app)) changed = true;
    if (inBarLayout(app, "activewindow")) {
        auto& A = app.awin;
        if (ev.window) {
            A.titleDue = {};
            A.pendingTitle.reset();
            if (ev.activeTitle && wmKind() == Wm::Mango) {  // the watch line named the active window: no `mmsg` round trip
                if (awinUpdate(app, ev.activeTitle->first, ev.activeTitle->second)) changed = true;
            } else if (awinRead(app)) changed = true;
        } else if (ev.title &&
                   ((!sideBar(app) && widgetStyle(app, "activewindow") != "chip") ||
                    (ev.activeTitle && !ev.activeTitle->first.empty() && ev.activeTitle->first != A.cls))) {
            // Vertical bars show the icon, and the chip shows the app name.
            A.pendingTitle = std::move(ev.activeTitle);
            if (A.titleDue == std::chrono::steady_clock::time_point{})
                A.titleDue = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
        }
    }
    if (ev.layout && ev.monitorLayout != app.monitorLayout) { app.monitorLayout = ev.monitorLayout; changed = true; }
    if (ev.keyboard && kbdRead(app, ev.keyboardName)) {
        oskSync(app);
        changed = true;
        if (app.clockP.open() && app.clockP.kind == 5) drawClockPanel(app);
    }
    if (wmKind() == Wm::Mango && !ev.tagsSig.empty()) {
        app.wmHasWatch = true;
        app.wmTagsSig = std::move(ev.tagsSig);
        app.wmActiveMonitor = std::move(ev.activeMonitor);
        app.wmKeyboardName = std::move(ev.keyboardName);
        if (ev.window && ev.activeTitle) app.wmActiveAppid = ev.activeTitle->first;
        else if (ev.window) app.wmActiveAppid.clear();
        app.wmActiveClientId = ev.activeClientId;
        app.wmHasActiveFullscreen = ev.hasActiveFullscreen;
        app.wmActiveFullscreen = ev.activeFullscreen;
    }
    if (changed) drawAll(app);
    return !eof;
}
