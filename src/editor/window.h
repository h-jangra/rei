// What Text does and its Wayland window: documents, keys, mouse, find/replace,
// multi-root sidebar with context menu & drag-and-drop, editable Markdown tables,
// presentation mode, clipboard, and Wayland event loop.
// Included once by editor.cpp, inside its anonymous namespace (after ui.h).
#pragma once

void say(const std::string& msg) { g.toast = msg; g.toastAt = Clock::now(); g.dirty = true; }

#include "../gui/proc.h"

void copyToClipboard(const std::string& text) {
    if (text.empty()) return;
    g.clipboard = text;
    runWrite({"wl-copy"}, text);
}
std::string pasteFromClipboard() {
    bool ok = false;
    const std::string s = runCapture({"wl-paste", "--no-newline"}, 800, ok);
    return ok ? s : g.clipboard;
}

static std::string mdVisibleLineSlice(const t3::Doc& d, int line, int selA, int selB) {
    const std::string& s = d.lines[static_cast<size_t>(line)];
    selA = std::clamp(selA, 0, static_cast<int>(s.size()));
    selB = std::clamp(selB, 0, static_cast<int>(s.size()));
    if (selA >= selB) return {};
    // code fence / frontmatter: copy raw content (already visible as-is) unless it's a hidden fence line
    const auto& pm = docPresMeta(const_cast<t3::Doc&>(d));
    const int fmEnd = pm.hasFrontmatter ? pm.fmEndLine : -1;
    if (line <= fmEnd) return s.substr(static_cast<size_t>(selA), static_cast<size_t>(selB - selA));
    // detect fence block
    int fenceStart = -1, fenceEnd = -1; char fenceCh = 0;
    {
        int fStart = -1; char fCh = 0;
        for (int l = fmEnd + 1; l < d.lineCount(); l++) {
            char ch = 0;
            if (t3::mdIsFenceLine(d.lines[static_cast<size_t>(l)], &ch)) {
                if (fStart < 0) { fStart = l; fCh = ch; }
                else if (ch == fCh) {
                    if (line >= fStart && line <= l) { fenceStart = fStart; fenceEnd = l; fenceCh = fCh; (void)fenceCh; break; }
                    fStart = -1;
                }
            }
        }
        if (fenceStart < 0 && fStart >= 0 && line >= fStart) { fenceStart = fStart; fenceEnd = d.lineCount() - 1; }
    }
    if (fenceStart >= 0) {
        // Hidden fence markers (when not actively editing the block) are not visible text.
        const bool inBlock = !d.hasSelection() && d.cur.line >= fenceStart && d.cur.line <= fenceEnd;
        if (!inBlock && (line == fenceStart || line == fenceEnd)) return {};
        return s.substr(static_cast<size_t>(selA), static_cast<size_t>(selB - selA));
    }
    // table: selection is handled by the table widget; fall back to raw slice
    for (int l = std::max(0, line - 200); l <= line && l + 1 < d.lineCount(); l++) {
        t3::MdTable t;
        if (t3::mdParseTableAt(d.lines, l, t) && line >= t.startLine && line <= t.endLine)
            return s.substr(static_cast<size_t>(selA), static_cast<size_t>(selB - selA));
    }
    // image line: visible copy is alt text
    std::string alt, path;
    if (t3::mdParseImageLine(s, alt, path)) {
        // if selection covers the line, return alt
        return alt;
    }
    // normal markdown line: format like renderer (no reveal) and take visible chars in selection
    size_t from = 0;
    int curCol = -1; // no reveal when copying
    if (int hl = t3::mdHeadingLevel(s, &from); hl > 0) {
        (void)hl;
    } else {
        notes_ui::ListLine li;
        if (notes_ui::mdListLine(s, li)) { from = li.content; }
        else {
            const size_t q = s.find_first_not_of(' ');
            if (q != std::string::npos && q <= 3 && s[q] == '>') {
                from = q + 1 + (q + 1 < s.size() && s[q + 1] == ' ' ? 1 : 0);
            } else {
                from = 0;
            }
        }
    }
    std::string disp; std::vector<int> dispToRaw; std::vector<t3::InlineSpan> spans;
    mdFormatCached(s, from, false, curCol, disp, dispToRaw, spans);
    std::string out;
    for (size_t i = 0; i < disp.size() && i < dispToRaw.size(); i++) {
        const int raw = dispToRaw[i];
        if (raw >= selA && raw < selB) out += disp[i];
    }
    return out;
}

static std::string visibleSelectionText(const t3::Doc& d) {
    if (!d.hasSelection()) return {};
    if (!liveMd(const_cast<t3::Doc&>(d))) return d.selectedText();
    const t3::Pos a = d.selStart(), b = d.selEnd();
    std::string out;
    for (int ln = a.line; ln <= b.line && ln < d.lineCount(); ln++) {
        const std::string& s = d.lines[static_cast<size_t>(ln)];
        const int ls = (ln == a.line) ? a.col : 0;
        const int le = (ln == b.line) ? b.col : static_cast<int>(s.size());
        out += mdVisibleLineSlice(d, ln, ls, le);
        if (ln < b.line) out += '\n';
    }
    return out;
}

static std::string visibleRangeText(const t3::Doc& d, t3::Pos a, t3::Pos b, bool linewise) {
    if (b < a) std::swap(a, b);
    if (!liveMd(const_cast<t3::Doc&>(d))) {
        if (linewise) { std::string t; int last = (b.col == 0 && b.line > a.line) ? b.line - 1 : b.line; for (int l = a.line; l <= last && l < d.lineCount(); l++) { t += d.lines[static_cast<size_t>(l)]; t += '\n'; } return t; }
        return d.textRange(a, b);
    }
    if (linewise) {
        int last = (b.col == 0 && b.line > a.line) ? b.line - 1 : b.line;
        std::string out;
        for (int l = a.line; l <= last && l < d.lineCount(); l++) { out += mdVisibleLineSlice(d, l, 0, static_cast<int>(d.lines[static_cast<size_t>(l)].size())); out += '\n'; }
        return out;
    }
    std::string out;
    for (int ln = a.line; ln <= b.line && ln < d.lineCount(); ln++) {
        const std::string& s = d.lines[static_cast<size_t>(ln)];
        const int ls = (ln == a.line) ? a.col : 0;
        const int le = (ln == b.line) ? b.col : static_cast<int>(s.size());
        out += mdVisibleLineSlice(d, ln, ls, le);
        if (ln < b.line) out += '\n';
    }
    return out;
}

static std::pair<t3::Pos, t3::Pos> mdAdjustDeleteRange(const t3::Doc& d, t3::Pos a, t3::Pos b, bool linewise) {
    if (b < a) std::swap(a, b);
    if (linewise || !liveMd(const_cast<t3::Doc&>(d)) || a.line != b.line) return {a, b};
    const std::string& s = d.lines[static_cast<size_t>(a.line)];
    int ra = a.col, rb = b.col;
    size_t hStart = 0; notes_ui::ListLine li;
    const size_t q = s.find_first_not_of(' ');
    std::string alt, path;
    if (t3::mdParseImageLine(s, alt, path)) { ra = 0; rb = static_cast<int>(s.size()); }
    else if (int hl = t3::mdHeadingLevel(s, &hStart); hl > 0) { (void)hl; if (a.col <= static_cast<int>(hStart) && b.col >= static_cast<int>(s.size())) { ra = 0; rb = static_cast<int>(s.size()); } else t3::mdExpandDeleteRange(s, hStart, s.size(), a.col, b.col, ra, rb); }
    else if (notes_ui::mdListLine(s, li)) { if (a.col <= static_cast<int>(li.content) && b.col >= static_cast<int>(s.size())) { ra = static_cast<int>(li.content); rb = static_cast<int>(s.size()); } else t3::mdExpandDeleteRange(s, li.content, s.size(), a.col, b.col, ra, rb); }
    else if (q != std::string::npos && q <= 3 && s[q] == '>') { const size_t body = q + 1 + (q + 1 < s.size() && s[q + 1] == ' ' ? 1 : 0); if (a.col <= static_cast<int>(body) && b.col >= static_cast<int>(s.size())) { ra = static_cast<int>(body); rb = static_cast<int>(s.size()); } else t3::mdExpandDeleteRange(s, body, s.size(), a.col, b.col, ra, rb); }
    else { t3::mdExpandDeleteRange(s, 0, s.size(), a.col, b.col, ra, rb); }
    a.col = std::clamp(ra, 0, static_cast<int>(s.size()));
    b.col = std::clamp(rb, 0, static_cast<int>(s.size()));
    return {a, b};
}

static void mdCutSelection(t3::Doc& d) {
    if (!d.hasSelection() || d.readOnly) return;
    copyToClipboard(visibleSelectionText(d));
    if (!liveMd(const_cast<t3::Doc&>(d))) { d.deleteSelection(); return; }
    t3::Pos a = d.selStart(), b = d.selEnd();
    if (a.line == b.line) {
        const std::string& s = d.lines[static_cast<size_t>(a.line)];
        int ra = a.col, rb = b.col;
        size_t hStart = 0; notes_ui::ListLine li;
        const size_t q = s.find_first_not_of(' ');
        std::string alt, path;
        if (t3::mdParseImageLine(s, alt, path)) { ra = 0; rb = static_cast<int>(s.size()); }
        else if (int hl = t3::mdHeadingLevel(s, &hStart); hl > 0) {
            (void)hl;
            if (a.col <= static_cast<int>(hStart) && b.col >= static_cast<int>(s.size())) { ra = 0; rb = static_cast<int>(s.size()); }
            else t3::mdExpandDeleteRange(s, hStart, s.size(), a.col, b.col, ra, rb);
        } else if (notes_ui::mdListLine(s, li)) {
            if (a.col <= static_cast<int>(li.content) && b.col >= static_cast<int>(s.size())) { ra = static_cast<int>(li.content); rb = static_cast<int>(s.size()); }
            else t3::mdExpandDeleteRange(s, li.content, s.size(), a.col, b.col, ra, rb);
        } else if (q != std::string::npos && q <= 3 && s[q] == '>') {
            const size_t body = q + 1 + (q + 1 < s.size() && s[q + 1] == ' ' ? 1 : 0);
            if (a.col <= static_cast<int>(body) && b.col >= static_cast<int>(s.size())) { ra = static_cast<int>(body); rb = static_cast<int>(s.size()); }
            else t3::mdExpandDeleteRange(s, body, s.size(), a.col, b.col, ra, rb);
        } else {
            t3::mdExpandDeleteRange(s, 0, s.size(), a.col, b.col, ra, rb);
        }
        a.col = std::clamp(ra, 0, static_cast<int>(s.size()));
        b.col = std::clamp(rb, 0, static_cast<int>(s.size()));
    }
    d.replaceRange(a, b, "", true, 0);
}

// ---- the settings kept between runs (vaults/roots shared with Rei Tools Notes via notes-vaults.txt) ----------------------------------
std::string settingsPath() { return dataDir() + "/text.txt"; }
std::string vaultsPath() { return reivaults::storePath(dataDir()); }
void syncRootsFromVaults() {
    g.sideRoots.clear();
    std::error_code ec;
    for (const auto& v : g.sideVaults) {
        if (fs::is_directory(v.path, ec)) g.sideRoots.push_back(v.path);
    }
}
void loadSettings() {
    reivaults::load(vaultsPath(), g.sideVaults, g.activeVaultPath);
    std::ifstream f(settingsPath());
    std::string line;
    std::error_code ec;
    bool migrated = false;
    while (std::getline(f, line)) {
        if (line.rfind("sidebar=", 0) == 0) g.sidebar = line.substr(8) != "0";
        else if (line.rfind("restore=", 0) == 0) g.restoreSession = line.substr(8) != "0";
        else if (line.rfind("wrap=", 0) == 0) g.wordWrap = line.substr(5) != "0";
        else if (line.rfind("vim=", 0) == 0) g.vim.enabled = line.substr(4) == "1";
        else if (line.rfind("vimChords=", 0) == 0) g.vim.chords = line.substr(10) != "0";
        else if (line.rfind("font=", 0) == 0) g.fontPx = std::clamp(std::atoi(line.c_str() + 5), 9, 40);
        else if (line.rfind("sideRoot=", 0) == 0 || line.rfind("sideDir=", 0) == 0) {
            const std::string p = line.substr(line.find('=') + 1);
            if (!p.empty() && fs::is_directory(p, ec)) {
                if (reivaults::add(g.sideVaults, p)) migrated = true;
            }
        } else if (line.rfind("sideClosed=", 0) == 0) {
            const std::string p = line.substr(11);
            if (!p.empty()) g.sideCollapsedRoots.insert(p);
        } else if (line.rfind("sideExp=", 0) == 0) {
            const std::string p = line.substr(8);
            if (!p.empty()) g.sideExpanded.insert(p);
        }
    }
    syncRootsFromVaults();
    if (migrated) reivaults::save(vaultsPath(), g.sideVaults, g.activeVaultPath);
}
void saveSettings() {
    std::error_code ec;
    fs::create_directories(dataDir(), ec);
    std::ofstream f(settingsPath(), std::ios::trunc);
    f << "sidebar=" << (g.sidebar ? 1 : 0)
      << "\nfont=" << g.fontPx
      << "\nrestore=" << (g.restoreSession ? 1 : 0)
      << "\nwrap=" << (g.wordWrap ? 1 : 0)
      << "\nvim=" << (g.vim.enabled ? 1 : 0)
      << "\nvimChords=" << (g.vim.chords ? 1 : 0) << "\n";
    for (const auto& r : g.sideCollapsedRoots) f << "sideClosed=" << r << "\n";
    for (const auto& e : g.sideExpanded) f << "sideExp=" << e << "\n";
    reivaults::save(vaultsPath(), g.sideVaults, g.activeVaultPath);
}

// ---- the session -----------------------------------------------------------------------------------------------------------------------
static bool g_restoringSession = false;
std::string sessionDir() { return dataDir() + "/session"; }
std::string sessionManifestPath() { return sessionDir() + "/manifest.tsv"; }
std::string legacySessionPath() { return dataDir() + "/text-session.txt"; }
bool docNeedsBackup(const t3::Doc& d) { return d.modified; }
std::string backupName(size_t i) { return "tab_" + std::to_string(i) + ".buf"; }
bool writeFileAtomic(const std::string& path, const std::string& data) {
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!f) return false;
    }
    fs::rename(tmp, path, ec);
    return !ec;
}
std::string readFileAll(const std::string& path, bool& ok) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { ok = false; return {}; }
    std::ostringstream ss;
    ss << f.rdbuf();
    ok = true;
    return ss.str();
}
void cleanSessionBackups(const std::set<std::string>& keep) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(sessionDir(), ec)) {
        if (!e.is_regular_file(ec)) continue;
        const std::string name = e.path().filename().string();
        if (name == "manifest.tsv" || name == "manifest.tsv.tmp") continue;
        if (!keep.count(name)) fs::remove(e.path(), ec);
    }
}
void saveSession() {
    std::error_code ec;
    fs::create_directories(sessionDir(), ec);
    std::set<std::string> keep;
    std::ostringstream body;
    int saved = 0, activeSaved = -1;
    for (size_t i = 0; i < g.docs.size(); i++) {
        const t3::Doc& d = *g.docs[i];
        const bool untitled = d.path.empty();
        if (untitled && !d.modified && d.lines.size() == 1 && d.lines[0].empty()) continue;
        std::string bak;
        if (docNeedsBackup(d)) {
            bak = backupName(i);
            if (writeFileAtomic(sessionDir() + "/" + bak, d.allText("\n"))) keep.insert(bak);
            else bak.clear();
        }
        if (static_cast<int>(i) == g.active) activeSaved = saved;
        body << (untitled ? "untitled" : "file") << '\t'
             << d.path << '\t' << d.cur.line << '\t' << d.cur.col << '\t' << static_cast<long>(d.scrollY)
             << '\t' << bak << '\t' << (d.crlf ? 1 : 0) << '\n';
        saved++;
    }
    std::ostringstream man;
    man << "v=2\nactive=" << std::max(0, activeSaved) << '\n' << body.str();
    writeFileAtomic(sessionManifestPath(), man.str());
    cleanSessionBackups(keep);
}

