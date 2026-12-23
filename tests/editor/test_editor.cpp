// Text: the highlighter and the document, without a window. `meson test -C build`.
#include <cstdio>
#include <cstdlib>
#include <fstream>

#include "../../src/editor/document.h"
#include "../../src/editor/markdown.h"
#include "../../src/editor/vim.h"
#include "../../src/gui/trash.h"
#include "../../src/vaults.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

using namespace t3;

static std::vector<uint8_t> tok(const char* lang, const std::string& line, LineState* st = nullptr) {
    std::vector<uint8_t> out;
    LineState in = st ? *st : LineState{};
    const LineState next = highlightLine(languages().at(lang), line, in, out);
    if (st) *st = next;
    return out;
}

static int T(const std::vector<uint8_t>& v, size_t i) { return i < v.size() ? v[i] : 255; }

static void testSyntax() {
    auto c = tok("cpp", "int x = 42; // note");
    CHECK(T(c, 0) == TType);       // int
    CHECK(T(c, 8) == TNumber);     // 42
    CHECK(T(c, 13) == TComment);   // // note
    c = tok("cpp", "return \"a // b\";");
    CHECK(T(c, 0) == TKeyword && T(c, 8) == TString);  // the // inside a string is not a comment
    c = tok("c", "#include <stdio.h>");
    CHECK(T(c, 0) == TPreproc && T(c, 10) == TString);
    LineState st;
    tok("cpp", "/* start", &st);
    CHECK(st.mode == MBlockComment);
    c = tok("cpp", "end */ int", &st);
    CHECK(T(c, 0) == TComment && T(c, 7) == TType && st.mode == MNormal);
    st = {};
    c = tok("python", "s = \"\"\"text", &st);
    CHECK(st.mode == MTripleDouble && T(c, 4) == TString);
    c = tok("python", "more\"\"\" + 1", &st);
    CHECK(st.mode == MNormal && T(c, 0) == TString && T(c, 10) == TNumber);
    c = tok("python", "def run(x):");
    CHECK(T(c, 0) == TKeyword && T(c, 4) == TFunction);
    st = {};
    tok("lua", "--[[ long", &st);
    CHECK(st.mode == MLuaComment);
    tok("lua", "]] x = 1", &st);
    CHECK(st.mode == MNormal);
    c = tok("json", "  \"key\": \"value\", \"n\": 3");
    CHECK(T(c, 2) == TAttr && T(c, 9) == TString && T(c, 23) == TNumber);
    c = tok("rust", "fn f<'a>(x: &'a str) {");
    CHECK(T(c, 0) == TKeyword);  // a lifetime does not swallow the line
    c = tok("markdown", "# Title");
    CHECK(T(c, 0) == THeading);
    c = tok("diff", "+added");
    CHECK(T(c, 0) == TAdded);
    CHECK(&detectLanguage("/x/main.cpp", "") == &languages().at("cpp"));
    CHECK(&detectLanguage("/x/Makefile", "") == &languages().at("make"));
    CHECK(&detectLanguage("/x/run", "#!/usr/bin/env python3") == &languages().at("python"));
    CHECK(&detectLanguage("/x/unknown.zzz", "") == &languages().at("plain"));
    CHECK(tok("cpp", std::string(5000, 'a')).size() == 5000);  // a huge line is left alone
}

static void testEditing() {
    Doc d;
    d.insertText("hello");
    CHECK(d.lines[0] == "hello" && d.cur == (Pos{0, 5}));
    d.insertText("\nworld");
    CHECK(d.lineCount() == 2 && d.lines[1] == "world");
    d.setCursor({0, 5}, false);
    d.replaceRange({0, 5}, {1, 0}, " ");
    CHECK(d.lineCount() == 1 && d.lines[0] == "hello world");
    CHECK(d.textRange({0, 6}, {0, 11}) == "world");
    d.setCursor({0, 0}, false);
    d.setCursor({0, 5}, true);
    CHECK(d.selectedText() == "hello");
    d.deleteSelection();
    CHECK(d.lines[0] == " world");
    CHECK(d.undo());
    CHECK(d.lines[0] == "hello world");
    CHECK(d.redo());
    CHECK(d.lines[0] == " world");
    // typing in a row is one undo step
    Doc t;
    for (char ch : std::string("abc")) t.insertText(std::string(1, ch), 1);
    CHECK(t.lines[0] == "abc");
    t.undo();
    CHECK(t.lines[0].empty());
    // multi-byte characters move and delete as one
    Doc u;
    u.insertText("aéb");
    u.setCursor({0, 3}, false);
    u.backspace(false);
    CHECK(u.lines[0] == "ab");
    CHECK(prevCol("aéb", 3) == 1 && nextCol("aéb", 1) == 3);
    // double-click word bounds (shared by the editor and the table cells)
    int a = 0, b = 0;
    wordBoundsAt("hello world", 7, a, b);
    CHECK(a == 6 && b == 11);
    wordBoundsAt("hello world", 1, a, b);
    CHECK(a == 0 && b == 5);
    wordBoundsAt("a+b", 1, a, b);
    CHECK(a == 1 && b == 2);
    wordBoundsAt("hi", 5, a, b);
    CHECK(a == 2 && b == 2);
}

