// Lightweight, optional Vim-style modal editing for Text.
// Operates directly on t3::Doc, Pos, selection, and undo/redo — no separate buffer.
// No Wayland/Cairo dependencies, so it is unit-tested directly by tests/editor/test_editor.cpp.
//
// The engine is a small state machine: Normal/Visual keys build a count and an optional
// operator, and every operator acts on a VimRange produced by a motion or a text object.
// That keeps one implementation of each command: "dw", "cw", "d2w", "di\"" and Visual "d"
// all delete through the same range.
#pragma once

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "document.h"

namespace t3 {

enum class VimMode { Normal, Insert, Visual, VisualLine };

// [a, b): a is the cursor side, b the end of the motion, so b may be before a.
// A linewise range runs a.line .. (the line before b.line). Inclusive adds b's character.
struct VimRange {
    Pos a, b;
    bool linewise = false;
    bool inclusive = false;
    bool valid = false;
};

struct VimState {
    using Clock = std::chrono::steady_clock;

    bool enabled = false;
    bool chords = true;          // configurable jk / kj insert-mode escape chords
    int chordMs = 250;
    VimMode mode = VimMode::Normal;
    char pending = 0;            // prefix key waiting for its second key ('g', 'f', 'r', 'i', ...)
    char lastInsertCh = 0;       // 'j' or 'k' for zero-latency jk / kj chord detection
    Clock::time_point lastInsertAt{};
    std::string yank;            // the unnamed register
    bool yankLinewise = false;   // whether `yank` is whole lines (paste below/above, not at the cursor)

    // The command being built up.
    int count = 0;              // count typed for the command in progress
    char op = 0;                // pending operator: d, c, y, > or <
    int opCount = 0;            // count typed before the operator (2d2w is 4 words)
    uint32_t lastFindCmd = 0;    // last f, F, t or T for ; and ,
    std::string lastFindChar;

    // Dot repeat: the last change as keys to replay, plus the text it inserted.
    bool changeValid = false;
    std::string changeKeys;
    int changeCount = 0;
    std::string changeInsert;
    bool changeInsertMode = false;
    bool replaying = false;

    // The insert session, so all of its edits are one undo step and one dot repeat.
    Pos insertStart;
    bool insertActive = false;
    size_t undoMark = 0;
    bool changeOpen = false;

    const char* modeLabel() const {
        switch (mode) {
            case VimMode::Insert: return "INSERT";
            case VimMode::Visual:
            case VimMode::VisualLine: return "VISUAL";
            default: return "NORMAL";
        }
    }
    bool isBlockCursor() const { return enabled && mode != VimMode::Insert; }

    void reset() {
        mode = VimMode::Normal;
        pending = 0;
        lastInsertCh = 0;
        count = 0;
        op = 0;
        opCount = 0;
        lastFindCmd = 0;
        lastFindChar.clear();
        changeValid = false;
        changeKeys.clear();
        changeCount = 0;
        changeInsert.clear();
        changeInsertMode = false;
        replaying = false;
        insertActive = false;
        changeOpen = false;
    }
    // Cancel an unfinished count/operator/prefix (focus moved, Escape, ...).
    void cancelPending() {
        pending = 0;
        op = 0;
        opCount = 0;
        count = 0;
        // A scratch buffer (a table cell) can go away mid-insert: drop the session
        // rather than merging undo groups of whatever document comes next.
        if (insertActive) {
            insertActive = false;
            changeOpen = false;
        }
    }

    // Folds a scratch Doc edited by the engine back into a one-line field (a table cell):
    // line breaks become spaces and the cursor and anchor are remapped onto the joined text.
    static void foldToLine(const Doc& d, std::string& text, size_t& cur, size_t& anc) {
        std::string joined;
        size_t c = 0, a = 0;
        for (int i = 0; i < d.lineCount(); i++) {
            if (i) joined += ' ';
            if (d.cur.line == i) c = joined.size() + static_cast<size_t>(std::max(0, d.cur.col));
            if (d.anchor.line == i) a = joined.size() + static_cast<size_t>(std::max(0, d.anchor.col));
            joined += d.lines[static_cast<size_t>(i)];
        }
        text.swap(joined);
        cur = std::min(c, text.size());
        anc = std::min(a, text.size());
    }

    static int firstNonBlank(const std::string& s) {
        size_t i = 0;
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) i++;
        return static_cast<int>(i);
    }

    // ---- the editor this engine drives -----------------------------------------------------------------------------------------------
    // Callbacks are optional: tests and the table-cell scratch buffer pass none.
    struct Ctx {
        Doc& d;
        const std::function<void(const std::string&)>& copy;
        const std::function<void()>& visible;
        const std::function<Pos(Pos, int)>& vertical;
        const std::function<void()>& find;
        const std::function<void(int)>& halfPage;
        const std::function<std::string(const Doc&, Pos, Pos, bool)>& visibleText;
        const std::function<std::pair<Pos,Pos>(const Doc&, Pos, Pos, bool)>& adjustDeleteRange;
    };

    // ---- UTF-8 aware navigation -----------------------------------------------------------------------------------------------------
    static int lineLen(const Doc& d, int line) { return static_cast<int>(d.lines[static_cast<size_t>(line)].size()); }
    static bool atEol(const Doc& d, Pos p) { return p.col >= lineLen(d, p.line); }
    static Pos chRight(const Doc& d, Pos p) {
        return p.col < lineLen(d, p.line) ? Pos{p.line, nextCol(d.lines[static_cast<size_t>(p.line)], p.col)} : p;
    }
    static Pos chLeft(const Doc& d, Pos p) {
        return p.col > 0 ? Pos{p.line, prevCol(d.lines[static_cast<size_t>(p.line)], p.col)} : p;
    }
    static Pos stepRight(const Doc& d, Pos p) {
        if (p.col < lineLen(d, p.line)) return chRight(d, p);
        return p.line + 1 < d.lineCount() ? Pos{p.line + 1, 0} : p;
    }
    static Pos stepLeft(const Doc& d, Pos p) {
        if (p.col > 0) return chLeft(d, p);
        return p.line > 0 ? Pos{p.line - 1, lineLen(d, p.line - 1)} : p;
    }
    // Letters are normalized to lower case by process(); this puts the typed case back for f/t/r.
    static uint32_t typedCase(uint32_t sym, bool upper) {
        return upper && sym >= 'a' && sym <= 'z' ? sym - 'a' + 'A' : sym;
    }
    static bool blankLine(const Doc& d, int l) {
        return d.lines[static_cast<size_t>(l)].find_first_not_of(" \t") == std::string::npos;
    }
    // 1 whitespace (or end of line), 2 word, 3 punctuation. WORDS are all 2.
    static int klass(const Doc& d, Pos p, bool big) {
        if (p.col >= lineLen(d, p.line)) return 1;
        const unsigned char ch = static_cast<unsigned char>(d.lines[static_cast<size_t>(p.line)][static_cast<size_t>(p.col)]);
        if (ch == ' ' || ch == '\t') return 1;
        if (big) return 2;
        return isWordByte(ch) ? 2 : 3;
    }

    // ---- word motions --------------------------------------------------------------------------------------------------------------
    static Pos wordFwd(const Doc& d, Pos p, bool big) {
        const int k = klass(d, p, big);
        if (k != 1)
            while (klass(d, p, big) == k) {
                const Pos q = chRight(d, p);
                if (q == p) break;
                p = q;
            }
        for (;;) {
            if (p.col < lineLen(d, p.line)) {
                if (klass(d, p, big) != 1) return p;
                p = chRight(d, p);
            } else {
                if (p.line + 1 >= d.lineCount()) return d.endPos();
                p = {p.line + 1, 0};
                if (d.lines[static_cast<size_t>(p.line)].empty()) return p;
            }
        }
    }
    static Pos wordBwd(const Doc& d, Pos p, bool big) {
        Pos q = stepLeft(d, p);
        for (;;) {
            if (q == Pos{0, 0}) return q;
            if (klass(d, q, big) != 1) {
                const int k = klass(d, q, big);
                while (q.col > 0) {
                    const Pos l = chLeft(d, q);
                    if (klass(d, l, big) != k) break;
                    q = l;
                }
                return q;
            }
            if (q.col == 0 && d.lines[static_cast<size_t>(q.line)].empty()) return q;
            q = stepLeft(d, q);
        }
    }
    static Pos wordEnd(const Doc& d, Pos p, bool big) {
        Pos q = stepRight(d, p);
        for (;;) {
            if (q == d.endPos()) return q;
            if (q.col < lineLen(d, q.line) && klass(d, q, big) != 1) {
                const int k = klass(d, q, big);
                for (;;) {
                    const Pos r = chRight(d, q);
                    if (r == q || klass(d, r, big) != k) break;
                    q = r;
                }
                return q;
            }
            q = stepRight(d, q);
        }
    }

