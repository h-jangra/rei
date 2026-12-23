// Lightweight, optional Vim-style modal editing for Text.
// Operates directly on t3::Doc, Pos, selection, and undo/redo — no separate buffer.
// No Wayland/Cairo dependencies, so it is unit-tested directly by tests/editor/test_editor.cpp.
#pragma once

#include <xkbcommon/xkbcommon-keysyms.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>

#include "document.h"

namespace t3 {

enum class VimMode { Normal, Insert, Visual };

struct VimState {
    using Clock = std::chrono::steady_clock;

    bool enabled = false;
    bool chords = true;          // configurable jk / kj insert-mode escape chords
    int chordMs = 250;
    VimMode mode = VimMode::Normal;
    char pending = 0;            // double-key Normal operator ('g', 'd', 'y')
    char lastInsertCh = 0;       // 'j' or 'k' for zero-latency jk / kj chord detection
    Clock::time_point lastInsertAt{};
    std::string yank;            // line yank ends with '\n'

    const char* modeLabel() const {
        switch (mode) {
            case VimMode::Insert: return "INSERT";
            case VimMode::Visual: return "VISUAL";
            default: return "NORMAL";
        }
    }
    bool isBlockCursor() const { return enabled && mode == VimMode::Normal; }

    void reset() {
        mode = VimMode::Normal;
        pending = 0;
        lastInsertCh = 0;
    }