static void testLines() {
    Doc d;
    d.lang = &languages().at("cpp");
    d.insertText("  if (x) {");
    d.newline();
    CHECK(d.lines[1] == "      " && d.cur.col == 6);  // indentation of the line plus a level
    Doc e;
    e.insertText("a\nb\nc");
    e.setCursor({0, 0}, false);
    e.setCursor({2, 1}, true);
    e.indentLines(false);
    CHECK(e.lines[0] == "    a" && e.lines[2] == "    c");
    e.undo();
    CHECK(e.lines[0] == "a" && e.lines[1] == "b" && e.lines[2] == "c");  // all the lines were one step
    e.lang = &languages().at("cpp");
    e.toggleComment();
    CHECK(e.lines[0] == "// a" && e.lines[2] == "// c");
    e.toggleComment();
    CHECK(e.lines[0] == "a");
    CHECK(visualColumn("\tx", 1) == 4 && colFromVisual("\tx", 4) == 1);
}

static void testFind() {
    Doc d;
    d.insertText("Foo bar\nfoo baz\nFOO");
    Pos p;
    CHECK(d.find("foo", false, {0, 0}, true, p) && p == (Pos{0, 0}));
    CHECK(d.find("foo", false, {0, 1}, true, p) && p == (Pos{1, 0}));
    CHECK(d.find("foo", true, {0, 0}, true, p) && p == (Pos{1, 0}));
    CHECK(d.find("foo", false, {1, 0}, false, p) && p == (Pos{0, 0}));
    CHECK(!d.find("zzz", false, {0, 0}, true, p));
    CHECK(d.countMatches("foo", false) == 3 && d.countMatches("foo", true) == 1);
    CHECK(d.replaceAll("foo", "x", false) == 3);
    CHECK(d.lines[0] == "x bar" && d.lines[2] == "x");
    d.undo();
    CHECK(d.lines[0] == "Foo bar" && d.lines[2] == "FOO");  // one step brings every one back
}

