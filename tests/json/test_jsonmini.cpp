// Tests of the shared flat JSON reader/writer (src/jsonmini.h): string escapes round-trip
// through escape()+field(), arrays, numbers/booleans as raw tokens, \u escapes incl. surrogate pairs.
// Run with `meson test -C build`.
#include "../../src/jsonmini.h"

#include <cstdio>
#include <string>
#include <vector>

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
    std::string v;

    // A value with a quote, backslash and newline written by escape() reads back identical.
    const std::string tricky = "My \"Wallpapers\" \\ folder\nsecond line\t";
    const std::string doc = "{\"wallpaperDir\": \"" + jsonmini::escape(tricky) + "\", \"n\": 42, \"on\": true}";
    check(jsonmini::field(doc, "wallpaperDir", v), "field finds wallpaperDir");
    eq(v, tricky, "escaped value round-trips");

    // The key after an escaped quote is still found (the old first-quote parser broke here).
    check(jsonmini::field(doc, "n", v), "field finds n after escaped quotes");
    eq(v, "42", "number token");
    check(jsonmini::field(doc, "on", v), "field finds on");
    eq(v, "true", "boolean token");
    check(!jsonmini::field(doc, "missing", v), "missing key fails");

    // Arrays of strings with escapes, and a ']' inside a string.
    const std::string arr = "{\"list\": [\"a\\\"b\", \"c]d\", \"e\\\\f\"], \"after\": 1}";
    std::vector<std::string> items;
    check(jsonmini::arrayField(arr, "list", items), "arrayField finds list");
    check(items.size() == 3, "array has 3 items");
    if (items.size() == 3) {
        eq(items[0], "a\"b", "array item 0");
        eq(items[1], "c]d", "array item 1 (] inside string)");
        eq(items[2], "e\\f", "array item 2");
    }
    check(jsonmini::field(arr, "after", v) && v == "1", "field after array");

    // \u escapes: BMP and a surrogate pair (U+1F600 grinning face).
    const std::string uni = "{\"a\": \"caf\\u00e9\", \"b\": \"\\ud83d\\ude00\"}";
    check(jsonmini::field(uni, "a", v), "unicode field a");
    eq(v, "caf\xc3\xa9", "u00e9 decodes to UTF-8");
    check(jsonmini::field(uni, "b", v), "unicode field b");
    eq(v, "\xf0\x9f\x98\x80", "surrogate pair decodes");

    // A config-shaped document like the shell's own: later keys survive an early tricky value.
    const std::string cfg = "{\"workspaces\": 5, \"terminal\": \"" + jsonmini::escape("weird \"term\"") +
                            "\", \"iconStyle\": \"broken\", \"trayExceptions\": [\"" + jsonmini::escape("a\"b") + "\"]}";
    check(jsonmini::field(cfg, "iconStyle", v) && v == "broken", "string key after tricky value");
    check(jsonmini::arrayField(cfg, "trayExceptions", items) && items.size() == 1 && items[0] == "a\"b", "array after tricky value");

    // A string value spelling an earlier key (escaped quotes + colon) must never match as the key.
    const std::string spoof = "{\"auth_message\":\"x \\\"auth_message_type\\\":\\\"visible\\\"\",\"type\":\"auth_message\",\"auth_message_type\":\"secret\"}";
    check(jsonmini::field(spoof, "auth_message_type", v) && v == "secret", "ignores key inside string value");
    check(jsonmini::field(spoof, "type", v) && v == "auth_message", "reads real type key after spoofed value");

    // Malformed input fails cleanly instead of reading garbage.
    check(!jsonmini::field("{\"a\": \"unterminated", "a", v), "unterminated string fails");
    check(!jsonmini::field("{\"a\": ", "a", v), "missing value fails");
    check(!jsonmini::arrayField("{\"a\": [\"x\"", "a", items), "unterminated array fails");

    // Top-level keys are listed in order; nested keys are not.
    const std::string cfg2 = "{\"known\": 1, \"nested\": {\"inner\": 2}, \"extraStr\": \"hi\", \"extraNum\": 7}";
    const auto ks = jsonmini::keys(cfg2);
    check(ks.size() == 4 && ks[0] == "known" && ks[1] == "nested" && ks[2] == "extraStr" && ks[3] == "extraNum", "keys lists top-level keys");
    size_t pos = 0;
    check(jsonmini::findKeyValue(cfg2, "extraNum", 0, pos), "findKeyValue finds unknown number");
    check(jsonmini::field(cfg2, "extraNum", v) && v == "7", "unknown number value");
    check(jsonmini::field(cfg2, "extraStr", v) && v == "hi", "unknown string value");

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