void openPath(const std::string& given);
void switchTo(int i);
void dropBlankDoc();
void restoreSession() {
    g_restoringSession = true;
    struct Guard { ~Guard(){ g_restoringSession = false; } } guard;
    std::ifstream f(sessionManifestPath());
    std::string line;
    if (std::getline(f, line)) {
        if (line == "v=2") {
            if (!std::getline(f, line) || line.rfind("active=", 0) != 0) return;
            const int wanted = std::max(0, std::atoi(line.c_str() + 7));
            std::vector<size_t> opened;
            while (std::getline(f, line) && opened.size() < 40) {
                std::stringstream ss(line);
                std::string kind, path, a, b, c, bak, cr;
                std::getline(ss, kind, '\t'); std::getline(ss, path, '\t'); std::getline(ss, a, '\t');
                std::getline(ss, b, '\t'); std::getline(ss, c, '\t'); std::getline(ss, bak, '\t'); std::getline(ss, cr, '\t');
                auto finishDoc = [&](t3::Doc& d) {
                    d.cur = d.anchor = d.clampPos({std::atoi(a.c_str()), std::atoi(b.c_str())});
                    d.scrollY = d.scrollTarget = static_cast<double>(std::max(0, std::atoi(c.c_str())));
                    opened.push_back(static_cast<size_t>(g.active));
                };
                if (!bak.empty()) {
                    if (!path.empty()) {
                        bool dup = false;
                        for (size_t di = 0; di < g.docs.size(); di++) if (g.docs[di]->path == path) { switchTo(static_cast<int>(di)); dup = true; break; }
                        if (dup) { finishDoc(doc()); continue; }
                    }
                    bool ok = false;
                    const std::string data = readFileAll(sessionDir() + "/" + bak, ok);
                    if (!ok) continue;
                    // shortcut: backup stores LF text; original file's CRLF flag is restored from manifest.
                    auto d = std::make_shared<t3::Doc>();
                    d->path = path;
                    d->crlf = (cr == "1");
                    d->lines.clear();
                    size_t from = 0;
                    for (size_t nl; (nl = data.find('\n', from)) != std::string::npos; from = nl + 1) d->lines.push_back(data.substr(from, nl - from));
                    d->lines.push_back(data.substr(from));
                    if (d->lines.empty()) d->lines.push_back("");
                    d->lenFreq.clear(); d->longestLine = 0;
                    for (const auto& l : d->lines) d->addLen(l.size());
                    d->modified = true;
                    d->detect();
                    d->detectIndent();
                    if (!path.empty()) {
                        struct stat st{};
                        if (stat(path.c_str(), &st) == 0) d->diskMtime = st.st_mtime;
                        else d->diskMtime = 0; // original deleted/moved: keep unsaved content recoverable
                    }
                    dropBlankDoc();
                    g.docs.push_back(std::move(d));
                    switchTo(static_cast<int>(g.docs.size()) - 1);
                    finishDoc(doc());
                    continue;
                }
                std::error_code ec;
                if (path.empty() || path[0] != '/' || !fs::is_regular_file(path, ec)) continue;
                openPath(path);
                if (g.docs.empty() || g.docs[static_cast<size_t>(g.active)]->path.empty()) continue;
                finishDoc(doc());
            }
            if (!opened.empty()) switchTo(static_cast<int>(opened[std::min(static_cast<size_t>(wanted), opened.size() - 1)]));
            return;
        }
    }
    // Legacy session format fallback.
    std::ifstream lf(legacySessionPath());
    std::string lline;
    if (!std::getline(lf, lline) || lline.rfind("active=", 0) != 0) return;
    const int wanted = std::max(0, std::atoi(lline.c_str() + 7));
    std::vector<size_t> opened;
    while (std::getline(lf, lline) && opened.size() < 40) {
        std::stringstream ss(lline);
        std::string path, a, b, c;
        std::getline(ss, path, '\t'); std::getline(ss, a, '\t'); std::getline(ss, b, '\t'); std::getline(ss, c, '\t');
        std::error_code ec;
        if (path.empty() || path[0] != '/' || !fs::is_regular_file(path, ec)) continue;
        openPath(path);
        if (g.docs.empty() || g.docs[static_cast<size_t>(g.active)]->path.empty()) continue;
        t3::Doc& d = doc();
        d.cur = d.anchor = d.clampPos({std::atoi(a.c_str()), std::atoi(b.c_str())});
        d.scrollY = d.scrollTarget = static_cast<double>(std::max(0, std::atoi(c.c_str())));
        opened.push_back(static_cast<size_t>(g.active));
    }
    if (!opened.empty()) switchTo(static_cast<int>(opened[std::min(static_cast<size_t>(wanted), opened.size() - 1)]));
}

// Single-instance handoff socket.
std::string socketPath() { return runtimeDir() + "/rei-text.sock"; }
int g_listenFd = -1;
bool handOffToRunning(int argc, char** argv) {
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const std::string path = socketPath();
    if (path.size() >= sizeof addr.sun_path) { close(fd); return false; }
    std::strcpy(addr.sun_path, path.c_str());
    if (connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) { close(fd); return false; }
    std::string msg;
    for (int i = 1; i < argc; i++) {
        char real[4096];
        const std::string abs = realpath(argv[i], real) ? std::string(real) : (argv[i][0] == '/' ? std::string(argv[i]) : std::string());
        if (!abs.empty() && abs.find('\n') == std::string::npos) msg += abs + "\n";
    }
    if (argc <= 1) msg = "NEW\n";
    for (size_t done = 0; done < msg.size();) {
        const ssize_t n = write(fd, msg.data() + done, msg.size() - done);
        if (n <= 0) break;
        done += static_cast<size_t>(n);
    }
    close(fd);
    return true;
}
void listenForHandOffs() {
    const std::string path = socketPath();
    unlink(path.c_str());
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof addr.sun_path) { close(fd); return; }
    std::strcpy(addr.sun_path, path.c_str());
    if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 || listen(fd, 8) != 0) { close(fd); return; }
    chmod(path.c_str(), 0600);
    g_listenFd = fd;
}
void addEmptyDoc();
void addSideRoot(const std::string& dir);
void acceptHandOffs() {
    if (g_listenFd < 0) return;
    while (true) {
        const int c = accept4(g_listenFd, nullptr, nullptr, SOCK_CLOEXEC);
        if (c < 0) break;
        std::string data;
        char buf[4096];
        pollfd p{c, POLLIN, 0};
        while (data.size() < 64 * 1024 && poll(&p, 1, 200) > 0) {
            const ssize_t n = read(c, buf, sizeof buf);
            if (n <= 0) break;
            data.append(buf, static_cast<size_t>(n));
        }
        close(c);
        std::stringstream ss(data);
        std::string line;
        while (std::getline(ss, line)) {
            std::error_code ec;
            if (line == "NEW") { const bool blank = g.docs.size() && doc().path.empty() && !doc().modified; if (!blank) addEmptyDoc(); }
            else if (!line.empty() && line[0] == '/' && fs::is_directory(line, ec)) {
                reivaults::load(vaultsPath(), g.sideVaults, g.activeVaultPath);
                addSideRoot(line);
                g.sidebar = true;
            } else if (!line.empty() && line[0] == '/') openPath(line);
        }
        g.dirty = true;
    }
}

// ---- Multi-root collapsible directory tree ---------------------------------------------------------------------------------------------
std::string defaultSideDir() {
    std::error_code ec;
    if (!g.sideSelDir.empty() && fs::is_directory(g.sideSelDir, ec)) return g.sideSelDir;
    for (const auto& r : g.sideRoots) if (fs::is_directory(r, ec)) return r;
    return homeDir();
}
void readDirChildren(const std::string& dir, std::vector<SideEntry>& out, int depth, int rootIdx, const std::string& relPrefix = "") {
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && out.size() < 5000; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name.empty() || name[0] == '.') continue;
        std::error_code e2;
        if (it->is_symlink(e2)) continue;
        const bool isDir = it->is_directory(e2);
        if (!isDir && !it->is_regular_file(e2)) continue;
        out.push_back({name, it->path().string(), relPrefix.empty() ? name : relPrefix + "/" + name, isDir, false, depth, rootIdx});
    }
    std::sort(out.begin(), out.end(), [](const SideEntry& a, const SideEntry& b) {
        if (a.dir != b.dir) return a.dir;
        return t3::lowerStr(a.name) < t3::lowerStr(b.name);
    });
}
void buildTreeRec(const std::string& dir, int depth, int rootIdx, std::set<std::string>& visited) {
    if (depth > 16 || g.sideEntries.size() >= 6000) return;
    std::error_code ec;
    const std::string canon = fs::weakly_canonical(dir, ec).string();
    if (!ec && !visited.insert(canon).second) return;
    std::vector<SideEntry> children;
    readDirChildren(dir, children, depth, rootIdx);
    for (auto& c : children) {
        if (g.sideEntries.size() >= 6000) break;
        const bool expand = c.dir && g.sideExpanded.count(c.path) > 0;
        const std::string p = c.path;
        g.sideEntries.push_back(std::move(c));
        if (expand) buildTreeRec(p, depth + 1, rootIdx, visited);
    }
}
void searchTreeRec(const std::string& dir, const std::string& needle, int depth, int rootIdx, const std::string& relPrefix, std::set<std::string>& visited) {
    if (depth > 6 || g.sideEntries.size() >= 3000) return;
    std::error_code ec;
    const std::string canon = fs::weakly_canonical(dir, ec).string();
    if (!ec && !visited.insert(canon).second) return;
    std::vector<SideEntry> children;
    readDirChildren(dir, children, depth, rootIdx, relPrefix);
    for (auto& c : children) {
        if (g.sideEntries.size() >= 3000) break;
        const bool match = t3::lowerStr(c.name).find(needle) != std::string::npos;
        const bool isDir = c.dir;
        const std::string p = c.path, rel = c.rel;
        if (match) g.sideEntries.push_back(std::move(c));
        if (isDir) searchTreeRec(p, needle, depth + 1, rootIdx, rel, visited);
    }
}
void pruneSideSelection() {
    if (g.sideSelected.empty() && g.sideAnchor.empty()) return;
    std::set<std::string> visible;
    for (const auto& e : g.sideEntries) if (!e.dir && !e.isRoot) visible.insert(e.path);
    for (auto it = g.sideSelected.begin(); it != g.sideSelected.end();) {
        if (visible.count(*it)) ++it;
        else it = g.sideSelected.erase(it);
    }
    if (!g.sideAnchor.empty() && !visible.count(g.sideAnchor)) g.sideAnchor.clear();
}
void readSideDir() {
    g.sideEntries.clear();
    const std::string q = t3::lowerStr(t3::mdTrim(g.sideSearch.s));
    const bool searching = g.sideInput == SideInput::Search && !q.empty();
    for (size_t ri = 0; ri < g.sideRoots.size(); ri++) {
        const std::string& root = g.sideRoots[ri];
        std::error_code ec;
        if (!fs::is_directory(root, ec)) continue;
        std::string label = fs::path(root).filename().empty() ? root : fs::path(root).filename().string();
        for (const auto& v : g.sideVaults) if (v.path == root && !v.name.empty()) { label = v.name; break; }
        g.sideEntries.push_back({label, root, label, true, true, 0, static_cast<int>(ri)});
        if (!searching && g.sideCollapsedRoots.count(root) > 0) continue;
        std::set<std::string> visited;
        if (searching) searchTreeRec(root, q, 0, static_cast<int>(ri), "", visited);
        else buildTreeRec(root, 0, static_cast<int>(ri), visited);
    }
    pruneSideSelection();
    g.sideBand.reset();
    g.dirty = true;
}
void addSideRoot(const std::string& dir) {
    std::error_code ec;
    std::string canon = fs::weakly_canonical(dir, ec).string();
    if (ec) canon = dir;
    if (!fs::is_directory(canon, ec)) return;
    reivaults::add(g.sideVaults, canon);
    g.activeVaultPath = canon;
    syncRootsFromVaults();
    g.sideCollapsedRoots.erase(canon);
    g.sideSelDir = canon;
    saveSettings();
    readSideDir();
}
void removeSideRoot(const std::string& root) {
    reivaults::remove(g.sideVaults, root, g.activeVaultPath);
    syncRootsFromVaults();
    g.sideCollapsedRoots.erase(root);
    if (g.sideSelDir == root) g.sideSelDir = g.sideRoots.empty() ? "" : g.sideRoots.front();
    saveSettings();
    readSideDir();
}
void followActiveFile() {
    const std::string& p = doc().path;
    if (p.empty()) return;
    const std::string dir = fs::path(p).parent_path().string();
    if (dir.empty()) return;
    std::error_code ec;
    std::string canon = fs::weakly_canonical(dir, ec).string();
    if (ec) canon = dir;
    if (!fs::is_directory(canon, ec)) return;
    if (g.sideRoots.size() == 1 && g.sideRoots.front() == canon) {
        g.sideSelDir = canon;
        return;
    }
    g.sideRoots = {canon};
    g.sideSelDir = canon;
    g.sideCollapsedRoots.clear();
    g.activeVaultPath = canon;
    readSideDir();
}

// Single toggleable sidebar input row
void closeSideInput() {
    const bool wasSearch = g.sideInput == SideInput::Search;
    g.sideInput = SideInput::None;
    g.sideField = {};
    g.sideInputTarget.clear();
    if (wasSearch) { g.sideSearch = {}; readSideDir(); }
    if (g.focus == 3) g.focus = 0;
    g.dirty = true;
}
void toggleSideInput(SideInput kind, const std::string& targetDir = "", const std::string& prefill = "") {
    if (g.sideInput == kind && kind != SideInput::Rename && targetDir.empty()) {
        closeSideInput();
        return;
    }
    const bool wasSearch = g.sideInput == SideInput::Search;
    g.sideInput = kind;
    if (kind == SideInput::Search) {
        g.sideField = {};
        g.sideInputTarget.clear();
        g.sideSearch.cur = g.sideSearch.s.size();
    } else {
        if (wasSearch) g.sideSearch = {};
        g.sideInputTarget = targetDir.empty() ? defaultSideDir() : targetDir;
        g.sideField = {prefill, prefill.size()};
    }
    g.focus = 3;
    g.caretReset = Clock::now();
    readSideDir();
}

// Keeps open tabs synced when a file or parent directory is renamed/moved.
void updateOpenTabPaths(const std::string& oldPath, const std::string& newPath) {
    bool changed = false;
    for (auto& d : g.docs) {
        if (d->path == oldPath) { d->path = newPath; d->detect(); changed = true; }
        else if (t3::mdIsSameOrSubdir(oldPath, d->path)) {
            d->path = newPath + d->path.substr(oldPath.size());
            d->detect();
            changed = true;
        }
    }
    if (changed) saveSession();
}
void updateTreePathState(const std::string& oldPath, const std::string& newPath) {
    std::set<std::string> nextExp;
    for (const auto& p : g.sideExpanded) {
        if (p == oldPath) nextExp.insert(newPath);
        else if (t3::mdIsSameOrSubdir(oldPath, p)) nextExp.insert(newPath + p.substr(oldPath.size()));
        else nextExp.insert(p);
    }
    g.sideExpanded = std::move(nextExp);
    for (auto& v : g.sideVaults) if (v.path == oldPath) v.path = newPath;
    if (g.activeVaultPath == oldPath) g.activeVaultPath = newPath;
    syncRootsFromVaults();
    if (g.sideSelDir == oldPath) g.sideSelDir = newPath;
}
bool moveEntry(const std::string& srcPath, const std::string& dstDir) {
    if (srcPath.empty() || dstDir.empty()) return false;
    std::error_code ec;
    const std::string srcCanon = fs::weakly_canonical(srcPath, ec).string();
    const std::string sPath = ec ? srcPath : srcCanon;
    const std::string dstCanon = fs::weakly_canonical(dstDir, ec).string();
    const std::string dDir = ec ? dstDir : dstCanon;
    if (!fs::is_directory(dDir, ec)) { say("Destination is not a folder"); return false; }
    if (fs::path(sPath).parent_path().string() == dDir) return false;
    if (fs::is_directory(sPath, ec) && t3::mdIsSameOrSubdir(sPath, dDir)) { say("Cannot move a folder into itself"); return false; }
    const fs::path target = fs::path(dDir) / fs::path(sPath).filename();
    if (fs::exists(target, ec)) { say(target.filename().string() + " already exists"); return false; }
    fs::rename(sPath, target, ec);
    if (ec) { say("Move failed: " + ec.message()); return false; }
    updateOpenTabPaths(sPath, target.string());
    updateTreePathState(sPath, target.string());
    g.sideExpanded.insert(dDir);
    saveSettings();
    readSideDir();
    return true;
}
void duplicateEntry(const std::string& srcPath, bool openCopy = true) {
    std::error_code ec;
    if (!fs::exists(srcPath, ec)) return;
    const bool isDir = fs::is_directory(srcPath, ec);
    const fs::path sp(srcPath), parent = sp.parent_path();
    std::string ext;
    const std::string stem = t3::mdSplitExtStem(sp.filename().string(), isDir, ext);
    fs::path dst;
    for (int n = 1; n < 1000; n++) {
        const std::string suffix = n == 1 ? " copy" : (" copy " + std::to_string(n));
        const fs::path cand = parent / (stem + suffix + ext);
        if (!fs::exists(cand, ec)) { dst = cand; break; }
    }
    if (dst.empty()) { say("Could not find a free copy name"); return; }
    fs::copy(sp, dst, isDir ? (fs::copy_options::recursive | fs::copy_options::skip_symlinks) : fs::copy_options::none, ec);
    if (ec) { say("Duplicate failed: " + ec.message()); return; }
    readSideDir();
    if (!isDir && openCopy) openPath(dst.string());
}
void commitSideInput() {
    if (g.sideInput == SideInput::None || g.sideInput == SideInput::Search) return;
    const std::string name = t3::mdTrim(g.sideField.s);
    if (!t3::validEntryName(name)) { say("Invalid name"); return; }
    std::error_code ec;
    if (g.sideInput == SideInput::Rename) {
        const fs::path oldP(g.sideInputTarget);
        const fs::path newP = oldP.parent_path() / name;
        if (newP == oldP) { closeSideInput(); return; }
        if (fs::exists(newP, ec)) { say(name + " already exists"); return; }
        fs::rename(oldP, newP, ec);
        if (ec) { say("Rename failed: " + ec.message()); return; }
        updateOpenTabPaths(oldP.string(), newP.string());
        updateTreePathState(oldP.string(), newP.string());
        closeSideInput();
        saveSettings();
        readSideDir();
        return;
    }
    const std::string parent = g.sideInputTarget.empty() ? defaultSideDir() : g.sideInputTarget;
    const fs::path target = fs::path(parent) / name;
    if (fs::exists(target, ec)) { say(name + " already exists"); return; }
    if (g.sideInput == SideInput::NewDir) {
        if (!fs::create_directory(target, ec)) { say("Could not create folder: " + ec.message()); return; }
        g.sideExpanded.insert(parent);
        g.sideExpanded.insert(target.string());
        g.sideSelDir = target.string();
        closeSideInput();
        saveSettings();
        readSideDir();
    } else {
        const int fd = open(target.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0644);
        if (fd < 0) { say(name + ": " + std::strerror(errno)); return; }
        close(fd);
        g.sideExpanded.insert(parent);
        closeSideInput();
        saveSettings();
        readSideDir();
        openPath(target.string());
    }
}
void requestDeleteEntries(const std::vector<std::string>& paths) {
    std::vector<std::string> targets;
    for (const auto& p : paths) if (!p.empty()) targets.push_back(p);
    if (targets.empty()) return;
    g.deleteTargets = std::move(targets);
    g.dialog = Dlg::DeleteEntry;
    g.dirty = true;
}
void requestDeleteEntry(const std::string& path) {
    if (std::find(g.sideRoots.begin(), g.sideRoots.end(), path) != g.sideRoots.end()) {
        removeSideRoot(path);
        return;
    }
    requestDeleteEntries({path});
}
void openContextMenu(double x, double y, const SideEntry& e) {
    g.ctxMenu = {};
    g.ctxMenu.open = true;
    g.ctxMenu.x = x;
    g.ctxMenu.y = y;
    g.ctxMenu.path = e.path;
    g.ctxMenu.parentDir = e.dir ? e.path : fs::path(e.path).parent_path().string();
    g.ctxMenu.isDir = e.dir;
    g.ctxMenu.isRoot = e.isRoot;
    if (e.isRoot) {
        g.ctxMenu.items = {
            {"New file", "document-add", CtxNewFile, false},
            {"New folder", "add-folder", CtxNewDir, false},
            {"Remove from sidebar", "close-circle", CtxRemoveRoot, true},
        };
    } else if (e.dir) {
        g.ctxMenu.items = {
            {"New file", "document-add", CtxNewFile, false},
            {"New folder", "add-folder", CtxNewDir, false},
            {"Rename", "pen-2", CtxRename, false},
            {"Duplicate", "copy", CtxDuplicate, false},
            {"Move to Trash", "trash-bin-minimalistic", CtxDelete, true},
        };
    } else {
        const bool multi = g.sideSelected.size() > 1 && g.sideSelected.count(e.path) > 0;
        g.ctxMenu.items = {{"Open", "file-text", CtxOpen, false}};
        if (!multi) g.ctxMenu.items.push_back({"Rename", "pen-2", CtxRename, false});
        g.ctxMenu.items.push_back({"Duplicate", "copy", CtxDuplicate, false});
        g.ctxMenu.items.push_back({"Move to Trash", "trash-bin-minimalistic", CtxDelete, true});
    }
    g.dirty = true;
}