static void testFiles() {
    const std::string dir = std::string(std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/tmp") + "/text-test-" + std::to_string(getpid());
    mkdir(dir.c_str(), 0700);
    const std::string file = dir + "/a.txt";
    { std::ofstream f(file, std::ios::binary); f << "one\r\ntwo\r\n"; }
    Doc d;
    std::string err;
    CHECK(d.load(file, err));
    CHECK(d.crlf && d.lineCount() == 3 && d.lines[1] == "two" && d.lines[2].empty());
    d.insertText("x");
    CHECK(d.modified && d.save("", err));
    std::ifstream in(file, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    CHECK(ss.str() == "xone\r\ntwo\r\n");  // the line endings of the file are kept
    { std::ofstream f(dir + "/bad.txt", std::ios::binary); f << "ok \xff\xfe end"; }
    Doc b;
    CHECK(b.load(dir + "/bad.txt", err) && b.readOnly);
    CHECK(!b.save("", err));
    { std::ofstream f(dir + "/bin.dat", std::ios::binary); f.write("ab\0cd", 5); }
    Doc n;
    CHECK(!n.load(dir + "/bin.dat", err));
    CHECK(!n.load(dir + "/missing", err));
    unlink(file.c_str()); unlink((dir + "/bad.txt").c_str()); unlink((dir + "/bin.dat").c_str()); rmdir(dir.c_str());
}

static void testMarkdown() {
    // Presentation frontmatter detection
    {
        std::vector<std::string> lines = {
            "---", "title: \"Hello Deck\"", "author: Ada # lead", "theme: dark", "transition: fade", "presentation: true", "---",
            "# Slide 1", "Body", "---", "# Slide 2", "```md", "---", "```", "After fence", "---", "Slide 3"
        };
        const PresMeta pm = parsePresentationMeta(lines);
        CHECK(pm.hasFrontmatter && pm.fmEndLine == 6 && pm.valid);
        CHECK(pm.title == "Hello Deck" && pm.author == "Ada" && pm.theme == "dark" && pm.transition == "fade");
        const auto slides = splitSlides(lines, pm);
        CHECK(slides.size() == 3);
        CHECK(slides[1].find("After fence") != std::string::npos);  // --- inside code fence must not split
    }
    {
        // Explicitly disabled frontmatter must NOT show Play button
        std::vector<std::string> off = {"---", "title: Draft", "theme: dark", "presentation: false", "---", "# Hi"};
        CHECK(!parsePresentationMeta(off).valid);
        // Non-presentation YAML frontmatter (e.g. blog post with title + date) must NOT enable presentation
        std::vector<std::string> blog = {"---", "title: Notes", "date: 2026-01-01", "---", "Hello"};
        const PresMeta bp = parsePresentationMeta(blog);
        CHECK(bp.hasFrontmatter && !bp.valid);
        // Unclosed frontmatter is ignored
        std::vector<std::string> unclosed = {"---", "title: Oops", "presentation: true"};
        CHECK(!parsePresentationMeta(unclosed).hasFrontmatter);
        // Implicit presentation when title + theme/transition are present
        std::vector<std::string> implicit = {"---", "title: Talk", "theme: accent", "---", "# Intro"};
        CHECK(parsePresentationMeta(implicit).valid);
        // Generated Create Slides template has valid frontmatter and 3 slides
        Doc tplDoc;
        tplDoc.insertText(mdSlidesTemplate(), 0);
        const PresMeta tpm = parsePresentationMeta(tplDoc.lines);
        CHECK(tpm.hasFrontmatter && tpm.valid && tpm.transition == "fade");
        CHECK(splitSlides(tplDoc.lines, tpm).size() == 3);
    }
    // Headings & rules & fences
    {
        size_t start = 0;
        CHECK(mdHeadingLevel("## Sub", &start) == 2 && start == 3);
        CHECK(mdHeadingLevel("#NoSpace") == 0);
        CHECK(mdIsRuleLine("---") && mdIsRuleLine("* * *") && !mdIsRuleLine("--"));
        char ch = 0; std::string lang;
        CHECK(mdIsFenceLine("```cpp", &ch, &lang) && ch == '`' && lang == "cpp");
    }
    // Images
    {
        std::string alt, path;
        CHECK(mdParseImageLine("![Logo](assets/logo.png)", alt, path) && alt == "Logo" && path == "assets/logo.png");
        CHECK(mdParseImageLine("![Shot](img.png \"Caption\")", alt, path) && path == "img.png");
        CHECK(!mdParseImageLine("text ![a](b.png)", alt, path));
    }
    // Tables + round-trip serializer
    {
        std::vector<std::string> tblLines = {"| A | B | C |", "| :--- | :---: | ---: |", "| 1 | a\\|b | 3 |", ""};
        MdTable tbl;
        CHECK(mdParseTableAt(tblLines, 0, tbl));
        CHECK(tbl.startLine == 0 && tbl.endLine == 2);
        CHECK(tbl.header.size() == 3 && tbl.aligns[0] == 0 && tbl.aligns[1] == 1 && tbl.aligns[2] == 2);
        CHECK(tbl.rows.size() == 1 && tbl.rows[0][1] == "a|b");
        const std::string ser = mdFormatTable(tbl);
        CHECK(ser == "| A | B | C |\n| --- | :---: | ---: |\n| 1 | a\\|b | 3 |");
        mdTableInsertRow(tbl, 0);
        CHECK(tbl.rows.size() == 2 && tbl.rows[0].size() == 3 && tbl.rows[0][0].empty());
        mdTableInsertCol(tbl, 1);
        CHECK(tbl.header.size() == 4 && tbl.header[1] == "Column" && tbl.rows[1].size() == 4);
        CHECK(mdTableDeleteRow(tbl, 0) && tbl.rows.size() == 1);
        CHECK(mdTableDeleteCol(tbl, 1) && tbl.header.size() == 3);
        CHECK(!mdTableDeleteCol(tbl, 0) || tbl.header.size() == 2);
        CHECK(mdTableDeleteCol(tbl, 0) && tbl.header.size() == 1);
        CHECK(!mdTableDeleteCol(tbl, 0));  // never delete the last remaining column
        // Structural table edit via Doc::replaceRange is cleanly undoable in one step.
        Doc td;
        td.lines = {"| H1 | H2 |", "| --- | --- |", "| a | b |"};
        MdTable dt;
        CHECK(mdParseTableAt(td.lines, 0, dt));
        mdTableInsertRow(dt, 1);
        td.replaceRange({dt.startLine, 0}, {dt.endLine, static_cast<int>(td.lines[dt.endLine].size())}, mdFormatTable(dt), true, 0);
        CHECK(td.lineCount() == 4);
        CHECK(td.undo() && td.lineCount() == 3 && td.lines[2] == "| a | b |");
        CHECK(td.redo() && td.lineCount() == 4);
    }
    // Table columns shrink to fit the view, never below the floor (then the table scrolls).
    {
        auto fitted = mdFitTableCols({300, 200, 100}, 400, 56);
        double sum = 0;
        for (double w : fitted) sum += w;
        CHECK(sum <= 400.01);
        CHECK(fitted[0] > fitted[1] && fitted[1] > fitted[2]);  // the widest column gives the most
        CHECK(mdFitTableCols({100, 100}, 500, 56) == std::vector<double>({100, 100}));
        fitted = mdFitTableCols({1000, 30}, 80, 56);
        CHECK(fitted[0] == 56 && fitted[1] == 30);  // floor reached: the table scrolls instead
    }
    // Inline live-preview mapping: hidden, all-revealed, element-level cursorCol reveal, ==highlight==, and exact heading/list/quote offsets
    {
        const std::string raw = "hi **bold** [lnk](https://x.io) `c` ~~no~~ ==hl== *it*";
        std::string out; std::vector<int> map; std::vector<InlineSpan> spans;
        mdFormatInlineMapped(raw, 0, raw.size(), out, map, spans, false, -1);
        CHECK(out == "hi bold lnk c no hl it");
        CHECK(map.size() == out.size());
        CHECK(map[3] == 5);  // 'b' of bold maps back to byte 5 in raw
        bool sawHl = false;
        for (const auto& sp : spans) if (sp.kind == InlineKind::Highlight && out.substr(sp.start, sp.end - sp.start) == "hl") sawHl = true;
        CHECK(sawHl);
        // Cursor inside ==hl== reveals ONLY ==...== delimiters!
        out.clear(); map.clear(); spans.clear();
        mdFormatInlineMapped(raw, 0, raw.size(), out, map, spans, false, 46);
        CHECK(out == "hi bold lnk c no ==hl== it");
        out.clear(); map.clear(); spans.clear();
        mdFormatInlineMapped(raw, 0, raw.size(), out, map, spans, true);
        CHECK(out == raw);
        CHECK(map[5] == 5);
        // Element-level: cursor inside **bold** reveals ONLY **...**, keeping link/code/strike/highlight/italic rendered!
        out.clear(); map.clear(); spans.clear();
        mdFormatInlineMapped(raw, 0, raw.size(), out, map, spans, false, 6);
        CHECK(out == "hi **bold** lnk c no hl it");
        // Heading / list / blockquote / checkbox exact raw offset regression test (must NOT double-add prefix offset!)
        const std::string h = "## Title";
        size_t hs = 0;
        CHECK(mdHeadingLevel(h, &hs) == 2 && hs == 3);
        out.clear(); map.clear(); spans.clear();
        mdFormatInlineMapped(h, hs, h.size(), out, map, spans, false, -1);
        CHECK(out == "Title" && map[0] == 3 && map[2] == 5 && map[4] == 7);
        const std::string cb = "- [x] Done";
        out.clear(); map.clear(); spans.clear();
        mdFormatInlineMapped(cb, 6, cb.size(), out, map, spans, false, -1);
        CHECK(out == "Done" && map[0] == 6 && map[3] == 9);
    }
    // Sidebar filename & path safety validation
    {
        CHECK(validEntryName("notes.md") && validEntryName("src"));
        CHECK(!validEntryName("") && !validEntryName("  ") && !validEntryName(".") && !validEntryName("..") && !validEntryName("a/b"));
        CHECK(mdIsSameOrSubdir("/a/foo", "/a/foo"));
        CHECK(mdIsSameOrSubdir("/a/foo", "/a/foo/bar"));
        CHECK(!mdIsSameOrSubdir("/a/foo", "/a/foobar"));
        CHECK(!mdIsSameOrSubdir("/a/foo", "/a/other"));
        std::string ext;
        CHECK(mdSplitExtStem("note.md", false, ext) == "note" && ext == ".md");
        CHECK(mdSplitExtStem(".env", false, ext) == ".env" && ext.empty());
        CHECK(mdSplitExtStem("v1.0", true, ext) == "v1.0" && ext.empty());
    }
    // Indentation detection
    {
        Doc s2; s2.lines = {"fn a() {", "  x();", "  y();", "}"}; s2.detectIndent();
        CHECK(!s2.useTabs && s2.indentWidth == 2);
        Doc s4; s4.lines = {"fn a() {", "    x();", "    y();", "}"}; s4.detectIndent();
        CHECK(!s4.useTabs && s4.indentWidth == 4);
        Doc tb; tb.lines = {"fn a() {", "\tx();", "\ty();", "}"}; tb.detectIndent();
        CHECK(tb.useTabs);
    }
}

static void testVaultsAndTrash() {
    const std::string base = std::string(std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/tmp") + "/rei-vt-" + std::to_string(getpid());
    const std::string vdir = base + "/myvault";
    std::filesystem::create_directories(vdir);

    // Vaults persistence round-trip & empty Markdown creation
    {
        const std::string store = base + "/notes-vaults.txt";
        std::vector<reivaults::Vault> vs;
        std::string active;
        CHECK(reivaults::add(vs, vdir));
        CHECK(!reivaults::add(vs, vdir));  // dedupe
        active = reivaults::canonicalDir(vdir);
        CHECK(reivaults::rename(vs, vdir, "Work"));
        CHECK(reivaults::save(store, vs, active));
        std::vector<reivaults::Vault> loaded;
        std::string loadedAct;
        reivaults::load(store, loaded, loadedAct);
        CHECK(loaded.size() == 1 && loaded[0].name == "Work" && loadedAct == active);
        std::string p1, p2, err;
        CHECK(reivaults::createEmptyMarkdown(vdir, p1, err));
        CHECK(reivaults::createEmptyMarkdown(vdir, p2, err));
        CHECK(p1 != p2 && std::filesystem::exists(p1) && std::filesystem::exists(p2));
        CHECK(reivaults::remove(loaded, vdir, loadedAct));
        CHECK(loaded.empty() && std::filesystem::is_directory(vdir));  // remove never deletes files
    }

    // XDG Trash (isolated via XDG_DATA_HOME)
    {
        const char* prev = std::getenv("XDG_DATA_HOME");
        const std::string keep = prev ? prev : "";
        const std::string xdg = base + "/xdg";
        setenv("XDG_DATA_HOME", xdg.c_str(), 1);
        const std::string f = vdir + "/note.md";
        { std::ofstream out(f); out << "hello"; }
        std::string err;
        CHECK(reitrash::moveToTrash(f, err));
        CHECK(!std::filesystem::exists(f));
        CHECK(std::filesystem::exists(xdg + "/Trash/files/note.md"));
        CHECK(std::filesystem::exists(xdg + "/Trash/info/note.md.trashinfo"));
        if (prev) setenv("XDG_DATA_HOME", keep.c_str(), 1);
        else unsetenv("XDG_DATA_HOME");
    }

    std::error_code ec;
    std::filesystem::remove_all(base, ec);
}

// Feeds printable keys (and \x1b for Escape) through the Vim engine.
// In Insert mode text goes in the way the editor does it: the chord check, then insertText.
static void vimKeys(VimState& v, Doc& d, const std::string& keys) {
    for (const char ch : keys) {
        if (v.mode == VimMode::Insert && ch != '\x1b') {
            const std::string text(1, ch);
            if (!v.tryInsertChord(d, text)) d.insertText(text, 1);
            continue;
        }
        uint32_t sym = static_cast<unsigned char>(ch);
        if (ch == '\x1b') sym = XKB_KEY_Escape;
        v.handleKey(d, sym, false, ch >= 'A' && ch <= 'Z', nullptr, nullptr);
    }
}

static Doc vimText(std::initializer_list<std::string> lines, Pos cur = {0, 0}) {
    Doc d;
    d.lines = lines;
    d.cur = d.anchor = d.clampPos(cur);
    return d;
}

static void testVimOps() {
    VimState v;
    v.enabled = true;

    // Operators compose with motions and counts.
    {
        Doc d = vimText({"one two three"});
        vimKeys(v, d, "dw");
        CHECK(d.lines[0] == "two three");
    }
    {
        Doc d = vimText({"one two three four"});
        vimKeys(v, d, "d2w");
        CHECK(d.lines[0] == "three four");
    }
    {
        Doc d = vimText({"one two three four"});
        vimKeys(v, d, "2dw");
        CHECK(d.lines[0] == "three four");
    }
    {
        Doc d = vimText({"a b c d e"});
        vimKeys(v, d, "2d2w");
        CHECK(d.lines[0] == "e");
    }
    {
        Doc d = vimText({"one two"});
        vimKeys(v, d, "de");
        CHECK(d.lines[0] == " two");
    }
    {
        Doc d = vimText({"one two"});
        vimKeys(v, d, "d$");
        CHECK(d.lines[0].empty());
    }
    {
        Doc d = vimText({"one two"}, {0, 4});
        vimKeys(v, d, "d0");
        CHECK(d.lines[0] == "two");
    }
    // "dw" on the last word of a line keeps the line break (Vim's exclusive-motion rule).
    {
        Doc d = vimText({"foo bar", "baz"}, {0, 4});
        vimKeys(v, d, "dw");
        CHECK(d.lines[0] == "foo " && d.lineCount() == 2 && d.lines[1] == "baz");
    }
    // dd and counts, and one undo step per change.
    {
        Doc d = vimText({"a", "b", "c"}, {1, 0});
        vimKeys(v, d, "dd");
        CHECK(d.lineCount() == 2 && d.lines[0] == "a" && d.lines[1] == "c");
        vimKeys(v, d, "u");
        CHECK(d.lineCount() == 3 && d.lines[1] == "b");
    }
    {
        Doc d = vimText({"a", "b", "c", "d"});
        vimKeys(v, d, "2dd");
        CHECK(d.lineCount() == 2 && d.lines[0] == "c" && d.lines[1] == "d");
    }
    {
        Doc d = vimText({"a", "b"}, {1, 0});
        vimKeys(v, d, "dd");
        CHECK(d.lineCount() == 1 && d.lines[0] == "a");  // the last line goes away, not just its text
    }
    {
        Doc d = vimText({"foo", "", "bar"}, {1, 0});
        vimKeys(v, d, "dw");
        CHECK(d.lineCount() == 2 && d.lines[0] == "foo" && d.lines[1] == "bar");
    }

    // cw is ce on a word, and c2w is not; ciw and ci( change inside objects.
    {
        Doc d = vimText({"one two"});
        vimKeys(v, d, "cwX\x1b");
        CHECK(d.lines[0] == "X two" && v.mode == VimMode::Normal);
    }
    {
        Doc d = vimText({"one two three"});
        vimKeys(v, d, "c2wX\x1b");
        CHECK(d.lines[0] == "X three");
    }
    {
        Doc d = vimText({"one two"}, {0, 2});
        vimKeys(v, d, "ciwX\x1b");
        CHECK(d.lines[0] == "X two");
    }
    {
        Doc d = vimText({"a (b c) d"}, {0, 4});
        vimKeys(v, d, "ci(X\x1b");
        CHECK(d.lines[0] == "a (X) d");
    }
    {
        Doc d = vimText({"a (b", " c) d"}, {0, 4});
        vimKeys(v, d, "di(");
        CHECK(d.lineCount() == 1 && d.lines[0] == "a () d");
    }

    // Quotes: inner, around (with the whitespace), and from outside the string.
    {
        Doc d = vimText({"say \"hi there\" now"});
        vimKeys(v, d, "di\"");
        CHECK(d.lines[0] == "say \"\" now");
    }
    {
        Doc d = vimText({"say \"hi there\" now"});
        vimKeys(v, d, "da\"");
        CHECK(d.lines[0] == "say now");
    }
    {
        Doc d = vimText({"a 'b' c"});
        vimKeys(v, d, "di'");
        CHECK(d.lines[0] == "a '' c");
    }
    {
        Doc d = vimText({"no quotes here"});
        vimKeys(v, d, "di\"");
        CHECK(d.lines[0] == "no quotes here");
    }

    // Paragraph objects and motions.
    {
        Doc d = vimText({"p1", "p2", "", "p3"});
        vimKeys(v, d, "dap");
        CHECK(d.lineCount() == 1 && d.lines[0] == "p3");
    }
    {
        Doc d = vimText({"p1", "p2", "", "p3"});
        vimKeys(v, d, "yap");
        CHECK(d.lineCount() == 4 && v.yank == "p1\np2\n\n" && v.yankLinewise);
    }
    {
        Doc d = vimText({"p1", "p2", "", "p3"});
        vimKeys(v, d, "}");
        CHECK(d.cur.line == 2);
        vimKeys(v, d, "{");
        CHECK(d.cur.line == 0);
    }
    {
        Doc d = vimText({"p1", "p2", "", "p3"}, {3, 0});
        vimKeys(v, d, "{");
        CHECK(d.cur.line == 2);  // the blank line above the paragraph
        vimKeys(v, d, "{");
        CHECK(d.cur.line == 0);
    }

    // Sentence motion and object.
    {
        Doc d = vimText({"One. Two. Three."});
        vimKeys(v, d, ")");
        CHECK(d.cur == (Pos{0, 5}));
        vimKeys(v, d, ")");
        CHECK(d.cur == (Pos{0, 10}));
        vimKeys(v, d, "(");
        CHECK(d.cur == (Pos{0, 5}));
    }
    {
        Doc d = vimText({"One. Two. Three."});
        vimKeys(v, d, "dis");
        CHECK(d.lines[0] == " Two. Three.");
    }

    // Character find, ; and , and find as an operator target.
    {
        Doc d = vimText({"a-b-c-d"});
        vimKeys(v, d, "f-");
        CHECK(d.cur == (Pos{0, 1}));
        vimKeys(v, d, ";");
        CHECK(d.cur == (Pos{0, 3}));
        vimKeys(v, d, ",");
        CHECK(d.cur == (Pos{0, 1}));
    }
    {
        Doc d = vimText({"ab-cd"});
        vimKeys(v, d, "df-");
        CHECK(d.lines[0] == "cd");
    }
    {
        Doc d = vimText({"ab-cd"});
        vimKeys(v, d, "dt-");
        CHECK(d.lines[0] == "-cd");
    }
    {
        Doc d = vimText({"a-b"});
        vimKeys(v, d, "dt-");  // t next to the target still lets the operator take the cursor char
        CHECK(d.lines[0] == "-b");
    }

    // r, s, D, C, S, A, I, o, O, J.
    {
        Doc d = vimText({"abc"});
        vimKeys(v, d, "2rX");
        CHECK(d.lines[0] == "XXc" && d.cur == (Pos{0, 1}));
    }
    {
        Doc d = vimText({"héllo"});
        vimKeys(v, d, "lrX");
        CHECK(d.lines[0] == "hXllo");
    }
    {
        Doc d = vimText({"ab"}, {0, 1});
        vimKeys(v, d, "5rX");
        CHECK(d.lines[0] == "ab");
    }
    {
        Doc d = vimText({"abc"});
        vimKeys(v, d, "sX\x1b");
        CHECK(d.lines[0] == "Xbc");
    }
    {
        Doc d = vimText({"abc"});
        vimKeys(v, d, "2sXY\x1b");
        CHECK(d.lines[0] == "XYc");
    }
    {
        Doc d = vimText({"abc def"}, {0, 4});
        vimKeys(v, d, "D");
        CHECK(d.lines[0] == "abc ");
    }
    {
        Doc d = vimText({"abc def"}, {0, 4});
        vimKeys(v, d, "CX\x1b");
        CHECK(d.lines[0] == "abc X");
    }
    {
        Doc d = vimText({"  abc"});
        vimKeys(v, d, "SX\x1b");
        CHECK(d.lines[0] == "X");
    }
    {
        Doc d = vimText({"abc"}, {0, 1});
        vimKeys(v, d, "A!\x1b");
        CHECK(d.lines[0] == "abc!");
        vimKeys(v, d, "I>\x1b");
        CHECK(d.lines[0] == ">abc!");
    }
    {
        Doc d = vimText({"ab"});
        vimKeys(v, d, "oX\x1b");
        CHECK(d.lineCount() == 2 && d.lines[1] == "X");
        vimKeys(v, d, "OY\x1b");
        CHECK(d.lineCount() == 3 && d.lines[1] == "Y" && d.lines[2] == "X");
    }
    {
        Doc d = vimText({"a", "b"});
        vimKeys(v, d, "J");
        CHECK(d.lineCount() == 1 && d.lines[0] == "a b");
    }
    {
        Doc d = vimText({"a", "b", "c"});
        vimKeys(v, d, "3J");
        CHECK(d.lineCount() == 1 && d.lines[0] == "a b c");
    }

    // Paste: linewise below/above, charwise after/before the cursor.
    {
        Doc d = vimText({"one", "two"});
        vimKeys(v, d, "yy");
        CHECK(v.yank == "one\n" && v.yankLinewise);
        vimKeys(v, d, "p");
        CHECK(d.lineCount() == 3 && d.lines[1] == "one" && d.lines[2] == "two");
        vimKeys(v, d, "u");
        CHECK(d.lineCount() == 2);
    }
    {
        Doc d = vimText({"ab"});
        vimKeys(v, d, "yl");   // yank "a"
        CHECK(v.yank == "a" && !v.yankLinewise);
        vimKeys(v, d, "lP");   // before 'b'
        CHECK(d.lines[0] == "aab");
    }

    // x/X, counts and no line join.
    {
        Doc d = vimText({"abcdef"});
        vimKeys(v, d, "2x");
        CHECK(d.lines[0] == "cdef");
        vimKeys(v, d, ".");
        CHECK(d.lines[0] == "ef");
    }
    {
        Doc d = vimText({"ab"}, {0, 1});
        vimKeys(v, d, "x");
        CHECK(d.lineCount() == 1 && d.lines[0] == "a");
        vimKeys(v, d, "lX");
        CHECK(d.lines[0].empty());
    }

    // Undo and redo of a whole change (delete + insert are one step).
    {
        Doc d = vimText({"one two"});
        vimKeys(v, d, "cwX\x1b");
        CHECK(d.lines[0] == "X two");
        vimKeys(v, d, "u");
        CHECK(d.lines[0] == "one two");
        v.handleKey(d, XKB_KEY_r, true, false, nullptr, nullptr);
        CHECK(d.lines[0] == "X two");
    }
    // Multi-edit commands are one undo step too.
    {
        Doc d = vimText({"a", "b", "c"});
        vimKeys(v, d, "3J");
        CHECK(d.lineCount() == 1);
        vimKeys(v, d, "u");
        CHECK(d.lineCount() == 3);
    }
    {
        Doc d = vimText({"a", "b"});
        vimKeys(v, d, ">>");
        CHECK(d.lines[0] == "    a" && d.lines[1] == "b");
        vimKeys(v, d, "u");
        CHECK(d.lines[0] == "a" && d.lines[1] == "b");
    }
    {
        Doc d = vimText({"a", "b"});
        vimKeys(v, d, ">j");
        CHECK(d.lines[0] == "    a" && d.lines[1] == "    b");
    }

    // Dot repeat.
    {
        Doc d = vimText({"a b c"});
        vimKeys(v, d, "dw");
        CHECK(d.lines[0] == "b c");
        vimKeys(v, d, ".");
        CHECK(d.lines[0] == "c");
    }
    {
        Doc d = vimText({"a b c"});
        vimKeys(v, d, "cwX\x1b");
        CHECK(d.lines[0] == "X b c");
        vimKeys(v, d, "w.");
        CHECK(d.lines[0] == "X X c");
    }

    // Visual mode: motions, text objects, line mode, indent, yank, paste over.
    {
        Doc d = vimText({"abcdef"});
        vimKeys(v, d, "vll");
        CHECK(v.mode == VimMode::Visual && d.selectedText() == "ab");
        vimKeys(v, d, "d");
        CHECK(d.lines[0] == "cdef" && v.mode == VimMode::Normal);
    }
    {
        Doc d = vimText({"one two"}, {0, 4});
        vimKeys(v, d, "viwd");
        CHECK(d.lines[0] == "one ");
    }
    {
        Doc d = vimText({"a", "b", "c", "d"});
        vimKeys(v, d, "Vjd");
        CHECK(d.lineCount() == 2 && d.lines[0] == "c" && d.lines[1] == "d");
    }
    {
        Doc d = vimText({"a", "b"});
        vimKeys(v, d, "Vj>");
        CHECK(d.lines[0] == "    a" && d.lines[1] == "    b" && v.mode == VimMode::Normal);
    }
    {
        Doc d = vimText({"abc"});
        vimKeys(v, d, "v$y");
        CHECK(v.yank == "abc" && !v.yankLinewise);
    }
    {
        Doc d = vimText({"abc"});
        vimKeys(v, d, "yl");   // register "a"
        vimKeys(v, d, "v$p");  // paste over the whole line
        CHECK(d.lines[0] == "a");
    }

    // $ sits on the last character (Vim), and a visual paste with an empty register changes nothing.
    {
        Doc d = vimText({"abc"});
        vimKeys(v, d, "$");
        CHECK(d.cur == (Pos{0, 2}));
    }
    {
        Doc d = vimText({"abc"});
        v.yank.clear();
        v.yankLinewise = false;
        vimKeys(v, d, "viwp");
        CHECK(d.lines[0] == "abc" && v.mode == VimMode::Visual);
        vimKeys(v, d, "\x1b");
    }
    // Counts on changes and text objects.
    {
        Doc d = vimText({"one two three"});
        vimKeys(v, d, "c2wX\x1b");
        CHECK(d.lines[0] == "X three");
    }
    {
        Doc d = vimText({"a b c"});
        vimKeys(v, d, "d2aw");
        CHECK(d.lines[0] == "c");
    }

    // Bracket aliases and escaped quotes.
    {
        Doc d = vimText({"a (b) c"}, {0, 4});
        vimKeys(v, d, "dib");
        CHECK(d.lines[0] == "a () c");
    }
    {
        Doc d = vimText({"x [a b] y"}, {0, 5});
        vimKeys(v, d, "da[");
        CHECK(d.lines[0] == "x  y");
    }
    {
        Doc d = vimText({"say \"a \\\"b\\\" c\" end"});
        vimKeys(v, d, "di\"");
        CHECK(d.lines[0] == "say \"\" end");
    }
    {
        Doc d = vimText({"foo.bar baz"});
        vimKeys(v, d, "yiW");
        CHECK(v.yank == "foo.bar");
    }
    {
        Doc d = vimText({"p1", "p2", "", "p3"});
        vimKeys(v, d, "dip");
        CHECK(d.lines.back() == "p3" && d.lines[0].empty());
    }

    // UTF-8: word motion and deletion never split a character.
    {
        Doc d = vimText({"héllo wörld"});
        vimKeys(v, d, "dw");
        CHECK(d.lines[0] == "wörld");
    }
    {
        Doc d = vimText({"héllo"});
        vimKeys(v, d, "x");
        CHECK(d.lines[0] == "éllo");
        vimKeys(v, d, "x");
        CHECK(d.lines[0] == "llo");
    }
}

static void testVim() {
    Doc d;
    d.lines = {"  hello world", "second line", "third"};
    VimState v;
    // Disabled by default: never consumes keys.
    CHECK(!v.enabled);
    CHECK(!v.handleKey(d, XKB_KEY_j, false, false, nullptr, nullptr));

    v.enabled = true;
    CHECK(v.isBlockCursor());
    // Motions: l, w, b, 0, $, gg, G
    CHECK(v.handleKey(d, XKB_KEY_I, false, true, nullptr, nullptr));
    CHECK(v.mode == VimMode::Insert && !v.isBlockCursor() && d.cur == (Pos{0, 2}));  // first non-blank
    CHECK(v.handleKey(d, XKB_KEY_Escape, false, false, nullptr, nullptr));
    CHECK(v.mode == VimMode::Normal && d.cur == (Pos{0, 1}));
    CHECK(v.handleKey(d, XKB_KEY_A, false, true, nullptr, nullptr));
    CHECK(v.mode == VimMode::Insert && d.cur == (Pos{0, 13}));  // end of line
    // Zero-latency jk chord exits Insert mode and removes the 'j'.
    const auto t0 = VimState::Clock::now();
    CHECK(!v.tryInsertChord(d, "j", t0));
    d.insertText("j", 1);
    CHECK(v.tryInsertChord(d, "k", t0 + std::chrono::milliseconds(80)));
    CHECK(v.mode == VimMode::Normal && d.lines[0] == "  hello world");
    // kj chord too.
    CHECK(v.handleKey(d, XKB_KEY_A, false, true, nullptr, nullptr));
    CHECK(!v.tryInsertChord(d, "k", t0));
    d.insertText("k", 1);
    CHECK(v.tryInsertChord(d, "j", t0 + std::chrono::milliseconds(80)));
    CHECK(v.mode == VimMode::Normal && d.lines[0] == "  hello world");
    // gg / G / dd / p / u / Ctrl+r
    v.handleKey(d, XKB_KEY_G, false, true, nullptr, nullptr);
    CHECK(d.cur.line == 2);
    v.handleKey(d, XKB_KEY_g, false, false, nullptr, nullptr);
    v.handleKey(d, XKB_KEY_g, false, false, nullptr, nullptr);
    CHECK(d.cur == (Pos{0, 0}));
    v.handleKey(d, XKB_KEY_j, false, false, nullptr, nullptr);
    v.handleKey(d, XKB_KEY_d, false, false, nullptr, nullptr);
    v.handleKey(d, XKB_KEY_d, false, false, nullptr, nullptr);
    CHECK(d.lineCount() == 2 && d.lines[1] == "third");
    v.handleKey(d, XKB_KEY_p, false, false, nullptr, nullptr);
    CHECK(d.lineCount() == 3 && d.lines[2] == "second line");
    v.handleKey(d, XKB_KEY_u, false, false, nullptr, nullptr);
    CHECK(d.lineCount() == 2);
    v.handleKey(d, XKB_KEY_r, true, false, nullptr, nullptr);
    CHECK(d.lineCount() == 3);
    // Visual mode character-wise select + yank + delete
    v.handleKey(d, XKB_KEY_0, false, false, nullptr, nullptr);
    v.handleKey(d, XKB_KEY_v, false, false, nullptr, nullptr);
    v.handleKey(d, XKB_KEY_l, false, false, nullptr, nullptr);
    v.handleKey(d, XKB_KEY_l, false, false, nullptr, nullptr);
    CHECK(v.mode == VimMode::Visual && d.selectedText() == "se");
    v.handleKey(d, XKB_KEY_d, false, false, nullptr, nullptr);
    CHECK(v.mode == VimMode::Normal && v.yank == "se" && d.lines[2] == "cond line");
    // Vim `/` find and Ctrl+D / Ctrl+U half-page callbacks
    int finds = 0, halfSum = 0;
    CHECK(v.handleKey(d, XKB_KEY_slash, false, false, nullptr, nullptr, nullptr, [&] { finds++; }, [&](int dir) { halfSum += dir; }));
    CHECK(v.handleKey(d, XKB_KEY_d, true, false, nullptr, nullptr, nullptr, [&] { finds++; }, [&](int dir) { halfSum += dir; }));
    CHECK(v.handleKey(d, XKB_KEY_u, true, false, nullptr, nullptr, nullptr, [&] { finds++; }, [&](int dir) { halfSum += dir; }));
    CHECK(finds == 1 && halfSum == 0);
    // A table cell is one line: a scratch Doc edited by vim folds back with spaces for line breaks.
    {
        Doc vd;
        vd.lines = {"ab", "cd"};
        vd.cur = {1, 1};
        vd.anchor = {0, 1};
        std::string text = "stale";
        size_t cur = 0, anc = 0;
        VimState::foldToLine(vd, text, cur, anc);
        CHECK(text == "ab cd");
        CHECK(cur == 4 && anc == 1);
    }
}

int main() {
    testSyntax();
    testEditing();
    testLines();
    testFind();
    testFiles();
    testMarkdown();
    testVaultsAndTrash();
    testVim();
    testVimOps();
    if (failures) { std::fprintf(stderr, "%d checks failed\n", failures); return 1; }
    std::puts("editor: all checks passed");
    return 0;
}
