// Regression tests for the centralized file and JSON helpers in src/fileutil.h:
// homeDir, stateDir, cacheDir, configPath, jsonValue, wipeStr.
// Run with `meson test -C build`.
#include "../../src/fileutil.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>

namespace {
int failures = 0, checks = 0;
void check(bool ok, const char* what) {
    checks++;
    if (!ok) { failures++; std::fprintf(stderr, "FAIL: %s\n", what); }
}
void eq(const std::string& got, const std::string& want, const char* what) {
    checks++;
    if (got != want) { failures++; std::fprintf(stderr, "FAIL: %s\n  got:  %s\n  want: %s\n", what, got.c_str(), want.c_str()); }
}
}  // namespace

int main() {
    // homeDir respects HOME.
    setenv("HOME", "/home/tester", 1);
    eq(homeDir(), "/home/tester", "homeDir from HOME");

    // stateDir respects XDG_STATE_HOME.
    setenv("XDG_STATE_HOME", "/custom/state", 1);
    eq(stateDir(), "/custom/state/rei", "stateDir from XDG_STATE_HOME");

    // stateDir falls back to ~/.local/state/rei.
    unsetenv("XDG_STATE_HOME");
    eq(stateDir(), "/home/tester/.local/state/rei", "stateDir fallback");

    // cacheDir respects XDG_CACHE_HOME.
    setenv("XDG_CACHE_HOME", "/custom/cache", 1);
    eq(cacheDir(), "/custom/cache/rei", "cacheDir from XDG_CACHE_HOME");

    // cacheDir falls back to ~/.cache/rei.
    unsetenv("XDG_CACHE_HOME");
    eq(cacheDir(), "/home/tester/.cache/rei", "cacheDir fallback");

    // configPath is under XDG_DATA_HOME, with no legacy fallbacks.
    setenv("XDG_DATA_HOME", "/custom/data", 1);
    eq(configPath(), "/custom/data/rei/config.json", "configPath from XDG_DATA_HOME");
    unsetenv("XDG_DATA_HOME");
    eq(configPath(), "/home/tester/.local/share/rei/config.json", "configPath fallback");

    // jsonValue finds a key and round-trips escapes.
    std::string v;
    std::string doc = "{\"name\": \"My \\\"Wallpapers\\\" \\n dir\", \"n\": 42}";
    check(jsonValue(doc, "name", v), "jsonValue finds name");
    eq(v, "My \"Wallpapers\" \n dir", "jsonValue round-trips escapes");
    check(jsonValue(doc, "n", v), "jsonValue finds n");
    eq(v, "42", "jsonValue number token");
    check(!jsonValue(doc, "missing", v), "jsonValue missing key fails");

    // wipeStr empties string.
    std::string secret = "hunter2";
    wipeStr(secret);
    check(secret.empty(), "wipeStr empties string");

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