// ---- Sidebar multi-selection -----------------------------------------------------------------------------------------------------------
std::vector<std::string> sideSelectedPaths() {
    std::vector<std::string> out;
    for (const auto& e : g.sideEntries) if (!e.dir && g.sideSelected.count(e.path)) out.push_back(e.path);
    return out;
}
void openSideSelection() {
    const std::vector<std::string> paths = sideSelectedPaths();
    g.sideFocus = false;
    for (const auto& p : paths) openPath(p);
    g.dirty = true;
}
void sideSelectOnly(const std::string& path) {
    g.sideSelected.clear();
    if (!path.empty()) g.sideSelected.insert(path);
    g.sideAnchor = path;
}
void sideSelectToggle(const std::string& path) {
    if (!g.sideSelected.erase(path)) g.sideSelected.insert(path);
    g.sideAnchor = path;
}
void sideSelectRange(const std::string& path) {
    int a = -1, b = -1;
    for (int i = 0; i < static_cast<int>(g.sideEntries.size()); i++) {
        const std::string& p = g.sideEntries[static_cast<size_t>(i)].path;
        if (p == g.sideAnchor) a = i;
        if (p == path) b = i;
    }
    if (b < 0) return;
    if (a < 0) { sideSelectOnly(path); return; }
    if (a > b) std::swap(a, b);
    g.sideSelected.clear();
    for (int i = a; i <= b; i++) {
        const auto& e = g.sideEntries[static_cast<size_t>(i)];
        if (!e.dir && !e.isRoot) g.sideSelected.insert(e.path);
    }
}
// Files a context action applies to: the whole selection when the clicked file is part of it.
std::vector<std::string> ctxSelectedPaths(const std::string& path, bool isDir) {
    if (!isDir && g.sideSelected.count(path)) {
        std::vector<std::string> all = sideSelectedPaths();
        if (!all.empty()) return all;
    }
    return {path};
}

// ---- Editable Rendered Tables ----------------------------------------------------------------------------------------------------------
void commitTableCell(bool closeAfter = false) {
    if (!g.tableEdit.active) return;
    t3::Doc& d = doc();
    if (g.tableEdit.docPtr != reinterpret_cast<size_t>(&d) || d.readOnly) {
        if (closeAfter) { g.tableEdit.active = false; if (g.focus == 6) g.focus = 0; g.vim.cancelPending(); }
        return;
    }
    t3::MdTable tbl;
    if (t3::mdParseTableAt(d.lines, g.tableEdit.startLine, tbl)) {
        const size_t r = static_cast<size_t>(std::max(0, g.tableEdit.row));
        const size_t c = static_cast<size_t>(std::max(0, g.tableEdit.col));
        if (c < tbl.header.size()) {
            const std::string val = t3::mdTrim(g.tableEdit.cell.s);
            if (r == 0) tbl.header[c] = val;
            else if (r - 1 < tbl.rows.size()) tbl.rows[r - 1][c] = val;
            const std::string serialized = t3::mdFormatTable(tbl);
            const t3::Pos a{tbl.startLine, 0};
            const t3::Pos b{tbl.endLine, static_cast<int>(d.lines[static_cast<size_t>(tbl.endLine)].size())};
            const std::string current = d.textRange(a, b);
            if (serialized != current) {
                d.replaceRange(a, b, serialized, true, 0);
                g.mdLayRev = ~0ull;
            }
        }
    }
    if (closeAfter) { g.tableEdit.active = false; if (g.focus == 6) g.focus = 0; g.vim.cancelPending(); }
    g.dirty = true;
}
void startTableEdit(int tblIdx, int row, int col, int desiredCol = -1) {
    t3::Doc& d = doc();
    if (d.readOnly || tblIdx < 0 || tblIdx >= static_cast<int>(g.mdTables.size())) return;
    if (g.tableEdit.active) commitTableCell(false);
    t3::MdTable tbl;
    const int st = g.mdTables[static_cast<size_t>(tblIdx)].startLine;
    if (!t3::mdParseTableAt(d.lines, st, tbl)) return;
    const int maxRow = static_cast<int>(tbl.rows.size());
    const int maxCol = static_cast<int>(tbl.header.size()) - 1;
    if (maxCol < 0) return;
    row = std::clamp(row, 0, maxRow);
    col = std::clamp(col, 0, maxCol);
    const std::string val = row == 0 ? tbl.header[static_cast<size_t>(col)] : tbl.rows[static_cast<size_t>(row - 1)][static_cast<size_t>(col)];
    const size_t cur = desiredCol >= 0 ? std::min<size_t>(static_cast<size_t>(desiredCol), val.size()) : val.size();
    g.tableEdit = {true, reinterpret_cast<size_t>(&d), tblIdx, tbl.startLine, tbl.endLine, row, col, {val, cur}, cur, {}};
    g.focus = 6;
    if (g.vim.enabled) { g.vim.cancelPending(); g.vim.lastInsertCh = 0; }
    g.caretReset = Clock::now();
    g.mdLayRev = ~0ull;
    g.dirty = true;
}
void applyTableTransform(int startLine, int newRow, int newCol, const std::function<bool(t3::MdTable&)>& fn) {
    t3::Doc& d = doc();
    if (d.readOnly) return;
    if (g.tableEdit.active) commitTableCell(false);
    t3::MdTable tbl;
    if (!t3::mdParseTableAt(d.lines, startLine, tbl)) return;
    const int oldEnd = tbl.endLine;
    if (!fn(tbl)) return;
    const t3::Pos a{tbl.startLine, 0};
    const t3::Pos b{oldEnd, static_cast<int>(d.lines[static_cast<size_t>(oldEnd)].size())};
    d.replaceRange(a, b, t3::mdFormatTable(tbl), true, 0);
    g.mdLayRev = ~0ull;
    if (g.tableEdit.active) {
        g.tableEdit.endLine = tbl.startLine + 1 + static_cast<int>(tbl.rows.size());
        g.tableEdit.row = std::clamp(newRow, 0, static_cast<int>(tbl.rows.size()));
        g.tableEdit.col = std::clamp(newCol, 0, std::max(0, static_cast<int>(tbl.header.size()) - 1));
        const std::string val = g.tableEdit.row == 0 ? tbl.header[static_cast<size_t>(g.tableEdit.col)]
                                                     : tbl.rows[static_cast<size_t>(g.tableEdit.row - 1)][static_cast<size_t>(g.tableEdit.col)];
        g.tableEdit.cell = {val, val.size()};
        g.tableEdit.cellAnc = val.size();
    }
    g.dirty = true;
}
void tableAddRow(int startLine) {
    applyTableTransform(startLine, g.tableEdit.row, g.tableEdit.col, [](t3::MdTable& t) {
        t3::mdTableInsertRow(t, static_cast<int>(t.rows.size()));
        return true;
    });
}
void openTableContextMenu(double x, double y, const TblCellHit& ch) {
    if (ch.tblIdx < 0 || ch.tblIdx >= static_cast<int>(g.mdTables.size())) return;
    g.ctxMenu = {};
    g.ctxMenu.open = true;
    g.ctxMenu.isTable = true;
    g.ctxMenu.x = x;
    g.ctxMenu.y = y;
    g.ctxMenu.tblStartLine = g.mdTables[static_cast<size_t>(ch.tblIdx)].startLine;
    g.ctxMenu.tblRow = ch.row;
    g.ctxMenu.tblCol = ch.col;
    g.ctxMenu.items = {
        {"Insert row above", "add-circle", CtxTblRowAbove, false},
        {"Insert row below", "add-circle", CtxTblRowBelow, false},
        {"Insert column before", "add-circle", CtxTblColBefore, false},
        {"Insert column after", "add-circle", CtxTblColAfter, false},
        {"Delete row", "trash-bin-minimalistic", CtxTblDelRow, true},
        {"Delete column", "trash-bin-minimalistic", CtxTblDelCol, true},
    };
    g.dirty = true;
}
void tableStepCell(int delta) {
    t3::Doc& d = doc();
    const int startLine = g.tableEdit.startLine;
    int row = g.tableEdit.row, col = g.tableEdit.col;
    commitTableCell(false);
    t3::MdTable tbl;
    if (!t3::mdParseTableAt(d.lines, startLine, tbl)) return;
    const int cols = static_cast<int>(tbl.header.size());
    const int rows = static_cast<int>(tbl.rows.size()) + 1;
    if (cols <= 0) return;
    int idx = row * cols + col + delta;
    if (idx >= rows * cols) { tableAddRow(startLine); row = rows; col = 0; }
    else if (idx < 0) { row = 0; col = 0; }
    else { row = idx / cols; col = idx % cols; }
    if (t3::mdParseTableAt(d.lines, startLine, tbl)) {
        const std::string val = row == 0 ? tbl.header[static_cast<size_t>(col)] : tbl.rows[static_cast<size_t>(row - 1)][static_cast<size_t>(col)];
        g.tableEdit.row = row; g.tableEdit.col = col;
        g.tableEdit.startLine = tbl.startLine; g.tableEdit.endLine = tbl.endLine;
        g.tableEdit.cell = {val, val.size()}; g.tableEdit.cellAnc = val.size();
        g.caretReset = Clock::now(); g.mdLayRev = ~0ull; g.dirty = true;
    }
}
void toggleVimMode() {
    g.vim.enabled = !g.vim.enabled;
    g.vim.reset();
    saveSettings();
    g.dirty = true;
}

// ---- Markdown mode, text wrap & presentation -------------------------------------------------------------------------------------------
void setMdRaw(bool raw) {
    t3::Doc& d = doc();
    if (!isMdDoc(d) || g.mdRaw == raw) return;
    if (g.tableEdit.active) commitTableCell(true);
    const int topLine = lineAtDocY(d, d.scrollY);
    g.mdRaw = raw;
    g.mdLayRev = ~0ull;
    if (!g.mdRaw || g.wordWrap) ensureLineLayout(d);
    d.scrollY = d.scrollTarget = lineTop(d, topLine);
    g.dirty = true;
}
void toggleMdRaw() { setMdRaw(!g.mdRaw); }
void closeHelp();
void createSlidesDoc() {
    const std::string dir = defaultSideDir();
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string target;
    for (int i = 1; i < 10000; i++) {
        const std::string name = i == 1 ? "Slides.md" : ("Slides " + std::to_string(i) + ".md");
        const fs::path cand = fs::path(dir) / name;
        const int fd = open(cand.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0644);
        if (fd >= 0) {
            const char* tpl = t3::mdSlidesTemplate();
            const size_t len = std::strlen(tpl);
            for (size_t done = 0; done < len;) {
                const ssize_t n = write(fd, tpl + done, len - done);
                if (n <= 0) { if (errno == EINTR) continue; break; }
                done += static_cast<size_t>(n);
            }
            close(fd);
            target = cand.string();
            break;
        }
        if (errno != EEXIST) { say("Could not create slides: " + std::string(std::strerror(errno))); return; }
    }
    if (target.empty()) { say("Could not allocate slides filename"); return; }
    closeHelp();
    readSideDir();
    openPath(target);
}
void setFontPx(int nextPx) {
    nextPx = std::clamp(nextPx, 9, 40);
    t3::Doc& d = doc();
    if (liveMd(d) || g.wordWrap) ensureLineLayout(d);
    const int topLine = lineAtDocY(d, d.scrollY);
    const double topH = std::max(1.0, lineHeightAt(d, topLine));
    const double frac = std::clamp((d.scrollY - lineTop(d, topLine)) / topH, 0.0, 1.0);
    if (nextPx != g.fontPx) {
        g.fontPx = nextPx;
        measureFont();
        g.mdLayRev = ~0ull;
        if (liveMd(d) || g.wordWrap) ensureLineLayout(d);
        saveSettings();
    }
    g.band.over = 0;
    d.scrollY = d.scrollTarget = lineTop(d, topLine) + frac * lineHeightAt(d, topLine);
    g.dirty = true;
}
void toggleSidebar() {
    t3::Doc& d = doc();
    const int topLine = lineAtDocY(d, d.scrollY);
    g.sidebar = !g.sidebar;
    g.mdLayRev = ~0ull;
    saveSettings();
    d.scrollY = d.scrollTarget = lineTop(d, topLine);
    g.dirty = true;
}
void toggleWordWrap() {
    t3::Doc& d = doc();
    const int topLine = lineAtDocY(d, d.scrollY);
    g.wordWrap = !g.wordWrap;
    g.mdLayRev = ~0ull;
    if (g.wordWrap || liveMd(d)) ensureLineLayout(d);
    d.scrollY = d.scrollTarget = lineTop(d, topLine);
    d.scrollX = 0;
    saveSettings();
    g.dirty = true;
}
void startPresentation() {
    t3::Doc& d = doc();
    if (!isMdDoc(d)) return;
    if (g.tableEdit.active) commitTableCell(true);
    const auto& pm = docPresMeta(d);
    if (!pm.valid) { say("No valid presentation frontmatter"); return; }
    g.presActiveMeta = pm;
    g.presSlides = t3::splitSlides(d.lines, pm);
    g.presIdx = g.presPrevIdx = 0;
    g.presTrans = 1.0;
    g.presenting = true;
    if (g.toplevel) xdg_toplevel_set_fullscreen(g.toplevel, nullptr);
    g.dirty = true;
}
void exitPresentation() {
    if (!g.presenting) return;
    g.presenting = false;
    if (g.toplevel) xdg_toplevel_unset_fullscreen(g.toplevel);
    g.dirty = true;
}
void stepSlide(int nextIdx) {
    if (g.presSlides.empty()) return;
    nextIdx = std::clamp(nextIdx, 0, static_cast<int>(g.presSlides.size()) - 1);
    if (nextIdx == g.presIdx) return;
    g.presPrevIdx = g.presIdx;
    g.presIdx = nextIdx;
    if (g.presActiveMeta.transition == "fade" || g.presActiveMeta.transition == "slide") {
        g.presTrans = 0.0;
        g.presTransStart = Clock::now();
    } else g.presTrans = 1.0;
    g.dirty = true;
}

