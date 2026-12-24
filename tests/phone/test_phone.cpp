// Phone Share (src/phone_share.h): the file name rules, the multipart reader (fed in pieces of every size) and
// the HTTP server on loopback, with a real socket: token, page, upload, collisions, traversal and a broken body.
#include "../../src/phone_share.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

static int g_fail = 0, g_run = 0;
#define CHECK(c) do { g_run++; if (!(c)) { g_fail++; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace phone_share;

static void names() {
    CHECK(safeName("photo.jpg") == "photo.jpg");
    CHECK(safeName("../../etc/passwd") == "passwd");
    CHECK(safeName("C:\\fakepath\\holiday.png") == "holiday.png");
    CHECK(safeName("") == "file");
    CHECK(safeName(".") == "file");
    CHECK(safeName("..") == "file");
    CHECK(safeName(".hidden") == ".hidden");
    CHECK(safeName("  spaced  ") == "spaced");
    CHECK(safeName("a\nb\tc.txt") == "abc.txt");
    const std::string longName = safeName(std::string(300, 'a') + ".jpg");
    CHECK(longName.size() == 200);
    CHECK(longName.substr(longName.size() - 4) == ".jpg");
    std::string es;  // 150 "é": 300 bytes of two-byte characters
    for (int i = 0; i < 150; i++) es += "\xC3\xA9";
    const std::string utf8 = safeName(es);
    CHECK(utf8.size() <= 200);
    CHECK(utf8.size() % 2 == 0);  // whole two-byte characters only
}

static void candidates() {
    CHECK(candidateName("photo.jpg", 0) == "photo.jpg");
    CHECK(candidateName("photo.jpg", 1) == "photo (1).jpg");
    CHECK(candidateName("a.tar.gz", 2) == "a.tar (2).gz");
    CHECK(candidateName("README", 1) == "README (1)");
    CHECK(candidateName(".hidden", 1) == ".hidden (1)");
}

static void boundaries() {
    CHECK(boundaryFromType("multipart/form-data; boundary=----X") == "----X");
    CHECK(boundaryFromType("multipart/form-data; boundary=\"abc\"") == "abc");
    CHECK(boundaryFromType("Multipart/Form-Data; Boundary=Q") == "Q");
    CHECK(boundaryFromType("text/plain") == "");
    CHECK(boundaryFromType("multipart/form-data") == "");
}

struct Collected {
    std::vector<std::string> names;
    std::string data;
    int ends = 0;
};

static bool parse(const std::string& boundary, const std::string& body, Collected& c, size_t chunk) {
    Multipart mp(boundary,
        [&](const std::string& n) { c.names.push_back(n); },
        [&](const char* p, size_t n) { c.data.append(p, n); },
        [&] { c.ends++; });
    for (size_t at = 0; at < body.size(); at += chunk) {
        if (!mp.feed(body.data() + at, std::min(chunk, body.size() - at))) return false;
    }
    return mp.finish();
}

static void multipart() {
    const std::string boundary = "----B0undary", two =
        "--" + boundary + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"a.txt\"\r\n\r\nAAA\r\n"
        "--" + boundary + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"b.bin\"\r\nContent-Type: application/octet-stream\r\n\r\nBBBB\r\n"
        "--" + boundary + "--\r\n";
    for (const size_t chunk : {two.size(), size_t(1), size_t(2), size_t(3), size_t(7), size_t(64)}) {
        Collected c;
        CHECK(parse(boundary, two, c, chunk));
        CHECK(c.names.size() == 2);
        CHECK(c.names[0] == "a.txt" && c.names[1] == "b.bin");
        CHECK(c.data == "AAABBBB");
        CHECK(c.ends == 2);
    }
    {  // a plain field has no file name, and its bytes still arrive
        Collected c;
        CHECK(parse(boundary, "--" + boundary + "\r\nContent-Disposition: form-data; name=\"note\"\r\n\r\nhi\r\n--" + boundary + "--\r\n", c, 3));
        CHECK(c.names.size() == 1 && c.names[0].empty());
        CHECK(c.data == "hi");
    }
    {  // a body cut before its closing boundary is not complete
        Collected c;
        CHECK(!parse(boundary, two.substr(0, two.size() - 30), c, 5));
    }
}

static std::string request(int port, const std::string& req) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return "";
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(static_cast<uint16_t>(port));
    inet_pton(AF_INET, "127.0.0.1", &sa.sin_addr);
    if (connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof sa) != 0) {
        close(fd);
        return "";
    }
    size_t off = 0;
    while (off < req.size()) {
        const ssize_t n = send(fd, req.data() + off, req.size() - off, MSG_NOSIGNAL);
        if (n <= 0) {
            close(fd);
            return "";
        }
        off += static_cast<size_t>(n);
    }
    std::string out;
    char buf[4096];
    for (;;) {
        const ssize_t n = recv(fd, buf, sizeof buf, 0);
        if (n <= 0) break;
        out.append(buf, static_cast<size_t>(n));
    }
    close(fd);
    return out;
}