    // ---- paragraph and sentence motions ---------------------------------------------------------------------------------------------
    static Pos paraFwd(const Doc& d, Pos p) {
        int l = p.line;
        if (blankLine(d, l))
            while (l < d.lineCount() && blankLine(d, l)) l++;
        while (l < d.lineCount() && !blankLine(d, l)) l++;
        return l < d.lineCount() ? Pos{l, 0} : d.endPos();
    }
    static Pos paraBwd(const Doc& d, Pos p) {
        int l = p.line;
        if (l == 0) return {0, 0};
        if (blankLine(d, l)) {  // on a blank line: the previous blank line (or the start)
            l--;
            while (l > 0 && blankLine(d, l)) l--;
            while (l > 0 && !blankLine(d, l)) l--;
            return {l, 0};
        }
        l--;  // in a paragraph: the blank line above it, or the start
        while (l > 0 && !blankLine(d, l)) l--;
        return {l, 0};
    }
    static bool sentenceStop(char c) { return c == '.' || c == '!' || c == '?'; }
    // Just past the sentence that starts at s (at most the end of its paragraph).
    static Pos sentenceEnd(const Doc& d, Pos s) {
        Pos q = s;
        while (q.line < d.lineCount()) {
            const std::string& line = d.lines[static_cast<size_t>(q.line)];
            if (q.col == 0 && blankLine(d, q.line)) return q;
            while (q.col < static_cast<int>(line.size())) {
                const char ch = line[static_cast<size_t>(q.col)];
                q.col = nextCol(line, q.col);
                if (sentenceStop(ch)) {
                    while (q.col < static_cast<int>(line.size()) && std::strchr(")]}\"'", line[static_cast<size_t>(q.col)])) q.col++;
                    return q;
                }
            }
            if (q.line + 1 >= d.lineCount()) return d.endPos();
            q = {q.line + 1, 0};
            if (blankLine(d, q.line)) return q;
        }
        return d.endPos();
    }
    static Pos nextSentence(const Doc& d, Pos e) {
        Pos q = e;
        for (;;) {
            if (q.line >= d.lineCount()) return d.endPos();
            const std::string& line = d.lines[static_cast<size_t>(q.line)];
            while (q.col < static_cast<int>(line.size()) &&
                   (line[static_cast<size_t>(q.col)] == ' ' || line[static_cast<size_t>(q.col)] == '\t')) q.col++;
            if (q.col < static_cast<int>(line.size())) return q;
            if (q.line + 1 >= d.lineCount()) return d.endPos();
            q = {q.line + 1, 0};
        }
    }
    static Pos sentenceStart(const Doc& d, Pos p) {
        int l = p.line;
        while (l > 0 && !blankLine(d, l - 1)) l--;
        Pos s{l, firstNonBlank(d.lines[static_cast<size_t>(l)])};
        for (int guard = 0; guard < 100000; guard++) {
            const Pos e = sentenceEnd(d, s);
            Pos nx = nextSentence(d, e);
            while (nx.line < d.lineCount() && blankLine(d, nx.line)) {
                if (nx.line + 1 >= d.lineCount()) { nx = d.endPos(); break; }
                nx = {nx.line + 1, 0};
            }
            if (nx == e || p < nx || nx.line >= d.lineCount()) return s;
            s = nx;
        }
        return p;
    }

    // ---- character find ------------------------------------------------------------------------------------------------------------
    // Moves to the nth `target` on the line (f/t forward, F/T backward) and sets dest.
    static bool findTarget(const Doc& d, Pos from, const std::string& target, uint32_t cmd, int n, Pos& dest) {
        if (target.empty() || n < 1) return false;
        const std::string& s = d.lines[static_cast<size_t>(from.line)];
        const int len = static_cast<int>(s.size());
        auto matchesAt = [&](int c) { return c + static_cast<int>(target.size()) <= len && s.compare(static_cast<size_t>(c), target.size(), target) == 0; };
        // A target's first byte (ASCII or a UTF-8 lead byte) never occurs inside another character, so memchr
        // lands only on character starts: no per-character walk of the line.
        const bool fwd = cmd == 'f' || cmd == 't';
        if (fwd) {
            int found = -1, seen = 0;
            for (size_t pos = static_cast<size_t>(std::min(len, from.col + 1)); pos < static_cast<size_t>(len);) {
                const char* p = static_cast<const char*>(std::memchr(s.data() + pos, target[0], static_cast<size_t>(len) - pos));
                if (!p) break;
                const int c = static_cast<int>(p - s.data());
                if (matchesAt(c) && ++seen == n) { found = c; break; }
                pos = static_cast<size_t>(c) + 1;
            }
            if (found < 0) return false;
            // t/T next to the target do not move, but an operator still acts on the cursor char.
            dest = {from.line, cmd == 't' ? prevCol(s, found) : found};
            return true;
        }
        std::vector<int> hits;  // matches before the cursor, in order (usually a handful)
        for (size_t pos = 0; pos < static_cast<size_t>(std::min(len, from.col));) {
            const char* p = static_cast<const char*>(std::memchr(s.data() + pos, target[0], static_cast<size_t>(std::min(len, from.col)) - pos));
            if (!p) break;
            const int c = static_cast<int>(p - s.data());
            if (matchesAt(c)) hits.push_back(c);
            pos = static_cast<size_t>(c) + 1;
        }
        if (static_cast<int>(hits.size()) < n) return false;
        const int found = hits[hits.size() - static_cast<size_t>(n)];
        dest = {from.line, cmd == 'T' ? nextCol(s, found) : found};
        return true;
    }

    // ---- ranges --------------------------------------------------------------------------------------------------------------------
    static VimRange lineRange(const Doc& d, int first, int last) {
        VimRange r;
        first = std::clamp(first, 0, d.lineCount() - 1);
        last = std::clamp(last, 0, d.lineCount() - 1);
        if (last < first) std::swap(first, last);
        r.a = {first, 0};
        r.b = last + 1 < d.lineCount() ? Pos{last + 1, 0} : d.endPos();
        r.linewise = true;
        r.valid = true;
        return r;
    }
    // One char past p, without crossing the end of the line.
    static Pos incEnd(const Doc& d, Pos p) {
        if (p.col < lineLen(d, p.line)) return chRight(d, p);
        return p;
    }
    // Normal mode keeps the cursor on a character, not past the end of the line.
    static void clampNormal(Doc& d) {
        const int len = lineLen(d, d.cur.line);
        if (len > 0 && d.cur.col >= len) d.cur.col = prevCol(d.lines[static_cast<size_t>(d.cur.line)], len);
        d.anchor = d.cur;
    }