// ---- the documents ---------------------------------------------------------------------------------------------------------------------
void ensureCursorVisible() {
    t3::Doc& d = doc();
    if (liveMd(d) || g.wordWrap) ensureLineLayout(d);
    const double top = lineTop(d, d.cur.line), lh = std::max(g.lineH, lineHeightAt(d, d.cur.line));
    const double viewH = g.textRect.h > 0 ? g.textRect.h : 400;
    if (top < d.scrollY) d.scrollY = top;
    else if (top + lh > d.scrollY + viewH) d.scrollY = top + lh - viewH;
    d.scrollTarget = d.scrollY;
    if (!g.wordWrap) {
        const double cx = colX(d, d.cur.line, d.cur.col), viewW = g.textRect.w > 0 ? g.textRect.w : 600;
        if (cx < d.scrollX) d.scrollX = std::max(0.0, cx - 60);
        else if (cx > d.scrollX + viewW - 24) d.scrollX = cx - viewW + 80;
    } else {
        d.scrollX = 0;
    }
    g.caretReset = Clock::now();
    g.caretOn = true;
    g.dirty = true;
}
void switchTo(int i) {
    if (i < 0 || i >= static_cast<int>(g.docs.size())) return;
    if (g.tableEdit.active) commitTableCell(true);
    if (i != g.active) g.prevActive = g.active;
    g.active = i;
    g.band.reset();
    g.mdLayRev = ~0ull;
    g.presRev = ~0ull;
    followActiveFile();
    if (!g_restoringSession) saveSession();
    g.dirty = true;
}
void addEmptyDoc() {
    g.docs.push_back(std::make_shared<t3::Doc>());
    switchTo(static_cast<int>(g.docs.size()) - 1);
}
void forgetDoc(size_t docId) {
    if (g.tableEdit.active && g.tableEdit.docPtr == docId) {
        g.tableEdit.active = false;
        if (g.focus == 6) g.focus = 0;
    }
    if (g.mdStructDoc == docId) {
        g.mdStructDoc = 0; g.mdStructRev = ~0ull;
        g.mdFenceStart.clear(); g.mdFenceEnd.clear(); g.mdTableOfLine.clear(); g.mdTables.clear();
    }
    if (g.mdLayDoc == docId) {
        g.mdLayDoc = 0; g.mdLayRev = ~0ull;
        g.mdLineY.clear(); g.mdLineH.clear();
    }
    if (g.widthDoc == docId) { g.widthDoc = 0; g.widthRevision = ~0ull; }
    if (g.matchKeyDoc == docId) { g.matchKeyDoc = 0; g.matchKeyRev = ~0ull; g.matchCount = 0; }
    if (g.presDoc == docId) { g.presDoc = 0; g.presRev = ~0ull; g.presMeta = {}; }
    pruneMdImagesForDoc(docId);
}
void dropBlankDoc() {
    if (g.docs.size() == 1 && g.docs[0]->path.empty() && !g.docs[0]->modified && g.docs[0]->lines.size() == 1 && g.docs[0]->lines[0].empty()) {
        forgetDoc(reinterpret_cast<size_t>(g.docs[0].get()));
        g.docs.clear();
    }
}
void openPath(const std::string& given) {
    std::error_code ec;
    std::string path = fs::weakly_canonical(given, ec).string();
    if (ec) path = given;
    if (fs::is_directory(path, ec)) {
        addSideRoot(path);
        g.sidebar = true;
        saveSettings();
        g.dirty = true;
        return;
    }
    for (size_t i = 0; i < g.docs.size(); i++) if (g.docs[i]->path == path) { switchTo(static_cast<int>(i)); return; }
    auto d = std::make_shared<t3::Doc>();
    std::string error;
    if (!fs::exists(path, ec)) { d->path = path; d->detect(); }
    else if (!d->load(path, error)) { say(fs::path(path).filename().string() + ": " + error); return; }
    else if (d->readOnly) say("Opened read-only: the file is not valid UTF-8");
    dropBlankDoc();
    g.docs.push_back(std::move(d));
    switchTo(static_cast<int>(g.docs.size()) - 1);
    followActiveFile();
}
void closeDoc(int i) {
    if (i < 0 || i >= static_cast<int>(g.docs.size())) return;
    const size_t closedDoc = reinterpret_cast<size_t>(g.docs[static_cast<size_t>(i)].get());
    if (g.presenting && i == g.active) { exitPresentation(); g.presSlides.clear(); }
    if (g.dialogDoc.lock() == g.docs[static_cast<size_t>(i)]) { g.dialog = Dlg::None; g.dialogDoc.reset(); }
    {
        t3::Doc& d = *g.docs[static_cast<size_t>(i)];
        {
            ClosedTab ct;
            ct.path = d.path;
            ct.line = d.cur.line;
            ct.col = d.cur.col;
            ct.scrollY = d.scrollY;
            if (d.path.empty() || d.modified) ct.doc = g.docs[static_cast<size_t>(i)]; // keep content for in-session reopen
            g.closedTabs.push_back(std::move(ct));
            if (g.closedTabs.size() > 24) g.closedTabs.erase(g.closedTabs.begin());
        }
    }
    forgetDoc(closedDoc);
    g.docs.erase(g.docs.begin() + i);
    if (g.prevActive == i) g.prevActive = -1;
    else if (g.prevActive > i) g.prevActive--;
    if (g.prevActive >= static_cast<int>(g.docs.size())) g.prevActive = -1;
    if (g.docs.empty()) addEmptyDoc();
    g.active = std::clamp(g.active > i ? g.active - 1 : g.active, 0, static_cast<int>(g.docs.size()) - 1);
    g.mdLayRev = ~0ull;
    g.presRev = ~0ull;
    saveSession();
    g.dirty = true;
}
void reopenClosedTab() {
    while (!g.closedTabs.empty()) {
        ClosedTab ct = std::move(g.closedTabs.back());
        g.closedTabs.pop_back();
        if (ct.doc) {
            dropBlankDoc();
            g.docs.push_back(ct.doc);
            switchTo(static_cast<int>(g.docs.size()) - 1);
            t3::Doc& d = doc();
            d.cur = d.anchor = d.clampPos({ct.line, ct.col});
            d.scrollY = d.scrollTarget = ct.scrollY;
            g.dirty = true;
            return;
        }
        std::error_code ec;
        if (ct.path.empty() || !fs::is_regular_file(ct.path, ec)) continue;
        bool wasOpen = false;
        for (const auto& d : g.docs) if (d->path == ct.path) { wasOpen = true; break; }
        openPath(ct.path);
        if (!wasOpen && doc().path == ct.path) {
            t3::Doc& d = doc();
            d.cur = d.anchor = d.clampPos({ct.line, ct.col});
            d.scrollY = d.scrollTarget = ct.scrollY;
        }
        g.dirty = true;
        return;
    }
    say("No closed tab to reopen");
}

void closeWindowChecked();

void startFileDialog(const fs::path& start, const std::shared_ptr<t3::Doc>& target = {}, After after = After::Nothing, bool pickingDir = false, const std::string& movingSrc = "") {
    if (g.fileDialog) { say("Close the open file dialog first"); return; }
    auto dialog = std::make_shared<FileDialog>();
    dialog->saving = static_cast<bool>(target);
    dialog->pickingDir = pickingDir;
    dialog->movingSrc = movingSrc;
    dialog->document = target;
    dialog->after = after;
    g.fileDialog = dialog;

    const bool saving = dialog->saving;
    const char* title = !movingSrc.empty() ? "Move to folder" : (pickingDir ? "Add folder" : (saving ? "Save As" : "Open files"));
    std::vector<std::string> native;
    if (const std::string files = filesProgram(); !files.empty()) {
        native = {files, "--pick", "--title", title};
        if (pickingDir) native.push_back("--dir");
        else if (saving) { native.push_back("--save"); native.push_back(start.filename().string()); }
        else native.push_back("--multiple");
        native.push_back("--");
        native.push_back((saving ? start.parent_path() : start).string());
    }
    std::vector<std::string> fallback = {"zenity", "--file-selection", std::string("--title=") + title};
    if (pickingDir) fallback.insert(fallback.end(), {"--directory", "--filename=" + (start / "").string()});
    else if (saving) fallback.insert(fallback.end(), {"--save", "--confirm-overwrite", "--filename=" + start.string()});
    else fallback.insert(fallback.end(), {"--multiple", "--separator=\n", "--filename=" + (start / "").string()});

    const int wakeFd = fcntl(g_wakeFd, F_DUPFD_CLOEXEC, 0);
    std::thread([dialog, native = std::move(native), fallback = std::move(fallback), wakeFd] {
        bool ok = false;
        int status = 127;
        std::string paths;
        if (!native.empty()) paths = runCapture(native, 0, ok, &status);
        if (status != 0 && status != 1) paths = runCapture(fallback, 0, ok, &status);
        if (!paths.empty() && paths.back() == '\n') paths.pop_back();
        {
            std::lock_guard<std::mutex> lock(dialog->mutex);
            dialog->paths = std::move(paths);
            dialog->status = status;
        }
        if (wakeFd >= 0) { const char c = 1; if (write(wakeFd, &c, 1) < 0) {} close(wakeFd); }
    }).detach();
}

void chooseFiles() { startFileDialog(defaultSideDir()); }
void pickSideDir() { startFileDialog(defaultSideDir(), {}, After::Nothing, true); }

void saveDocAs(int i, After after = After::Nothing) {
    if (i < 0 || i >= static_cast<int>(g.docs.size())) return;
    const auto& target = g.docs[static_cast<size_t>(i)];
    if (target->readOnly) { say("This file is read-only"); return; }
    const fs::path start = target->path.empty() ? fs::path(defaultSideDir()) / target->title() : fs::path(target->path);
    startFileDialog(start, target, after);
}
bool saveDoc(int i, After after = After::Nothing) {
    if (i < 0 || i >= static_cast<int>(g.docs.size())) return false;
    if (g.tableEdit.active && i == g.active) commitTableCell(false);
    t3::Doc& d = *g.docs[static_cast<size_t>(i)];
    if (d.path.empty()) { saveDocAs(i, after); return false; }
    std::string error;
    if (!d.save("", error)) { say(d.title() + ": " + error); return false; }
    saveSession();
    g.dirty = true;
    return true;
}
void finishFileDialog() {
    if (!g.fileDialog) return;
    const auto dialog = g.fileDialog;
    std::string paths;
    int status;
    {
        std::lock_guard<std::mutex> lock(dialog->mutex);
        status = dialog->status;
        if (status < 0) return;
        paths = std::move(dialog->paths);
    }
    g.fileDialog.reset();
    const auto target = dialog->document.lock();
    if (status == 1 || (dialog->saving && !target)) return;
    if (status != 0 || paths.empty()) { say("Could not open the file dialog"); return; }
    if (dialog->pickingDir) {
        const size_t nl = paths.find('\n');
        const std::string chosen = nl == std::string::npos ? paths : paths.substr(0, nl);
        if (!dialog->movingSrc.empty()) moveEntry(dialog->movingSrc, chosen);
        else addSideRoot(chosen);
        return;
    }
    if (!dialog->saving) {
        std::stringstream files(paths);
        for (std::string path; std::getline(files, path);) if (!path.empty()) openPath(path);
        return;
    }
    const auto tab = std::find(g.docs.begin(), g.docs.end(), target);
    if (tab == g.docs.end()) return;
    std::string error;
    if (!target->save(paths, error)) { say(fs::path(paths).filename().string() + ": " + error); return; }
    const int index = static_cast<int>(tab - g.docs.begin());
    readSideDir();
    saveSession();
    g.dirty = true;
    if (dialog->after == After::CloseDoc) closeDoc(index);
    else if (dialog->after == After::Quit) closeWindowChecked();
}

void requestCloseDoc(int i) {
    if (i < 0 || i >= static_cast<int>(g.docs.size())) return;
    if (g.tableEdit.active && i == g.active) commitTableCell(true);
    closeDoc(i);
    saveSession();
}
void closeWindowChecked() {
    if (g.tableEdit.active) commitTableCell(true);
    saveSession(); // preserve unsaved changes for restart; no confirmation
    g.running = false;
}
void dialogAnswer(int id) {
    const Dlg kind = g.dialog;
    if (kind == Dlg::DeleteEntry) {
        const std::vector<std::string> targets = g.deleteTargets;
        g.dialog = Dlg::None;
        g.deleteTargets.clear();
        g.dirty = true;
        if (id != DlgDiscard || targets.empty()) return;
        for (const auto& p : targets) {
            for (const auto& d : g.docs) {
                if (d->modified && (d->path == p || t3::mdIsSameOrSubdir(p, d->path))) {
                    say("Save or close unsaved tabs before moving to Trash");
                    return;
                }
            }
        }
        for (const auto& p : targets) {
            std::string err;
            if (!reitrash::moveToTrash(p, err)) { say("Move to Trash failed: " + err); continue; }
            for (int i = static_cast<int>(g.docs.size()) - 1; i >= 0; i--) {
                const std::string& dp = g.docs[static_cast<size_t>(i)]->path;
                if (!dp.empty() && (dp == p || t3::mdIsSameOrSubdir(p, dp))) closeDoc(i);
            }
            g.sideExpanded.erase(p);
        }
        g.sideSelected.clear();
        readSideDir();
        return;
    }
    const auto target = g.dialogDoc.lock();
    const auto tab = std::find(g.docs.begin(), g.docs.end(), target);
    const After after = kind == Dlg::CloseTab ? After::CloseDoc : After::Quit;
    if (id == DlgSave && tab != g.docs.end() && g.fileDialog) {
        if (g.fileDialog->document.lock() == target) {
            g.fileDialog->after = after; g.dialog = Dlg::None; g.dialogDoc.reset(); g.dirty = true; return;
        }
        if (target->path.empty()) { say("Close the open file dialog first"); return; }
    }
    g.dialog = Dlg::None;
    g.dialogDoc.reset();
    g.dirty = true;
    if (id == DlgCancel || tab == g.docs.end()) return;
    const int i = static_cast<int>(tab - g.docs.begin());
    if (id == DlgDiscard) {
        if (g.fileDialog && g.fileDialog->document.lock() == target) g.fileDialog->document.reset();
        if (kind == Dlg::CloseTab) closeDoc(i);
        else { g.docs[static_cast<size_t>(i)]->modified = false; closeWindowChecked(); }
        return;
    }
    if (saveDoc(i, after)) {
        if (kind == Dlg::CloseTab) closeDoc(i); else closeWindowChecked();
    }
}

// ---- find and replace ------------------------------------------------------------------------------------------------------------------
void openFind(bool withReplace) {
    if (g.tableEdit.active) commitTableCell(true);
    g.findOpen = true;
    g.replaceOpen = withReplace;
    g.focus = 1;
    const std::string sel = doc().selectedText();
    if (!sel.empty() && sel.find('\n') == std::string::npos && sel.size() < 200) g.find = {sel, sel.size()};
    g.find.cur = g.find.s.size();
    g.caretReset = Clock::now();
    g.dirty = true;
}
void closeFind() { g.findOpen = false; g.replaceOpen = false; g.focus = 0; g.dirty = true; }
void toggleFind(bool withReplace) {
    if (g.findOpen && g.replaceOpen == withReplace) { closeFind(); return; }
    openFind(withReplace);
}
void findNext(bool forward, bool fromStart = false) {
    t3::Doc& d = doc();
    if (g.find.s.empty()) return;
    t3::Pos from = fromStart ? d.selStart() : (forward ? d.selEnd() : d.selStart());
    t3::Pos found;
    if (!d.find(g.find.s, g.matchCase, from, forward, found)) { say("No matches"); return; }
    d.anchor = found;
    d.cur = {found.line, found.col + static_cast<int>(g.find.s.size())};
    d.wantVis = -1;
    ensureCursorVisible();
}
void replaceOne() {
    t3::Doc& d = doc();
    if (d.readOnly || g.find.s.empty()) return;
    const std::string sel = d.selectedText();
    const bool matches = g.matchCase ? sel == g.find.s : t3::lowerStr(sel) == t3::lowerStr(g.find.s);
    if (matches) {
        const t3::Pos a = d.selStart();
        const t3::Pos end = d.replaceRange(a, d.selEnd(), g.replace.s, true, 0);
        d.cur = d.anchor = end;
        d.fixCursorAfter();
    }
    findNext(true);
}
void replaceEverything() {
    t3::Doc& d = doc();
    if (d.readOnly || g.find.s.empty()) return;
    const int n = d.replaceAll(g.find.s, g.replace.s, g.matchCase);
    say(std::string("Replaced: ") + std::to_string(n));
    ensureCursorVisible();
}

// ---- editing keys ----------------------------------------------------------------------------------------------------------------------
size_t fieldPrev(const std::string& s, size_t i) { return static_cast<size_t>(t3::prevCol(s, static_cast<int>(i))); }
size_t fieldNext(const std::string& s, size_t i) { return static_cast<size_t>(t3::nextCol(s, static_cast<int>(i))); }

bool modActive(const char* name) { return g.xkbState && xkb_state_mod_name_is_active(g.xkbState, name, XKB_STATE_MODS_EFFECTIVE) > 0; }

std::string keyText(uint32_t key, xkb_keysym_t sym, bool& consumed) {
    consumed = false;
    if (g.composeState && !modActive(XKB_MOD_NAME_CTRL) && !modActive(XKB_MOD_NAME_ALT)) {
        xkb_compose_state_feed(g.composeState, sym);
        switch (xkb_compose_state_get_status(g.composeState)) {
            case XKB_COMPOSE_COMPOSING: consumed = true; return "";
            case XKB_COMPOSE_CANCELLED: xkb_compose_state_reset(g.composeState); consumed = true; return "";
            case XKB_COMPOSE_COMPOSED: {
                char buf[64];
                const int n = xkb_compose_state_get_utf8(g.composeState, buf, sizeof buf);
                xkb_compose_state_reset(g.composeState);
                return n > 0 ? std::string(buf, static_cast<size_t>(n)) : "";
            }
            default: break;
        }
    }
    char buf[16];
    const int n = xkb_state_key_get_utf8(g.xkbState, key + 8, buf, sizeof buf);
    if (n <= 0 || static_cast<unsigned char>(buf[0]) < 0x20 || buf[0] == 0x7f) return "";
    return std::string(buf, static_cast<size_t>(n));
}

