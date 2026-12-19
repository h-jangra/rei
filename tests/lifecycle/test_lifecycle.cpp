// Headless lifecycle integration tests: session bus discovery, SNI tray watcher/activation,
// launcher desktop spawning hygiene, and multi-window / empty-appid / minimized window matching.
#define main rei_application_main
#include "../../src/main.cpp"
#undef main

#include <atomic>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <thread>

namespace {
int failures = 0;
#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); ++failures; } } while (0)

std::string readText(const std::filesystem::path& path) {
    std::ifstream f(path);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

struct MockSni {
    std::string status = "Active";
    std::string id = "mock-tray";
    std::string title = "MockTray";
    std::string icon = "audio-card";
    std::atomic<int> activates{0};
    std::atomic<bool> stop{false};
};

int sniGetProp(sd_bus* bus, const char*, const char*, const char* prop, sd_bus_message* reply, void* ud, sd_bus_error*) {
    (void)bus;
    auto* st = static_cast<MockSni*>(ud);
    if (!std::strcmp(prop, "Id")) return sd_bus_message_append(reply, "s", st->id.c_str());
    if (!std::strcmp(prop, "Title")) return sd_bus_message_append(reply, "s", st->title.c_str());
    if (!std::strcmp(prop, "Status")) return sd_bus_message_append(reply, "s", st->status.c_str());
    if (!std::strcmp(prop, "IconName")) return sd_bus_message_append(reply, "s", st->icon.c_str());
    if (!std::strcmp(prop, "IconThemePath")) return sd_bus_message_append(reply, "s", "");
    if (!std::strcmp(prop, "Menu")) return sd_bus_message_append(reply, "o", "/NO_DBUSMENU");
    if (!std::strcmp(prop, "ItemIsMenu")) return sd_bus_message_append(reply, "b", 0);
    return 0;
}

int sniActivate(sd_bus_message* m, void* ud, sd_bus_error*) {
    auto* st = static_cast<MockSni*>(ud);
    st->activates.fetch_add(1);
    return sd_bus_reply_method_return(m, "");
}

const sd_bus_vtable kSniVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Activate", "ii", "", sniActivate, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_PROPERTY("Id", "s", sniGetProp, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("Title", "s", sniGetProp, 0, 0),
    SD_BUS_PROPERTY("Status", "s", sniGetProp, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("IconName", "s", sniGetProp, 0, 0),
    SD_BUS_PROPERTY("IconThemePath", "s", sniGetProp, 0, 0),
    SD_BUS_PROPERTY("Menu", "o", sniGetProp, 0, 0),
    SD_BUS_PROPERTY("ItemIsMenu", "b", sniGetProp, 0, 0),
    SD_BUS_VTABLE_END,
};

void pumpMainBus(App& app, int ms) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < deadline) {
        while (sd_bus_process(app.bus, nullptr) > 0) {}
        sd_bus_flush(app.bus);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2 || std::string(argv[1]) != "--private-bus") {
        execlp("dbus-run-session", "dbus-run-session", "--", argv[0], "--private-bus", nullptr);
        if (errno == ENOENT) {
            std::fprintf(stderr, "Lifecycle test skipped: dbus-run-session is required.\n");
            return 77;
        }
        std::perror("dbus-run-session");
        return 1;
    }

    namespace fs = std::filesystem;
    char temp[] = "/tmp/rei-lifecycle-test-XXXXXX";
    if (!mkdtemp(temp)) return 1;
    const fs::path root(temp);
    const fs::path binDir = root / "bin";
    const fs::path homeDir = root / "home";
    const fs::path appDir = homeDir / ".local/share/applications";
    const fs::path workDir = root / "workdir";
    const fs::path mmsgLog = root / "mmsg.log";
    const fs::path mmsgClients = root / "clients.json";
    const fs::path launchLog = root / "launch.log";
    fs::create_directories(binDir);
    fs::create_directories(homeDir / ".dbus/session-bus");
    fs::create_directories(appDir);
    fs::create_directories(workDir);

