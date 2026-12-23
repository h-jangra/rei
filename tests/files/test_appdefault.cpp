// Setting the default application of a file type: it is written to mimeapps.list and the next lookup already sees it.
#include <gio/gio.h>
#include <gio/gdesktopappinfo.h>
#include <glib.h>

#include <cstdio>
#include <filesystem>
#include <string>

#include "../../src/files/appdefault.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

int main() {
    gchar* dir = g_dir_make_tmp("rei-appdefault-XXXXXX", nullptr);
    CHECK(dir != nullptr);
    if (!dir) return 1;
    const std::string root = dir;
    g_free(dir);
    const std::string data = root + "/data", config = root + "/config", apps = data + "/applications";
    CHECK(g_mkdir_with_parents(apps.c_str(), 0700) == 0);
    CHECK(g_mkdir_with_parents(config.c_str(), 0700) == 0);
    setenv("XDG_DATA_HOME", data.c_str(), 1);
    setenv("XDG_CONFIG_HOME", config.c_str(), 1);

    const std::string other = apps + "/aaa-other.desktop", mine = apps + "/rei-test.desktop";
    CHECK(g_file_set_contents(other.c_str(), "[Desktop Entry]\nType=Application\nName=Other\nExec=/bin/true %f\nMimeType=text/plain;\n", -1, nullptr));
    CHECK(g_file_set_contents(mine.c_str(), "[Desktop Entry]\nType=Application\nName=Rei Test\nExec=/bin/true %f\nMimeType=text/plain;\n", -1, nullptr));
    CHECK(g_file_set_contents((apps + "/mimeinfo.cache").c_str(), "[MIME Cache]\ntext/plain=aaa-other.desktop;rei-test.desktop;\n", -1, nullptr));

    GAppInfo* before = g_app_info_get_default_for_type("text/plain", FALSE);
    CHECK(before != nullptr && std::string(g_app_info_get_name(before)) == "Other");
    if (before) g_object_unref(before);

    GDesktopAppInfo* app = g_desktop_app_info_new_from_filename(mine.c_str());
    CHECK(app != nullptr);
    if (app) {
        std::string error;
        CHECK(setDefaultForType(G_APP_INFO(app), "text/plain", error));
        CHECK(error.empty());
        GAppInfo* after = g_app_info_get_default_for_type("text/plain", FALSE);
        CHECK(after != nullptr && std::string(g_app_info_get_name(after)) == "Rei Test");
        if (after) g_object_unref(after);
        gchar* written = nullptr;
        CHECK(g_file_get_contents((config + "/mimeapps.list").c_str(), &written, nullptr, nullptr));
        if (written) {
            CHECK(std::string(written).find("text/plain=rei-test.desktop") != std::string::npos);
            g_free(written);
        }
        gchar* tracked = nullptr;
        CHECK(g_file_get_contents((data + "/rei/file-defaults.txt").c_str(), &tracked, nullptr, nullptr));
        if (tracked) {
            CHECK(std::string(tracked) == "text/plain\trei-test.desktop\n");
            g_free(tracked);
        }
        std::string ignored;
        CHECK(!setDefaultForType(nullptr, "text/plain", ignored));
        CHECK(!ignored.empty());
        g_object_unref(app);
    }
    {  // a typed command made default: its own desktop entry, one %f, a literal % doubled
        std::string error;
        CHECK(appdefault::setCustomDefaultForType("/bin/echo --pct=100% --flag %f", "text/plain", error));
        CHECK(error.empty());
        GAppInfo* after = g_app_info_get_default_for_type("text/plain", FALSE);
        CHECK(after != nullptr);
        if (after) {
            const char* command = g_app_info_get_commandline(after);
            const std::string line = command ? command : "";
            CHECK(line.find("/bin/echo") != std::string::npos);
            CHECK(line.find("100%%") != std::string::npos);
            size_t fields = 0;
            for (size_t at = line.find("%f"); at != std::string::npos; at = line.find("%f", at + 2)) fields++;
            CHECK(fields == 1);
        }
        std::string ignored;
        CHECK(!appdefault::setCustomDefaultForType("rei-test", "", ignored));
        CHECK(!ignored.empty());
        CHECK(!appdefault::setCustomDefaultForType("foo\nExec=/bin/sh", "text/plain", ignored));
        CHECK(!appdefault::setCustomDefaultForType("foo\rExec=/bin/sh", "text/plain", ignored));
        CHECK(!appdefault::setCustomDefaultForType("foo", "text/plain\nExec=/bin/sh", ignored));
        CHECK(!appdefault::setCustomDefaultForType("foo", "../plain", ignored));
        CHECK(!appdefault::setCustomDefaultForType("foo", "noslash", ignored));
        if (after) g_object_unref(after);
    }
    std::filesystem::remove_all(root);
    if (failures == 0) std::printf("files appdefault: all passed\n");
    return failures == 0 ? 0 : 1;
}