    // A motion as a range. `n` is the repeat count, `hasCount` tells G whether it got a line number.
    // `keys` is what dot repeat replays.
    VimRange motionFor(const Doc& d, uint32_t sym, bool upper, int n, bool hasCount, std::string& keys) const {
        VimRange r;
        r.a = d.cur;
        if (n < 1) n = 1;
        auto rep = [&](Pos p, bool big, int kind) {  // 0 w, 1 b, 2 e
            for (int i = 0; i < n; i++) {
                const Pos q = kind == 0 ? wordFwd(d, p, big) : kind == 1 ? wordBwd(d, p, big) : wordEnd(d, p, big);
                if (q == p) break;
                p = q;
            }
            return p;
        };
        switch (sym) {
            case 'h': case XKB_KEY_Left:
                keys = "h"; r.b = d.cur;
                for (int i = 0; i < n; i++) { const Pos q = stepLeft(d, r.b); if (q == r.b) break; r.b = q; }
                r.valid = true;
                break;
            case 'l': case XKB_KEY_Right:
                keys = "l"; r.b = d.cur;
                for (int i = 0; i < n; i++) { const Pos q = stepRight(d, r.b); if (q == r.b) break; r.b = q; }
                r.valid = true;
                break;
            case 'j': case XKB_KEY_Down: return lineRange(d, d.cur.line, d.cur.line + n);
            case 'k': case XKB_KEY_Up: return lineRange(d, d.cur.line - n, d.cur.line);
            case 'w': keys = upper ? "W" : "w"; r.b = rep(d.cur, upper, 0); r.valid = true; break;
            case 'b': keys = upper ? "B" : "b"; r.b = rep(d.cur, upper, 1); r.valid = true; break;
            case 'e': keys = upper ? "E" : "e"; r.b = rep(d.cur, upper, 2); r.inclusive = true; r.valid = true; break;
            case '0': keys = "0"; r.b = {d.cur.line, 0}; r.valid = true; break;
            case '^': keys = "^"; r.b = {d.cur.line, firstNonBlank(d.lines[static_cast<size_t>(d.cur.line)])}; r.valid = true; break;
            case '$': {
                keys = "$";
                const int l = std::min(d.lineCount() - 1, d.cur.line + n - 1);
                const int len = lineLen(d, l);
                const int last = len > 0 ? prevCol(d.lines[static_cast<size_t>(l)], len) : 0;
                r.b = {l, last};
                if (l == d.cur.line && d.cur.col >= len) r.b = d.cur;  // already past the end: no-op
                r.inclusive = true;
                r.valid = true;
                break;
            }
            case 'G': {
                keys = "G";
                const int l = hasCount ? std::clamp(n - 1, 0, d.lineCount() - 1) : d.lineCount() - 1;
                return lineRange(d, d.cur.line, l);
            }
            case '{': keys = "{"; r.b = d.cur; for (int i = 0; i < n; i++) { const Pos q = paraBwd(d, r.b); if (q == r.b) break; r.b = q; } r.valid = true; break;
            case '}': keys = "}"; r.b = d.cur; for (int i = 0; i < n; i++) { const Pos q = paraFwd(d, r.b); if (q == r.b) break; r.b = q; } r.valid = true; break;
            case ')':
                keys = ")"; r.b = d.cur;
                for (int i = 0; i < n; i++) {
                    const Pos e = sentenceEnd(d, sentenceStart(d, r.b));
                    Pos q = nextSentence(d, e);
                    while (q.line < d.lineCount() && blankLine(d, q.line)) {
                        if (q.line + 1 >= d.lineCount()) { q = d.endPos(); break; }
                        q = {q.line + 1, 0};
                    }
                    q = d.clampPos(q);
                    if (q == r.b) break;
                    r.b = q;
                }
                r.valid = true;
                break;
            case '(':
                keys = "("; r.b = d.cur;
                for (int i = 0; i < n; i++) { const Pos q = sentenceStart(d, stepLeft(d, r.b)); if (q == r.b) break; r.b = q; }
                r.valid = true;
                break;
            case ';': case ',': {
                if (!lastFindCmd) break;
                uint32_t cmd = lastFindCmd;
                if (sym == ',') cmd = cmd == 'f' ? 'F' : cmd == 'F' ? 'f' : cmd == 't' ? 'T' : 't';
                keys = sym == ';' ? ";" : ",";
                Pos dest;
                if (!findTarget(d, d.cur, lastFindChar, cmd, n, dest)) break;
                r.b = dest;
                r.inclusive = true;  // f and t both include where they land
                r.valid = true;
                break;
            }
            default: break;
        }
        return r;
    }

    // ---- text objects --------------------------------------------------------------------------------------------------------------
    static void wordRun(const Doc& d, Pos p, Pos& a, Pos& b) {
        const int k = klass(d, p, false);
        a = b = p;
        while (a.col > 0) {
            const Pos l = chLeft(d, a);
            if (klass(d, l, false) != k) break;
            a = l;
        }
        while (b.col < lineLen(d, b.line)) {
            const Pos r = chRight(d, b);
            if (r == b || klass(d, r, false) != k) break;
            b = r;
        }
        b = chRight(d, b);
    }
    static void bigRun(const Doc& d, Pos p, Pos& a, Pos& b) {
        a = b = p;
        while (a.col > 0 && klass(d, chLeft(d, a), true) != 1) a = chLeft(d, a);
        while (b.col < lineLen(d, b.line) && klass(d, b, true) != 1) b = chRight(d, b);
    }
    static VimRange wordObject(const Doc& d, Pos p, bool around, bool big) {
        VimRange r;
        if (d.lines[static_cast<size_t>(p.line)].empty()) { r.a = r.b = p; r.valid = true; return r; }
        if (p.col >= lineLen(d, p.line)) p = chLeft(d, p);  // at the end of a line: the last character
        Pos a = p, b = p;
        if (big) bigRun(d, p, a, b);
        else wordRun(d, p, a, b);
        r.a = a;
        r.b = b;
        if (around) {
            Pos e = b;
            while (e.col < lineLen(d, e.line) &&
                   (d.lines[static_cast<size_t>(e.line)][static_cast<size_t>(e.col)] == ' ' ||
                    d.lines[static_cast<size_t>(e.line)][static_cast<size_t>(e.col)] == '\t')) e = chRight(d, e);
            if (e != b) r.b = e;
            else {
                Pos s = a;
                while (s.col > 0) {
                    const Pos l = chLeft(d, s);
                    const char ch = d.lines[static_cast<size_t>(l.line)][static_cast<size_t>(l.col)];
                    if (ch != ' ' && ch != '\t') break;
                    s = l;
                }
                r.a = s;
            }
        }
        r.valid = true;
        return r;
    }
    static VimRange paragraphObject(const Doc& d, Pos p, bool around) {
        const bool blank = blankLine(d, p.line);
        int first = p.line, last = p.line;
        while (first > 0 && blankLine(d, first - 1) == blank) first--;
        while (last + 1 < d.lineCount() && blankLine(d, last + 1) == blank) last++;
        if (around) {
            if (!blank) {
                if (last + 1 < d.lineCount() && blankLine(d, last + 1)) last++;
                else if (first > 0 && blankLine(d, first - 1)) first--;
            } else if (last + 1 < d.lineCount()) {
                // on blank lines: ap takes the blank run and the paragraph after it
                last++;
                while (last + 1 < d.lineCount() && !blankLine(d, last + 1)) last++;
            } else if (first > 0) {
                first--;
                while (first > 0 && !blankLine(d, first - 1)) first--;
            }
        }
        return lineRange(d, first, last);
    }
    static VimRange sentenceObject(const Doc& d, Pos p, bool around) {
        const Pos s = sentenceStart(d, p);
        const Pos e = sentenceEnd(d, s);
        VimRange r;
        r.a = s;
        r.b = e;
        if (around) {
            Pos q = e;
            for (;;) {
                const std::string& line = d.lines[static_cast<size_t>(q.line)];
                if (q.col < static_cast<int>(line.size()) &&
                    (line[static_cast<size_t>(q.col)] == ' ' || line[static_cast<size_t>(q.col)] == '\t')) { q.col++; continue; }
                if (q.col >= static_cast<int>(line.size()) && q.line + 1 < d.lineCount() && !blankLine(d, q.line + 1)) { q = {q.line + 1, 0}; continue; }
                break;
            }
            r.b = q;
        }
        r.valid = true;
        return r;
    }
    static VimRange quoteObject(const Doc& d, Pos p, char quote, bool around) {
        VimRange r;
        const std::string& s = d.lines[static_cast<size_t>(p.line)];
        struct Pair { int a, b; };
        std::vector<Pair> pairs;
        for (int i = 0; i < static_cast<int>(s.size());) {
            if (s[static_cast<size_t>(i)] == quote) {
                int j = nextCol(s, i);
                while (j < static_cast<int>(s.size())) {
                    if (s[static_cast<size_t>(j)] == '\\') { j = nextCol(s, std::min(static_cast<int>(s.size()), nextCol(s, j))); continue; }
                    if (s[static_cast<size_t>(j)] == quote) break;
                    j = nextCol(s, j);
                }
                if (j < static_cast<int>(s.size())) { pairs.push_back({i, j}); i = nextCol(s, j); continue; }
                break;
            }
            i = nextCol(s, i);
        }
        if (pairs.empty()) return r;
        int pick = -1;
        for (size_t i = 0; i < pairs.size(); i++)
            if (p.col > pairs[i].a && p.col <= pairs[i].b) { pick = static_cast<int>(i); break; }
        if (pick < 0)
            for (size_t i = 0; i < pairs.size(); i++)
                if (p.col <= pairs[i].a) { pick = static_cast<int>(i); break; }
        if (pick < 0) pick = static_cast<int>(pairs.size()) - 1;
        const Pair pr = pairs[static_cast<size_t>(pick)];
        r.a = {p.line, pr.a + 1};
        r.b = {p.line, pr.b};
        if (around) {
            r.a = {p.line, pr.a};
            r.b = {p.line, pr.b + 1};
            while (r.b.col < lineLen(d, r.b.line) &&
                   (d.lines[static_cast<size_t>(r.b.line)][static_cast<size_t>(r.b.col)] == ' ' ||
                    d.lines[static_cast<size_t>(r.b.line)][static_cast<size_t>(r.b.col)] == '\t')) r.b = chRight(d, r.b);
        }
        r.valid = true;
        return r;
    }
    static bool chAt(const Doc& d, Pos p, char ch) {
        return p.col < lineLen(d, p.line) && d.lines[static_cast<size_t>(p.line)][static_cast<size_t>(p.col)] == ch;
    }
    static VimRange blockObject(const Doc& d, Pos p, char open, char close, bool around) {
        VimRange r;
        Pos o{}, c{};
        bool haveO = false, haveC = false;
        if (chAt(d, p, open)) { o = p; haveO = true; }
        else if (chAt(d, p, close)) { c = p; haveC = true; }
        if (!haveO && !haveC) {
            int depth = 0;
            Pos q = p;
            for (;;) {
                if (chAt(d, q, close)) depth++;
                else if (chAt(d, q, open)) {
                    if (depth == 0) { o = q; haveO = true; break; }
                    depth--;
                }
                if (q.line == 0 && q.col == 0) break;
                q = stepLeft(d, q);
            }
        }
        if (haveC && !haveO) {
            int depth = 1;
            Pos q = stepLeft(d, c);
            for (;;) {
                if (chAt(d, q, close)) depth++;
                else if (chAt(d, q, open)) {
                    if (--depth == 0) { o = q; haveO = true; break; }
                }
                if (q.line == 0 && q.col == 0) break;
                q = stepLeft(d, q);
            }
        }
        if (!haveO) {  // not inside anything: the next pair on this line, like Vim
            Pos q = p;
            while (q.line == p.line && !chAt(d, q, open)) {
                const Pos nx = chRight(d, q);
                if (nx == q) break;
                q = nx;
            }
            if (chAt(d, q, open)) { o = q; haveO = true; }
        }
        if (haveO) {
            int depth = 0;
            Pos q = chRight(d, o);
            for (;;) {
                if (q == d.endPos()) break;
                if (chAt(d, q, open)) depth++;
                else if (chAt(d, q, close)) {
                    if (depth == 0) { c = q; haveC = true; break; }
                    depth--;
                }
                q = stepRight(d, q);
            }
        }
        if (!haveO || !haveC) return r;
        r.a = chRight(d, o);
        r.b = c;
        if (around) { r.a = o; r.b = chRight(d, c); }
        r.valid = true;
        return r;
    }
    VimRange textObject(const Doc& d, char kind, uint32_t sym, bool upper, int n = 1) const {
        const bool around = kind == 'a';
        switch (sym) {
            case 'w': {
                VimRange r = wordObject(d, d.cur, around, upper);
                for (int i = 1; i < n && r.valid; i++) {
                    const VimRange nx = wordObject(d, r.b, around, upper);
                    if (!nx.valid || !(r.b < nx.b)) break;
                    r.b = nx.b;
                }
                return r;
            }
            case 's': return sentenceObject(d, d.cur, around);
            case 'p': return paragraphObject(d, d.cur, around);
            case '"': case '\'': case '`': return quoteObject(d, d.cur, static_cast<char>(sym), around);
            case '(': case ')': case 'b': return blockObject(d, d.cur, '(', ')', around);
            case '[': case ']': return blockObject(d, d.cur, '[', ']', around);
            case '{': case '}': case 'B': return blockObject(d, d.cur, '{', '}', around);
            case '<': case '>': return blockObject(d, d.cur, '<', '>', around);
            default: return {};
        }
    }