    // 1. Test session_bus.h parser & autolaunch file discovery without DBUS_SESSION_BUS_ADDRESS.
    const std::string origBus = std::getenv("DBUS_SESSION_BUS_ADDRESS") ? std::getenv("DBUS_SESSION_BUS_ADDRESS") : "";
    CHECK(!origBus.empty());

    {
        char addr[256] = {};
        pid_t pid = 0;
        const char* sample =
            "# comment\n"
            "DBUS_SESSION_BUS_ADDRESS='unix:path=/tmp/dbus-TestSock,guid=1234'\n"
            "DBUS_SESSION_BUS_PID=4242\n";
        CHECK(rei_dbus_parse_session_env(sample, addr, sizeof addr, &pid) == 0);
        CHECK(std::string(addr) == "unix:path=/tmp/dbus-TestSock,guid=1234");
        CHECK(pid == 4242);

        char disp[16] = {};
        rei_dbus_display_num(":1.0", disp, sizeof disp);
        CHECK(std::string(disp) == "1");
        rei_dbus_display_num(nullptr, disp, sizeof disp);
        CHECK(std::string(disp) == "0");
    }

    // Verify stale/missing runtime bus + ~/.dbus/session-bus/<mid>-0 discovery.
    char mid[64] = {};
    if (rei_dbus_read_machine_id(mid, sizeof mid) == 0) {
        setenv("HOME", homeDir.c_str(), 1);
        setenv("XDG_RUNTIME_DIR", (root / "empty-rt").c_str(), 1);
        setenv("DISPLAY", ":0", 1);
        unsetenv("DBUS_SESSION_BUS_ADDRESS");
        {
            std::ofstream f(homeDir / ".dbus/session-bus" / (std::string(mid) + "-0"));
            f << "DBUS_SESSION_BUS_ADDRESS='" << origBus << "'\n";
            f << "DBUS_SESSION_BUS_PID=" << getpid() << "\n";
        }
        CHECK(rei_ensure_session_bus_env() == 0);
        const char* discovered = std::getenv("DBUS_SESSION_BUS_ADDRESS");
        CHECK(discovered != nullptr && std::string(discovered) == origBus);
    }
    setenv("DBUS_SESSION_BUS_ADDRESS", origBus.c_str(), 1);

    // 2. Test SNI watcher, org.kde + org.freedesktop fallback, Passive/Active, NameOwnerChanged, and Activate.
    App app;
    CHECK(rei_open_session_bus(&app.bus) == 0 && app.bus != nullptr);
    sd_bus_set_method_call_timeout(app.bus, 1500000);
    CHECK(traywatch_start(app.bus, trayChanged, &app) == 0);

