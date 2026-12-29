#include "commands/named_scheme.h"
#include "commands/privacy.h"
#include "commands/scheme.h"
#include "core/filesystem.h"
#include "core/http.h"
#include "core/json.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

static void testJson() {
    using namespace rei::core::json;
    Value v;
    std::string err;
    assert(parse(R"({"name":"rei","n":42,"ok":true,"arr":[1,"two\nline",null]})", v, &err));
    assert(v.isObject());
    assert(v.getString("name") == "rei");
    assert(v.getInt("n") == 42);
    assert(v.get("ok")->asBool() == true);
    assert(v.get("arr")->asArray().size() == 3);
    assert(v.get("arr")->asArray()[1].asString() == "two\nline");
    assert(v.get("arr")->asArray()[2].isNull());

    // Streaming parsePrefix for pw-dump frames.
    std::string stream = "[{\"id\":1}] [{\"id\":2}]";
    size_t consumed = 0;
    assert(parsePrefix(stream, v, consumed));
    assert(v.isArray() && v.asArray().size() == 1 && v.asArray()[0].getInt("id") == 1);
    stream.erase(0, consumed);
    assert(parsePrefix(stream, v, consumed));
    assert(v.isArray() && v.asArray().size() == 1 && v.asArray()[0].getInt("id") == 2);

    // Invalid JSON rejected.
    assert(!parse("{unclosed", v, &err));
}

static void testFilesystem() {
    using namespace rei::core;
    assert(isValidHexColor("#1a2b3c"));
    assert(isValidHexColor("#AABBCC"));
    assert(!isValidHexColor("1a2b3c"));
    assert(!isValidHexColor("#12345"));
    assert(!isValidHexColor("#gggggg"));
    assert(sanitizeSlug("Hello, World!/App") == "hello-world-app");
    assert(urlJoin("https://example.com/app/page.html", "/icons/a.png") == "https://example.com/icons/a.png");
    assert(urlJoin("https://example.com/app/page.html", "icon.png") == "https://example.com/app/icon.png");
    assert(urlJoin("https://example.com/app/page.html", "//cdn.example.com/i.png") == "https://cdn.example.com/i.png");

    const std::string tmp = "/tmp/rei-commands-test-" + std::to_string(getpid());
    mkdirp(tmp);
    const std::string target = tmp + "/atomic.txt";
    assert(atomicWrite(target, "hello world\n"));
    assert(!fileStatKey(target).empty());
    fs::remove_all(tmp);
}

static void testMaterialColorUtilities() {
    const char* schemes[] = {
        "scheme-tonal-spot", "scheme-neutral", "scheme-content", "scheme-expressive",
        "scheme-fidelity", "scheme-fruit-salad", "scheme-monochrome", "scheme-rainbow", "scheme-vibrant"
    };
    const uint32_t red = 0xFFDC2828u;
    const uint32_t blue = 0xFF1E46DCu;
    for (const char* s : schemes) {
        for (bool dark : {true, false}) {
            std::map<std::string, std::string> roles;
            assert(rei::commands::scheme::generateFromArgb(red, s, dark, roles));
            assert(roles.size() == 49);
            for (const auto& [k, v] : roles) {
                assert(rei::core::isValidHexColor(v));
            }
        }
    }
    std::map<std::string, std::string> rRoles, bRoles;
    rei::commands::scheme::generateFromArgb(red, "scheme-tonal-spot", true, rRoles);
    rei::commands::scheme::generateFromArgb(blue, "scheme-tonal-spot", true, bRoles);
    assert(rRoles["primary"] != bRoles["primary"]);
    assert(rRoles["surface"] != bRoles["surface"]);
}

static void testNamedSchemes() {
    const auto found = rei::commands::named_scheme::discover();
    assert(found.count("catppuccin") == 1);
    const auto roles = rei::commands::named_scheme::computeRoles(found.at("catppuccin"), "dark", {"yellow", "green", "blue"});
    assert(roles.at("surface") == "#1e1e2e");
    assert(rei::core::isValidHexColor(roles.at("primary")));
    const std::string out = rei::commands::named_scheme::formatColorsJson(roles);
    rei::core::json::Value parsed;
    assert(rei::core::json::parse(out, parsed));
    assert(parsed.asObject().size() == 49);
}

static void testUrlEncode() {
    assert(rei::core::urlEncode("abc-_.~123") == "abc-_.~123");
    assert(rei::core::urlEncode("hello world/a&b=c") == "hello%20world%2Fa%26b%3Dc");
    const auto bad = rei::core::httpGet("file:///etc/passwd");
    assert(!bad.ok && bad.error == "Unsupported address.");
}

static void testPrivacyMonitor() {
    rei::commands::privacy::Monitor mon;
    std::string row;

    // Initial dump split across two chunks: mic capture active, camera not linked yet.
    const std::string dump =
        "[{\"id\":1,\"type\":\"PipeWire:Interface:Node\",\"info\":{\"props\":{\"media.class\":\"Audio/Source\",\"node.name\":\"mic\"}}},"
        "{\"id\":2,\"type\":\"PipeWire:Interface:Node\",\"info\":{\"props\":{\"media.class\":\"Stream/Input/Audio\",\"application.name\":\"OBS\"}}},"
        "{\"id\":3,\"type\":\"PipeWire:Interface:Link\",\"info\":{\"state\":\"active\",\"output-node-id\":1,\"input-node-id\":2}},"
        "{\"id\":4,\"type\":\"PipeWire:Interface:Node\",\"info\":{\"props\":{\"media.class\":\"Video/Source\",\"device.api\":\"v4l2\",\"node.name\":\"v4l2_input.0\"}}},"
        "{\"id\":5,\"type\":\"PipeWire:Interface:Node\",\"info\":{\"props\":{\"media.class\":\"Stream/Input/Video\",\"application.name\":\"Meet\"}}}]";
    const size_t split = dump.size() / 2;
    assert(!mon.feed(dump.data(), split, row));
    assert(mon.feed(dump.data() + split, dump.size() - split, row));
    assert(row == "OBS\t\t");

    // Duplicate state produces no update.
    const std::string noop = "[{\"id\":99,\"type\":\"PipeWire:Interface:Port\",\"info\":{\"x\":1}}]";
    assert(!mon.feed(noop.data(), noop.size(), row));

    // Activate camera link.
    const std::string camOn = "[{\"id\":6,\"type\":\"PipeWire:Interface:Link\",\"info\":{\"state\":\"active\",\"output-node-id\":4,\"input-node-id\":5}}]";
    assert(mon.feed(camOn.data(), camOn.size(), row));
    assert(row == "OBS\tMeet\t");

    // Remove mic link and reset.
    const std::string micOff = "[{\"id\":3,\"info\":null}]";
    assert(mon.feed(micOff.data(), micOff.size(), row));
    assert(row == "\tMeet\t");

    // Oversized malformed chunk is dropped cleanly instead of growing unboundedly.
    std::string huge(5 * 1024 * 1024, 'x');
    assert(!mon.feed(huge.data(), huge.size(), row));
    mon.reset();
}

int main() {
    testJson();
    testFilesystem();
    testUrlEncode();
    testPrivacyMonitor();
    testMaterialColorUtilities();
    testNamedSchemes();
    std::puts("all command tests passed");
    return 0;
}
