// A searchable dropdown of units: the picker the Tools Units page had, as a component the
// converting apps (Calculator, launcher...) can drop next to a unit chip. It draws itself
// over the card of the chip and reports what was picked.
#pragma once
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "draw.h"
#include "../units.h"

struct UnitDropdown {
    struct Hit { Rect r; int arg; };  // arg: a unit index, or -2 for the search box

    bool open = false;
    std::string filter;
    size_t caret = 0;
    double scroll = 0, max = 0;
    Rect area, search;
    std::vector<Hit> hits;
    double px = 0, py = 0;
    bool inside = false;

    void openAt() { open = true; filter.clear(); caret = 0; scroll = 0; }
    void close() { open = false; filter.clear(); caret = 0; }
    void toggle() { if (open) close(); else openAt(); }
    void motion(double x, double y) { px = x; py = y; inside = true; }
    void leave() { inside = false; }

    static std::string lower(std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }
    static size_t prevChar(const std::string& s, size_t i) {
        if (i == 0) return 0;
        i--;
        while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) i--;
        return i;
    }
    static size_t nextChar(const std::string& s, size_t i) {
        if (i >= s.size()) return s.size();
        i++;
        while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) i++;
        return i;
    }

    std::vector<int> items(const std::vector<unitconv::UnUnit>& units) const {
        std::vector<int> v;
        const std::string f = lower(filter);
        for (size_t i = 0; i < units.size(); i++) {
            const std::string hay = lower(units[i].sym + " " + units[i].name);
            if (f.empty() || hay.find(f) != std::string::npos) v.push_back(static_cast<int>(i));
        }
        return v;
    }

    bool hovered(const Rect& r, int arg) {
        hits.push_back({r, arg});
        return inside && r.contains(px, py);
    }

    // Draws the list over `card` (the chip's card); `selected` is the id of the unit in use.
    void draw(cairo_t* cr, const Rect& card, const std::vector<unitconv::UnUnit>& units, const std::string& selected) {
        if (!open) return;
        hits.clear();
        area = {card.x + 10, card.y + 66, card.w - 20, card.h - 76};
        src(cr, color("surface_container_highest"));
        rrect(cr, area.x, area.y, area.w, area.h, uimetric::kWindow);
        cairo_fill(cr);
        const auto list = items(units);
        const double pad = 10, gap = 5, rowH = 38;
        const double searchH = units.size() > 14 ? 34 : 0;
        search = searchH > 0 ? Rect{area.x + pad, area.y + pad, area.w - 2 * pad, searchH} : Rect{};
        if (searchH > 0) {
            caret = std::min(caret, filter.size());
            hovered(search, -2);
            text(cr, filter.empty() ? std::string("Type to search") : filter, search.x + 8, search.y + 7, 15, false,
                 color(filter.empty() ? "on_surface_variant" : "on_surface"), filter.empty() ? 0.6 : 1, search.w - 16);
            if (!filter.empty()) {
                double cw = textWidth(filter.substr(0, caret), 15, false);
                src(cr, color("primary"));
                cairo_rectangle(cr, search.x + 8 + cw, search.y + 7, 2, 20);
                cairo_fill(cr);
            }
        }
        const Rect listR{area.x + pad, area.y + pad + searchH, area.w - 2 * pad, area.h - 2 * pad - searchH};
        const int cols = listR.w > 330 ? 2 : 1;
        const int rows = (static_cast<int>(list.size()) + cols - 1) / cols;
        const double cw = (listR.w - (cols - 1) * gap) / cols;
        max = std::max(0.0, rows * (rowH + gap) - gap - listR.h);
        scroll = std::clamp(scroll, 0.0, max);
        cairo_save(cr);
        cairo_rectangle(cr, listR.x, listR.y, listR.w, listR.h);
        cairo_clip(cr);
        for (size_t k = 0; k < list.size(); k++) {
            const Rect r{listR.x + (k % cols) * (cw + gap), listR.y + (k / cols) * (rowH + gap) - scroll, cw, rowH};
            if (r.y + r.h < listR.y || r.y > listR.y + listR.h) continue;
            const unitconv::UnUnit& u = units[static_cast<size_t>(list[k])];
            const bool on = u.id == selected;
            const Color bg = on ? color("primary") : color("surface_container_high"), fg = on ? color("on_primary") : color("on_surface");
            const bool hov = hovered(r, list[k]) && listR.contains(px, py);
            src(cr, hov ? mix(fg, bg, 0.14) : bg);
            rrect(cr, r.x, r.y, r.w, r.h, uimetric::kControl);
            cairo_fill(cr);
            text(cr, u.name + "  \xC2\xB7  " + u.sym, r.x + 16, r.y + 9, 14, true, fg, 1, r.w - 32);
        }
        cairo_restore(cr);
        if (list.empty()) text(cr, "Nothing found", listR.x + 12, listR.y + 12, 15, false, color("on_surface_variant"), 0, 0.7);
    }

    // The picked unit, -2 when the search box was clicked, -1 when nothing was.
    int click() {
        if (!open) return -1;
        for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
            if (!it->r.contains(px, py)) continue;
            if (it->arg == -2) { caret = filter.size(); return -2; }
            const int picked = it->arg;
            close();
            return picked;
        }
        if (!area.contains(px, py)) close();
        return -1;
    }

    // Keys while the list is open: the picked unit, or -1.
    int key(xkb_keysym_t sym, const std::string& typed, const std::vector<unitconv::UnUnit>& units) {
        if (!open) return -1;
        caret = std::min(caret, filter.size());
        switch (sym) {
            case XKB_KEY_Escape: close(); return -1;
            case XKB_KEY_Left: caret = prevChar(filter, caret); return -1;
            case XKB_KEY_Right: caret = nextChar(filter, caret); return -1;
            case XKB_KEY_Home: caret = 0; return -1;
            case XKB_KEY_End: caret = filter.size(); return -1;
            case XKB_KEY_BackSpace:
                if (caret > 0) { const size_t p = prevChar(filter, caret); filter.erase(p, caret - p); caret = p; scroll = 0; }
                return -1;
            case XKB_KEY_Delete:
                if (caret < filter.size()) { filter.erase(caret, nextChar(filter, caret) - caret); scroll = 0; }
                return -1;
            case XKB_KEY_Return: case XKB_KEY_KP_Enter: {
                const auto list = items(units);
                if (list.empty()) return -1;
                const int picked = list[0];
                close();
                return picked;
            }
            default: break;
        }
        if (!typed.empty()) { filter.insert(caret, typed); caret += typed.size(); scroll = 0; }
        return -1;
    }

    bool wheel(double dy) {
        if (!open || max <= 0) return false;
        scroll = std::clamp(scroll + (dy > 0 ? 48.0 : -48.0), 0.0, max);
        return true;
    }
};