Field* focusedField() {
    switch (g.focus) {
        case 1: return &g.find;
        case 2: return &g.replace;
        case 3: return g.sideInput == SideInput::Search ? &g.sideSearch : &g.sideField;
        case 5: return &g.helpSearch;
        case 6: return &g.tableEdit.cell;
        default: return nullptr;
    }
}
void openHelp() {
    if (g.tableEdit.active) commitTableCell(true);
    g.helpOpen = true;
    g.helpSearch = {};
    g.focus = 5;
    g.caretReset = Clock::now();
    g.dirty = true;
}
void closeHelp() {
    g.helpOpen = false;
    g.helpSearch = {};
    if (g.focus == 5) g.focus = 0;
    g.dirty = true;
}

bool fieldKey(uint32_t key, xkb_keysym_t sym, bool ctrl, bool shift) {
    Field* fp = focusedField();
    if (!fp) return false;
    Field& f = *fp;
    f.cur = std::min(f.cur, f.s.size());
    g.caretReset = Clock::now();
    g.dirty = true;
    const int which = g.focus;
    const bool isFind = which == 1, isSide = which == 3, isSideSearch = isSide && g.sideInput == SideInput::Search;
    const bool isHelp = which == 5, isTable = which == 6;
    auto tblDelSel = [&] {
        if (!isTable || g.tableEdit.cellAnc == f.cur) return false;
        const size_t a = std::min(g.tableEdit.cellAnc, f.cur), b = std::max(g.tableEdit.cellAnc, f.cur);
        f.s.erase(a, b - a);
        f.cur = g.tableEdit.cellAnc = a;
        return true;
    };
    auto tblSyncAnc = [&](bool extend) {
        if (isTable && !extend) g.tableEdit.cellAnc = f.cur;
    };
    auto tableRowStep = [&](int dir) {  // Up/Down (and Normal-mode j/k): move the editor to the row above/below
        const int c = g.tableEdit.col, keep = static_cast<int>(f.cur), wanted = g.tableEdit.row + dir;
        commitTableCell(false);
        t3::MdTable tbl;
        if (t3::mdParseTableAt(doc().lines, g.tableEdit.startLine, tbl))
            startTableEdit(g.tableEdit.tblIdx, std::clamp(wanted, 0, static_cast<int>(tbl.rows.size())), c, keep);
    };
    if (isTable && g.vim.enabled) {
        const bool nav = sym == XKB_KEY_Tab || sym == XKB_KEY_ISO_Left_Tab || sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter ||
                         sym == XKB_KEY_Up || sym == XKB_KEY_Down;
        if (!nav) {
            if (g.vim.mode == t3::VimMode::Insert) {
                if (sym == XKB_KEY_Escape) {  // Insert -> Normal, the cell stays open
                    g.vim.mode = t3::VimMode::Normal;
                    g.vim.lastInsertCh = 0;
                    if (f.cur > 0) f.cur = fieldPrev(f.s, f.cur);
                    g.tableEdit.cellAnc = f.cur;
                    return false;
                }
            } else if (sym == XKB_KEY_Escape && g.vim.mode == t3::VimMode::Normal) {
                commitTableCell(true);  // Normal mode: Escape leaves the cell
                return false;
            } else if (g.vim.mode == t3::VimMode::Normal && (sym == XKB_KEY_j || sym == XKB_KEY_k)) {
                tableRowStep(sym == XKB_KEY_j ? 1 : -1);
                return false;
            } else {
                // Run the vim engine over a one-line scratch Doc and fold the result back into the cell.
                t3::Doc vd;
                vd.lines = {f.s};
                vd.cur = {0, static_cast<int>(f.cur)};
                vd.anchor = {0, static_cast<int>(g.tableEdit.cellAnc)};
                if (g.vim.handleKey(vd, sym, ctrl, shift, copyToClipboard, nullptr, nullptr, nullptr, nullptr,
                            [](const t3::Doc& doc, t3::Pos a, t3::Pos b, bool linewise){ return visibleRangeText(doc,a,b,linewise); },
                            [](const t3::Doc& doc, t3::Pos a, t3::Pos b, bool linewise){ return mdAdjustDeleteRange(doc,a,b,linewise); })) {
                    t3::VimState::foldToLine(vd, f.s, f.cur, g.tableEdit.cellAnc);
                    return true;
                }
            }
        }
    }
    if (isTable && ctrl) {
        if (sym == XKB_KEY_a || sym == XKB_KEY_A) { g.tableEdit.cellAnc = 0; f.cur = f.s.size(); return false; }
        if (sym == XKB_KEY_c || sym == XKB_KEY_C) {
            const size_t a = std::min(g.tableEdit.cellAnc, f.cur), b = std::max(g.tableEdit.cellAnc, f.cur);
            if (b > a) copyToClipboard(f.s.substr(a, b - a));
            return false;
        }
        if (sym == XKB_KEY_x || sym == XKB_KEY_X) {
            const size_t a = std::min(g.tableEdit.cellAnc, f.cur), b = std::max(g.tableEdit.cellAnc, f.cur);
            if (b > a) { copyToClipboard(f.s.substr(a, b - a)); tblDelSel(); }
            return false;
        }
        if (sym == XKB_KEY_z || sym == XKB_KEY_Z) {
            commitTableCell(false);
            if (shift) doc().redo(); else doc().undo();
            g.mdLayRev = ~0ull;
            t3::MdTable tbl;
            if (t3::mdParseTableAt(doc().lines, g.tableEdit.startLine, tbl)) startTableEdit(g.tableEdit.tblIdx, g.tableEdit.row, g.tableEdit.col);
            else { g.tableEdit.active = false; g.focus = 0; }
            return false;
        }
        if (sym == XKB_KEY_y || sym == XKB_KEY_Y) {
            commitTableCell(false);
            doc().redo();
            g.mdLayRev = ~0ull;
            t3::MdTable tbl;
            if (t3::mdParseTableAt(doc().lines, g.tableEdit.startLine, tbl)) startTableEdit(g.tableEdit.tblIdx, g.tableEdit.row, g.tableEdit.col);
            else { g.tableEdit.active = false; g.focus = 0; }
            return false;
        }
    }
    switch (sym) {
        case XKB_KEY_Escape:
            if (isTable) commitTableCell(true);
            else if (isHelp) { if (!f.s.empty()) f = {}; else closeHelp(); }
            else if (isSide) closeSideInput();
            else closeFind();
            return false;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter:
            if (isTable) {
                const int sl = g.tableEdit.startLine, c = g.tableEdit.col, nextRow = g.tableEdit.row + 1;
                const int keepCol = static_cast<int>(f.cur);
                commitTableCell(false);
                t3::MdTable tbl;
                if (t3::mdParseTableAt(doc().lines, sl, tbl)) {
                    if (nextRow > static_cast<int>(tbl.rows.size())) tableAddRow(sl);
                    startTableEdit(g.tableEdit.tblIdx, nextRow, c, keepCol);
                }
            } else if (isFind) findNext(!shift);
            else if (which == 2) replaceOne();
            else if (isSide && !isSideSearch) commitSideInput();
            return false;
        case XKB_KEY_Up:
            if (isTable) { tableRowStep(-1); return false; }
            return false;
        case XKB_KEY_Down:
            if (isTable) { tableRowStep(1); return false; }
            return false;
        case XKB_KEY_Tab: case XKB_KEY_ISO_Left_Tab:
            if (isTable) tableStepCell((sym == XKB_KEY_ISO_Left_Tab || shift) ? -1 : 1);
            else if ((isFind || which == 2) && g.replaceOpen) g.focus = isFind ? 2 : 1;
            return false;
        case XKB_KEY_Left: f.cur = fieldPrev(f.s, f.cur); tblSyncAnc(shift); return true;
        case XKB_KEY_Right: f.cur = fieldNext(f.s, f.cur); tblSyncAnc(shift); return true;
        case XKB_KEY_Home: f.cur = 0; tblSyncAnc(shift); return false;
        case XKB_KEY_End: f.cur = f.s.size(); tblSyncAnc(shift); return false;
        case XKB_KEY_BackSpace:
            if (!tblDelSel() && f.cur > 0) {
                const size_t p = fieldPrev(f.s, f.cur);
                f.s.erase(p, f.cur - p);
                f.cur = p;
                tblSyncAnc(false);
                if (isFind) findNext(true, true);
                else if (isSideSearch) { g.sidePos = 0; readSideDir(); }
            }
            return true;
        case XKB_KEY_Delete:
            if (!tblDelSel() && f.cur < f.s.size()) {
                f.s.erase(f.cur, fieldNext(f.s, f.cur) - f.cur);
                tblSyncAnc(false);
                if (isFind) findNext(true, true);
                else if (isSideSearch) { g.sidePos = 0; readSideDir(); }
            }
            return true;
        case XKB_KEY_v: case XKB_KEY_V:
            if (ctrl) {
                tblDelSel();
                std::string p = pasteFromClipboard();
                p.erase(std::remove(p.begin(), p.end(), '\n'), p.end());
                f.s.insert(f.cur, p);
                f.cur += p.size();
                tblSyncAnc(false);
                if (isFind) findNext(true, true);
                else if (isSideSearch) { g.sidePos = 0; readSideDir(); }
                return false;
            }
            break;
        default: break;
    }
    if (ctrl) return false;
    bool consumed;
    const std::string t = keyText(key, sym, consumed);
    if (t.empty() || f.s.size() > 400) return consumed;
    tblDelSel();
    f.s.insert(f.cur, t);
    f.cur += t.size();
    tblSyncAnc(false);
    if (isFind) findNext(true, true);
    else if (isSideSearch) { g.sidePos = 0; readSideDir(); }
    return true;
}

void moveBy(t3::Pos to, bool extend) {
    t3::Doc& d = doc();
    d.setCursor(to, extend);
    ensureCursorVisible();
}

// Markdown-aware Enter (reuses mdedit::mdEnter from src/mdedit.h + smart code-block indent).
bool mdHandleEnter(t3::Doc& d) {
    if (!isMdDoc(d) || d.readOnly || d.hasSelection()) return false;
    const auto& pm = docPresMeta(d);
    if (pm.hasFrontmatter && d.cur.line <= pm.fmEndLine) return false;
    if (g.mdFenceStart.size() == static_cast<size_t>(d.lineCount()) && g.mdFenceStart[static_cast<size_t>(d.cur.line)] >= 0) {
        // Inside fenced code block: preserve leading indentation (plus level after bracket/colon).
        d.newline();
        return true;
    }
    const std::string& line = d.lines[static_cast<size_t>(d.cur.line)];
    const MdEditResult r = mdEnter(line, d.cur.col);
    if (!r.changed) return false;
    const t3::Pos end = d.replaceRange({d.cur.line, r.from}, {d.cur.line, r.to}, r.with, true, 0);
    // Empty-list exit replaces line with ""; otherwise cursor goes to end of inserted marker.
    d.cur = d.anchor = r.with.empty() ? t3::Pos{d.cur.line, 0} : end;
    d.wantVis = -1;
    d.fixCursorAfter();
    return true;
}

// Markdown-aware Backspace: delete empty paired delimiters or empty list/quote prefix in one step.
bool mdHandleBackspace(t3::Doc& d) {
    if (!isMdDoc(d) || d.readOnly || d.hasSelection()) return false;
    const std::string& line = d.lines[static_cast<size_t>(d.cur.line)];
    const int c = d.cur.col;
    // Empty paired delimiters: **|**, *|*, ~~|~~, `|`
    for (const char* m : {"**", "~~", "*", "`"}) {
        const int ml = static_cast<int>(std::strlen(m));
        if (c >= ml && c + ml <= static_cast<int>(line.size()) &&
            line.compare(static_cast<size_t>(c - ml), static_cast<size_t>(ml), m) == 0 &&
            line.compare(static_cast<size_t>(c), static_cast<size_t>(ml), m) == 0) {
            d.replaceRange({d.cur.line, c - ml}, {d.cur.line, c + ml}, "", true, 0);
            d.cur = d.anchor = {d.cur.line, c - ml};
            d.fixCursorAfter();
            return true;
        }
    }
    // Empty list / task / blockquote marker prefix
    const mdedit::Prefix p = mdedit::prefixOf(line);
    if (p.kind != mdedit::Kind::None && c == p.length && p.kind != mdedit::Kind::Heading) {
        d.replaceRange({d.cur.line, p.indent}, {d.cur.line, p.length}, "", true, 0);
        d.cur = d.anchor = {d.cur.line, p.indent};
        d.fixCursorAfter();
        return true;
    }
    return false;
}