static bool splitUrl(const std::string& url, int& port, std::string& token) {
    const std::string head = "http://127.0.0.1:";
    if (url.rfind(head, 0) != 0) return false;
    const size_t slash = url.find('/', head.size());
    if (slash == std::string::npos) return false;
    port = std::atoi(url.substr(head.size(), slash - head.size()).c_str());
    const size_t end = url.find('/', slash + 1);
    token = url.substr(slash + 1, end == std::string::npos ? std::string::npos : end - slash - 1);
    return port > 0 && !token.empty();
}

static std::string readFile(const std::string& path) {
    std::ifstream f(path);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

static bool hasTemp(const std::string& dir) {
    for (const auto& e : std::filesystem::directory_iterator(dir))
        if (e.path().filename().string().rfind(".rei-upload-", 0) == 0) return true;
    return false;
}

static void server() {
    namespace fs = std::filesystem;
    char tpl[] = "/tmp/phone-test-XXXXXX";
    const char* root = mkdtemp(tpl);
    if (!root) {
        std::printf("SKIP server: no temp dir\n");
        return;
    }
    const std::string dest = std::string(root) + "/downloads";
    ShareServer s;
    if (!s.start(dest, "<p>{{TOKEN}}</p>", "127.0.0.1")) {
        std::printf("SKIP server: %s\n", s.snapshot().error.c_str());
        fs::remove_all(root);
        return;
    }
    int port = 0;
    std::string token;
    CHECK(splitUrl(s.snapshot().url, port, token));

    const std::string page = request(port, "GET /" + token + "/ HTTP/1.1\r\nHost: x\r\n\r\n");
    CHECK(page.find("HTTP/1.1 200") != std::string::npos);
    CHECK(s.snapshot().pageViews == 1);  // the phone opening the page counts (a blocked port never gets here)
    CHECK(page.find("<p>" + token + "</p>") != std::string::npos);
    CHECK(request(port, "GET /deadbeef/ HTTP/1.1\r\nHost: x\r\n\r\n").find("403") != std::string::npos);
    CHECK(request(port, "GET /" + token + "/nope HTTP/1.1\r\nHost: x\r\n\r\n").find("404") != std::string::npos);
    CHECK(request(port, "GET /" + token + "/theme HTTP/1.1\r\nHost: x\r\n\r\n").find("{}") != std::string::npos);  // none set yet
    s.setTheme("{\"bg\":\"#2e3440\"}");
    const std::string theme = request(port, "GET /" + token + "/theme HTTP/1.1\r\nHost: x\r\n\r\n");
    CHECK(theme.find("application/json") != std::string::npos);
    CHECK(theme.find("{\"bg\":\"#2e3440\"}") != std::string::npos);

    CHECK(request(port, "GET /" + token + "/clip HTTP/1.1\r\nHost: x\r\n\r\n").find("{\"text\":\"\"}") != std::string::npos);  // nothing copied yet
    s.setClip("from \"pc\"\nline");
    CHECK(request(port, "GET /" + token + "/clip HTTP/1.1\r\nHost: x\r\n\r\n").find("from \\\"pc\\\"\\u000aline") != std::string::npos);
    const std::string clipBody = "phone text";
    CHECK(request(port, "POST /" + token + "/clip HTTP/1.1\r\nHost: x\r\nContent-Type: text/plain\r\nContent-Length: " +
                            std::to_string(clipBody.size()) + "\r\n\r\n" + clipBody)
              .find("200 OK") != std::string::npos);
    CHECK(s.snapshot().clipFromPhone == clipBody);
    CHECK(s.snapshot().clipSeq == 1);

    const std::string boundary = "----ReiTest";
    auto body = [&](const std::string& name, const std::string& content) {
        return "--" + boundary + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"" + name +
               "\"\r\nContent-Type: application/octet-stream\r\n\r\n" + content + "\r\n--" + boundary + "--\r\n";
    };
    auto post = [&](const std::string& b) {
        return request(port, "POST /" + token + "/upload?size=5 HTTP/1.1\r\nHost: x\r\nContent-Type: multipart/form-data; boundary=" +
                               boundary + "\r\nContent-Length: " + std::to_string(b.size()) + "\r\n\r\n" + b);
    };
    CHECK(post(body("photo.jpg", "HELLO")).find("200 OK") != std::string::npos);
    CHECK(fs::exists(dest + "/photo.jpg"));
    CHECK(readFile(dest + "/photo.jpg") == "HELLO");
    CHECK(post(body("photo.jpg", "SECOND")).find("200 OK") != std::string::npos);  // never overwritten
    CHECK(readFile(dest + "/photo.jpg") == "HELLO");
    CHECK(readFile(dest + "/photo (1).jpg") == "SECOND");
    CHECK(post(body("../../evil.txt", "X")).find("200 OK") != std::string::npos);
    CHECK(fs::exists(dest + "/evil.txt"));
    CHECK(!fs::exists(std::string(root) + "/evil.txt"));
    CHECK(request(port, "POST /" + token + "/upload HTTP/1.1\r\nHost: x\r\nContent-Type: text/plain\r\nContent-Length: 3\r\n\r\nabc").find("415") != std::string::npos);

    {  // a file offered to the phone: listed and downloadable by id, never by path
        const std::string offer = std::string(root) + "/offer.txt";
        std::ofstream(offer) << "OFFERED";
        const uint64_t id = s.addFile(offer);
        CHECK(id > 0);
        CHECK(request(port, "GET /" + token + "/list HTTP/1.1\r\nHost: x\r\n\r\n").find("\"name\":\"offer.txt\"") != std::string::npos);
        const std::string got = request(port, "GET /" + token + "/file/" + std::to_string(id) + " HTTP/1.1\r\nHost: x\r\n\r\n");
        CHECK(got.find("HTTP/1.1 200") != std::string::npos);
        CHECK(got.find("OFFERED") != std::string::npos);
        CHECK(request(port, "GET /" + token + "/file/999 HTTP/1.1\r\nHost: x\r\n\r\n").find("404") != std::string::npos);
        CHECK(s.removeFile(id));
        CHECK(request(port, "GET /" + token + "/file/" + std::to_string(id) + " HTTP/1.1\r\nHost: x\r\n\r\n").find("404") != std::string::npos);
        CHECK(!s.removeFile(id));
    }

    {  // a phone that drops mid upload leaves no half file behind
        const std::string full = body("big.bin", std::string(200000, 'z'));
        const std::string head = "POST /" + token + "/upload HTTP/1.1\r\nHost: x\r\nContent-Type: multipart/form-data; boundary=" +
                                 boundary + "\r\nContent-Length: " + std::to_string(full.size()) + "\r\n\r\n";
        const unsigned long before = s.snapshot().revision;
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in sa{};
        sa.sin_family = AF_INET;
        sa.sin_port = htons(static_cast<uint16_t>(port));
        inet_pton(AF_INET, "127.0.0.1", &sa.sin_addr);
        if (connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof sa) == 0) {
            const std::string half = head + full.substr(0, 100000);
            send(fd, half.data(), half.size(), MSG_NOSIGNAL);
        }
        close(fd);
        // the revision moves when the part opens and again when it is cleaned up: after that no file is left
        for (int i = 0; i < 300 && s.snapshot().revision < before + 2; i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        CHECK(s.snapshot().revision >= before + 2);
        CHECK(!fs::exists(dest + "/big.bin"));
        CHECK(!hasTemp(dest));
    }

    s.stop();
    CHECK(!s.running());
    std::error_code ec;
    fs::remove_all(root, ec);
    CHECK(!ec);
}

static void nftChains() {
    // shaped like /etc/nftables.conf as the nftables service loads it
    const std::string rules =
        "table inet filter {\n"
        "\tchain input {\n"
        "\t\ttype filter hook input priority 0; policy drop;\n"
        "\t\tiif lo accept\n"
        "\t\ttcp dport 22 accept\n"
        "\t}\n"
        "\tchain forward {\n"
        "\t\ttype filter hook forward priority 0; policy drop;\n"
        "\t}\n"
        "}\n";
    const NftInput in = nftInput(rules, 22);
    CHECK(in.found && in.family == "inet" && in.table == "filter" && in.chain == "input" && in.portAccepted);
    CHECK(!nftInput(rules, 44670).portAccepted);  // the sharing port is not allowed yet
    CHECK(!nftInput(rules, 220).portAccepted);    // dport 22 must not match a longer number
    CHECK(!nftInput("", 80).found);

    // a ruleset that is not inet/filter/input: the command must name what exists
    const std::string custom =
        "table ip6 mango {\n"
        " chain in6 { type filter hook input priority 0; policy drop;\n"
        "  tcp dport 80 accept }\n"
        "}\n";
    const NftInput c = nftInput(custom, 80);
    CHECK(c.found && c.family == "ip6" && c.table == "mango" && c.chain == "in6" && c.portAccepted);
}

int main() {
    names();
    candidates();
    boundaries();
    multipart();
    nftChains();
    server();
    std::printf("%d checks, %d failed\n", g_run, g_fail);
    return g_fail == 0 ? 0 : 1;
}
