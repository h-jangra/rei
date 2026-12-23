// Tests of the model of Software (src/software/model.h): what the package tools print, searching and the checks on names.
#include <cstdio>

#include "../../src/software/model.h"
#include "../../src/software/txn.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main() {
    using namespace sw;
    // names
    CHECK(validPackageName("firefox") && validPackageName("lib32-glibc") && validPackageName("g++") && validPackageName("python-3.12"));
    CHECK(!validPackageName("") && !validPackageName("-Rns") && !validPackageName("a b") && !validPackageName("a;rm") && !validPackageName("$(x)") && !validPackageName(".hidden"));
    CHECK(validFlatpakId("org.mozilla.firefox") && validFlatpakId("io.github.some_app-x.App"));
    CHECK(!validFlatpakId("firefox") && !validFlatpakId("-x.y") && !validFlatpakId("a.b c") && !validFlatpakId("a..") && !validFlatpakId("a/b.c"));
    CHECK(validRemote("flathub") && !validRemote("--user") && !validRemote("a b"));

    // the transaction of a system update
    {
        TxnState t;
        for (const char* l : {":: Synchronizing package databases...", " core                 130.4 KiB  1.01 MiB/s 00:00 [######] 100%", ":: Starting full system upgrade...", "resolving dependencies...",
                              "looking for conflicting packages...", "Packages (3) linux-6.18.13.arch1-1  mesa-25.1.0-1  lib32-glibc-2.40-2", "Total Download Size:   75.00 MiB",
                              "Total Installed Size:  300.00 MiB", ":: Proceed with installation? [Y/n]", ":: Retrieving packages...",
                              " mesa-25.1.0-1-x86_64     25.0 MiB  5.00 MiB/s 00:05 [######] 100%", " linux-6.18.13.arch1-1-x86_64   50.0 MiB  8.00 MiB/s 00:06 [######] 100%",
                              "(3/3) checking keys in keyring", "(3/3) checking package integrity", ":: Processing package changes...", "(1/3) upgrading linux", "(2/3) upgrading mesa"})
            t.feed(l);
        CHECK(t.packages.size() == 3 && t.packages[0].name == "linux" && t.packages[1].name == "mesa" && t.packages[2].name == "lib32-glibc");
        CHECK(t.kernel && t.total == 3 && t.totalDownloadMiB == 75.0);
        CHECK(t.packages[0].downloaded && t.packages[1].downloaded && t.packages[2].downloaded);
        CHECK(t.phase == TxnState::Installing && t.installedCount == 1 && t.current == "mesa");
        CHECK(t.progress() > 0.45 && t.progress() < 0.96);
        t.feed(":: Running post-transaction hooks...");
        CHECK(t.phase == TxnState::Hooks && t.installedCount == 2);
        t.finish(true);
        CHECK(t.phase == TxnState::Done && t.installedCount == 3 && t.progress() == 1.0);
        TxnState u;
        u.feed("Packages (1) foo-1.0-1");
        u.live(" foo-1.0-1-x86_64   1.0 MiB  1.0 MiB/s 00:01 [###---] 40%");
        CHECK(u.liveName == "foo" && u.livePct == 40 && u.phase == TxnState::Downloading);
        TxnState v;  // VerbosePkgLists
        v.feed("Package (2)  Old Version  New Version  Net Change  Download Size");
        v.feed("extra/mesa   25.0-1  25.1-1  1.00 MiB  20.00 MiB");
        v.feed("core/zlib    1.3-1   1.3.1-1  0.00 MiB  0.10 MiB");
        CHECK(v.packages.size() == 2 && v.packages[0].name == "mesa" && v.packages[0].from == "25.0-1" && v.packages[0].sizeMiB == 20.0);
        TxnState f;  // flatpak: nothing known
        f.feed("Looking for updates…");
        CHECK(f.packages.empty());
        CHECK(TxnState::nameOf("lib32-glibc-2.40-2") == "lib32-glibc" && TxnState::nameOf("a") == "a");
    }

    // flatpak table (5-column and dedup)
    {
        const auto v = parseFlatpakTable("org.mozilla.firefox\tFirefox\tFast browser\t130.0\tflathub\nbroken line\norg.mozilla.firefox\tDup\tx\t1\tflathub\ncom.valvesoftware.Steam\tSteam\t\t1.0\tflathub\n", false);
        CHECK(v.size() == 2 && v[0].id == "org.mozilla.firefox" && v[0].name == "Firefox" && v[0].summary == "Fast browser" && v[0].origin == "flathub" && !v[0].installed);
        CHECK(v[1].summary.empty());
    }
    // sizes
    CHECK(sizeBytes("0B") == 0);
    CHECK(sizeBytes("2 KB") == 2048);
    CHECK(sizeBytes("1 MiB") == 1048576);
    CHECK(sizeBytes("10 MiB") > sizeBytes("9 MiB"));
    // xbps (Void Linux)
    {
        std::string n, v;
        CHECK(xbpsNameVersion("ntfs-3g-2024.10.9_1", n, v) && n == "ntfs-3g" && v == "2024.10.9_1");
        CHECK(xbpsNameVersion("libsigc++-2.12.1_1", n, v) && n == "libsigc++" && v == "2.12.1_1");
        CHECK(!xbpsNameVersion("firefox", n, v) && !xbpsNameVersion("-bad-1.0_1", n, v));
        CHECK(xbpsRepoName("https://repo-default.voidlinux.org/current/multilib/") == "multilib");
        const auto s = parseXbpsSearch("[*] firefox-115.0_1 Mozilla Firefox web browser\n[-] vlc-3.0.20_1 Video player\nbroken line\n[-] -evil-1.0_1 x\n");
        CHECK(s.size() == 2 && s[0].id == "firefox" && s[0].version == "115.0_1" && s[0].installed && s[0].summary == "Mozilla Firefox web browser" && !s[1].installed && s[1].src == Source::Xbps);
        const auto li = parseXbpsInstalled("ii firefox-115.0_1 Mozilla Firefox web browser\nuu halfconfigured-1.0_1 Half\nhr going-1.0_1 Gone\n");
        CHECK(li.size() == 2 && li[0].installed && li[1].id == "halfconfigured");
        const auto sizes = parseXbpsInstalledSizes("ntfs-3g-2024.10.9_1: 1234KB\nlibsigc++-2.12.1_1: 512KB\nbroken line\n");
        CHECK(sizes.size() == 2 && sizes.at("ntfs-3g") == "1234KB" && sizes.at("libsigc++") == "512KB");
        const auto hog = parseXhog("firefox-115.0_1                            273MB\nlibsigc++-2.12.1_1  512KB\nbroken line\nmeta-1.0_1  0B\n");
        CHECK(hog.size() == 3 && hog[0].id == "firefox" && hog[0].version == "115.0_1" && hog[0].installedSize == "273MB" && hog[0].installed);
        CHECK(hog[1].id == "libsigc++" && hog[2].installedSize == "0B");
        const auto info = parseXbpsInfo("architecture: x86_64\npkgname: firefox\npkgver: firefox-115.0_1\nshort_desc: Mozilla Firefox web browser\nhomepage: https://www.mozilla.org/firefox/\nlicense: MPL-2.0\nmaintainer: Void Linux contributors\nrepository: https://repo-default.voidlinux.org/current\ninstalled_size: 312MiB\nfilename-size: 812KiB\nrun_depends:\n\tglibc>=2.40_1\n\tnss>=3.100_1\n", false);
        CHECK(info.size() == 1 && info[0].id == "firefox" && info[0].version == "115.0_1" && info[0].summary.find("Mozilla") == 0 && info[0].url.starts_with("https://www.mozilla.org") && info[0].license == "MPL-2.0" && info[0].origin == "current" && info[0].installedSize == "312MiB" && info[0].downloadSize == "812KiB" && info[0].depends.size() == 2 && info[0].depends[0] == "glibc>=2.40_1");
        CHECK(parseXbpsInfo("pkgver: -bad-1_1\n", true).empty());
        const auto up = parseXbpsUpdates("firefox-115.0_1 update x86_64 https://repo-default.voidlinux.org/current 12345 6789\nvlc-3.0.20_1 install x86_64 https://repo-default.voidlinux.org/current 1 2\nfirefox-115.0_1 update x86_64 https://repo-default.voidlinux.org/current 1 2\n");
        CHECK(up.size() == 1 && up[0].id == "firefox" && up[0].newVersion == "115.0_1" && up[0].origin == "current" && up[0].update && up[0].version.empty());
        const auto old = parseXbpsUpdates("Name Action Version New version Download size\nfirefox update 114.0_1 115.0_1 812KiB\nvlc install 3.0_1 3.0.20_1 9MiB\nbad line here now\n");
        CHECK(old.size() == 1 && old[0].id == "firefox" && old[0].version == "114.0_1" && old[0].newVersion == "115.0_1");
    }
    // Interactive package manager prompts.
    CHECK(packagePrompt("Do you want to continue? [Y/n] ") == Prompt::YesNo);
    CHECK(packagePrompt("Proceed with these changes? [y/N]: ") == Prompt::YesNo);
    CHECK(packagePrompt("Enter a selection (default=all): ") == Prompt::Selection);
    CHECK(packagePrompt("Which do you want to use (0 to abort)? [0-2]: ") == Prompt::Selection);
    CHECK(packagePrompt("Password:") == Prompt::None);
    CHECK(packagePrompt("==> ") == Prompt::None);
    CHECK(validPackageSelection("Ab") && validPackageSelection("1 2-4"));
    CHECK(!validPackageSelection("a;whoami") && !validPackageSelection("invalid"));
    // searching
    {
        Pkg a; a.id = a.name = "vlc"; a.summary = "media player";
        Pkg b; b.id = "org.videolan.VLC"; b.name = "VLC media player"; b.summary = "plays everything";
        Pkg c; c.id = c.name = "mpv"; c.summary = "a media player based on vlc";
        CHECK(matchScore(a, "vlc") == 100);
        CHECK(matchScore(a, "vlc") > matchScore(c, "vlc"));
        CHECK(matchScore(a, "VLC player") > 0 && matchScore(a, "vlc zzz") == 0 && matchScore(a, "") == 0);
        CHECK(matchScore(b, "vlc") > 0);
    }
    if (failures == 0) std::puts("software model: all ok");
    return failures ? 1 : 0;
}
