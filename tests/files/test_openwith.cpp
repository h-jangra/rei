// The custom command of Open With: it becomes an argument list without a shell, %f is the file, and a path is never split.
#include <cstdio>
#include <string>
#include <vector>

#include "../../src/files/openwith.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static bool same(const std::vector<std::string>& got, const std::vector<std::string>& want) {
    return got == want;
}

int main() {
    const std::string path = "/tmp/a folder/it's a file.txt";
    {  // %f is one argument, even when the path has spaces and a quote
        const auto p = openwith::parse("mpv --flag %f", path);
        CHECK(p.error.empty());
        CHECK(same(p.argv, {"mpv", "--flag", path}));
    }
    {  // no %f: the path goes at the end
        const auto p = openwith::parse("gedit", path);
        CHECK(p.error.empty());
        CHECK(same(p.argv, {"gedit", path}));
    }
    {  // quotes group words; an escaped space stays in one word
        const auto p = openwith::parse("foo 'a b' \"c d\" e\\ f", path);
        CHECK(p.error.empty());
        CHECK(same(p.argv, {"foo", "a b", "c d", "e f", path}));
    }
    {  // a backslash inside double quotes escapes the next character
        const auto p = openwith::parse("echo \"a \\\"b\\\" c\"", path);
        CHECK(p.error.empty());
        CHECK(same(p.argv, {"echo", "a \"b\" c", path}));
    }
    {  // single quotes are literal
        const auto p = openwith::parse("echo 'a \\ b'", path);
        CHECK(p.error.empty());
        CHECK(same(p.argv, {"echo", "a \\ b", path}));
    }
    {  // an empty quoted argument is kept
        const auto p = openwith::parse("foo '' %f", path);
        CHECK(p.error.empty());
        CHECK(same(p.argv, {"foo", "", path}));
    }
    {  // %F, %u and %U (the codes a desktop Exec line uses) are the file too
        for (const char* code : {"%F", "%u", "%U"}) {
            const auto p = openwith::parse(std::string("nvim ") + code, path);
            CHECK(p.error.empty());
            CHECK(same(p.argv, {"nvim", path}));
        }
    }
    {  // more than one %f
        const auto p = openwith::parse("%f --copy=%f", path);
        CHECK(p.error.empty());
        CHECK(same(p.argv, {path, "--copy=" + path}));
    }
    {  // bad commands
        CHECK(!openwith::parse("", path).error.empty());
        CHECK(!openwith::parse("   ", path).error.empty());
        CHECK(!openwith::parse("foo 'bar", path).error.empty());
        CHECK(!openwith::parse("foo \\", path).error.empty());
        CHECK(!openwith::parse("foo\nExec=id", path).error.empty());
        CHECK(!openwith::parse("foo\rExec=id", path).error.empty());
    }
    if (failures == 0) std::printf("files openwith: all passed\n");
    return failures == 0 ? 0 : 1;
}