    // ---- changes, undo and dot repeat -----------------------------------------------------------------------------------------------
    void beginChange(Doc& d) {
        if (changeOpen) endChange(d);
        undoMark = d.undoStack.size();
        changeOpen = true;
        d.breakUndoGroup();
    }
    // All the edits of one Vim change become one undo step.
    void endChange(Doc& d) {
        if (!changeOpen) return;
        changeOpen = false;
        if (d.undoStack.size() <= undoMark) return;
        const int g = d.undoStack[undoMark].group;
        for (size_t i = undoMark; i < d.undoStack.size(); i++) d.undoStack[i].group = g;
    }
    void recordChange(const std::string& keys, int n, bool insert) {
        if (replaying) return;
        changeValid = true;
        changeKeys = keys;
        changeCount = n;
        changeInsertMode = insert;
        changeInsert.clear();
    }
    void enterInsert(Doc& d, Pos at) {
        d.cur = d.anchor = d.clampPos(at);
        insertStart = d.cur;
        insertActive = true;
        mode = VimMode::Insert;
        lastInsertCh = 0;
    }
    void finishInsert(Doc& d) {
        if (!insertActive) return;
        insertActive = false;
        const Pos lo = insertStart < d.cur ? insertStart : d.cur;
        const Pos hi = insertStart < d.cur ? d.cur : insertStart;
        const std::string text = d.textRange(lo, hi);
        endChange(d);
        if (!replaying) changeInsert = text;
    }
    void setYank(const std::string& s, bool linewise) {
        yank = s;
        yankLinewise = linewise;
    }