    static int firstNonBlank(const std::string& s) {
        size_t i = 0;
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) i++;
        return static_cast<int>(i);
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
                    mode = VimMode::Normal;
                    pending = 0;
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
                   const std::function<void(int)>& onHalfPage = nullptr) {
        if (!enabled) return false;
        auto moveTo = [&](Pos p, bool extend) {
            d.setCursor(p, extend);
            if (onEnsureVisible) onEnsureVisible();
        };
        auto moveVert = [&](int dy, bool extend) {
            const int keep = d.wantVis;
            Pos p = onVertical ? onVertical(d.cur, dy) : d.vertical(d.cur, dy);
            d.cur = d.clampPos(p);
            if (!extend) d.anchor = d.cur;
            d.wantVis = keep < 0 ? visualColumn(d.lines[static_cast<size_t>(d.cur.line)], d.cur.col) : keep;
            if (onEnsureVisible) onEnsureVisible();
        };
        auto copyOut = [&](const std::string& s) {
            yank = s;
            if (onCopy && !s.empty()) onCopy(s);
        };

        if (mode == VimMode::Insert) {
            if (sym == XKB_KEY_Escape) {
                mode = VimMode::Normal;
                pending = 0;
                lastInsertCh = 0;
                if (d.cur.col > 0) d.setCursor(d.left(d.cur), false);
                if (onEnsureVisible) onEnsureVisible();
                return true;
            }
            // Non-j/k keys clear pending chord state inside the caller on text insert or below for nav keys.
            if (sym != XKB_KEY_j && sym != XKB_KEY_k) lastInsertCh = 0;
            return false;
        }

        const bool vis = mode == VimMode::Visual;
        if (ctrl && (sym == XKB_KEY_r || sym == XKB_KEY_R)) {
            d.redo();
            if (onEnsureVisible) onEnsureVisible();
            return true;
        }
        if (ctrl && (sym == XKB_KEY_d || sym == XKB_KEY_D) && onHalfPage) {
            onHalfPage(1);
            return true;
        }
        if (ctrl && (sym == XKB_KEY_u || sym == XKB_KEY_U) && onHalfPage) {
            onHalfPage(-1);
            return true;
        }
        if (ctrl) return false;  // preserve all Ctrl editor shortcuts (save, open, find, tabs, sidebar...)

        if (pending == 'g') {
            pending = 0;
            if (sym == XKB_KEY_g) { moveTo({0, 0}, vis); return true; }
        }
        if (pending == 'd') {
            pending = 0;
            if (sym == XKB_KEY_d && !d.readOnly) {
                const int l = d.cur.line;
                copyOut(d.lines[static_cast<size_t>(l)] + "\n");
                if (d.lineCount() == 1) d.replaceRange({0, 0}, {0, static_cast<int>(d.lines[0].size())}, "", true, 0);
                else if (l + 1 < d.lineCount()) d.replaceRange({l, 0}, {l + 1, 0}, "", true, 0);
                else d.replaceRange({l - 1, static_cast<int>(d.lines[static_cast<size_t>(l - 1)].size())}, {l, static_cast<int>(d.lines[static_cast<size_t>(l)].size())}, "", true, 0);
                d.cur = d.anchor = d.clampPos({l, 0});
                d.fixCursorAfter();
                if (onEnsureVisible) onEnsureVisible();
                return true;
            }
        }
        if (pending == 'y') {
            pending = 0;
            if (sym == XKB_KEY_y) {
                copyOut(d.lines[static_cast<size_t>(d.cur.line)] + "\n");
                return true;
            }
        }

        switch (sym) {
            case XKB_KEY_Escape:
                pending = 0;
                if (vis) { mode = VimMode::Normal; d.anchor = d.cur; if (onEnsureVisible) onEnsureVisible(); }
                return true;
            case XKB_KEY_h: case XKB_KEY_Left: moveTo(d.left(d.cur), vis); return true;
            case XKB_KEY_l: case XKB_KEY_Right: moveTo(d.right(d.cur), vis); return true;
            case XKB_KEY_k: case XKB_KEY_Up: moveVert(-1, vis); return true;
            case XKB_KEY_j: case XKB_KEY_Down: moveVert(1, vis); return true;
            case XKB_KEY_w: moveTo(d.wordRight(d.cur), vis); return true;
            case XKB_KEY_b: moveTo(d.wordLeft(d.cur), vis); return true;
            case XKB_KEY_e: {
                Pos p = d.wordRight(d.cur);
                if (p.col > 0) p = d.left(p);
                moveTo(p, vis);
                return true;
            }
            case XKB_KEY_0: moveTo({d.cur.line, 0}, vis); return true;
            case XKB_KEY_dollar: moveTo({d.cur.line, static_cast<int>(d.lines[static_cast<size_t>(d.cur.line)].size())}, vis); return true;
            case XKB_KEY_g:
                if (shift) moveTo(d.endPos(), vis);
                else pending = 'g';
                return true;
            case XKB_KEY_G: moveTo(d.endPos(), vis); return true;
            case XKB_KEY_v:
                if (vis) { mode = VimMode::Normal; d.anchor = d.cur; }
                else { mode = VimMode::Visual; d.anchor = d.cur; }
                if (onEnsureVisible) onEnsureVisible();
                return true;
            case XKB_KEY_i:
                if (shift) {
                    if (!d.readOnly) { mode = VimMode::Insert; lastInsertCh = 0; moveTo({d.cur.line, firstNonBlank(d.lines[static_cast<size_t>(d.cur.line)])}, false); }
                } else if (!d.readOnly) {
                    mode = VimMode::Insert; lastInsertCh = 0; d.anchor = d.cur; if (onEnsureVisible) onEnsureVisible();
                }
                return true;
            case XKB_KEY_I:
                if (!d.readOnly) { mode = VimMode::Insert; lastInsertCh = 0; moveTo({d.cur.line, firstNonBlank(d.lines[static_cast<size_t>(d.cur.line)])}, false); }
                return true;
            case XKB_KEY_a:
                if (shift) {
                    if (!d.readOnly) { mode = VimMode::Insert; lastInsertCh = 0; moveTo({d.cur.line, static_cast<int>(d.lines[static_cast<size_t>(d.cur.line)].size())}, false); }
                } else if (!d.readOnly) {
                    mode = VimMode::Insert; lastInsertCh = 0; d.cur = d.right(d.cur); d.anchor = d.cur; if (onEnsureVisible) onEnsureVisible();
                }
                return true;
            case XKB_KEY_A:
                if (!d.readOnly) { mode = VimMode::Insert; lastInsertCh = 0; moveTo({d.cur.line, static_cast<int>(d.lines[static_cast<size_t>(d.cur.line)].size())}, false); }
                return true;
            case XKB_KEY_o:
                if (!d.readOnly) {
                    const int l = d.cur.line, e = static_cast<int>(d.lines[static_cast<size_t>(l)].size());
                    d.replaceRange({l, e}, {l, e}, "\n", true, 0);
                    d.cur = d.anchor = {l + 1, 0};
                    d.fixCursorAfter();
                    mode = VimMode::Insert; lastInsertCh = 0;
                    if (onEnsureVisible) onEnsureVisible();
                }
                return true;
            case XKB_KEY_O:
                if (!d.readOnly) {
                    const int l = d.cur.line;
                    d.replaceRange({l, 0}, {l, 0}, "\n", true, 0);
                    d.cur = d.anchor = {l, 0};
                    d.fixCursorAfter();
                    mode = VimMode::Insert; lastInsertCh = 0;
                    if (onEnsureVisible) onEnsureVisible();
                }
                return true;
            case XKB_KEY_x:
                if (!d.readOnly) {
                    if (vis && d.hasSelection()) { copyOut(d.selectedText()); d.deleteSelection(); mode = VimMode::Normal; }
                    else d.deleteForward(false);
                    if (onEnsureVisible) onEnsureVisible();
                }
                return true;
            case XKB_KEY_d:
                if (vis && d.hasSelection() && !d.readOnly) {
                    copyOut(d.selectedText()); d.deleteSelection(); mode = VimMode::Normal;
                    if (onEnsureVisible) onEnsureVisible();
                } else pending = 'd';
                return true;
            case XKB_KEY_y:
                if (vis && d.hasSelection()) {
                    copyOut(d.selectedText()); d.anchor = d.cur; mode = VimMode::Normal;
                    if (onEnsureVisible) onEnsureVisible();
                } else pending = 'y';
                return true;
            case XKB_KEY_p:
                if (!d.readOnly && !yank.empty()) {
                    if (yank.back() == '\n') {
                        const int l = d.cur.line, e = static_cast<int>(d.lines[static_cast<size_t>(l)].size());
                        std::string line = yank; line.pop_back();
                        d.replaceRange({l, e}, {l, e}, "\n" + line, true, 0);
                        d.cur = d.anchor = {l + 1, 0};
                        d.fixCursorAfter();
                    } else d.insertText(yank);
                    if (onEnsureVisible) onEnsureVisible();
                }
                return true;
            case XKB_KEY_u:
                d.undo();
                if (onEnsureVisible) onEnsureVisible();
                return true;
            case XKB_KEY_slash:
                if (onFind) onFind();
                return true;
            default:
                return true;
        }
    }
};

}  // namespace t3