bool handleKey(uint32_t key) {
    if (!g.xkbState) return false;
    const xkb_keysym_t sym = xkb_state_key_get_one_sym(g.xkbState, key + 8);
    const bool ctrl = modActive(XKB_MOD_NAME_CTRL), shift = modActive(XKB_MOD_NAME_SHIFT), alt = modActive(XKB_MOD_NAME_ALT);
    if (g.ctxMenu.open) {
        if (sym == XKB_KEY_Escape) { g.ctxMenu.open = false; g.dirty = true; }
        return false;
    }
    if (g.presenting) {
        switch (sym) {
            case XKB_KEY_Escape: case XKB_KEY_q: case XKB_KEY_Q: exitPresentation(); break;
            case XKB_KEY_Right: case XKB_KEY_Down: case XKB_KEY_space: case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_Next: stepSlide(g.presIdx + 1); break;
            case XKB_KEY_Left: case XKB_KEY_Up: case XKB_KEY_BackSpace: case XKB_KEY_Prior: stepSlide(g.presIdx - 1); break;
            case XKB_KEY_Home: stepSlide(0); break;
            case XKB_KEY_End: stepSlide(static_cast<int>(g.presSlides.size()) - 1); break;
            default: break;
        }
        return false;
    }
    if (g.dialog != Dlg::None) {
        if (sym == XKB_KEY_Escape) dialogAnswer(DlgCancel);
        else if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) dialogAnswer(g.dialog == Dlg::DeleteEntry ? DlgDiscard : DlgSave);
        else if ((sym == XKB_KEY_n || sym == XKB_KEY_N) && !ctrl && !alt && g.dialog != Dlg::DeleteEntry) dialogAnswer(DlgDiscard);
        return false;
    }
    if (g.helpOpen) {
        if (sym == XKB_KEY_F1) { closeHelp(); return false; }
        if (sym == XKB_KEY_Escape) {
            if (!g.helpSearch.s.empty()) g.helpSearch = {};
            else closeHelp();
            g.dirty = true;
            return false;
        }
        if (sym == XKB_KEY_Tab || sym == XKB_KEY_ISO_Left_Tab) {
            g.helpTab = (g.helpTab + (shift ? 2 : 1)) % 3;
            g.dirty = true;
            return false;
        }
        return fieldKey(key, sym, ctrl, shift);
    }
    if (sym == XKB_KEY_F1) { openHelp(); return false; }
    t3::Doc& d = doc();
    if (ctrl && alt && (sym == XKB_KEY_v || sym == XKB_KEY_V)) { toggleVimMode(); return false; }
    if (alt && (sym == XKB_KEY_z || sym == XKB_KEY_Z)) { toggleWordWrap(); return false; }
    if (g.sideFocus) {
        const bool enter = sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter;
        if (g.focus == 0 && !g.vim.enabled && !ctrl && !alt && enter && !g.sideSelected.empty()) {
            g.sideFocus = false;
            openSideSelection();
            return false;
        }
        g.sideFocus = false;
    }
    t3::Pos posAt(double x, double y);
    if (g.vim.enabled && g.focus == 0 && !alt) {
        auto snapVert = [&](t3::Pos from, int dy) -> t3::Pos {
            t3::Pos p;
            if (g.wordWrap || liveMd(d)) {
                const int keep = d.wantVis < 0 ? t3::visualColumn(d.lines[static_cast<size_t>(from.line)], from.col) : d.wantVis;
                const double x = g.textRect.x + 8 + keep * g.charW - d.scrollX;
                const double top = g.textRect.y + lineTop(d, from.line) - d.scrollY - g.band.over;
                double curY = top + g.lineH * 0.5;
                for (int i = 0; i < 400; i++) { // shortcut: linear probe to locate current visual row; fine for wrapped text sizes.
                    const double y = top + i * g.lineH + g.lineH * 0.5;
                    const t3::Pos hit = posAt(x, y);
                    if (hit.line > from.line || (hit.line == from.line && hit.col >= from.col)) { curY = y; break; }
                }
                p = posAt(x, curY + dy * g.lineH);
                if (p.line == from.line && dy != 0) {
                    const double lh = lineHeightAt(d, from.line);
                    if (lh > g.lineH * 1.5) {
                        const t3::Pos topHit = posAt(x, top + g.lineH * 0.5);
                        const t3::Pos botHit = posAt(x, top + lh - g.lineH * 0.5);
                        if (topHit.col == botHit.col) p = posAt(x, dy > 0 ? top + lh + g.lineH * 0.5 : top - g.lineH * 0.5);
                    }
                }
            } else {
                p = d.vertical(from, dy);
            }
            if (liveMd(d) && g.mdTableOfLine.size() == static_cast<size_t>(d.lineCount()) && p.line >= 0 && p.line < d.lineCount() && g.mdTableOfLine[static_cast<size_t>(p.line)] >= 0) {
                const auto& tbl = g.mdTables[static_cast<size_t>(g.mdTableOfLine[static_cast<size_t>(p.line)])];
                p.line = dy < 0 ? std::max(0, tbl.startLine - 1) : std::min(d.lineCount() - 1, tbl.endLine + 1);
            }
            return p;
        };
        auto onHalfPage = [&](int dir) {
            const int lines = std::max(1, g.viewLines / 2) * dir;
            const int keep = d.wantVis;
            const t3::Pos p = snapVert(d.cur, lines);
            d.cur = d.clampPos(p);
            if (g.vim.mode != t3::VimMode::Visual && g.vim.mode != t3::VimMode::VisualLine) d.anchor = d.cur;
            d.wantVis = keep < 0 ? t3::visualColumn(d.lines[static_cast<size_t>(d.cur.line)], d.cur.col) : keep;
            d.scrollY = std::clamp(d.scrollY + lines * g.lineH, 0.0, g.scrollMaxY);
            d.scrollTarget = d.scrollY;
            ensureCursorVisible();
        };
        if (g.vim.handleKey(d, sym, ctrl, shift, copyToClipboard, ensureCursorVisible, snapVert, [&] { openFind(false); }, onHalfPage,
                            [](const t3::Doc& doc, t3::Pos a, t3::Pos b, bool linewise){ return visibleRangeText(doc,a,b,linewise); },
                            [](const t3::Doc& doc, t3::Pos a, t3::Pos b, bool linewise){ return mdAdjustDeleteRange(doc,a,b,linewise); })) return true;
    }
    if (ctrl) {
        switch (sym) {
            case XKB_KEY_q: case XKB_KEY_Q: closeWindowChecked(); return false;
            case XKB_KEY_s: case XKB_KEY_S: if (shift) saveDocAs(g.active); else saveDoc(g.active); return false;
            case XKB_KEY_o: case XKB_KEY_O: chooseFiles(); return false;
            case XKB_KEY_n: case XKB_KEY_N: addEmptyDoc(); return false;
            case XKB_KEY_w: case XKB_KEY_W: requestCloseDoc(g.active); return false;
            case XKB_KEY_t: case XKB_KEY_T: if (shift) { reopenClosedTab(); return false; } break;
            case XKB_KEY_b: case XKB_KEY_B: toggleSidebar(); return false;
            case XKB_KEY_f: case XKB_KEY_F: toggleFind(false); return false;
            case XKB_KEY_h: case XKB_KEY_H: toggleFind(true); return false;
            case XKB_KEY_m: case XKB_KEY_M: if (shift && isMdDoc(d)) { toggleMdRaw(); return false; } break;
            case XKB_KEY_p: case XKB_KEY_P: if (shift && isMdDoc(d)) { startPresentation(); return false; } break;
            case XKB_KEY_Tab: case XKB_KEY_ISO_Left_Tab: {
                const int n = static_cast<int>(g.docs.size());
                if (shift) {
                    if (g.prevActive >= 0 && g.prevActive < n && g.prevActive != g.active) switchTo(g.prevActive);
                    else if (n > 1) switchTo((g.active - 1 + n) % n);
                } else switchTo((g.active + 1) % n);
                return false;
            }
            case XKB_KEY_Prior: switchTo(std::max(0, g.active - 1)); return false;
            case XKB_KEY_Next: switchTo(std::min(static_cast<int>(g.docs.size()) - 1, g.active + 1)); return false;
            case XKB_KEY_plus: case XKB_KEY_equal: case XKB_KEY_KP_Add: setFontPx(g.fontPx + 1); return false;
            case XKB_KEY_minus: case XKB_KEY_KP_Subtract: setFontPx(g.fontPx - 1); return false;
            case XKB_KEY_0: case XKB_KEY_KP_0: setFontPx(14); return false;
            default: break;
        }
    }
    if (g.focus != 0) return fieldKey(key, sym, ctrl, shift);
    if (sym == XKB_KEY_F3) { if (g.findOpen) findNext(!shift); else openFind(false); return false; }
    if (sym == XKB_KEY_Escape) { if (g.findOpen) closeFind(); else if (d.hasSelection()) { d.anchor = d.cur; if (g.vim.enabled && (g.vim.mode == t3::VimMode::Visual || g.vim.mode == t3::VimMode::VisualLine)) { g.vim.mode = t3::VimMode::Normal; g.vim.pending = 0; g.vim.count = 0; g.vim.opCount = 0; } g.dirty = true; } return false; }
    if (ctrl) {
        switch (sym) {
            case XKB_KEY_z: case XKB_KEY_Z: if (shift) d.redo(); else d.undo(); ensureCursorVisible(); return false;
            case XKB_KEY_y: case XKB_KEY_Y: d.redo(); ensureCursorVisible(); return false;
            case XKB_KEY_a: case XKB_KEY_A: d.selectAll(); g.dirty = true; return false;
            case XKB_KEY_c: case XKB_KEY_C: copyToClipboard(visibleSelectionText(d)); return false;
            case XKB_KEY_x: case XKB_KEY_X: if (d.hasSelection() && !d.readOnly) { mdCutSelection(d); ensureCursorVisible(); } return false;
            case XKB_KEY_v: case XKB_KEY_V: {
                std::string p = pasteFromClipboard();
                p.erase(std::remove(p.begin(), p.end(), '\r'), p.end());
                if (!p.empty() && !d.readOnly) { t3::validUtf8(p, &p); d.insertText(p); ensureCursorVisible(); }
                return false;
            }
            case XKB_KEY_slash: case XKB_KEY_KP_Divide: d.toggleComment(); ensureCursorVisible(); return false;
            case XKB_KEY_d: case XKB_KEY_D: {
                if (d.readOnly) return false;
                if (d.hasSelection()) { const std::string t = d.selectedText(); const t3::Pos e = d.selEnd(); d.replaceRange(e, e, t, true, 0); }
                else { const std::string& s = d.lines[static_cast<size_t>(d.cur.line)]; d.replaceRange({d.cur.line, static_cast<int>(s.size())}, {d.cur.line, static_cast<int>(s.size())}, "\n" + s, true, 0); d.cur.line++; d.anchor = d.cur; }
                ensureCursorVisible();
                return false;
            }
            case XKB_KEY_Home: moveBy({0, 0}, shift); return false;
            case XKB_KEY_End: moveBy(d.endPos(), shift); return false;
            case XKB_KEY_Left: moveBy(d.wordLeft(d.cur), shift); return true;
            case XKB_KEY_Right: moveBy(d.wordRight(d.cur), shift); return true;
            case XKB_KEY_BackSpace: d.backspace(true); ensureCursorVisible(); return true;
            case XKB_KEY_Delete: d.deleteForward(true); ensureCursorVisible(); return true;
            default: return false;
        }
    }
    if (alt) {
        if (sym == XKB_KEY_Up || sym == XKB_KEY_Down) {
            if (d.readOnly) return true;
            const int l = d.cur.line, to = l + (sym == XKB_KEY_Up ? -1 : 1);
            if (to < 0 || to >= d.lineCount()) return true;
            const std::string a = d.lines[static_cast<size_t>(l)], b = d.lines[static_cast<size_t>(to)];
            const int lo = std::min(l, to), col = d.cur.col;
            d.replaceRange({lo, 0}, {lo + 1, static_cast<int>(d.lines[static_cast<size_t>(lo + 1)].size())}, (l < to ? b + "\n" + a : a + "\n" + b), true, 0);
            d.cur = d.anchor = d.clampPos({to, col});
            ensureCursorVisible();
        }
        return true;
    }
    switch (sym) {
        case XKB_KEY_Left: if (d.hasSelection() && !shift) moveBy(d.selStart(), false); else moveBy(d.left(d.cur), shift); return true;
        case XKB_KEY_Right: if (d.hasSelection() && !shift) moveBy(d.selEnd(), false); else moveBy(d.right(d.cur), shift); return true;
        case XKB_KEY_Up:
        case XKB_KEY_Down: {
            const int dy = (sym == XKB_KEY_Down) ? 1 : -1;
            const int keep = d.wantVis;
            const int keepCol = keep < 0 ? t3::visualColumn(d.lines[static_cast<size_t>(d.cur.line)], d.cur.col) : keep;
            t3::Pos p;
            if (g.wordWrap || liveMd(d)) {
                const double x = g.textRect.x + 8 + keepCol * g.charW - d.scrollX;
                const double top = g.textRect.y + lineTop(d, d.cur.line) - d.scrollY - g.band.over;
                double curY = top + g.lineH * 0.5;
                for (int i = 0; i < 400; i++) { const double y = top + i * g.lineH + g.lineH * 0.5; const t3::Pos hit = posAt(x, y); if (hit.line > d.cur.line || (hit.line == d.cur.line && hit.col >= d.cur.col)) { curY = y; break; } }
                p = posAt(x, curY + dy * g.lineH);
                if (p.line == d.cur.line && dy != 0) {
                    const double lh = lineHeightAt(d, d.cur.line);
                    if (lh > g.lineH * 1.5) {
                        const t3::Pos topHit = posAt(x, top + g.lineH * 0.5);
                        const t3::Pos botHit = posAt(x, top + lh - g.lineH * 0.5);
                        if (topHit.col == botHit.col) p = posAt(x, dy > 0 ? top + lh + g.lineH * 0.5 : top - g.lineH * 0.5);
                    }
                }
            } else {
                p = d.vertical(d.cur, dy);
            }
            if (liveMd(d) && g.mdTableOfLine.size() == static_cast<size_t>(d.lineCount()) && p.line >= 0 && p.line < d.lineCount() && g.mdTableOfLine[static_cast<size_t>(p.line)] >= 0) {
                const auto& tbl = g.mdTables[static_cast<size_t>(g.mdTableOfLine[static_cast<size_t>(p.line)])];
                p.line = dy < 0 ? std::max(0, tbl.startLine - 1) : std::min(d.lineCount() - 1, tbl.endLine + 1);
            }
            d.cur = d.clampPos(p); if (!shift) d.anchor = d.cur;
            d.wantVis = keep < 0 ? t3::visualColumn(d.lines[static_cast<size_t>(d.cur.line)], d.cur.col) : keep;
            ensureCursorVisible(); return true;
        }
        case XKB_KEY_Prior: case XKB_KEY_Next: {
            const int page = std::max(1, g.viewLines - 2) * (sym == XKB_KEY_Prior ? -1 : 1);
            const int keep = d.wantVis;
            const t3::Pos p = d.vertical(d.cur, page);
            d.cur = d.clampPos(p);
            if (!shift) d.anchor = d.cur;
            d.wantVis = keep < 0 ? t3::visualColumn(d.lines[static_cast<size_t>(d.cur.line)], d.cur.col) : keep;
            d.scrollY = std::clamp(d.scrollY + page * g.lineH, 0.0, g.scrollMaxY);
            d.scrollTarget = d.scrollY;
            ensureCursorVisible();
            return false;
        }
        case XKB_KEY_Home: case XKB_KEY_KP_Home: moveBy(d.homePos(d.cur), shift); return false;
        case XKB_KEY_End: case XKB_KEY_KP_End: moveBy({d.cur.line, static_cast<int>(d.lines[static_cast<size_t>(d.cur.line)].size())}, shift); return false;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter:
            if (!mdHandleEnter(d)) d.newline();
            ensureCursorVisible();
            return true;
        case XKB_KEY_BackSpace:
            if (!mdHandleBackspace(d)) d.backspace(false);
            ensureCursorVisible();
            return true;
        case XKB_KEY_Delete: d.deleteForward(false); ensureCursorVisible(); return true;
        case XKB_KEY_Tab: case XKB_KEY_ISO_Left_Tab:
            if (d.readOnly) return false;
            if (sym == XKB_KEY_ISO_Left_Tab || shift) d.indentLines(true);
            else if (d.hasSelection() && d.selStart().line != d.selEnd().line) d.indentLines(false);
            else d.insertText(std::string(static_cast<size_t>(d.indentWidth - t3::visualColumn(d.lines[static_cast<size_t>(d.cur.line)], d.cur.col) % d.indentWidth), ' '), 1);
            ensureCursorVisible();
            return true;
        default: break;
    }
    bool consumed;
    const std::string t = keyText(key, sym, consumed);
    if (t.empty()) return consumed;
    if (d.readOnly) { say("This file is read-only"); return false; }
    if (g.vim.tryInsertChord(d, t)) { ensureCursorVisible(); return false; }
    d.insertText(t, 1);
    ensureCursorVisible();
    return true;
}

// ---- the mouse -------------------------------------------------------------------------------------------------------------------------
t3::Pos posAt(double x, double y) {
    t3::Doc& d = doc();
    const double offY = d.scrollY + g.band.over;
    const double docY = y - g.textRect.y + offY;
    const int line = lineAtDocY(d, docY);
    const double vx = x - (g.textRect.x + 8) + d.scrollX;
    const double vy = docY - lineTop(d, line);
    if (liveMd(d) || g.wordWrap) return {line, mdRawColAtXY(d, line, vx, vy)};
    const int vis = std::max(0, static_cast<int>(std::lround(vx / g.charW)));
    return {line, t3::colFromVisual(d.lines[static_cast<size_t>(line)], vis)};
}

void updateCursor();
void setHoverImpl() {
    int id = None, arg = 0;
    if (g.inside) for (auto it = g.hits.rbegin(); it != g.hits.rend(); ++it) if (it->r.contains(g.px, g.py)) { id = it->id; arg = it->arg; break; }
    if (id != g.hoverId || arg != g.hoverArg) { g.hoverId = id; g.hoverArg = arg; g.dirty = true; }
}
void setHover() { setHoverImpl(); updateCursor(); }

void updateCursor() {
    if (!g.cursorMgr || !g.pointer || !g.inside) return;
    if (!g.cursorDev) g.cursorDev = wp_cursor_shape_manager_v1_get_pointer(g.cursorMgr, g.pointer);
    int shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
    if (g.sideDrag.active) shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRABBING;
    else switch (g.hoverId) {
        case TextArea: case FindField: case ReplaceField: case SideInputField: case HelpSearch: case TblCell:
            shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT; break;
        case None: case Gutter: case Scrim: case Scrollbar: break;
        default: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER; break;
    }
    if (shape == g.cursorShape) return;
    g.cursorShape = shape;
    wp_cursor_shape_device_v1_set_shape(g.cursorDev, g.enterSerial, shape);
}

void dragScrollTo(double py) {
    const double travel = g.scrollTrack.h - g.thumbH;
    if (travel <= 0 || g.scrollMaxY <= 0) return;
    const double top = std::clamp(py - g.dragScrollOffset, g.scrollTrack.y, g.scrollTrack.y + travel);
    doc().scrollY = std::clamp((top - g.scrollTrack.y) / travel * g.scrollMaxY, 0.0, g.scrollMaxY);
    doc().scrollTarget = doc().scrollY;
    g.band.reset();
    g.dirty = true;
}
void onMotion() {
    if (g.dragScroll) { dragScrollTo(g.py); return; }
    // Track hovered rendered table for horizontal Shift+wheel scrolling.
    int newHoverTbl = -1;
    if (g.inside && liveMd(doc())) {
        for (size_t i = 0; i < g.mdTableRects.size() && i < g.mdTables.size(); i++) {
            if (g.mdTableRects[i].contains(g.px, g.py)) { newHoverTbl = g.mdTables[i].startLine; break; }
        }
    }
    g.hoverTableStart = newHoverTbl;
    if (g.sideDrag.pending || g.sideDrag.active) {
        if (!g.sideDrag.active && (std::fabs(g.px - g.sideDrag.startX) > 6 || std::fabs(g.py - g.sideDrag.startY) > 6)) {
            g.sideDrag.active = true;
        }
        if (g.sideDrag.active) {
            setHover();
            g.sideDrag.dropDir.clear();
            if ((g.hoverId == SideFolder || g.hoverId == SideRoot) && g.hoverArg >= 0 && g.hoverArg < static_cast<int>(g.sideEntries.size())) {
                const std::string cand = g.sideEntries[static_cast<size_t>(g.hoverArg)].path;
                if (!t3::mdIsSameOrSubdir(g.sideDrag.srcPath, cand)) g.sideDrag.dropDir = cand;
            }
            g.dirty = true;
            return;
        }
    }
    if (g.selecting) {
        t3::Doc& d = doc();
        const t3::Pos old = d.cur;
        const t3::Pos oldAnchor = d.anchor;
        if (g.clickCount >= 3) {
            const t3::Pos p = posAt(g.px, g.py); const int a = d.anchor.line;
            if (p.line >= a) { d.anchor = {a, 0}; d.cur = p.line + 1 < d.lineCount() ? t3::Pos{p.line + 1, 0} : t3::Pos{p.line, static_cast<int>(d.lines[static_cast<size_t>(p.line)].size())}; }
            else { d.cur = {p.line, 0}; d.anchor = {a + 1 < d.lineCount() ? a + 1 : a, 0}; }
        } else d.cur = posAt(g.px, g.py);
        if (d.cur.line == old.line && d.cur.col == old.col && d.anchor.line == oldAnchor.line && d.anchor.col == oldAnchor.col) return;
        d.wantVis = -1;
        if (g.vim.enabled && !g.blockSelect) {
            g.vim.pending = 0; g.vim.count = 0; g.vim.opCount = 0;
            if (g.clickCount >= 3) g.vim.mode = t3::VimMode::VisualLine;
            else if (d.hasSelection()) g.vim.mode = t3::VimMode::Visual;
        }
        g.caretReset = Clock::now();
        g.dirty = true;
        return;
    }
    setHover();
}
void onRelease() {
    if (g.sideDrag.pending || g.sideDrag.active) {
        const SideDrag dr = g.sideDrag;
        g.sideDrag = {};
        if (dr.active && !dr.dropDir.empty()) {
            moveEntry(dr.srcPath, dr.dropDir);
        } else if (!dr.active && !dr.srcPath.empty()) {
            // Simple click (no drag): toggle folder or open file.
            if (dr.srcDir) {
                g.sideSelDir = dr.srcPath;
                if (g.sideExpanded.count(dr.srcPath)) g.sideExpanded.erase(dr.srcPath);
                else g.sideExpanded.insert(dr.srcPath);
                saveSettings();
                readSideDir();
            } else {
                g.sideSelDir = fs::path(dr.srcPath).parent_path().string();
                openPath(dr.srcPath);
            }
        }
        updateCursor();
        g.dirty = true;
        return;
    }
    if (g.selecting) { g.selecting = false; doc().breakUndoGroup(); }
    if (g.dragScroll) { g.dragScroll = false; g.dirty = true; }
}

