// Installed-app picker shared by the Autostart and Keybinds pages.
struct ToolsAppPicker {
    bool open = false;
    std::vector<AsDesk> installed;
    std::string search;
    size_t curSearch = 0;
    Elastic scroll;
    Rect area{};
    std::map<std::string, cairo_surface_t*> icons;

    ~ToolsAppPicker() {
        for (const auto& [name, surface] : icons) {
            if (surface) cairo_surface_destroy(surface);
        }
    }

    void show() {
        installed = asInstalled();
        open = true;
        search.clear();
        curSearch = 0;
        scroll.reset();
    }

    // The icon of an app (28 px), or a letter on a disc when the theme does not have it.
    void drawAppIcon(cairo_t* cr, const std::string& iconName, const std::string& label, double cx, double cy, double size, double alpha) {
        auto it = icons.find(iconName);
        if (it == icons.end()) {  // the icon theme in use first (its own icon for the name), then the plain lookup
            const std::string file = icon_theme::lookup(iconName, static_cast<int>(size) * 2, homeDir());
            cairo_surface_t* made = file.empty() ? nullptr : tkLoadIcon(file, static_cast<int>(size));
            it = icons.emplace(iconName, made ? made : tkLoadIcon(iconName, static_cast<int>(size))).first;
        }
        cairo_surface_t* ic = it->second;
        if (ic) {
            cairo_save(cr);
            cairo_translate(cr, cx - size / 2, cy - size / 2);
            cairo_scale(cr, size / cairo_image_surface_get_width(ic), size / cairo_image_surface_get_height(ic));
            cairo_set_source_surface(cr, ic, 0, 0);
            cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BEST);
            cairo_paint_with_alpha(cr, alpha);
            cairo_restore(cr);
            return;
        }
        src(cr, g.color("primary_container"), alpha);
        cairo_arc(cr, cx, cy, size / 2 + 2, 0, 2 * M_PI);
        cairo_fill(cr);
        const std::string letter = label.empty() ? "?" : label.substr(0, 1);
        double tw = 0, th = 0;
        measure(letter, 17, true, 0, tw, th);
        text(cr, letter, cx - tw / 2, cy - th / 2, 17, true, g.color("on_primary_container"), 0, alpha);
    }
    std::vector<int> matches() const {
        std::vector<int> out;
        const std::string q = asLower(search);
        for (size_t i = 0; i < installed.size(); i++) {
            if (q.empty() || asLower(installed[i].name).find(q) != std::string::npos || asLower(installed[i].id).find(q) != std::string::npos) out.push_back(static_cast<int>(i));
        }
        return out;
    }
    template<bool otherCommand = false, class Page>
    void draw(Page& page, cairo_t* cr, Rect r) {
        page.hits.push_back({r, Page::PickScrim, 0});
        src(cr, Color{0, 0, 0}, 0.5);
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
        cairo_fill(cr);
        const double cw = std::min(640.0, r.w - 48), ch = std::min(r.h - 20, 640.0);
        const Rect card{r.x + (r.w - cw) / 2, r.y + (r.h - ch) / 2, cw, ch};
        page.hits.push_back({card, Page::PickCard, 0});
        src(cr, g.color("surface_container_high"));
        rrect(cr, card.x, card.y, card.w, card.h, uimetric::kWindow);
        cairo_fill(cr);
        const double pad = 26;
        text(cr, ("Choose an app"), card.x + pad, card.y + 22, 22, true, g.color("on_surface"));
        const Rect close{card.x + card.w - pad - 36, card.y + 16, 40, 40};
        page.iconBtn(cr, close, "close-circle", g.color("on_surface_variant"), page.hot(close, Page::PickClose));
        page.field(cr, {card.x + pad, card.y + 68, card.w - 2 * pad, 46}, search, ("Search apps"), true, Page::PickItem, -1, curSearch);
        const double bottom = card.y + card.h - (otherCommand ? 82 : pad);
        if constexpr (otherCommand) {
            const std::string label = ("Other command");
            const Rect custom{card.x + pad, card.y + card.h - 68, page.pillW(label, true) + 8, 48};
            page.pill(cr, custom, label, "add-circle", g.color("surface_container_highest"), g.color("on_surface"), page.hot(custom, Page::PickCustom));
        }
        const double top = card.y + 126;
        area = {card.x + pad, top, card.w - 2 * pad, std::max(0.0, bottom - top)};
        cairo_save(cr);
        cairo_rectangle(cr, area.x, area.y, area.w, area.h);
        cairo_clip(cr);
        const std::vector<int> m = matches();
        const double rowH = 52;
        scroll.max = std::max(0.0, m.size() * rowH - area.h);
        scroll.fit();
        double y = area.y - scroll.off();
        for (const int i : m) {
            if (y + rowH > area.y && y < area.y + area.h) {
                const AsDesk& a = installed[static_cast<size_t>(i)];
                const Rect row{area.x, y, area.w, rowH - 4};
                if (page.hot(row, Page::PickItem, i) && area.contains(g.px - kPad, g.py - kBarH)) { src(cr, g.color("on_surface"), 0.08); rrect(cr, row.x, row.y, row.w, row.h, uimetric::kControl); cairo_fill(cr); }
                drawAppIcon(cr, a.icon, a.name, row.x + 28, row.y + row.h / 2, 28, 1);
                trLine(cr, a.name, row.x + 56, row.y + 8, row.w - 70, 15, true, g.color("on_surface"));
                trLine(cr, a.id, row.x + 56, row.y + 28, row.w - 70, 12, false, g.color("on_surface_variant"), 0.7);
            }
            y += rowH;
        }
        if (m.empty()) {
            const std::string e = ("No apps found");
            double tw = 0, th = 0;
            measure(e, 16, true, 0, tw, th);
            text(cr, e, area.x + (area.w - tw) / 2, area.y + 40, 16, true, g.color("on_surface_variant"));
        }
        cairo_restore(cr);
    }
};