    // A rough keysym -> UTF-8: Latin-1 keysyms are their code point, Unicode keysyms are 0x01000000|cp.
    static std::string symText(uint32_t sym) {
        if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) return "\n";
        if (sym == XKB_KEY_Tab || sym == XKB_KEY_ISO_Left_Tab) return "\t";
        if (sym == XKB_KEY_space) return " ";
        uint32_t cp = 0;
        if (sym >= 0x20 && sym <= 0xff) cp = sym;
        else if ((sym & 0xff000000u) == 0x01000000u) cp = sym & 0x00ffffffu;
        if (!cp || cp > 0x10ffff) return {};
        std::string out;
        if (cp < 0x80) out += static_cast<char>(cp);
        else if (cp < 0x800) { out += static_cast<char>(0xc0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3f)); }
        else if (cp < 0x10000) { out += static_cast<char>(0xe0 | (cp >> 12)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3f)); out += static_cast<char>(0x80 | (cp & 0x3f)); }
        else { out += static_cast<char>(0xf0 | (cp >> 18)); out += static_cast<char>(0x80 | ((cp >> 12) & 0x3f)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3f)); out += static_cast<char>(0x80 | (cp & 0x3f)); }
        return out;
    }

    // ---- moving --------------------------------------------------------------------------------------------------------------------
    void moveTo(Ctx& c, Pos p, bool extend) {
        c.d.setCursor(p, extend);
        if (c.visible) c.visible();
    }
    void moveVert(Ctx& c, int dy, bool extend) {
        const int keep = c.d.wantVis;
        Pos p = c.vertical ? c.vertical(c.d.cur, dy) : c.d.vertical(c.d.cur, dy);
        c.d.cur = c.d.clampPos(p);
        if (!extend) c.d.anchor = c.d.cur;
        c.d.wantVis = keep < 0 ? visualColumn(c.d.lines[static_cast<size_t>(c.d.cur.line)], c.d.cur.col) : keep;
        if (c.visible) c.visible();
    }

    // ---- operators -----------------------------------------------------------------------------------------------------------------
    int totalCount() const {
        const long long n = static_cast<long long>(std::max(1, opCount)) * std::max(1, count);
        return static_cast<int>(std::min<long long>(n, 999999999));
    }

    void applyOperator(Ctx& c, char o, VimRange r, int n, const std::string& keys) {
        if (!r.valid) return;
        Doc& d = c.d;
        if (d.readOnly && o != 'y') return;
        Pos from = r.a, to = r.b;
        const bool back = to < from;
        Pos x = back ? to : from, y = back ? from : to;
        bool linewise = r.linewise;
        if (!linewise && !back) {
            if (r.inclusive) y = incEnd(d, y);
            else if (y.col == 0 && y.line > x.line) {
                // Vim's exclusive-motion rule. "dw" on a word always stops at the end of the line.
                const bool wordMotion = (keys == "w" || keys == "W") && klass(d, x, keys == "W") != 1;
                if (!wordMotion && x.col <= firstNonBlank(d.lines[static_cast<size_t>(x.line)])) linewise = true;
                else y = {y.line - 1, lineLen(d, y.line - 1)};
            }
        }
        if (!linewise && x == y) return;
        const int last = linewise ? ((y.col == 0 && y.line > x.line) ? y.line - 1 : y.line) : y.line;

        std::string text;
        if (linewise) {
            for (int l = x.line; l <= last; l++) { text += d.lines[static_cast<size_t>(l)]; text += '\n'; }
        } else text = d.textRange(x, y);

        if (o == 'y') {
            setYank(text, linewise);
            if (c.copy && !text.empty()) c.copy(text);
            if (back) moveTo(c, x, false);
            return;
        }
        if (o == '>' || o == '<') {
            beginChange(d);
            d.anchor = {x.line, 0};
            d.cur = last + 1 < d.lineCount() ? Pos{last + 1, 0} : d.endPos();
            d.indentLines(o == '<');
            d.cur = d.anchor = d.clampPos({x.line, firstNonBlank(d.lines[static_cast<size_t>(x.line)])});
            endChange(d);
            recordChange(std::string(1, o) + keys, n, false);
            if (c.visible) c.visible();
            return;
        }
        if (o != 'd' && o != 'c') return;
        setYank(text, linewise);
        beginChange(d);
        if (linewise) {
            const bool more = last + 1 < d.lineCount();
            if (o == 'd') {
                if (more) d.replaceRange({x.line, 0}, {last + 1, 0}, "");
                else if (x.line > 0) d.replaceRange({x.line - 1, lineLen(d, x.line - 1)}, d.endPos(), "");
                else d.replaceRange({0, 0}, d.endPos(), "");
                d.cur = d.anchor = d.clampPos({x.line, firstNonBlank(d.lines[static_cast<size_t>(std::min(x.line, d.lineCount() - 1))])});
                clampNormal(d);
                d.fixCursorAfter();
                endChange(d);
                recordChange("d" + keys, n, false);
            } else {
                d.replaceRange({x.line, 0}, more ? Pos{last + 1, 0} : d.endPos(), more ? "\n" : "");
                d.cur = d.anchor = d.clampPos({x.line, 0});
                d.fixCursorAfter();
                recordChange("c" + keys, n, true);
                enterInsert(d, {x.line, 0});
            }
        } else {
            d.replaceRange(x, y, "");
            d.cur = d.anchor = x;
            if (o == 'd') {
                clampNormal(d);
                d.fixCursorAfter();
                endChange(d);
                recordChange("d" + keys, n, false);
            } else {
                d.fixCursorAfter();
                recordChange("c" + keys, n, true);
                enterInsert(d, x);
            }
        }
        if (c.visible) c.visible();
    }

    // ---- editing commands ----------------------------------------------------------------------------------------------------------
    void deleteChars(Ctx& c, int n, bool before) {
        Doc& d = c.d;
        if (d.readOnly) return;
        Pos a = d.cur, b = d.cur;
        if (before) {
            for (int i = 0; i < n; i++) { const Pos q = stepLeft(d, a); if (q == a) break; a = q; }
        } else {
            for (int i = 0; i < n; i++) {
                if (atEol(d, b)) break;
                b = chRight(d, b);
            }
        }
        if (a == b) return;
        beginChange(d);
        setYank(d.textRange(a, b), false);
        d.replaceRange(a, b, "");
        d.cur = d.anchor = a;
        clampNormal(d);
        d.fixCursorAfter();
        endChange(d);
        recordChange(before ? "X" : "x", n, false);
        if (c.visible) c.visible();
    }
    void replaceChars(Ctx& c, const std::string& ch, int n) {
        Doc& d = c.d;
        if (d.readOnly || ch.empty() || ch == "\n" || n < 1) return;
        Pos e = d.cur;
        for (int i = 0; i < n; i++) {
            if (atEol(d, e)) return;  // Vim refuses when the line is too short
            e = chRight(d, e);
        }
        std::string text;
        for (int i = 0; i < n; i++) text += ch;
        beginChange(d);
        d.replaceRange(d.cur, e, text);
        Pos p = d.cur;
        for (int i = 1; i < n; i++) p = chRight(d, p);
        d.cur = d.anchor = p;
        d.fixCursorAfter();
        endChange(d);
        recordChange("r" + ch, n, false);
        if (c.visible) c.visible();
    }
    void substChars(Ctx& c, int n) {
        Doc& d = c.d;
        if (d.readOnly) return;
        Pos e = d.cur;
        for (int i = 0; i < n; i++) {
            if (atEol(d, e)) break;
            e = chRight(d, e);
        }
        beginChange(d);
        if (e != d.cur) d.replaceRange(d.cur, e, "");
        recordChange("s", n, true);
        enterInsert(d, d.cur);
        d.fixCursorAfter();
        if (c.visible) c.visible();
    }
    void insertCommand(Ctx& c, const std::string& key, Pos at) {
        if (c.d.readOnly) return;
        beginChange(c.d);
        recordChange(key, count > 0 ? count : 1, true);
        enterInsert(c.d, at);
        count = 0;
    }
    void openLine(Ctx& c, bool above) {
        Doc& d = c.d;
        if (d.readOnly) return;
        beginChange(d);
        const int l = d.cur.line;
        if (above) {
            d.replaceRange({l, 0}, {l, 0}, "\n");
            d.cur = d.anchor = {l, 0};
        } else {
            const int e = lineLen(d, l);
            d.replaceRange({l, e}, {l, e}, "\n");
            d.cur = d.anchor = {l + 1, 0};
        }
        d.fixCursorAfter();
        recordChange(above ? "O" : "o", count > 0 ? count : 1, true);
        enterInsert(d, d.cur);
        count = 0;
        if (c.visible) c.visible();
    }
    void pasteCore(Ctx& c, bool before, int n) {
        Doc& d = c.d;
        if (yank.empty()) return;
        // A count can be huge; stop before the document limit instead of building gigabytes.
        n = std::max(1, std::min(n, static_cast<int>(std::max<size_t>(1, kMaxFile / yank.size()))));
        std::string text = yank;
        for (int i = 1; i < n; i++) text += yank;
        if (yankLinewise) {
            if (text.empty() || text.back() != '\n') text += '\n';
            if (before) {
                d.replaceRange({d.cur.line, 0}, {d.cur.line, 0}, text);
                d.cur = d.anchor = {d.cur.line, 0};
            } else {
                const int l = d.cur.line, e = lineLen(d, l);
                std::string body = text;
                body.pop_back();
                d.replaceRange({l, e}, {l, e}, "\n" + body);
                d.cur = d.anchor = {l + 1, 0};
            }
        } else {
            Pos at = d.cur;
            if (!before && at.col < lineLen(d, at.line)) at = chRight(d, at);
            const Pos end = d.replaceRange(at, at, text);
            // Vim: on the last inserted char, or at the start when the put spans lines.
            d.cur = d.anchor = text.find('\n') == std::string::npos && at < end ? stepLeft(d, end) : at;
        }
        d.fixCursorAfter();
    }
    void paste(Ctx& c, bool before, int n) {
        if (c.d.readOnly || yank.empty()) return;
        beginChange(c.d);
        pasteCore(c, before, n);
        endChange(c.d);
        recordChange(before ? "P" : "p", n, false);
        if (c.visible) c.visible();
    }
    void joinLines(Ctx& c, int n) {
        Doc& d = c.d;
        if (d.readOnly) return;
        const int last = std::min(d.lineCount() - 1, d.cur.line + std::max(2, n) - 1);
        if (last == d.cur.line) return;
        const std::string base = d.lines[static_cast<size_t>(d.cur.line)];
        std::string merged = base;
        int curCol = static_cast<int>(base.size());
        for (int l = d.cur.line + 1; l <= last; l++) {
            const std::string& line = d.lines[static_cast<size_t>(l)];
            const std::string add = line.substr(static_cast<size_t>(firstNonBlank(line)));
            const int joinPos = static_cast<int>(merged.size());
            if (!add.empty()) {
                if (!merged.empty() && merged.back() != ' ' && merged.back() != '\t' && add[0] != ')') merged += ' ';
                merged += add;
            }
            curCol = joinPos;
        }
        beginChange(d);
        const Pos at{d.cur.line, static_cast<int>(base.size())};
        d.replaceRange(at, {last, lineLen(d, last)}, merged.substr(base.size()));
        d.cur = d.anchor = {at.line, merged.empty() ? 0 : std::min(curCol, static_cast<int>(merged.size()) - 1)};
        d.fixCursorAfter();
        endChange(d);
        recordChange("J", n, false);
        if (c.visible) c.visible();
    }

    // ---- Visual mode ---------------------------------------------------------------------------------------------------------------
    VimRange visualRange(const Doc& d) const {
        VimRange r;
        if (mode == VimMode::VisualLine) {
            int first = std::min(d.anchor.line, d.cur.line);
            int last = std::max(d.anchor.line, d.cur.line);
            if (d.cur.col == 0 && d.cur.line > d.anchor.line) last--;
            if (d.anchor.col == 0 && d.anchor.line > d.cur.line) last--;
            return lineRange(d, first, last);
        }
        r.a = d.selStart();
        r.b = d.selEnd();
        if (r.a == r.b) r.b = incEnd(d, r.a);  // Vim's Visual mode always covers the cursor
        r.valid = true;
        return r;
    }
    void snapVisualLine(Ctx& c) {
        Doc& d = c.d;
        const bool curAtBottom = d.cur.line > d.anchor.line || (d.cur.line == d.anchor.line && d.cur.col >= d.anchor.col);
        int first = std::min(d.anchor.line, d.cur.line);
        int last = std::max(d.anchor.line, d.cur.line);
        if (d.cur.col == 0 && d.cur.line > d.anchor.line) last--;
        if (d.anchor.col == 0 && d.anchor.line > d.cur.line) last--;
        const Pos top = {first, 0};
        const Pos bot = last + 1 < d.lineCount() ? Pos{last + 1, 0} : Pos{last, lineLen(d, last)};
        d.anchor = curAtBottom ? top : bot;
        d.cur = curAtBottom ? bot : top;
    }
    // j/k in Visual-line mode move the selection edge, not the line under it again.
    void visualLineMove(Ctx& c, int dy) {
        Doc& d = c.d;
        const bool curAtBottom = d.cur.line > d.anchor.line || (d.cur.line == d.anchor.line && d.cur.col > d.anchor.col);
        int first = std::min(d.anchor.line, d.cur.line);
        int last = std::max(d.anchor.line, d.cur.line);
        if (d.cur.col == 0 && d.cur.line > d.anchor.line) last--;
        if (d.anchor.col == 0 && d.anchor.line > d.cur.line) last--;
        int curEnd = curAtBottom ? last : first;
        const int ancEnd = curAtBottom ? first : last;
        for (int i = 0; i < std::abs(dy); i++) curEnd = std::clamp(curEnd + (dy > 0 ? 1 : -1), 0, d.lineCount() - 1);
        const int newFirst = std::min(curEnd, ancEnd);
        const int newLast = std::max(curEnd, ancEnd);
        const bool nowBottom = curEnd >= ancEnd;
        const Pos top = {newFirst, 0};
        const Pos bot = newLast + 1 < d.lineCount() ? Pos{newLast + 1, 0} : Pos{newLast, lineLen(d, newLast)};
        d.anchor = nowBottom ? top : bot;
        d.cur = nowBottom ? bot : top;
        if (c.visible) c.visible();
    }
    void extendVisualDest(Ctx& c, Pos dest, bool inclusive) {
        Pos p = dest;
        if (inclusive && !(dest < c.d.anchor)) p = incEnd(c.d, dest);
        c.d.cur = c.d.clampPos(p);
        if (mode == VimMode::VisualLine) snapVisualLine(c);
        if (c.visible) c.visible();
    }
    void extendVisualRange(Ctx& c, const VimRange& r) {
        extendVisualDest(c, r.b, r.inclusive || r.linewise);
    }
    void extendVisualTo(Ctx& c, VimRange r) {
        if (!r.valid) return;
        Doc& d = c.d;
        if (r.linewise) {
            mode = VimMode::VisualLine;
            const int first = r.a.line;
            const int last = (r.b.col == 0 && r.b.line > first) ? r.b.line - 1 : r.b.line;
            d.anchor = {first, 0};
            d.cur = last + 1 < d.lineCount() ? Pos{last + 1, 0} : Pos{last, lineLen(d, last)};
        } else {
            mode = VimMode::Visual;
            d.anchor = r.a;
            d.cur = r.b;
        }
        if (c.visible) c.visible();
    }
    void visualOperator(Ctx& c, char o) {
        Doc& d = c.d;
        if (d.readOnly && o != 'y') return;
        const bool line = mode == VimMode::VisualLine;
        const VimRange r = visualRange(d);
        if (!r.valid) return;
        const Pos x = r.a, y = r.b;
        const int last = line ? ((y.col == 0 && y.line > x.line) ? y.line - 1 : y.line) : y.line;
        std::string text;
        if (line) {
            for (int l = x.line; l <= last; l++) { text += d.lines[static_cast<size_t>(l)]; text += '\n'; }
        } else text = d.textRange(x, y);
        const std::string clipText = c.visibleText ? c.visibleText(d, x, y, line) : text;

        if (o == 'y') {
            setYank(clipText, line);
            if (c.copy && !clipText.empty()) c.copy(clipText);
            mode = VimMode::Normal;
            d.cur = d.anchor = x;
            if (c.visible) c.visible();
            return;
        }
        if (o == '>' || o == '<') {
            d.anchor = {x.line, 0};
            d.cur = last + 1 < d.lineCount() ? Pos{last + 1, 0} : d.endPos();
            d.indentLines(o == '<');
            d.cur = d.anchor = d.clampPos({x.line, firstNonBlank(d.lines[static_cast<size_t>(x.line)])});
            mode = VimMode::Normal;
            if (c.visible) c.visible();
            return;
        }
        if (o == 'd' || o == 'x' || o == 'c') {
            setYank(clipText, line);
            if (c.copy && !clipText.empty() && o != 'c') c.copy(clipText);
            Pos dx = x, dy = y;
            if (!line && c.adjustDeleteRange) { auto p = c.adjustDeleteRange(d, x, y, line); dx = p.first; dy = p.second; }
            beginChange(d);
            if (line) {
                const bool more = last + 1 < d.lineCount();
                if (o == 'c') {
                    d.replaceRange({x.line, 0}, more ? Pos{last + 1, 0} : d.endPos(), more ? "\n" : "");
                    d.fixCursorAfter();
                    enterInsert(d, {x.line, 0});
                } else {
                    if (more) d.replaceRange({x.line, 0}, {last + 1, 0}, "");
                    else if (x.line > 0) d.replaceRange({x.line - 1, lineLen(d, x.line - 1)}, d.endPos(), "");
                    else d.replaceRange({0, 0}, d.endPos(), "");
                    d.cur = d.anchor = d.clampPos({x.line, firstNonBlank(d.lines[static_cast<size_t>(std::min(x.line, d.lineCount() - 1))])});
                    clampNormal(d);
                    d.fixCursorAfter();
                    mode = VimMode::Normal;
                    endChange(d);
                }
            } else if (dx == dy) {
                if (o == 'c') { enterInsert(d, dx); }
                else { mode = VimMode::Normal; endChange(d); }
            } else {
                d.replaceRange(dx, dy, "");
                d.cur = d.anchor = dx;
                if (o == 'c') {
                    d.fixCursorAfter();
                    enterInsert(d, dx);
                } else {
                    clampNormal(d);
                    d.fixCursorAfter();
                    mode = VimMode::Normal;
                    endChange(d);
                }
            }
            if (c.visible) c.visible();
            return;
        }
        if (o == 'p' || o == 'P') {
            if (yank.empty()) return;  // Vim leaves the text alone when there is nothing to put
            beginChange(d);
            d.replaceRange(x, y, "");
            d.cur = d.anchor = x;
            pasteCore(c, false, count > 0 ? count : 1);
            endChange(d);
            mode = VimMode::Normal;
            if (c.visible) c.visible();
            count = 0;
            return;
        }
        if (o == 'J') {
            joinLines(c, std::max(2, last - x.line + 1));
            mode = VimMode::Normal;
            return;
        }
        if (o == 'r') { pending = 'r'; return; }
        if (o == 'u' || o == 'U') {
            std::string out = d.textRange(x, y);
            for (size_t i = 0; i < out.size(); i++) {
                const unsigned char ch = static_cast<unsigned char>(out[i]);
                if (ch >= 0x80) continue;
                out[i] = static_cast<char>(o == 'u' ? std::tolower(ch) : std::toupper(ch));
            }
            if (d.textRange(x, y) != out) {
                beginChange(d);
                d.replaceRange(x, y, out);
                d.cur = d.anchor = x;
                d.fixCursorAfter();
                endChange(d);
            }
            mode = VimMode::Normal;
            if (c.visible) c.visible();
            return;
        }
    }
    void replaceSelectionWith(Ctx& c, const std::string& ch) {
        Doc& d = c.d;
        if (d.readOnly || ch.empty() || ch == "\n") return;
        const VimRange r = visualRange(d);
        if (!r.valid || r.a == r.b) return;
        const std::string t = d.textRange(r.a, r.b);
        int chars = 0;
        for (int i = 0; i < static_cast<int>(t.size()); i = nextCol(t, i)) chars++;
        std::string rep;
        for (int i = 0; i < chars; i++) rep += ch;
        beginChange(d);
        d.replaceRange(r.a, r.b, rep);
        d.cur = d.anchor = r.a;
        d.fixCursorAfter();
        endChange(d);
        mode = VimMode::Normal;
        if (c.visible) c.visible();
    }

    // ---- the key state machine ------------------------------------------------------------------------------------------------------
    void doFind(Ctx& c, char cmd, const std::string& target, int n) {
        lastFindCmd = static_cast<uint32_t>(cmd);
        lastFindChar = target;
        Pos dest;
        if (!findTarget(c.d, c.d.cur, target, static_cast<uint32_t>(cmd), n, dest)) return;
        const bool incl = true;  // f, F, t and T all include where they land
        const bool vis = mode == VimMode::Visual || mode == VimMode::VisualLine;
        if (op) {
            VimRange r;
            r.a = c.d.cur;
            r.b = dest;
            r.inclusive = incl;
            r.valid = true;
            applyOperator(c, op, r, n, std::string(1, cmd) + target);
            op = 0;
            opCount = 0;
        } else if (vis) {
            extendVisualDest(c, dest, incl);
        } else {
            moveTo(c, dest, false);
        }
        count = 0;
    }
    void plainMotion(Ctx& c, uint32_t sym, bool upper, bool vis) {
        const int n = count > 0 ? count : 1;
        if (sym == 'j' || sym == 'k' || sym == XKB_KEY_Down || sym == XKB_KEY_Up) {
            const int dy = (sym == 'j' || sym == XKB_KEY_Down) ? n : -n;
            if (vis && mode == VimMode::VisualLine) visualLineMove(c, dy);
            else moveVert(c, dy, vis);
            count = 0;
            return;
        }
        if (sym == 'G') {
            const int l = count > 0 ? std::clamp(count - 1, 0, c.d.lineCount() - 1) : c.d.lineCount() - 1;
            if (vis) extendVisualRange(c, lineRange(c.d, c.d.cur.line, l));
            else moveTo(c, {l, firstNonBlank(c.d.lines[static_cast<size_t>(l)])}, false);
            count = 0;
            return;
        }
        std::string keys;
        const VimRange r = motionFor(c.d, sym, upper, n, count > 0, keys);
        if (r.valid) {
            if (vis) extendVisualRange(c, r);
            else moveTo(c, r.b, false);
        }
        count = 0;
    }
    void prefixKey(Ctx& c, uint32_t sym, bool upper) {
        Doc& d = c.d;
        const char p = pending;
        pending = 0;
        if (p == 'g') {
            if (sym == 'g') {
                const int line = count > 0 ? std::clamp(count - 1, 0, d.lineCount() - 1) : 0;
                if (op) {
                    applyOperator(c, op, lineRange(d, std::min(d.cur.line, line), std::max(d.cur.line, line)), totalCount(), "gg");
                    op = 0;
                    opCount = 0;
                } else if (mode == VimMode::Visual || mode == VimMode::VisualLine) {
                    extendVisualDest(c, {line, 0}, true);
                } else {
                    moveTo(c, {line, 0}, false);
                }
                count = 0;
                return;
            }
            if (sym == '_') {
                const std::string& s = d.lines[static_cast<size_t>(d.cur.line)];
                int last = static_cast<int>(s.size());
                while (last > 0 && (s[static_cast<size_t>(last - 1)] == ' ' || s[static_cast<size_t>(last - 1)] == '\t')) last--;
                const int col = last > 0 ? prevCol(s, last) : 0;
                if (op) {
                    VimRange r;
                    r.a = d.cur;
                    r.b = {d.cur.line, col};
                    r.inclusive = true;
                    r.valid = true;
                    applyOperator(c, op, r, totalCount(), "g_");
                    op = 0;
                    opCount = 0;
                } else if (mode == VimMode::Visual || mode == VimMode::VisualLine) {
                    extendVisualDest(c, {d.cur.line, col}, true);
                } else {
                    moveTo(c, {d.cur.line, col}, false);
                }
                count = 0;
                return;
            }
            cancelPending();
            return;
        }
        if (p == 'f' || p == 'F' || p == 't' || p == 'T') {
            const std::string target = symText(typedCase(sym, upper));
            if (target.empty()) { cancelPending(); return; }
            doFind(c, p, target, count > 0 ? count : 1);
            return;
        }
        if (p == 'r') {
            const std::string ch = symText(typedCase(sym, upper));
            if (ch.empty()) { cancelPending(); return; }
            if (mode == VimMode::Visual || mode == VimMode::VisualLine) replaceSelectionWith(c, ch);
            else replaceChars(c, ch, count > 0 ? count : 1);
            count = 0;
            return;
        }
        if (p == 'i' || p == 'a') {
            if (op) {
                const VimRange r = textObject(d, p, sym, upper, totalCount());
                if (r.valid) {
                    std::string k(1, p);
                    k += upper && sym < 128 ? std::string(1, static_cast<char>(std::toupper(static_cast<int>(sym)))) : std::string(1, static_cast<char>(sym));
                    applyOperator(c, op, r, totalCount(), k);
                }
                op = 0;
                opCount = 0;
                count = 0;
            } else if (mode == VimMode::Visual || mode == VimMode::VisualLine) {
                const VimRange r = textObject(d, p, sym, upper, count > 0 ? count : 1);
                extendVisualTo(c, r);
                count = 0;
            }
            return;
        }
        cancelPending();
    }
    void opKey(Ctx& c, uint32_t sym, bool upper) {
        Doc& d = c.d;
        if (sym >= '0' && sym <= '9' && (count > 0 || sym != '0')) {
            count = std::min(999999999, count * 10 + static_cast<int>(sym - '0'));
            return;
        }
        if (sym == static_cast<uint32_t>(op)) {
            applyOperator(c, op, lineRange(d, d.cur.line, d.cur.line + totalCount() - 1), totalCount(), std::string(1, op));
            op = 0;
            opCount = 0;
            count = 0;
            return;
        }
        if (sym == 'g' && upper) {  // G
            std::string keys;
            const int n = totalCount();
            const VimRange r = motionFor(d, 'G', false, n, opCount > 0 || count > 0, keys);
            if (r.valid) applyOperator(c, op, r, n, keys);
            op = 0;
            opCount = 0;
            count = 0;
            return;
        }
        if (sym == 'g' || sym == 'i' || sym == 'a') { pending = static_cast<char>(sym); return; }
        if (sym == 'f' || sym == 't') { pending = upper ? static_cast<char>(sym - 32) : static_cast<char>(sym); return; }
        // "cw" on a word changes to the end of that word ("ce", or "cl" on its last char), like Vim.
        // With a count it is c{count-1}w + e, which is where Vim lands too.
        if (op == 'c' && (sym == 'w' || sym == 'W') && klass(d, d.cur, upper) != 1) {
            const int n = totalCount();
            VimRange r;
            r.a = d.cur;
            if (n == 1) {
                Pos a = d.cur, b = d.cur;
                if (upper) bigRun(d, d.cur, a, b);
                else wordRun(d, d.cur, a, b);
                const Pos nx = chRight(d, d.cur);
                if (nx == d.cur || klass(d, nx, upper) != klass(d, d.cur, upper)) b = incEnd(d, d.cur);  // on the last char: change only it
                r.b = b;
                r.valid = true;
            } else {
                Pos b = d.cur;
                for (int i = 0; i < n - 1; i++) b = wordFwd(d, b, upper);
                r.b = wordEnd(d, b, upper);
                r.inclusive = true;
                r.valid = true;
            }
            applyOperator(c, op, r, n, upper ? "W" : "w");
            op = 0;
            opCount = 0;
            count = 0;
            return;
        }
        std::string keys;
        const int n = totalCount();
        const VimRange r = motionFor(d, sym, upper, n, opCount > 0 || count > 0, keys);
        if (r.valid) applyOperator(c, op, r, n, keys);
        else cancelPending();
        op = 0;
        opCount = 0;
        count = 0;
    }

    bool process(Ctx& c, uint32_t sym, bool ctrl, bool shift) {
        Doc& d = c.d;
        bool upper = shift;
        if (sym >= XKB_KEY_A && sym <= XKB_KEY_Z) {
            sym = sym - XKB_KEY_A + XKB_KEY_a;
            upper = true;
        }

        if (mode == VimMode::Insert) {
            if (sym == XKB_KEY_Escape) {
                finishInsert(d);
                mode = VimMode::Normal;
                cancelPending();
                lastInsertCh = 0;
                if (d.cur.col > 0) d.setCursor(d.left(d.cur), false);
                if (c.visible) c.visible();
                return true;
            }
            if (sym != XKB_KEY_j && sym != XKB_KEY_k) lastInsertCh = 0;
            return false;
        }

        const bool vis = mode == VimMode::Visual || mode == VimMode::VisualLine;

        if (ctrl) {
            if (sym == XKB_KEY_r) { cancelPending(); d.redo(); if (c.visible) c.visible(); return true; }
            if (sym == XKB_KEY_d && c.halfPage) { c.halfPage(1); return true; }
            if (sym == XKB_KEY_u && c.halfPage) { c.halfPage(-1); return true; }
            cancelPending();
            return false;  // preserve all the other Ctrl editor shortcuts
        }

        if (pending) { prefixKey(c, sym, upper); return true; }
        if (op) { opKey(c, sym, upper); return true; }

        if (sym >= '0' && sym <= '9' && (count > 0 || sym != '0')) {
            count = std::min(999999999, count * 10 + static_cast<int>(sym - '0'));
            return true;
        }

        switch (sym) {
            case XKB_KEY_Escape:
                cancelPending();
                if (vis) { mode = VimMode::Normal; d.anchor = d.cur; if (c.visible) c.visible(); }
                else if (d.hasSelection()) d.anchor = d.cur;
                return true;
            case 'h': case 'l': case 'w': case 'b': case 'e': case '0': case '^': case '$':
            case '{': case '}': case '(': case ')': case ';': case ',':
            case XKB_KEY_Left: case XKB_KEY_Right:
                plainMotion(c, sym, upper, vis);
                return true;
            case 'j': case 'k': case XKB_KEY_Up: case XKB_KEY_Down:
                if (upper && sym == 'j') {
                    if (vis) visualOperator(c, 'J');
                    else joinLines(c, count > 0 ? count : 2);
                    count = 0;
                    return true;
                }
                if (upper && sym == 'k') { count = 0; return true; }  // K: no man page here
                plainMotion(c, sym, upper, vis);
                return true;
            case 'g':
                if (upper) plainMotion(c, 'G', false, vis);
                else pending = 'g';
                return true;
            case 'f': case 't':
                pending = upper ? static_cast<char>(sym - 32) : static_cast<char>(sym);
                return true;
            case 'r':
                if (upper) { count = 0; return true; }  // R (replace mode) is not supported
                pending = 'r';
                return true;
            case 'v':
                if (upper) {
                    if (mode == VimMode::VisualLine) { mode = VimMode::Normal; d.anchor = d.cur; }
                    else { mode = VimMode::VisualLine; d.anchor = {d.cur.line, 0}; d.cur = d.anchor; snapVisualLine(c); }
                } else if (mode == VimMode::Visual) {
                    mode = VimMode::Normal;
                    d.anchor = d.cur;
                } else if (mode == VimMode::VisualLine) {
                    mode = VimMode::Visual;
                } else {
                    mode = VimMode::Visual;
                    d.anchor = d.cur;
                }
                if (c.visible) c.visible();
                return true;
            case 'o':
                if (vis) {
                    std::swap(d.anchor, d.cur);
                    if (mode == VimMode::VisualLine) snapVisualLine(c);
                    if (c.visible) c.visible();
                    return true;
                }
                openLine(c, upper);
                return true;
            case 'i':
                if (vis) { pending = 'i'; return true; }
                if (upper) {
                    const Pos at{d.cur.line, firstNonBlank(d.lines[static_cast<size_t>(d.cur.line)])};
                    moveTo(c, at, false);
                    insertCommand(c, "I", at);
                } else insertCommand(c, "i", d.cur);
                return true;
            case 'a':
                if (vis) { pending = 'a'; return true; }
                if (upper) {
                    const Pos at{d.cur.line, lineLen(d, d.cur.line)};
                    moveTo(c, at, false);
                    insertCommand(c, "A", at);
                } else {
                    Pos at = d.cur;
                    if (at.col < lineLen(d, at.line)) at = chRight(d, at);
                    insertCommand(c, "a", at);
                }
                return true;
            case 'd': case 'c': case 'y': case '>': case '<':
                if (vis) {
                    visualOperator(c, static_cast<char>(sym));
                } else if (upper && (sym == 'd' || sym == 'c')) {
                    // D and C are d$ and c$ (with the count on $).
                    std::string keys;
                    const int n = std::max(1, count);
                    const VimRange r = motionFor(d, '$', false, n, count > 0, keys);
                    applyOperator(c, static_cast<char>(sym), r, n, "$");
                    count = 0;
                } else if (upper && sym == 'y') {
                    const int n = std::max(1, count);
                    applyOperator(c, 'y', lineRange(d, d.cur.line, d.cur.line + n - 1), n, "y");
                    count = 0;
                } else {
                    op = static_cast<char>(sym);
                    opCount = count;
                    count = 0;
                }
                return true;
            case 'x':
                if (vis) visualOperator(c, 'x');
                else { deleteChars(c, count > 0 ? count : 1, upper); count = 0; }
                return true;
            case 's':
                if (vis) { visualOperator(c, 'c'); return true; }
                if (upper) {
                    applyOperator(c, 'c', lineRange(d, d.cur.line, d.cur.line + std::max(1, count) - 1), std::max(1, count), "c");
                    count = 0;
                } else {
                    substChars(c, count > 0 ? count : 1);
                    count = 0;
                }
                return true;
            case 'p':
                if (vis) { visualOperator(c, 'p'); }
                else { paste(c, upper, count > 0 ? count : 1); count = 0; }
                return true;
            case 'u':
                if (vis) visualOperator(c, upper ? 'U' : 'u');
                else if (!upper) { cancelPending(); d.undo(); if (c.visible) c.visible(); }
                return true;
            case '.':
                dotRepeat(c);
                return true;
            case '/':
                if (c.find) c.find();
                return true;
            default:
                count = 0;
                return true;
        }
    }

    void feedKeys(Ctx& c, const std::string& keys) {
        for (const unsigned char ch : keys) {
            const bool sh = ch >= 'A' && ch <= 'Z';
            process(c, ch, false, sh);
        }
    }
    void dotRepeat(Ctx& c) {
        if (!changeValid) return;
        const int n = count > 0 ? count : changeCount;
        const bool saved = replaying;
        replaying = true;
        if (changeInsertMode) {
            feedKeys(c, changeKeys);
            if (mode == VimMode::Insert) {
                std::string all;
                const size_t cap = changeInsert.empty() ? 0 : std::max<size_t>(1, kMaxFile / changeInsert.size());
                const int times = static_cast<int>(std::min<size_t>(static_cast<size_t>(std::max(1, n)), cap));
                for (int i = 0; i < times; i++) all += changeInsert;
                if (!all.empty()) c.d.insertText(all, 1);
                process(c, XKB_KEY_Escape, false, false);
            }
        } else {
            std::string keys;
            if (n > 1) keys = std::to_string(n);
            keys += changeKeys;
            feedKeys(c, keys);
        }
        replaying = saved;
        count = 0;
    }

    // Zero-latency Insert chord check: call when a single typed UTF-8 char arrives in Insert mode.
    // Returns true if the char completed `jk` or `kj` (it removes the previous char and enters Normal mode).
    bool tryInsertChord(Doc& d, const std::string& inserted, Clock::time_point now = Clock::now()) {
        if (!enabled || !chords || mode != VimMode::Insert || d.readOnly || d.hasSelection()) {
            lastInsertCh = 0;
            return false;
        }
        if (inserted.size() == 1 && (inserted[0] == 'j' || inserted[0] == 'k')) {
            const char ch = inserted[0];
            const bool pair = (lastInsertCh == 'j' && ch == 'k') || (lastInsertCh == 'k' && ch == 'j');
            const auto dt = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastInsertAt).count();
            if (pair && dt <= chordMs && d.cur.col > 0) {
                const std::string& line = d.lines[static_cast<size_t>(d.cur.line)];
                if (line[static_cast<size_t>(d.cur.col - 1)] == lastInsertCh) {
                    d.replaceRange({d.cur.line, d.cur.col - 1}, {d.cur.line, d.cur.col}, "", true, 0);
                    d.cur = d.anchor = d.clampPos({d.cur.line, std::max(0, d.cur.col - 1)});
                    d.fixCursorAfter();
                    finishInsert(d);
                    mode = VimMode::Normal;
                    pending = 0;
                    count = 0;
                    op = 0;
                    lastInsertCh = 0;
                    return true;
                }
            }
            lastInsertCh = ch;
            lastInsertAt = now;
            return false;
        }
        lastInsertCh = 0;
        return false;
    }

    // Returns true when Vim consumed the key event.
    // `onCopy` syncs yanked text to the system clipboard when provided.
    // `onEnsureVisible` scrolls the cursor into view and marks the window dirty.
    // `onVertical` allows snapping over hidden 0-height Markdown table rows.
    // `onFind` opens Find on `/`; `onHalfPage` scrolls half a screen on Ctrl+D / Ctrl+U.
    bool handleKey(Doc& d, uint32_t sym, bool ctrl, bool shift,
                   const std::function<void(const std::string&)>& onCopy,
                   const std::function<void()>& onEnsureVisible,
                   const std::function<Pos(Pos, int)>& onVertical = nullptr,
                   const std::function<void()>& onFind = nullptr,
                   const std::function<void(int)>& onHalfPage = nullptr,
                   const std::function<std::string(const Doc&, Pos, Pos, bool)>& onVisibleText = nullptr,
                   const std::function<std::pair<Pos,Pos>(const Doc&, Pos, Pos, bool)>& onAdjustDeleteRange = nullptr) {
        if (!enabled) return false;
        Ctx c{d, onCopy, onEnsureVisible, onVertical, onFind, onHalfPage, onVisibleText, onAdjustDeleteRange};
        return process(c, sym, ctrl, shift);
    }
};

}  // namespace t3