void runContextAction(int idx) {
    if (idx < 0 || idx >= static_cast<int>(g.ctxMenu.items.size())) return;
    const auto it = g.ctxMenu.items[static_cast<size_t>(idx)];
    const std::string path = g.ctxMenu.path, parent = g.ctxMenu.parentDir;
    const bool isDir = g.ctxMenu.isDir;
    const int tStart = g.ctxMenu.tblStartLine, tRow = g.ctxMenu.tblRow, tCol = g.ctxMenu.tblCol;
    g.ctxMenu.open = false;
    switch (it.act) {
        case CtxOpen:
            if (g.sideSelected.count(path)) openSideSelection();
            else openPath(path);
            break;
        case CtxNewFile: toggleSideInput(SideInput::NewFile, parent); break;
        case CtxNewDir: toggleSideInput(SideInput::NewDir, parent); break;
        case CtxRename: toggleSideInput(SideInput::Rename, path, fs::path(path).filename().string()); break;
        case CtxDuplicate: {
            const std::vector<std::string> targets = ctxSelectedPaths(path, isDir);
            for (const auto& p : targets) duplicateEntry(p, targets.size() == 1);
            break;
        }
        case CtxDelete: {
            const std::vector<std::string> targets = ctxSelectedPaths(path, isDir);
            if (targets.size() == 1) requestDeleteEntry(targets[0]);
            else requestDeleteEntries(targets);
            break;
        }
        case CtxRemoveRoot: removeSideRoot(path); break;
        case CtxTblRowAbove:
            applyTableTransform(tStart, tRow, tCol, [tRow](t3::MdTable& t) {
                t3::mdTableInsertRow(t, tRow <= 0 ? 0 : tRow - 1);
                return true;
            });
            break;
        case CtxTblRowBelow:
            applyTableTransform(tStart, tRow + 1, tCol, [tRow](t3::MdTable& t) {
                t3::mdTableInsertRow(t, tRow <= 0 ? 0 : tRow);
                return true;
            });
            break;
        case CtxTblColBefore:
            applyTableTransform(tStart, tRow, tCol, [tCol](t3::MdTable& t) {
                t3::mdTableInsertCol(t, tCol);
                return true;
            });
            break;
        case CtxTblColAfter:
            applyTableTransform(tStart, tRow, tCol + 1, [tCol](t3::MdTable& t) {
                t3::mdTableInsertCol(t, tCol + 1);
                return true;
            });
            break;
        case CtxTblDelRow:
            if (tRow > 0) applyTableTransform(tStart, std::max(0, tRow - 1), tCol, [tRow](t3::MdTable& t) {
                return t3::mdTableDeleteRow(t, tRow - 1);
            });
            else say("Header row cannot be deleted");
            break;
        case CtxTblDelCol:
            applyTableTransform(tStart, tRow, std::max(0, tCol - 1), [tCol](t3::MdTable& t) {
                return t3::mdTableDeleteCol(t, tCol);
            });
            break;
        default: break;
    }
    g.dirty = true;
}

void onClick(uint32_t button) {
    setHover();
    // Right-click opens context menu on table cells or sidebar entries.
    if (button == 0x111) {
        g.sideFocus = false;
        if (g.presenting || g.dialog != Dlg::None || g.helpOpen) return;
        if (g.hoverId == TblCell && g.hoverArg >= 0 && g.hoverArg < static_cast<int>(g.mdTableCells.size())) {
            openTableContextMenu(g.px, g.py, g.mdTableCells[static_cast<size_t>(g.hoverArg)]);
        } else if ((g.hoverId == SideTreeFile || g.hoverId == SideFolder || g.hoverId == SideRoot) &&
            g.hoverArg >= 0 && g.hoverArg < static_cast<int>(g.sideEntries.size())) {
            const SideEntry& e = g.sideEntries[static_cast<size_t>(g.hoverArg)];
            if (!e.dir && !e.isRoot && !g.sideSelected.count(e.path)) sideSelectOnly(e.path);
            openContextMenu(g.px, g.py, e);
        } else {
            g.ctxMenu.open = false;
            g.dirty = true;
        }
        return;
    }
    if (g.ctxMenu.open) {
        if (button != 0x110) return;
        if (g.hoverId == CtxItem) runContextAction(g.hoverArg);
        else { g.ctxMenu.open = false; g.dirty = true; }
        return;
    }
    if (g.presenting) {
        if (button == 0x110) stepSlide(g.px < g.width * 0.30 ? g.presIdx - 1 : g.presIdx + 1);
        return;
    }
    if (g.dialog != Dlg::None) {
        if (button != 0x110) return;
        if (g.hoverId == DlgSave || g.hoverId == DlgDiscard || g.hoverId == DlgCancel) dialogAnswer(g.hoverId);
        else if (g.hoverId == Scrim && g.hoverArg == 0) dialogAnswer(DlgCancel);
        return;
    }
    if (g.helpOpen) {
        if (button == 0x110) {
            if (g.hoverId == HelpSearch) { g.focus = 5; g.helpSearch.cur = g.helpSearch.s.size(); g.dirty = true; }
            else if (g.hoverId == HelpTab) { g.helpTab = std::clamp(g.hoverArg, 0, 2); g.dirty = true; }
            else if (g.hoverId == CreateSlidesBtn) createSlidesDoc();
            else if (g.hoverId == Scrim && g.hoverArg == 3) closeHelp();
        }
        return;
    }
    if (button != 0x110) return;

    if (g.tableEdit.active && g.hoverId != TblCell) {
        commitTableCell(true);
    }
    if (g.hoverId != FindField && g.hoverId != ReplaceField && g.hoverId != SideInputField &&
        g.hoverId != SideNewFile && g.hoverId != SideNewDir && g.hoverId != SideSearchBtn &&
        g.hoverId != TblCell && g.focus != 0 && !(g.hoverId == Scrim && g.hoverArg == 2)) {
        g.focus = 0;
        g.dirty = true;
    }
    t3::Doc& d = doc();
    g.sideFocus = false;
    switch (g.hoverId) {
        case TabItem: switchTo(g.hoverArg); break;
        case TabClose: requestCloseDoc(g.hoverArg); break;
        case SideToggle: toggleSidebar(); break;
        case WrapToggle: toggleWordWrap(); break;
        case VimToggle: toggleVimMode(); break;
        case SideRoot:
            if (g.hoverArg >= 0 && g.hoverArg < static_cast<int>(g.sideEntries.size())) {
                const std::string r = g.sideEntries[static_cast<size_t>(g.hoverArg)].path;
                g.sideSelDir = r;
                if (g.sideCollapsedRoots.count(r)) g.sideCollapsedRoots.erase(r);
                else g.sideCollapsedRoots.insert(r);
                saveSettings();
                readSideDir();
            }
            break;
        case SideNewFile: toggleSideInput(SideInput::NewFile); break;
        case SideNewDir: toggleSideInput(SideInput::NewDir); break;
        case SideSearchBtn: toggleSideInput(SideInput::Search); break;
        case SideDirPick: pickSideDir(); break;
        case SideInputField: {
            g.focus = 3;
            Field& f = g.sideInput == SideInput::Search ? g.sideSearch : g.sideField;
            f.cur = f.s.size();
            g.dirty = true;
            break;
        }
        case SideFolder:
            if (g.hoverArg >= 0 && g.hoverArg < static_cast<int>(g.sideEntries.size())) {
                const auto& e = g.sideEntries[static_cast<size_t>(g.hoverArg)];
                g.sideDrag = {true, false, g.px, g.py, e.path, true, ""};
            }
            break;
        case SideTreeFile:
            if (g.hoverArg >= 0 && g.hoverArg < static_cast<int>(g.sideEntries.size())) {
                const auto& e = g.sideEntries[static_cast<size_t>(g.hoverArg)];
                if (modActive(XKB_MOD_NAME_CTRL)) {
                    g.sideFocus = true;
                    sideSelectToggle(e.path);
                    g.sideDrag = {};
                    g.dirty = true;
                    break;
                }
                if (modActive(XKB_MOD_NAME_SHIFT)) {
                    g.sideFocus = true;
                    sideSelectRange(e.path);
                    g.sideDrag = {};
                    g.dirty = true;
                    break;
                }
                g.sideFocus = false;
                sideSelectOnly(e.path);
                g.sideDrag = {true, false, g.px, g.py, e.path, false, ""};
            }
            break;
        case MdModeBtn: toggleMdRaw(); break;
        case PresPlay: startPresentation(); break;
        case HelpBtn: openHelp(); break;
        case TblCell:
            if (g.hoverArg >= 0 && g.hoverArg < static_cast<int>(g.mdTableCells.size())) {
                const auto& ch = g.mdTableCells[static_cast<size_t>(g.hoverArg)];
                const std::string txt = (ch.tblIdx >= 0 && ch.tblIdx < static_cast<int>(g.mdTables.size()))
                    ? (ch.row == 0 ? g.mdTables[static_cast<size_t>(ch.tblIdx)].header[static_cast<size_t>(ch.col)]
                                   : g.mdTables[static_cast<size_t>(ch.tblIdx)].rows[static_cast<size_t>(ch.row - 1)][static_cast<size_t>(ch.col)])
                    : std::string();
                // Place caret accurately inside the clicked cell text.
                const double localX = std::max(0.0, g.px - (ch.r.x + 8.0));
                int best = static_cast<int>(txt.size());
                for (size_t i = 0; i <= txt.size(); i = static_cast<size_t>(t3::nextCol(txt, static_cast<int>(i)))) {
                    if (textWidth(txt.substr(0, i), g.fontPx * 0.96, ch.row == 0) >= localX) { best = static_cast<int>(i); break; }
                    if (i == txt.size()) break;
                }
                const auto now = Clock::now();
                const int cellKey = -1 - (ch.tblIdx * 100000 + ch.row * 1000 + ch.col);  // negative: never matches a text line
                const bool again = now - g.lastClick < std::chrono::milliseconds(420) && cellKey == g.lastClickLine && std::abs(best - g.lastClickCol) <= 2;
                g.clickCount = again ? g.clickCount % 3 + 1 : 1;
                g.lastClick = now; g.lastClickLine = cellKey; g.lastClickCol = best;
                startTableEdit(ch.tblIdx, ch.row, ch.col, best);
                if (g.vim.enabled) g.vim.mode = t3::VimMode::Insert;  // a click edits like an input
                if (g.clickCount == 2) {
                    int a = 0, b = 0;
                    t3::wordBoundsAt(txt, best, a, b);
                    g.tableEdit.cellAnc = static_cast<size_t>(a);
                    g.tableEdit.cell.cur = static_cast<size_t>(b);
                } else if (g.clickCount == 3) {
                    g.tableEdit.cellAnc = 0;
                    g.tableEdit.cell.cur = txt.size();
                }
            }
            break;
        case MdTask:
            if (!d.readOnly && g.hoverArg >= 0 && g.hoverArg < static_cast<int>(g.mdTasks.size())) {
                const auto& tk = g.mdTasks[static_cast<size_t>(g.hoverArg)];
                if (tk.line >= 0 && tk.line < d.lineCount() && tk.col >= 0 && tk.col < static_cast<int>(d.lines[static_cast<size_t>(tk.line)].size())) {
                    const char ch = d.lines[static_cast<size_t>(tk.line)][static_cast<size_t>(tk.col)];
                    if (ch == ' ' || ch == 'x' || ch == 'X') {
                        d.replaceRange({tk.line, tk.col}, {tk.line, tk.col + 1}, ch == ' ' ? "x" : " ", true, 0);
                        g.dirty = true;
                    }
                }
            }
            break;
        case FindField: g.focus = 1; g.find.cur = g.find.s.size(); g.dirty = true; break;
        case ReplaceField: g.focus = 2; g.replace.cur = g.replace.s.size(); g.dirty = true; break;
        case FindPrev: findNext(false); break;
        case FindNext: findNext(true); break;
        case FindCase: g.matchCase = !g.matchCase; g.dirty = true; break;
        case FindClose: closeFind(); break;
        case ReplaceOne: replaceOne(); break;
        case ReplaceAllBtn: replaceEverything(); break;
        case Scrollbar: g.dragScroll = true; g.dragScrollOffset = g.py - g.thumbTop; g.dirty = true; break;
        case Gutter: {
            const t3::Pos p = posAt(g.textRect.x + 10, g.py);
            d.selectLine(p.line); g.selecting = true; g.clickCount = 3;
            if (g.vim.enabled) { g.vim.pending = 0; g.vim.count = 0; g.vim.opCount = 0; g.vim.mode = t3::VimMode::VisualLine; }
            g.dirty = true; break;
        }
        case TextArea: {
            const t3::Pos p = posAt(g.px, g.py);
            const auto now = Clock::now();
            const bool again = now - g.lastClick < std::chrono::milliseconds(420) && p.line == g.lastClickLine && std::abs(p.col - g.lastClickCol) <= 1;
            g.clickCount = again ? g.clickCount % 3 + 1 : 1;
            g.lastClick = now; g.lastClickLine = p.line; g.lastClickCol = p.col;
            const bool alt = modActive(XKB_MOD_NAME_ALT);
            if (alt) { g.blockSelect = true; g.blockAnchor = p; d.setCursor(p, false); }
            else {
                g.blockSelect = false;
                if (modActive(XKB_MOD_NAME_SHIFT)) d.setCursor(p, true);
                else if (g.clickCount == 2) d.selectWordAt(p);
                else if (g.clickCount == 3) d.selectLine(p.line);
                else d.setCursor(p, false);
            }
            g.selecting = true; g.focus = 0; g.vim.lastInsertCh = 0;
            if (g.vim.enabled) {
                g.vim.pending = 0; g.vim.count = 0; g.vim.opCount = 0;
                if (g.clickCount == 3) g.vim.mode = t3::VimMode::VisualLine;
                else if (d.hasSelection()) g.vim.mode = t3::VimMode::Visual;
                else g.vim.mode = t3::VimMode::Normal;
            }
            g.caretReset = Clock::now(); g.dirty = true;
            break;
        }
        default: break;
    }
}
void onWheel(double v) {
    if (g.presenting) { stepSlide(g.presIdx + (v > 0 ? 1 : -1)); return; }
    if (g.dialog != Dlg::None || g.helpOpen || g.ctxMenu.open) return;
    if (g.px < g.sideRect.x + g.sideRect.w && g.sidebar && g.px >= g.sideRect.x && g.py > g.sideRect.y) { elasticWheel(g.sideBand, g.sidePos, g.sideMax, wheel::pixels(v, 32)); g.dirty = true; return; }
    if (g.docs.size() > 1 && g.py < kTabH) { g.tabScroll += wheel::pixels(v, 40); g.dirty = true; return; }
    t3::Doc& d = doc();
    if (modActive(XKB_MOD_NAME_CTRL)) {
        if (v != 0) setFontPx(g.fontPx + (v < 0 ? 1 : -1));
        return;
    }
    if (modActive(XKB_MOD_NAME_SHIFT)) {
        if (g.hoverTableStart >= 0 && g.tableMaxScrollX > 0) {
            g.tableScrollX = std::clamp(g.tableScrollX + wheel::pixels(v, 48), 0.0, g.tableMaxScrollX);
            g.dirty = true;
            return;
        }
        if (!g.wordWrap) { d.scrollX = std::clamp(d.scrollX + wheel::pixels(v, 40), 0.0, g.scrollMaxX); g.dirty = true; return; }
    }
    elasticWheel(g.band, d.scrollTarget, g.scrollMaxY, wheel::pixels(v, g.lineH * 2));
    g.dirty = true;
}

// ---- Wayland ---------------------------------------------------------------------------------------------------------------------------
void onFrameDone(void*, wl_callback* cb, uint32_t) { wl_callback_destroy(cb); g.frameCallback = nullptr; }
const wl_callback_listener kFrameListener = {onFrameDone};
void onBufferRelease(void* data, wl_buffer*) { static_cast<Buffer*>(data)->busy = false; }
const wl_buffer_listener kBufferListener = {onBufferRelease};

