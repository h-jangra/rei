// Pure C++ Markdown helpers for Text: YAML frontmatter & presentation slide splitting,
// block element detection (headings, tables, images, fences, rules, quotes), inline
// byte-offset mapping for live preview, and safe sidebar filename validation.
// No Wayland or Cairo dependencies, so it is tested directly by tests/editor/test_editor.cpp.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>
#include <vector>

namespace t3 {

inline std::string mdTrim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r");
    if (a == std::string::npos) return "";
    const size_t b = s.find_last_not_of(" \t\r");
    return s.substr(a, b - a + 1);
}

inline std::string mdLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline std::string mdUnquote(std::string s) {
    s = mdTrim(s);
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

inline bool mdIsFenceLine(const std::string& s, char* fenceCh = nullptr, std::string* lang = nullptr) {
    size_t i = 0;
    while (i < s.size() && s[i] == ' ' && i < 3) i++;
    if (s.compare(i, 3, "```") != 0 && s.compare(i, 3, "~~~") != 0) return false;
    if (fenceCh) *fenceCh = s[i];
    if (lang) {
        size_t j = i;
        while (j < s.size() && s[j] == s[i]) j++;
        std::string info = mdTrim(s.substr(j));
        const size_t sp = info.find_first_of(" \t");
        *lang = sp == std::string::npos ? info : info.substr(0, sp);
    }
    return true;
}

inline bool mdIsRuleLine(const std::string& s) {
    char c = 0;
    int n = 0;
    for (char ch : s) {
        if (ch == ' ' || ch == '\t' || ch == '\r') continue;
        if (ch != '-' && ch != '*' && ch != '_') return false;
        if (c && ch != c) return false;
        c = ch;
        n++;
    }
    return n >= 3;
}

// Returns heading level 1..6 and fills contentStart (byte offset after "# "), or 0.
inline int mdHeadingLevel(const std::string& s, size_t* contentStart = nullptr) {
    size_t h = 0;
    while (h < s.size() && s[h] == '#') h++;
    if (h < 1 || h > 6 || h >= s.size() || s[h] != ' ') return 0;
    if (contentStart) *contentStart = h + 1;
    return static_cast<int>(h);
}

// Matches a standalone image line: ![alt](path) with optional whitespace.
inline bool mdParseImageLine(const std::string& s, std::string& alt, std::string& path) {
    const std::string t = mdTrim(s);
    if (t.size() < 5 || t[0] != '!' || t[1] != '[') return false;
    const size_t close = t.find("](", 2);
    if (close == std::string::npos) return false;
    const size_t end = t.find(')', close + 2);
    if (end == std::string::npos || end + 1 != t.size()) return false;
    alt = t.substr(2, close - 2);
    path = mdUnquote(t.substr(close + 2, end - close - 2));
    // Strip optional title inside markdown image destination: path "title"
    if (!path.empty() && path.find(' ') != std::string::npos && path.find('/') == std::string::npos) {
        const size_t sp = path.find(' ');
        if (path[sp + 1] == '"' || path[sp + 1] == '\'') path = path.substr(0, sp);
    } else if (const size_t q = path.find(" \""); q != std::string::npos) {
        path = mdTrim(path.substr(0, q));
    }
    return !path.empty();
}

// ---- Tables ----------------------------------------------------------------------------------------------------------------------------
inline std::vector<std::string> mdSplitTableRow(const std::string& line) {
    std::string t = mdTrim(line);
    if (!t.empty() && t.front() == '|') t.erase(0, 1);
    if (!t.empty() && t.back() == '|') t.pop_back();
    std::vector<std::string> cells;
    std::string cur;
    for (size_t i = 0; i < t.size(); i++) {
        if (t[i] == '\\' && i + 1 < t.size() && t[i + 1] == '|') { cur += '|'; i++; }
        else if (t[i] == '|') { cells.push_back(mdTrim(cur)); cur.clear(); }
        else cur += t[i];
    }
    cells.push_back(mdTrim(cur));
    return cells;
}

inline bool mdIsTableSepLine(const std::string& line, std::vector<int>* aligns = nullptr) {
    if (line.find('|') == std::string::npos && line.find('-') == std::string::npos) return false;
    const auto cells = mdSplitTableRow(line);
    if (cells.empty()) return false;
    if (aligns) aligns->clear();
    bool anyPipe = line.find('|') != std::string::npos;
    if (!anyPipe && cells.size() < 2) return false;
    for (const auto& c : cells) {
        if (c.empty()) return false;
        size_t a = 0, b = c.size();
        const bool left = c[a] == ':';
        const bool right = b > 0 && c[b - 1] == ':';
        if (left) a++;
        if (right && b > a) b--;
        if (b <= a) return false;
        int dashes = 0;
        for (size_t i = a; i < b; i++) {
            if (c[i] != '-') return false;
            dashes++;
        }
        if (dashes < 1) return false;
        if (aligns) aligns->push_back(left && right ? 1 : right ? 2 : 0);
    }
    return true;
}

// Shrinks table column widths to fit `viewW`: wide columns give space first and none goes
// below `floorW`. Widths stay over the view (the table scrolls) when even the floor does not fit.
inline std::vector<double> mdFitTableCols(std::vector<double> widths, double viewW, double floorW) {
    double sum = 0;
    for (double w : widths) sum += w;
    for (int pass = 0; pass < 4 && sum > viewW; pass++) {
        double fixed = 0, flex = 0;
        for (double w : widths) { if (w <= floorW) fixed += w; else flex += w; }
        if (flex <= 0) break;
        const double scale = std::max(0.0, viewW - fixed) / flex;
        sum = 0;
        for (double& w : widths) {
            if (w > floorW) w = std::max(floorW, w * scale);
            sum += w;
        }
    }
    return widths;
}

struct MdTable {
    int startLine = 0, endLine = 0;  // inclusive
    std::vector<std::string> header;
    std::vector<int> aligns;         // 0 left, 1 center, 2 right
    std::vector<std::vector<std::string>> rows;
};

inline bool mdParseTableAt(const std::vector<std::string>& lines, int start, MdTable& out) {
    if (start < 0 || start + 1 >= static_cast<int>(lines.size())) return false;
    if (lines[static_cast<size_t>(start)].find('|') == std::string::npos) return false;
    std::vector<int> aligns;
    if (!mdIsTableSepLine(lines[static_cast<size_t>(start + 1)], &aligns)) return false;
    out = {};
    out.startLine = start;
    out.header = mdSplitTableRow(lines[static_cast<size_t>(start)]);
    if (out.header.empty()) return false;
    out.aligns = std::move(aligns);
    const size_t cols = out.header.size();
    out.aligns.resize(cols, 0);
    int l = start + 2;
    while (l < static_cast<int>(lines.size())) {
        const std::string& rowLine = lines[static_cast<size_t>(l)];
        if (mdTrim(rowLine).empty() || rowLine.find('|') == std::string::npos) break;
        auto row = mdSplitTableRow(rowLine);
        row.resize(cols);
        out.rows.push_back(std::move(row));
        l++;
    }
    out.endLine = l - 1;
    return true;
}

inline std::string mdFormatTable(const MdTable& tbl) {
    const size_t cols = tbl.header.size();
    if (cols == 0) return "";
    auto esc = [](const std::string& cell) {
        std::string out;
        for (char c : cell) {
            if (c == '\r' || c == '\n') out += ' ';
            else if (c == '|') out += "\\|";
            else out += c;
        }
        return mdTrim(out);
    };
    auto joinRow = [&](const std::vector<std::string>& row) {
        std::string s = "|";
        for (size_t c = 0; c < cols; c++) {
            s += " " + (c < row.size() ? esc(row[c]) : std::string()) + " |";
        }
        return s;
    };
    std::string out = joinRow(tbl.header) + "\n|";
    for (size_t c = 0; c < cols; c++) {
        const int al = c < tbl.aligns.size() ? tbl.aligns[c] : 0;
        out += al == 1 ? " :---: |" : al == 2 ? " ---: |" : " --- |";
    }
    for (const auto& r : tbl.rows) out += "\n" + joinRow(r);
    return out;
}

inline void mdTableInsertRow(MdTable& tbl, int at) {
    const size_t cols = tbl.header.size();
    if (cols == 0) return;
    at = std::clamp(at, 0, static_cast<int>(tbl.rows.size()));
    tbl.rows.insert(tbl.rows.begin() + at, std::vector<std::string>(cols));
}

inline bool mdTableDeleteRow(MdTable& tbl, int rowIdx) {
    if (rowIdx < 0 || rowIdx >= static_cast<int>(tbl.rows.size())) return false;
    tbl.rows.erase(tbl.rows.begin() + rowIdx);
    return true;
}

inline void mdTableInsertCol(MdTable& tbl, int at) {
    const size_t cols = tbl.header.size();
    at = std::clamp(at, 0, static_cast<int>(cols));
    tbl.header.insert(tbl.header.begin() + at, "Column");
    if (tbl.aligns.size() < cols) tbl.aligns.resize(cols, 0);
    tbl.aligns.insert(tbl.aligns.begin() + at, 0);
    for (auto& r : tbl.rows) {
        if (r.size() < cols) r.resize(cols);
        r.insert(r.begin() + at, "");
    }
}

inline bool mdTableDeleteCol(MdTable& tbl, int colIdx) {
    const size_t cols = tbl.header.size();
    if (cols <= 1 || colIdx < 0 || colIdx >= static_cast<int>(cols)) return false;
    tbl.header.erase(tbl.header.begin() + colIdx);
    if (static_cast<size_t>(colIdx) < tbl.aligns.size()) tbl.aligns.erase(tbl.aligns.begin() + colIdx);
    for (auto& r : tbl.rows) {
        if (static_cast<size_t>(colIdx) < r.size()) r.erase(r.begin() + colIdx);
    }
    return true;
}

// ---- YAML Frontmatter & Presentation ---------------------------------------------------------------------------------------------------
struct PresMeta {
    bool hasFrontmatter = false;
    int fmEndLine = -1;            // inclusive line index of closing --- (or -1)
    bool valid = false;            // valid AND enabled presentation metadata
    std::string title, author;
    std::string theme = "default"; // default, dark, light, accent, minimal
    std::string transition = "none"; // none, fade, slide
};

inline bool mdParseBool(const std::string& raw, bool& out) {
    const std::string v = mdLower(mdUnquote(raw));
    if (v == "true" || v == "yes" || v == "on" || v == "1") { out = true; return true; }
    if (v == "false" || v == "no" || v == "off" || v == "0") { out = false; return true; }
    return false;
}

inline int findFrontmatterEnd(const std::vector<std::string>& lines) {
    if (lines.size() < 2 || mdTrim(lines[0]) != "---") return -1;
    const int limit = std::min<int>(static_cast<int>(lines.size()), 100);
    for (int i = 1; i < limit; i++) {
        const std::string t = mdTrim(lines[static_cast<size_t>(i)]);
        if (t == "---" || t == "...") return i;
    }
    return -1;
}

inline PresMeta parsePresentationMeta(const std::vector<std::string>& lines) {
    PresMeta m;
    const int end = findFrontmatterEnd(lines);
    if (end < 0) return m;
    m.hasFrontmatter = true;
    m.fmEndLine = end;
    bool hasExplicitFlag = false, explicitEnabled = false;
    bool hasTheme = false, hasTransition = false, hasTitle = false;
    for (int i = 1; i < end; i++) {
        const std::string& raw = lines[static_cast<size_t>(i)];
        const std::string t = mdTrim(raw);
        if (t.empty() || t[0] == '#') continue;
        const size_t colon = t.find(':');
        if (colon == std::string::npos || colon == 0) continue;
        const std::string key = mdLower(mdTrim(t.substr(0, colon)));
        std::string val = mdTrim(t.substr(colon + 1));
        // Strip trailing inline YAML comment outside quotes.
        if (!val.empty() && val.front() != '"' && val.front() != '\'') {
            const size_t hash = val.find(" #");
            if (hash != std::string::npos) val = mdTrim(val.substr(0, hash));
        }
        val = mdUnquote(val);
        if (key == "title") { m.title = val; hasTitle = !val.empty(); }
        else if (key == "author") { m.author = val; }
        else if (key == "theme" && !val.empty()) { m.theme = mdLower(val); hasTheme = true; }
        else if (key == "transition" && !val.empty()) { m.transition = mdLower(val); hasTransition = true; }
        else if (key == "presentation" || key == "slides") {
            bool b = false;
            if (mdParseBool(val, b)) { hasExplicitFlag = true; explicitEnabled = b; }
        }
    }
    // Enabled when explicitly turned on, or when title is paired with presentation keys (theme/transition)
    // and not explicitly disabled.
    if (hasExplicitFlag) m.valid = explicitEnabled;
    else m.valid = hasTitle && (hasTheme || hasTransition);
    return m;
}

inline std::vector<std::string> splitSlides(const std::vector<std::string>& lines, const PresMeta& meta) {
    std::vector<std::string> slides;
    const int start = meta.hasFrontmatter ? meta.fmEndLine + 1 : 0;
    std::string cur;
    bool fenced = false;
    char fenceCh = 0;
    auto pushSlide = [&] {
        const std::string trimmed = mdTrim(cur);
        if (!trimmed.empty()) slides.push_back(trimmed);
        cur.clear();
    };
    for (int i = start; i < static_cast<int>(lines.size()); i++) {
        const std::string& line = lines[static_cast<size_t>(i)];
        char ch = 0;
        if (mdIsFenceLine(line, &ch)) {
            if (!fenced) { fenced = true; fenceCh = ch; }
            else if (ch == fenceCh) fenced = false;
            cur += line + "\n";
            continue;
        }
        if (!fenced && mdTrim(line) == "---") {
            pushSlide();
            continue;
        }
        cur += line + "\n";
    }
    pushSlide();
    return slides;
}

inline const char* mdSlidesTemplate() {
    return "---\n"
           "title: Presentation\n"
           "author: \n"
           "theme: default\n"
           "transition: fade\n"
           "presentation: true\n"
           "---\n"
           "\n"
           "# Title Slide\n"
           "\n"
           "Subtitle or speaker notes.\n"
           "\n"
           "---\n"
           "\n"
           "## Second Slide\n"
           "\n"
           "- Point one\n"
           "- Point two\n"
           "\n"
           "---\n"
           "\n"
           "## Summary\n"
           "\n"
           "Thank you!\n";
}

// ---- Inline Live Preview Mapping -------------------------------------------------------------------------------------------------------
// Maps a Markdown line's inline formatting to display text + spans + raw byte positions.
// Keeps the original raw string untouched while allowing accurate cursor hit-testing.
enum class InlineKind : uint8_t { Bold, Italic, Strike, Highlight, Code, Link, Syntax };
struct InlineSpan { int start = 0, end = 0; InlineKind kind = InlineKind::Bold; };

inline bool mdInlinePunct(char c) { return std::ispunct(static_cast<unsigned char>(c)) != 0; }
inline bool mdInlineWord(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || (static_cast<unsigned char>(c) & 0x80); }

inline size_t mdInlineFindClose(const std::string& s, const char* mark, size_t from) {
    const size_t n = std::strlen(mark);
    for (size_t j = s.find(mark, from); j != std::string::npos; j = s.find(mark, j + 1)) {
        if (j > from && s[j - 1] != ' ' && s[j - 1] != '\n') {
            if (n == 1 && j + 1 < s.size() && s[j + 1] == mark[0]) continue;
            return j;
        }
    }
    return std::string::npos;
}

// When `revealAll` is true, reveals all syntax on the range.
// Otherwise when `cursorCol >= 0` (byte offset relative to `s`), reveals delimiters ONLY for
// the inline element(s) containing `cursorCol` (element-level Typora reveal).
// Always stores exact raw byte offsets relative to `s` in `dispToRaw`.
inline void mdFormatInlineMapped(const std::string& s, size_t from, size_t to,
                                 std::string& out, std::vector<int>& dispToRaw,
                                 std::vector<InlineSpan>& spans, bool revealAll, int cursorCol = -1) {
    auto emitChar = [&](char ch, size_t rawIdx) {
        out.push_back(ch);
        dispToRaw.push_back(static_cast<int>(rawIdx));
    };
    auto emitSlice = [&](size_t a, size_t b, bool syntax) {
        const int st = static_cast<int>(out.size());
        for (size_t k = a; k < b; k++) emitChar(s[k], k);
        if (syntax && static_cast<int>(out.size()) > st) spans.push_back({st, static_cast<int>(out.size()), InlineKind::Syntax});
    };
    auto hitCursor = [&](size_t elemStart, size_t elemEnd) {
        if (revealAll) return true;
        return cursorCol >= static_cast<int>(elemStart) && cursorCol <= static_cast<int>(elemEnd);
    };
    for (size_t i = from; i < to;) {
        // Escaped punctuation
        if (s[i] == '\\' && i + 1 < to && mdInlinePunct(s[i + 1])) {
            if (hitCursor(i, i + 2)) emitSlice(i, i + 1, true);
            emitChar(s[i + 1], i + 1);
            i += 2;
            continue;
        }
        // Inline code
        if (s[i] == '`') {
            const size_t j = s.find('`', i + 1);
            if (j != std::string::npos && j < to && j > i + 1) {
                const bool rev = hitCursor(i, j + 1);
                if (rev) emitSlice(i, i + 1, true);
                const int st = static_cast<int>(out.size());
                emitSlice(i + 1, j, false);
                spans.push_back({st, static_cast<int>(out.size()), InlineKind::Code});
                if (rev) emitSlice(j, j + 1, true);
                i = j + 1;
                continue;
            }
        }
        // Links [label](url)
        if (s[i] == '[') {
            const size_t close = s.find("](", i + 1);
            const size_t end = close != std::string::npos && close < to ? s.find(')', close + 2) : std::string::npos;
            if (end != std::string::npos && end < to && close > i + 1) {
                const bool rev = hitCursor(i, end + 1);
                if (rev) emitSlice(i, i + 1, true);
                const int st = static_cast<int>(out.size());
                mdFormatInlineMapped(s, i + 1, close, out, dispToRaw, spans, revealAll, cursorCol);
                spans.push_back({st, static_cast<int>(out.size()), InlineKind::Link});
                if (rev) emitSlice(close, end + 1, true);
                i = end + 1;
                continue;
            }
        }
        // Autolinks
        if ((s.compare(i, 7, "http://") == 0 || s.compare(i, 8, "https://") == 0) && (i == from || !mdInlineWord(s[i - 1]))) {
            size_t e = i;
            while (e < to && s[e] != ' ' && s[e] != '\t') e++;
            while (e > i && std::strchr(".,;:!?)", s[e - 1])) e--;
            const int st = static_cast<int>(out.size());
            emitSlice(i, e, false);
            spans.push_back({st, static_cast<int>(out.size()), InlineKind::Link});
            i = e;
            continue;
        }
        // Paired markers: **, __, ~~, ==, *, _
        bool matched = false;
        const struct { const char* mark; InlineKind kind; } rules[] = {
            {"**", InlineKind::Bold}, {"__", InlineKind::Bold}, {"~~", InlineKind::Strike},
            {"==", InlineKind::Highlight}, {"*", InlineKind::Italic}, {"_", InlineKind::Italic},
        };
        for (const auto& r : rules) {
            const size_t n = std::strlen(r.mark);
            if (i + n >= to || s.compare(i, n, r.mark) != 0 || s[i + n] == ' ') continue;
            if (n == 1 && r.mark[0] == '_' && i > from && mdInlineWord(s[i - 1])) continue;
            const size_t j = mdInlineFindClose(s, r.mark, i + n);
            if (j == std::string::npos || j + n > to) continue;
            if (n == 1 && r.mark[0] == '_' && j + 1 < to && mdInlineWord(s[j + 1])) continue;
            const bool rev = hitCursor(i, j + n);
            if (rev) emitSlice(i, i + n, true);
            const int st = static_cast<int>(out.size());
            mdFormatInlineMapped(s, i + n, j, out, dispToRaw, spans, revealAll, cursorCol);
            spans.push_back({st, static_cast<int>(out.size()), r.kind});
            if (rev) emitSlice(j, j + n, true);
            i = j + n;
            matched = true;
            break;
        }
        if (matched) continue;
        emitChar(s[i], i);
        i++;
    }
}

// Expands [selA,selB) to the full raw construct only when the selection covers the construct's
// entire content (so deleting rendered content doesn't leave empty/broken Markdown like []() or ****).
inline void mdExpandDeleteRange(const std::string& s, size_t from, size_t to, int selA, int selB, int& outA, int& outB) {
    if (selA >= selB) return;
    for (size_t i = from; i < to;) {
        if (s[i] == '\\' && i + 1 < to && mdInlinePunct(s[i + 1])) { i += 2; continue; }
        if (s[i] == '`') {
            const size_t j = s.find('`', i + 1);
            if (j != std::string::npos && j < to && j > i + 1) {
                if (selA <= static_cast<int>(i + 1) && selB >= static_cast<int>(j)) { outA = std::min(outA, static_cast<int>(i)); outB = std::max(outB, static_cast<int>(j + 1)); }
                i = j + 1; continue;
            }
        }
        if (s[i] == '[') {
            const size_t close = s.find("](", i + 1);
            const size_t end = close != std::string::npos && close < to ? s.find(')', close + 2) : std::string::npos;
            if (end != std::string::npos && end < to && close > i + 1) {
                // only expand if the whole label content is selected
                if (selA <= static_cast<int>(i + 1) && selB >= static_cast<int>(close)) { outA = std::min(outA, static_cast<int>(i)); outB = std::max(outB, static_cast<int>(end + 1)); }
                else mdExpandDeleteRange(s, i + 1, close, selA, selB, outA, outB);
                i = end + 1; continue;
            }
        }
        if ((s.compare(i, 7, "http://") == 0 || s.compare(i, 8, "https://") == 0) && (i == from || !mdInlineWord(s[i - 1]))) {
            size_t e = i; while (e < to && s[e] != ' ' && s[e] != '\t') e++; while (e > i && std::strchr(".,;:!?)", s[e - 1])) e--;
            i = e; continue;
        }
        bool matched = false;
        const struct { const char* mark; } rules[] = {{"**"}, {"__"}, {"~~"}, {"=="}, {"*"}, {"_"}};
        for (const auto& r : rules) {
            const size_t n = std::strlen(r.mark);
            if (i + n >= to || s.compare(i, n, r.mark) != 0 || s[i + n] == ' ') continue;
            if (n == 1 && r.mark[0] == '_' && i > from && mdInlineWord(s[i - 1])) continue;
            const size_t j = mdInlineFindClose(s, r.mark, i + n);
            if (j == std::string::npos || j + n > to) continue;
            if (n == 1 && r.mark[0] == '_' && j + 1 < to && mdInlineWord(s[j + 1])) continue;
            if (selA <= static_cast<int>(i + n) && selB >= static_cast<int>(j)) { outA = std::min(outA, static_cast<int>(i)); outB = std::max(outB, static_cast<int>(j + n)); }
            else mdExpandDeleteRange(s, i + n, j, selA, selB, outA, outB);
            i = j + n; matched = true; break;
        }
        if (matched) continue;
        i++;
    }
}

// ---- Sidebar path safety helpers -------------------------------------------------------------------------------------------------------
inline bool validEntryName(const std::string& raw) {
    const std::string name = mdTrim(raw);
    if (name.empty() || name == "." || name == "..") return false;
    if (name.find('/') != std::string::npos || name.find('\0') != std::string::npos) return false;
    return true;
}

inline bool mdIsSameOrSubdir(const std::string& src, const std::string& dstDir) {
    if (src.empty() || dstDir.empty()) return false;
    std::string a = src, b = dstDir;
    while (a.size() > 1 && a.back() == '/') a.pop_back();
    while (b.size() > 1 && b.back() == '/') b.pop_back();
    if (a == b) return true;
    return b.size() > a.size() && b.compare(0, a.size(), a) == 0 && b[a.size()] == '/';
}

inline std::string mdSplitExtStem(const std::string& name, bool isDir, std::string& ext) {
    ext.clear();
    if (isDir) return name;
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0) return name;
    ext = name.substr(dot);
    return name.substr(0, dot);
}

}  // namespace t3