    {
        MockSni kdeMock;
        kdeMock.id = "easyeffects-mock";
        kdeMock.title = "Easy Effects";
        std::atomic<int> pendingStatus{0};  // 1=Passive, 2=Active
        std::atomic<bool> registered{false};

        std::thread cliThread([&] {
            sd_bus* cli = nullptr;
            if (sd_bus_open_user(&cli) < 0 || !cli) return;
            if (sd_bus_add_object_vtable(cli, nullptr, "/StatusNotifierItem", "org.kde.StatusNotifierItem", kSniVtable, &kdeMock) < 0) {
                sd_bus_unref(cli);
                return;
            }
            sd_bus_message* regMsg = nullptr;
            sd_bus_message_new_method_call(cli, &regMsg, "org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
                                           "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem");
            sd_bus_message_append(regMsg, "s", "/StatusNotifierItem");
            sd_bus_send(cli, regMsg, nullptr);
            sd_bus_message_unref(regMsg);
            sd_bus_flush(cli);
            registered = true;
            while (!kdeMock.stop.load()) {
                int st = pendingStatus.exchange(0);
                if (st == 1) {
                    kdeMock.status = "Passive";
                    sd_bus_emit_signal(cli, "/StatusNotifierItem", "org.kde.StatusNotifierItem", "NewStatus", "s", "Passive");
                } else if (st == 2) {
                    kdeMock.status = "Active";
                    sd_bus_emit_signal(cli, "/StatusNotifierItem", "org.kde.StatusNotifierItem", "NewStatus", "s", "Active");
                }
                while (sd_bus_process(cli, nullptr) > 0) {}
                sd_bus_flush(cli);
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            sd_bus_unref(cli);
        });

        while (!registered.load()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        pumpMainBus(app, 150);
        CHECK(app.trayDirty);
        app.trayDirty = false;
        refreshTray(app);
        CHECK(app.tray.size() == 1);
        if (app.tray.size() == 1) {
            CHECK(app.tray[0].id == "easyeffects-mock");
            CHECK(app.tray[0].iface == "org.kde.StatusNotifierItem");
            // Leading-slash registration must normalize item_id to "<sender>/StatusNotifierItem"
            CHECK(app.tray[0].bus.rfind(":", 0) == 0);
            CHECK(app.tray[0].path == "/StatusNotifierItem");
        }

        // Transition to Passive hides the tray item cleanly.
        app.trayDirty = false;
        pendingStatus = 1;
        while (pendingStatus.load() != 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        pumpMainBus(app, 120);
        CHECK(app.trayDirty);
        refreshTray(app);
        CHECK(app.tray.empty());

        // Transition back to Active restores it cleanly; left-click activates when no window exists.
        app.trayDirty = false;
        pendingStatus = 2;
        while (pendingStatus.load() != 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        pumpMainBus(app, 120);
        CHECK(app.trayDirty);
        refreshTray(app);
        CHECK(app.tray.size() == 1);

        kdeMock.stop = true;
        cliThread.join();
        pumpMainBus(app, 120);
        refreshTray(app);
        CHECK(app.tray.empty());  // NameOwnerChanged unregisters disconnected SNI item
    }

    // Also verify org.freedesktop.StatusNotifierItem fallback.
    {
        MockSni fdoMock;
        fdoMock.id = "fdo-mock";
        fdoMock.title = "FdoTray";
        std::atomic<bool> registered{false};

        std::thread cliThread([&] {
            sd_bus* cli = nullptr;
            if (sd_bus_open_user(&cli) < 0 || !cli) return;
            if (sd_bus_add_object_vtable(cli, nullptr, "/StatusNotifierItem", "org.freedesktop.StatusNotifierItem", kSniVtable, &fdoMock) < 0 ||
                sd_bus_request_name(cli, "org.freedesktop.StatusNotifierItem-9999-1", 0) < 0) {
                sd_bus_unref(cli);
                return;
            }
            sd_bus_message* regMsg = nullptr;
            sd_bus_message_new_method_call(cli, &regMsg, "org.freedesktop.StatusNotifierWatcher", "/StatusNotifierWatcher",
                                           "org.freedesktop.StatusNotifierWatcher", "RegisterStatusNotifierItem");
            sd_bus_message_append(regMsg, "s", "org.freedesktop.StatusNotifierItem-9999-1");
            sd_bus_send(cli, regMsg, nullptr);
            sd_bus_message_unref(regMsg);
            sd_bus_flush(cli);
            registered = true;
            while (!fdoMock.stop.load()) {
                while (sd_bus_process(cli, nullptr) > 0) {}
                sd_bus_flush(cli);
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            sd_bus_unref(cli);
        });

        while (!registered.load()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        pumpMainBus(app, 150);
        refreshTray(app);
        CHECK(app.tray.size() == 1);
        if (app.tray.size() == 1) {
            CHECK(app.tray[0].id == "fdo-mock");
            CHECK(app.tray[0].iface == "org.freedesktop.StatusNotifierItem");
        }
        // No windows open -> trayClick sends Activate over org.freedesktop.StatusNotifierItem.
        app.pointerX = 50;
        app.pointerY = 20;
        trayClick(app, 0, false);
        pumpMainBus(app, 100);
        CHECK(fdoMock.activates.load() == 1);

        fdoMock.stop = true;
        cliThread.join();
        pumpMainBus(app, 100);
        refreshTray(app);
    }

    // 3. Test mock MangoWC + multi-monitor + minimized/unfocused + empty-appid window matching.
    {
        std::ofstream f(binDir / "mmsg");
        f << "#!/bin/sh\n"
             "if [ \"$1\" = get ] && [ \"$2\" = all-monitors ]; then\n"
             "  printf '{\"monitors\":[{\"name\":\"eDP-1\",\"active\":true,\"active_tags\":[1]},{\"name\":\"HDMI-A-1\",\"active\":false,\"active_tags\":[2]}]}'\n"
             "elif [ \"$1\" = get ] && [ \"$2\" = all-clients ]; then\n"
             "  cat \"" << mmsgClients.string() << "\"\n"
             "elif [ \"$1\" = dispatch ]; then\n"
             "  printf '%s\\n' \"$*\" >> \"" << mmsgLog.string() << "\"\n"
             "fi\n";
    }
    chmod((binDir / "mmsg").c_str(), 0700);
    {
        std::ofstream f(binDir / "gio");
        f << "#!/bin/sh\n"
             "printf 'ARGS=%s\\nPWD=%s\\nDBUS=%s\\nSTDIN=%s\\n' \"$*\" \"$PWD\" \"$DBUS_SESSION_BUS_ADDRESS\" \"$(readlink /proc/self/fd/0)\" > \""
          << launchLog.string() << "\"\n";
    }
    chmod((binDir / "gio").c_str(), 0700);

    const std::string testPath = binDir.string() + ":/usr/sbin:/usr/bin:/bin";
    setenv("PATH", testPath.c_str(), 1);
    setenv("MANGO_INSTANCE_SIGNATURE", "/tmp/mock-mango", 1);

    // Desktop entry parsing + Path= + gio launch + child hygiene.
    const fs::path desktopPath = appDir / "AndroidMic.desktop";
    {
        std::ofstream f(desktopPath);
        f << "[Desktop Entry]\nType=Application\nName=AndroidMic\nExec=AndroidMic %u\nPath=" << workDir.string() << "\nIcon=AndroidMic\n";
    }
    AppEntry entry;
    CHECK(parseDesktopEntry(desktopPath.string(), "AndroidMic", entry));
    CHECK(entry.desktopPath == desktopPath.string());
    CHECK(entry.workDir == workDir.string());
    app.apps.push_back(entry);

    // Block SIGTERM/SIGINT and ignore SIGPIPE/SIGCHLD as main.cpp does, then launchAppEntry.
    sigset_t blk;
    sigemptyset(&blk);
    sigaddset(&blk, SIGTERM);
    sigaddset(&blk, SIGINT);
    sigprocmask(SIG_BLOCK, &blk, nullptr);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_IGN);

    launchAppEntry(app, entry);
    for (int i = 0; i < 60 && !fs::exists(launchLog); i++) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(fs::exists(launchLog));
    const std::string ltext = readText(launchLog);
    CHECK(ltext.find("launch " + desktopPath.string()) != std::string::npos);
    CHECK(ltext.find("PWD=" + workDir.string()) != std::string::npos);
    CHECK(ltext.find("DBUS=" + origBus) != std::string::npos);
    CHECK(ltext.find("STDIN=/dev/null") != std::string::npos);

    // Empty appid (AndroidMic) + minimized rank-0 window + secondary monitor window.
    {
        std::ofstream f(mmsgClients);
        f << "{\"clients\":["
          << "{\"id\":10,\"pid\":9001,\"title\":\"AndroidMic\",\"appid\":\"\",\"monitor\":\"eDP-1\",\"tags\":[8],\"is_visible\":false,\"is_focused\":false,\"is_minimized\":true},"
          << "{\"id\":11,\"pid\":9002,\"title\":\"Easy Effects\",\"appid\":\"com.github.wwmm.easyeffects\",\"monitor\":\"HDMI-A-1\",\"tags\":[1],\"is_visible\":true,\"is_focused\":false,\"is_minimized\":false}"
          << "]}";
    }
    const std::string wins = wmWindowsTsv();
    CHECK(wins.find("10\tAndroidMic\t") != std::string::npos);  // active monitor window with empty appid falls back to title
    CHECK(wins.find("11\t") == std::string::npos);  // secondary monitor window excluded
    CHECK(appEntryForClass(app, "AndroidMic") != nullptr);

    // Secondary monitor EasyEffects icon must be found and focused by trayFocusWindow!
    TrayIcon eeIcon;
    eeIcon.id = "easyeffects";
    eeIcon.title = "easyeffects";
    eeIcon.iconName = "com.github.wwmm.easyeffects-symbolic";
    const TrayWindow wEe = trayFindWindow(app, eeIcon);
    CHECK(wEe.id == "11");
    CHECK(trayFocusWindow(app, eeIcon));

    // Minimized window at rank 0 must STILL invoke wmFocusWindow (unminimizes & focuses).
    TrayIcon amIcon;
    amIcon.id = "androidmic";
    amIcon.title = "AndroidMic";
    const TrayWindow wAm = trayFindWindow(app, amIcon);
    CHECK(wAm.id == "10");
    CHECK(wAm.minimized);
    CHECK(trayFocusWindow(app, amIcon));

    for (int i = 0; i < 60 && readText(mmsgLog).find("focusid client,10") == std::string::npos; i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const std::string mlog = readText(mmsgLog);
    CHECK(mlog.find("dispatch focusid client,11") != std::string::npos);
    CHECK(mlog.find("dispatch focusid client,10") != std::string::npos);

    // Focused, visible, non-minimized window lets SNI Activate handle native toggle.
    {
        std::ofstream f(mmsgClients);
        f << "{\"clients\":[{\"id\":12,\"pid\":9003,\"title\":\"Easy Effects\",\"appid\":\"com.github.wwmm.easyeffects\",\"monitor\":\"eDP-1\",\"tags\":[1],\"is_visible\":true,\"is_focused\":true,\"is_minimized\":false}]}";
    }
    CHECK(!trayFocusWindow(app, eeIcon));

    // Launcher app grid: prefix-first filtering, case-insensitive contains, grid geometry.
    {
        AppEntry editor;
        editor.id = "mic-editor";
        editor.name = "Mic Editor";
        editor.generic = "Audio Utility";
        editor.exec = "mic-editor";
        app.apps.push_back(editor);
        Launcher& L = app.launcher;
        L.gridMode = true;
        L.gridApps = {0, 1};
        L.text = "mic";
        gridFilter(app);
        CHECK(L.gridShown.size() == 2);
        if (L.gridShown.size() == 2) {
            CHECK(app.apps[L.gridShown[0]].name == "Mic Editor");  // prefix match before contains
            CHECK(app.apps[L.gridShown[1]].name == "AndroidMic");
        }
        L.text = "AUDIO";
        gridFilter(app);
        CHECK(L.gridShown.size() == 1 && L.gridShown[0] == 1);  // generic name, case-insensitive
        L.text.clear();
        gridFilter(app);
        CHECK(L.gridShown.size() == 2);
        const LaunLayout g = launcherLayoutTarget(app);
        CHECK(g.pw == kGridCols * kGridCellW + 2 * kGridPad);
        CHECK(g.ph == kLaunBarH + 1 + kGridRows * kGridCellH + 2 * kGridPad);

        // Switching to the grid from search keeps the query, cursor and filtered apps.
        L.gridMode = false;
        L.text = "mic";
        L.cursor = 2;
        L.anchor = 2;
        app.appsCheckedAt = std::chrono::steady_clock::now();
        launcherToggleGrid(app);
        CHECK(L.gridMode && !L.gridClosing);
        CHECK(L.text == "mic" && L.cursor == 2 && L.anchor == 2);
        CHECK(L.gridShown.size() == 2);
        // Toggling back leaves the grid (closing toward search) and still keeps the query.
        launcherToggleGrid(app);
        CHECK(L.gridMode && L.gridClosing);
        CHECK(L.text == "mic" && L.cursor == 2 && L.anchor == 2);
        L.gridMode = false;
        L.gridClosing = false;
        L.gridT = 0;
    }

    sd_bus_unref(app.bus);
    app.bus = nullptr;
    std::error_code ec;
    fs::remove_all(root, ec);
    if (failures == 0) std::puts("lifecycle-test: all checks passed");
    return failures == 0 ? 0 : 1;
}