Buffer* acquireBuffer(int width, int height, double scale) {
    Buffer* spare = nullptr;
    for (auto& slot : g.buffers) {
        if (slot.busy) continue;
        if (slot.buffer && slot.frame.lw == width && slot.frame.lh == height && slot.frame.scale == scale) return &slot;
        if (!spare) spare = &slot;
    }
    if (!spare) return nullptr;
    spare->clear();
    auto& frame = spare->frame;
    if (!hidpi::begin(frame, width, height, scale, "rei-text")) return nullptr;
    wl_shm_pool* pool = wl_shm_create_pool(g.shm, frame.fd, static_cast<int32_t>(frame.size));
    if (pool) { spare->buffer = wl_shm_pool_create_buffer(pool, 0, frame.pw, frame.ph, frame.stride, WL_SHM_FORMAT_ARGB8888); wl_shm_pool_destroy(pool); }
    close(frame.fd);
    frame.fd = -1;
    if (!spare->buffer) { spare->clear(); return nullptr; }
    wl_buffer_add_listener(spare->buffer, &kBufferListener, spare);
    return spare;
}

void render() {
    if (!g.configured || !g.surface || g.frameCallback) return;
    Buffer* slot = acquireBuffer(g.width, g.height, g.scale.factor());
    if (!slot) return;
    g_scale = g.scale.factor();
    hidpi::Frame& f = slot->frame;
    cairo_t* cr = mkcr(f.surface);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    drawWindow(cr, g.width, g.height);
    cairo_destroy(cr);
    cairo_surface_flush(f.surface);
    g.frameCallback = wl_surface_frame(g.surface);
    if (g.frameCallback) wl_callback_add_listener(g.frameCallback, &kFrameListener, nullptr);
    slot->busy = true;
    hidpi::present(g.surface, slot->buffer, f, g.scale);
    g.dirty = false;
    setHover();
}

void onWmPing(void*, xdg_wm_base* wm, uint32_t serial) { xdg_wm_base_pong(wm, serial); }
const xdg_wm_base_listener kWmListener = {onWmPing};
void onXdgConfigure(void*, xdg_surface* s, uint32_t serial) { xdg_surface_ack_configure(s, serial); g.configured = true; g.dirty = true; }
const xdg_surface_listener kXdgSurfaceListener = {onXdgConfigure};
void onTopConfigure(void*, xdg_toplevel*, int32_t w, int32_t h, wl_array*) {
    if (w > 0 && h > 0) { g.width = std::max(kMinW, w); g.height = std::max(kMinH, h); }
    g.dirty = true;
}
void onTopClose(void*, xdg_toplevel*) { closeWindowChecked(); }
const xdg_toplevel_listener kToplevelListener = {onTopConfigure, onTopClose, nullptr, nullptr};

void onPEnter(void*, wl_pointer*, uint32_t serial, wl_surface*, wl_fixed_t x, wl_fixed_t y) { g.enterSerial = serial; g.cursorShape = -1; g.inside = true; g.px = wl_fixed_to_double(x); g.py = wl_fixed_to_double(y); setHover(); }
void onPLeave(void*, wl_pointer*, uint32_t, wl_surface*) { g.inside = false; setHover(); }
void onPMotion(void*, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) { g.px = wl_fixed_to_double(x); g.py = wl_fixed_to_double(y); onMotion(); }
void onPButton(void*, wl_pointer*, uint32_t, uint32_t, uint32_t button, uint32_t state) { if (state == WL_POINTER_BUTTON_STATE_PRESSED) onClick(button); else if (button == 0x110) onRelease(); }
void onPAxis(void*, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t value) { if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) onWheel(wl_fixed_to_double(value)); }
const wl_pointer_listener kPointerListener = {onPEnter, onPLeave, onPMotion, onPButton, onPAxis, [](void*, wl_pointer*) {}, [](void*, wl_pointer*, uint32_t) {},
                                              [](void*, wl_pointer*, uint32_t, uint32_t) {}, [](void*, wl_pointer*, uint32_t, int32_t) {}, nullptr, nullptr, nullptr};

void onKKeymap(void*, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
    if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
        void* map = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (map != MAP_FAILED) {
            if (!g.xkbCtx) g.xkbCtx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
            xkb_keymap* km = xkb_keymap_new_from_string(g.xkbCtx, static_cast<const char*>(map), XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
            munmap(map, size);
            if (km) {
                if (g.xkbState) xkb_state_unref(g.xkbState);
                if (g.xkbMap) xkb_keymap_unref(g.xkbMap);
                g.xkbMap = km; g.xkbState = xkb_state_new(km);
            }
        }
    }
    close(fd);
}
void onKKey(void*, wl_keyboard*, uint32_t, uint32_t, uint32_t key, uint32_t state) {
    if (state == WL_KEYBOARD_KEY_STATE_RELEASED) { if (key == g.repeatKey) g.repeatKey = 0; return; }
    if (handleKey(key) && g.kbRate > 0) { g.repeatKey = key; g.repeatAt = Clock::now() + std::chrono::milliseconds(g.kbDelay); }
    else g.repeatKey = 0;
}
void onKMods(void*, wl_keyboard*, uint32_t, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t group) { if (g.xkbState) xkb_state_update_mask(g.xkbState, dep, lat, lock, 0, 0, group); }
void onKRepeat(void*, wl_keyboard*, int32_t rate, int32_t delay) { g.kbRate = rate; g.kbDelay = delay; }
const wl_keyboard_listener kKeyboardListener = {onKKeymap, [](void*, wl_keyboard*, uint32_t, wl_surface*, wl_array*) {}, [](void*, wl_keyboard*, uint32_t, wl_surface*) { g.repeatKey = 0; },
                                                onKKey, onKMods, onKRepeat};

void onSeatCaps(void*, wl_seat* seat, uint32_t caps) {
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !g.pointer) { g.pointer = wl_seat_get_pointer(seat); wl_pointer_add_listener(g.pointer, &kPointerListener, nullptr); }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !g.keyboard) { g.keyboard = wl_seat_get_keyboard(seat); wl_keyboard_add_listener(g.keyboard, &kKeyboardListener, nullptr); }
}
const wl_seat_listener kSeatListener = {onSeatCaps, [](void*, wl_seat*, const char*) {}};

void onGlobal(void*, wl_registry* reg, uint32_t name, const char* iface, uint32_t version) {
    if (!std::strcmp(iface, wl_compositor_interface.name)) g.compositor = static_cast<wl_compositor*>(wl_registry_bind(reg, name, &wl_compositor_interface, std::min(version, 4u)));
    else if (!std::strcmp(iface, wl_shm_interface.name)) g.shm = static_cast<wl_shm*>(wl_registry_bind(reg, name, &wl_shm_interface, 1));
    else if (!std::strcmp(iface, wp_viewporter_interface.name) && !hidpi::disabled()) g.viewporter = static_cast<wp_viewporter*>(wl_registry_bind(reg, name, &wp_viewporter_interface, 1));
    else if (!std::strcmp(iface, wp_fractional_scale_manager_v1_interface.name) && !hidpi::disabled()) g.fscaleMgr = static_cast<wp_fractional_scale_manager_v1*>(wl_registry_bind(reg, name, &wp_fractional_scale_manager_v1_interface, 1));
    else if (!std::strcmp(iface, wp_cursor_shape_manager_v1_interface.name)) g.cursorMgr = static_cast<wp_cursor_shape_manager_v1*>(wl_registry_bind(reg, name, &wp_cursor_shape_manager_v1_interface, 1));
    else if (!std::strcmp(iface, wl_seat_interface.name)) { g.seat = static_cast<wl_seat*>(wl_registry_bind(reg, name, &wl_seat_interface, std::min(version, 5u))); wl_seat_add_listener(g.seat, &kSeatListener, nullptr); }
    else if (!std::strcmp(iface, xdg_wm_base_interface.name)) { g.wm = static_cast<xdg_wm_base*>(wl_registry_bind(reg, name, &xdg_wm_base_interface, 1)); xdg_wm_base_add_listener(g.wm, &kWmListener, nullptr); }
}
const wl_registry_listener kRegistryListener = {onGlobal, [](void*, wl_registry*, uint32_t) {}};

bool connectWayland() {
    g.display = wl_display_connect(nullptr);
    if (!g.display) { std::fprintf(stderr, "rei-text: no Wayland display\n"); return false; }
    g.registry = wl_display_get_registry(g.display);
    wl_registry_add_listener(g.registry, &kRegistryListener, nullptr);
    if (wl_display_roundtrip(g.display) < 0 || !g.compositor || !g.shm || !g.wm) { std::fprintf(stderr, "rei-text: missing Wayland globals\n"); return false; }
    wl_display_roundtrip(g.display);
    g.surface = wl_compositor_create_surface(g.compositor);
    hidpi::attach(g.scale, g.surface, g.viewporter, g.fscaleMgr, [] { g.dirty = true; });
    g.xsurface = xdg_wm_base_get_xdg_surface(g.wm, g.surface);
    xdg_surface_add_listener(g.xsurface, &kXdgSurfaceListener, nullptr);
    g.toplevel = xdg_surface_get_toplevel(g.xsurface);
    xdg_toplevel_add_listener(g.toplevel, &kToplevelListener, nullptr);
    xdg_toplevel_set_title(g.toplevel, "Text");
    xdg_toplevel_set_app_id(g.toplevel, "rei-text");
    xdg_toplevel_set_min_size(g.toplevel, kMinW, kMinH);
    wl_surface_commit(g.surface);
    return true;
}

void tick() {
    const auto now = Clock::now();
    const double dt = std::min(0.05, std::chrono::duration<double>(now - g.lastTick).count());
    g.lastTick = now;
    {
        t3::Doc& d = doc();
        if (std::fabs(d.scrollTarget - d.scrollY) > 0.5) {
            d.scrollY += (d.scrollTarget - d.scrollY) * (1 - std::exp(-dt * 18));
            g.dirty = true;
        } else if (d.scrollY != d.scrollTarget) {
            d.scrollY = d.scrollTarget;
            g.dirty = true;
        }
    }
    finishFileDialog();
    if (g.repeatKey && now >= g.repeatAt) {
        if (!handleKey(g.repeatKey)) g.repeatKey = 0;
        g.repeatAt = now + std::chrono::milliseconds(std::max(1, 1000 / std::max(1, g.kbRate)));
    }
    static Clock::time_point lastColorCheck{};  // a stat per tick was a syscall per frame while scrolling/typing
    if (now - lastColorCheck >= std::chrono::milliseconds(750)) {
        lastColorCheck = now;
        if (mtimeOf(colorsPath()) != g_colorsStamp) { loadColors(); g.mdLayRev = ~0ull; g.dirty = true; }
    }
    if (g.band.step() | g.sideBand.step()) g.dirty = true;
    if (g.selecting && g.dialog == Dlg::None) {
        const double edge = 28, speed = 16;
        const double above = g.textRect.y + edge - g.py, below = g.py - (g.textRect.y + g.textRect.h - edge);
        t3::Doc& d = doc();
        if (above > 0) d.scrollY = std::max(0.0, d.scrollY - speed * std::min(1.0, above / edge));
        else if (below > 0) d.scrollY = std::min(g.scrollMaxY, d.scrollY + speed * std::min(1.0, below / edge));
        if (above > 0 || below > 0) { d.scrollTarget = d.scrollY; d.cur = posAt(g.px, g.py); g.dirty = true; }
    }
    if (g.presenting && g.presTrans < 1.0) {
        g.presTrans = std::min(1.0, std::chrono::duration<double>(now - g.presTransStart).count() / 0.22);
        g.dirty = true;
    }
    if (!g.toast.empty() && std::chrono::duration<double>(now - g.toastAt).count() > 4) { g.toast.clear(); g.dirty = true; }  // repaint only to expire it, not at 10 fps while shown
    {
        const bool blink = !(g.vim.enabled && g.vim.mode == t3::VimMode::Insert);
        const bool on = !blink || (std::chrono::duration_cast<std::chrono::milliseconds>(now - g.caretReset).count() / 530 % 2 == 0);
        if (on != g.caretOn) { g.caretOn = on; g.dirty = true; }
    }
    {
        static Clock::time_point lastBackup{};
        if (now - lastBackup >= std::chrono::seconds(2)) {
            bool needs = false;
            for (const auto& d : g.docs) if (d->modified) { needs = true; break; }
            if (needs) { saveSession(); lastBackup = now; }
        }
    }
}

int pollTimeoutBase() {
    if (g.presenting && g.presTrans < 1.0) return 16;
    if (g.band.busy() || g.sideBand.busy() || g.selecting) return 16;
    if (std::fabs(doc().scrollTarget - doc().scrollY) > 0.5) return 16;
    if (!g.toast.empty()) return 100;
    return 140;
}

int pollTimeout() {
    int t = pollTimeoutBase();
    if (g.repeatKey) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(g.repeatAt - Clock::now()).count();
        t = std::min<int>(t, static_cast<int>(std::max<long long>(1, left)));
    }
    return t;
}

void teardown() {
    for (auto& kv : g.mdImages) destroyMdImg(kv.second);
    g.mdImages.clear();
    g.mdImageBytes = 0;
    if (g.cursorDev) wp_cursor_shape_device_v1_destroy(g.cursorDev);
    if (g.frameCallback) wl_callback_destroy(g.frameCallback);
    if (g.toplevel) xdg_toplevel_destroy(g.toplevel);
    if (g.xsurface) xdg_surface_destroy(g.xsurface);
    hidpi::detach(g.scale);
    if (g.surface) wl_surface_destroy(g.surface);
    for (auto& b : g.buffers) b.clear();
    if (g.display) { wl_display_flush(g.display); wl_display_disconnect(g.display); }
    if (g.composeState) xkb_compose_state_unref(g.composeState);
    if (g.composeTable) xkb_compose_table_unref(g.composeTable);
    if (g.xkbState) xkb_state_unref(g.xkbState);
    if (g.xkbMap) xkb_keymap_unref(g.xkbMap);
    if (g.xkbCtx) xkb_context_unref(g.xkbCtx);
}

volatile sig_atomic_t g_term = 0;
void onTermSignal(int) { g_term = 1; }

int run(int argc, char** argv) {
    const std::string cfg = readFile(configPath());
    std::string mat, style, scale;
    if (jsonValue(cfg, "iconScale", scale) && !scale.empty()) g_iconScale = std::clamp(std::atoi(scale.c_str()), 60, 150);
    if (jsonValue(cfg, "iconStyle", style)) g_iconStyle = style == "line-duotone" ? "line-duotone" : "filled-color";
    applyShellFont(fontFamilyFromConfig(dataDir() + "/config.json"), fontWeightFromConfig(dataDir() + "/config.json", "fontWeightText", 450), fontWeightFromConfig(dataDir() + "/config.json", "fontWeightTitle", 550));
    loadColors();
    loadSettings();
    if (handOffToRunning(argc, argv)) return 0;
    if (!connectWayland()) return 1;
    listenForHandOffs();
    g.xkbCtx = g.xkbCtx ? g.xkbCtx : xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    {
        const char* loc = std::getenv("LC_ALL");
        if (!loc || !*loc) loc = std::getenv("LC_CTYPE");
        if (!loc || !*loc) loc = std::getenv("LANG");
        g.composeTable = xkb_compose_table_new_from_locale(g.xkbCtx, loc && *loc ? loc : "C", XKB_COMPOSE_COMPILE_NO_FLAGS);
        if (g.composeTable) g.composeState = xkb_compose_state_new(g.composeTable, XKB_COMPOSE_STATE_NO_FLAGS);
    }
    cairo_surface_t* dummy = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    cairo_t* dcr = mkcr(dummy);
    g_measure = pango_cairo_create_layout(dcr);
    measureFont();

    int wake[2];
    if (pipe2(wake, O_CLOEXEC | O_NONBLOCK) < 0) return 1;
    g_wakeFd = wake[1];
    g.docs.push_back(std::make_shared<t3::Doc>());
    if (g.restoreSession) { restoreSession(); saveSession(); }
    for (int i = 1; i < argc; i++) openPath(argv[i]);
    if (!doc().path.empty()) followActiveFile();
    else {
        std::string initDir = homeDir();
        std::error_code ec;
        if (!initDir.empty() && fs::is_directory(initDir, ec)) {
            g.sideRoots = {initDir};
            g.sideSelDir = initDir;
            g.activeVaultPath = initDir;
        } else {
            g.sideRoots.clear();
            g.sideSelDir.clear();
        }
        readSideDir();
    }

    std::signal(SIGTERM, onTermSignal);
    std::signal(SIGINT, onTermSignal);
    std::signal(SIGHUP, onTermSignal);
    std::signal(SIGPIPE, SIG_IGN);
    while (g.running && !g_term) {
        while (wl_display_prepare_read(g.display) != 0) wl_display_dispatch_pending(g.display);
        wl_display_flush(g.display);
        pollfd fds[] = {{wl_display_get_fd(g.display), POLLIN, 0}, {wake[0], POLLIN, 0}, {g_listenFd, POLLIN, 0}};
        if (poll(fds, 3, pollTimeout()) < 0 && errno != EINTR) { wl_display_cancel_read(g.display); break; }
        if (fds[0].revents & POLLIN) wl_display_read_events(g.display);
        else wl_display_cancel_read(g.display);
        wl_display_dispatch_pending(g.display);
        if (fds[0].revents & (POLLERR | POLLHUP)) break;
        if (fds[1].revents & POLLIN) { char junk[64]; while (read(wake[0], junk, sizeof junk) > 0) {} g.dirty = true; }
        if (fds[2].revents & POLLIN) acceptHandOffs();
        tick();
        if (g.dirty) render();
    }
    saveSession();
    if (g_listenFd >= 0) { close(g_listenFd); unlink(socketPath().c_str()); }
    teardown();
    g_object_unref(g_measure);
    cairo_destroy(dcr);
    cairo_surface_destroy(dummy);
    return 0;
}
