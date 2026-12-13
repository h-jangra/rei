// The login screen's pure logic (src/greetdata.h, src/greetproto.h): users, sessions,
// host configs and the greetd wire shapes. Run with `meson test -C build greetdata`.
#include <cassert>
#include <iostream>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

#include "../../src/greetdata.h"
#include "../../src/greetproto.h"
#include "../../src/greetdclient.h"

void stamp(const char*) {}  // greetdclient.h's seam: the test logs nothing

int main() {
    using namespace greetdata;

    // login.defs + passwd
    const auto defs = loginDefs("UID_MIN 1000\nUID_MAX 60000\n#UID_MIN 5\n");
    assert(defs.first == 1000 && defs.second == 60000);
    assert(loginDefs("").first == 1000);
    const auto users = parseUsers(
        "root:x:0:0:r:/root:/bin/sh\n"
        "daemon:x:1:1:d:/:/usr/sbin/nologin\n"
        "hj:x:1000:1000:H J:/home/hj:/bin/sh\n"
        "gone:x:1001:1001::/home/gone:/usr/bin/false\n"
        "sys:x:999:999::/:/bin/sh\n"
        "bad line\n",
        defs.first, defs.second);
    assert(users.size() == 1 && users[0].name == "hj" && users[0].real == "H J");

    // .desktop parsing, Exec splitting, field codes
    assert((splitExec("env A=1 \"/opt/my app/run\" %U") == std::vector<std::string>{"env", "A=1", "/opt/my app/run"}));
    assert((splitExec("niri-session") == std::vector<std::string>{"niri-session"}));
    const auto runnable = [](const std::string& p) { return p != "missing"; };
    const auto ses = parseDesktop("niri",
                                  "[Desktop Entry]\nName=Niri\nExec=/usr/bin/niri --session\nDesktopNames=niri\n",
                                  runnable);
    assert(ses && ses->id == "niri" && ses->name == "Niri" && ses->cmd.size() == 2);
    assert((ses->env() == std::vector<std::string>{"XDG_SESSION_TYPE=wayland", "XDG_SESSION_DESKTOP=niri", "XDG_CURRENT_DESKTOP=niri"}));
    assert(!parseDesktop("x", "[Desktop Entry]\nExec=missing\nTryExec=missing\n", runnable));
    assert(!parseDesktop("x", "[Desktop Entry]\nName=X\nExec=foo\nHidden=true\n", runnable));
    assert(!parseDesktop("x", "[Other]\nExec=foo\n", runnable));
    const auto mango = parseDesktop("mango", "[Desktop Entry]\nExec=mango\nDesktopNames=mango;wlroots;\n", runnable);
    assert(mango && mango->name == "mango" && mango->desktops == "mango:wlroots");

    // host configs: whitelist enforcement
    const std::string mg = buildMangoConfig("us,ru", "grp:alt_shift_toggle", true, false);
    assert(mg.find("xkb_rules_layout = \"us,ru\"") != std::string::npos);
    assert(mg.find("numlock_on = 1") != std::string::npos);
    assert(buildMangoConfig("us\";evil", "", false, false).find("evil") == std::string::npos);
    assert(buildMangoConfig("us", "", false, true).find("xkb") == std::string::npos);
    const std::string sw = buildSwayConfig("us,de", "grp:alt_shift_toggle", true, false, "/usr/local/bin/rei-greet");
    assert(sw.find("xkb_layout \"us,de\"") != std::string::npos);
    assert(sw.find("exec \"/usr/local/bin/rei-greet\"") != std::string::npos);
    const std::string ni = buildNiriConfig("us,ru", "grp:alt_shift_toggle", true, false, "/usr/local/bin/rei-greet");
    assert(ni.find("layout \"us,ru\"") != std::string::npos);
    assert(ni.find("numlock") != std::string::npos);
    assert(ni.find("spawn-at-startup \"/usr/local/bin/rei-greet\"") != std::string::npos);
    assert(buildNiriConfig("us\";evil", "", false, false, "/g").find("evil") == std::string::npos);
    assert(buildNiriConfig("us", "", false, true, "/g").find("xkb") == std::string::npos);
    const std::string hy = buildHyprlandConfig("us,ru", "grp:alt_shift_toggle", true, false, "/usr/local/bin/rei-greet");
    assert(hy.find("kb_layout = \"us,ru\"") != std::string::npos);
    assert(hy.find("numlock_by_default = true") != std::string::npos);
    assert(hy.find("hl.exec_cmd(\"/usr/local/bin/rei-greet\")") != std::string::npos);
    assert(buildHyprlandConfig("us\";evil", "", false, false, "/g").find("evil") == std::string::npos);
    assert(buildHyprlandConfig("us", "", false, true, "/g").find("kb_layout") == std::string::npos);

    // greetd protocol shapes
    assert(greetproto::buildCreateSession("hj \"x\"") ==
           "{\"type\":\"create_session\",\"username\":\"hj \\\"x\\\"\"}");
    assert(greetproto::buildAnswer(std::nullopt) ==
           "{\"type\":\"post_auth_message_response\",\"response\":null}");
    assert(greetproto::buildAnswer(std::string("a\tb")) ==
           "{\"type\":\"post_auth_message_response\",\"response\":\"a\\tb\"}");
    assert(greetproto::buildStartSession({"niri-session"}, {"XDG_SESSION_TYPE=wayland"}) ==
           "{\"type\":\"start_session\",\"cmd\":[\"niri-session\"],\"env\":[\"XDG_SESSION_TYPE=wayland\"]}");
    assert(greetproto::buildCancelSession() == "{\"type\":\"cancel_session\"}");
    const auto r = greetproto::parseReply("{\"type\":\"auth_message\",\"auth_message_type\":\"secret\",\"auth_message\":\"Password: \"}");
    assert(r.type == "auth_message" && r.authMessageType == "secret" && r.authMessage == "Password: ");
    const auto e = greetproto::parseReply("{\"type\":\"error\",\"error_type\":\"auth_error\",\"description\":\"no\\\"pe\"}");
    assert(e.type == "error" && e.errorType == "auth_error" && e.description == "no\"pe");
    assert(greetproto::parseReply("{\"type\":\"success\"}").type == "success");
    assert(greetproto::jsonField("{\"n\":3}", "n") == std::nullopt);
    // \u escapes: one code unit, one above the basic plane (a surrogate pair, as UTF-8), and the plain ASCII case
    assert(greetproto::jsonField("{\"s\":\"\\u00e9t\\u00e9\"}", "s") == std::string("\xc3\xa9t\xc3\xa9"));
    assert(greetproto::jsonField("{\"s\":\"\\ud83d\\ude00\"}", "s") == std::string("\xf0\x9f\x98\x80"));
    assert(greetproto::jsonField("{\"s\":\"a\\u0041\"}", "s") == std::string("aA"));
    assert(greetproto::jsonField("{\"s\":\"\\ud83d\"}", "s") == std::string("\xed\xa0\xbd"));  // a lone half is kept as it is
    assert(greetproto::jsonField("{\"s\":\"\\uZZZZ\"}", "s") == std::nullopt);

    // Fake greetd over a socketpair: wrong password, then right password with
    // an info message and a visible second prompt.
    assert(pipe(g_askPipe) == 0 && pipe(g_evPipe) == 0);
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) == 0);
    const struct timeval kTimeout{10, 0};
    setsockopt(sv[0], SOL_SOCKET, SO_RCVTIMEO, &kTimeout, sizeof kTimeout);
    setsockopt(sv[1], SOL_SOCKET, SO_RCVTIMEO, &kTimeout, sizeof kTimeout);
    const auto recvRaw = [fd = sv[1]](std::string& body) {
        uint32_t len = 0;
        assert(readAllFd(fd, &len, 4));
        body.assign(len, '\0');
        assert(readAllFd(fd, body.data(), len));
    };
    const auto sendRaw = [fd = sv[1]](const std::string& body) {
        const uint32_t len = static_cast<uint32_t>(body.size());
        assert(writeAllFd(fd, &len, 4) && writeAllFd(fd, body.data(), body.size()));
    };
    const auto field = [](const std::string& body, const char* key) {
        const auto v = greetproto::jsonField(body, key);
        assert(v.has_value());
        return *v;
    };
    std::thread fake([&] {
        std::string m;
        recvRaw(m); assert(field(m, "type") == "create_session" && field(m, "username") == "hj");
        sendRaw("{\"type\":\"auth_message\",\"auth_message_type\":\"secret\",\"auth_message\":\"Password: \"}");
        recvRaw(m); assert(field(m, "response") == "wrong");
        sendRaw("{\"type\":\"error\",\"error_type\":\"auth_error\",\"description\":\"nope\"}");
        recvRaw(m); assert(field(m, "type") == "cancel_session");
        sendRaw("{\"type\":\"success\"}");
        recvRaw(m); assert(field(m, "type") == "create_session");
        sendRaw("{\"type\":\"auth_message\",\"auth_message_type\":\"secret\",\"auth_message\":\"Password: \"}");
        recvRaw(m); assert(field(m, "response") == "right");
        sendRaw("{\"type\":\"auth_message\",\"auth_message_type\":\"info\",\"auth_message\":\"Hello\"}");
        recvRaw(m); assert(!greetproto::jsonField(m, "response").has_value());
        sendRaw("{\"type\":\"auth_message\",\"auth_message_type\":\"visible\",\"auth_message\":\"Code: \"}");
        Ask a;
        a.kind = Ask::Answer;
        a.answer = "123456";
        pushAsk(std::move(a));
        recvRaw(m); assert(field(m, "response") == "123456");
        sendRaw("{\"type\":\"success\"}");
        recvRaw(m); assert(field(m, "type") == "start_session" && m.find("\"mango\"") != std::string::npos);
        sendRaw("{\"type\":\"success\"}");
    });
    std::thread worker([&] {
        GreetdConn c;
        c.fd = sv[0];
        Ask wrong;
        wrong.user = "hj";
        wrong.pass = "wrong";
        wrong.cmd = {"mango"};
        assert(greetdLogin(c, wrong));
        Ask right;
        right.user = "hj";
        right.pass = "right";
        right.cmd = {"mango"};
        assert(greetdLogin(c, right));
        close(sv[0]);
    });
    fake.join();
    worker.join();
    close(sv[1]);
    std::vector<Ev::Kind> kinds;
    {
        std::lock_guard<std::mutex> lk(g_chanMx);
        for (const Ev& e : g_evs) kinds.push_back(e.kind);
    }
    assert(std::find(kinds.begin(), kinds.end(), Ev::Prompt) != kinds.end());
    const auto failedAt = std::find(kinds.begin(), kinds.end(), Ev::Failed);
    const auto startedAt = std::find(kinds.begin(), kinds.end(), Ev::Started);
    assert(failedAt != kinds.end() && startedAt != kinds.end() && failedAt < startedAt);

    std::cout << "greetdata: ok\n";
    return 0;
}
