// What Text draws. Included once by editor.cpp, inside its anonymous namespace.
#pragma once

bool hot(const Rect& r, int id, int arg = 0) {
    g.hits.push_back({r, id, arg});
    return g.hoverId == id && g.hoverArg == arg;
}
bool hotIn(const Rect& r, const Rect& visible, int id, int arg = 0) {
    const double x0 = std::max(r.x, visible.x), y0 = std::max(r.y, visible.y);
    const double x1 = std::min(r.x + r.w, visible.x + visible.w), y1 = std::min(r.y + r.h, visible.y + visible.h);
    if (x1 <= x0 || y1 <= y0) return false;
    return hot({x0, y0, x1 - x0, y1 - y0}, id, arg);
}

void strokeBorder(cairo_t* cr, const Rect& r, double rad, const Color& c, double alpha = 0.55, double lw = 1.0) {
    src(cr, c, alpha);
    cairo_set_line_width(cr, lw);
    rrect(cr, r.x + 0.5, r.y + 0.5, r.w - 1.0, r.h - 1.0, std::max(0.0, rad - 0.5));
    cairo_stroke(cr);
}

void miniIconButton(cairo_t* cr, const Rect& r, int id, const char* ic, bool active = false, int iconSz = 16, bool plain = false) {
    const bool hov = hot(r, id);
    const Color bg = active ? color("secondary_container") : color("surface_container_high");
    const Color fg = active ? color("on_secondary_container") : color("on_surface_variant");
    if (!plain && (active || hov)) {
        src(cr, active ? bg : mix(color("on_surface"), color("background"), 0.10));
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kSmall);
        cairo_fill(cr);
    }
    if (!plain && active) strokeBorder(cr, r, uimetric::kSmall, color("primary"), 0.45);
    icon(cr, ic, r.x + (r.w - iconSz) / 2, r.y + (r.h - iconSz) / 2, iconSz, hov && !active ? color("on_surface") : fg, active || hov ? 1.0 : 0.85);
}

void drawField(cairo_t* cr, const Rect& r, int id, const Field& f, int which, const std::string& placeholder, double px = 13.5) {
    const bool focused = g.focus == which && which != 0, hov = hot(r, id);
    const Color bg = color(focused ? "surface_container_highest" : "surface_container_high");
    src(cr, hov && !focused ? mix(color("on_surface"), bg, 0.06) : bg);
    rrect(cr, r.x, r.y, r.w, r.h, uimetric::kSmall);
    cairo_fill(cr);
    strokeBorder(cr, r, uimetric::kSmall, color(focused ? "primary" : "outline_variant"), focused ? 0.95 : 0.55, focused ? 1.5 : 1.0);
    const double pad = px < 13 ? 8 : 11;
    const double tx = r.x + pad, tw = std::max(8.0, r.w - 2 * pad);
    const double ty = r.y + (r.h - px * 1.25) / 2;
    if (f.s.empty()) text(cr, placeholder, tx, ty, px, false, color("on_surface_variant"), 0.65, tw);
    else text(cr, f.s, tx, ty, px, false, color("on_surface"), 1, tw);
    if (focused && g.caretOn) {
        const double cw = textWidth(f.s.substr(0, std::min(f.cur, f.s.size())), px, false);
        src(cr, color("on_surface"));
        cairo_rectangle(cr, tx + std::min(cw, tw), r.y + (r.h - (px + 4)) / 2, 1.8, px + 4);
        cairo_fill(cr);
    }
}

// ---- the colours of the code: the palette of the shell -----------------------------------------------------------------------------------
struct Hsl { double h, s, l; };
Hsl toHsl(const Color& c) {
    const double mx = std::max({c.r, c.g, c.b}), mn = std::min({c.r, c.g, c.b}), l = (mx + mn) / 2, d = mx - mn;
    double h = 0, s = 0;
    if (d > 1e-9) {
        s = l > 0.5 ? d / (2 - mx - mn) : d / (mx + mn);
        if (mx == c.r) h = std::fmod((c.g - c.b) / d + 6, 6);
        else if (mx == c.g) h = (c.b - c.r) / d + 2;
        else h = (c.r - c.g) / d + 4;
        h *= 60;
    }
    return {h, s, l};
}
Color fromHsl(double h, double s, double l) {
    h = std::fmod(std::fmod(h, 360) + 360, 360);
    const double c = (1 - std::fabs(2 * l - 1)) * s, x = c * (1 - std::fabs(std::fmod(h / 60, 2) - 1)), m = l - c / 2;
    double r = 0, g_ = 0, b = 0;
    if (h < 60) { r = c; g_ = x; } else if (h < 120) { r = x; g_ = c; } else if (h < 180) { g_ = c; b = x; }
    else if (h < 240) { g_ = x; b = c; } else if (h < 300) { r = x; b = c; } else { r = c; b = x; }
    return {r + m, g_ + m, b + m};
}
Color tokenColor(uint8_t t) {
    using namespace t3;
    static time_t stamp = 0;
    static Color table[TCount];
    if (stamp != g_colorsStamp || t >= TCount) {
        stamp = g_colorsStamp;
        const Color text = color("on_surface"), bg = color("background"), primary = color("primary");
        const bool dark = (0.2126 * bg.r + 0.7152 * bg.g + 0.0722 * bg.b) < 0.5;
        const Hsl p = toHsl(primary);
        const double l = dark ? std::clamp(p.l, 0.66, 0.80) : std::clamp(p.l, 0.28, 0.42), s = std::clamp(std::max(p.s, 0.5), 0.5, 0.7);
        auto turn = [&](double deg) { return fromHsl(p.h + deg, s, l); };
        for (int i = 0; i < TCount; i++) table[i] = text;
        table[TKeyword] = primary;
        table[TTag] = primary;
        table[THeading] = primary;
        table[TString] = turn(110);
        table[TNumber] = turn(-38);
        table[TType] = turn(58);
        table[TFunction] = turn(205);
        table[TAttr] = turn(165);
        table[TPreproc] = turn(-85);
        table[TEmphasis] = turn(110);
        table[TComment] = mix(color("on_surface_variant"), color("surface_container"), 0.7);
        table[TAdded] = turn(110);
        table[TRemoved] = color("error");
    }
    return table[t < TCount ? t : 0];
}

const char* kMonoFamily = "JetBrainsMono Nerd Font Mono,JetBrains Mono,Hack,Adwaita Mono,DejaVu Sans Mono,Monospace";
PangoFontDescription* monoFont(double px = -1) {
    PangoFontDescription* d = pango_font_description_new();
    pango_font_description_set_family(d, kMonoFamily);
    pango_font_description_set_absolute_size(d, (px > 0 ? px : g.fontPx) * PANGO_SCALE);
    return d;
}
void measureFont() {
    static int cachedPx = -1;  // was re-laid-out on every frame
    if (cachedPx == g.fontPx) return;
    cachedPx = g.fontPx;
    PangoFontDescription* d = monoFont();
    pango_layout_set_font_description(g_measure, d);
    pango_font_description_free(d);
    pango_layout_set_width(g_measure, -1);
    pango_layout_set_text(g_measure, "MMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMM", -1);
    PangoRectangle ink, logical;
    pango_layout_get_extents(g_measure, &ink, &logical);
    g.charW = logical.width / 40.0 / PANGO_SCALE;
    g.lineH = std::ceil(g.fontPx * 1.55);
}

// ---- Markdown helpers & image cache (raster + SVG via existing librsvg/gdk-pixbuf) -----------------------------------------------------
bool isMdDoc(const t3::Doc& d) { return d.lang && d.lang->style == t3::Style::Markdown; }
bool liveMd(const t3::Doc& d) { return isMdDoc(d) && !g.mdRaw; }

const t3::PresMeta& docPresMeta(t3::Doc& d) {
    const size_t id = reinterpret_cast<size_t>(&d);
    if (g.presRev != d.revision || g.presDoc != id) {
        g.presMeta = isMdDoc(d) ? t3::parsePresentationMeta(d.lines) : t3::PresMeta{};
        g.presRev = d.revision;
        g.presDoc = id;
    }
    return g.presMeta;
}

std::string resolveMdImagePath(const t3::Doc& d, const std::string& raw) {
    if (raw.empty() || raw.rfind("http://", 0) == 0 || raw.rfind("https://", 0) == 0) return "";
    std::string p = raw;
    if (p.rfind("file://", 0) == 0) p = p.substr(7);
    if (p.rfind("~/", 0) == 0) p = homeDir() + p.substr(1);
    std::error_code ec;
    fs::path fp(p);
    if (fp.is_relative()) {
        const fs::path base = !d.path.empty() ? fs::path(d.path).parent_path() : (g.sideRoots.empty() ? fs::path(homeDir()) : fs::path(g.sideRoots[0]));
        fp = base / fp;
    }
    const fs::path canon = fs::weakly_canonical(fp, ec);
    return ec ? fp.string() : canon.string();
}

constexpr int kMaxMdImgW = 960;
constexpr int kMaxMdImgH = 540;
constexpr size_t kMaxMdImageBytes = 24ULL * 1024 * 1024;
constexpr size_t kMaxMdImageEntries = 48;

void destroyMdImg(MdImg& e) {
    if (!e.surf) return;
    if (g.mdImageBytes >= e.bytes) g.mdImageBytes -= e.bytes;
    else g.mdImageBytes = 0;
    cairo_surface_destroy(e.surf);
    e.surf = nullptr;
    e.bytes = 0;
}

void addMdImgOwner(MdImg& e, size_t docId) {
    if (std::find(e.owners.begin(), e.owners.end(), docId) == e.owners.end()) e.owners.push_back(docId);
}

void evictMdImages(const std::string& keepKey) {
    while (g.mdImageBytes > kMaxMdImageBytes || g.mdImages.size() > kMaxMdImageEntries) {
        auto victim = g.mdImages.end();
        const bool needBytes = g.mdImageBytes > kMaxMdImageBytes;
        for (auto it = g.mdImages.begin(); it != g.mdImages.end(); ++it) {
            if (it->first == keepKey) continue;
            if (needBytes && !it->second.surf) continue;
            if (victim == g.mdImages.end() || it->second.lastUse < victim->second.lastUse) victim = it;
        }
        if (victim == g.mdImages.end()) break;
        destroyMdImg(victim->second);
        g.mdImages.erase(victim);
    }
}

void pruneMdImagesForDoc(size_t docId) {
    size_t freed = 0, removed = 0;
    for (auto it = g.mdImages.begin(); it != g.mdImages.end();) {
        auto& ow = it->second.owners;
        ow.erase(std::remove(ow.begin(), ow.end(), docId), ow.end());
        if (ow.empty()) {
            freed += it->second.bytes;
            removed++;
            destroyMdImg(it->second);
            it = g.mdImages.erase(it);
        } else {
            ++it;
        }
    }
#ifdef __GLIBC__
    if (freed > 0 || removed > 0) malloc_trim(0);
#else
    (void)freed;
    (void)removed;
#endif
}

cairo_surface_t* decodeRasterScaled(const std::string& resolved, int maxW, int maxH, int& origW, int& origH) {
    origW = origH = 0;
    GdkPixbufFormat* fmt = gdk_pixbuf_get_file_info(resolved.c_str(), &origW, &origH);
    if (!fmt || origW <= 0 || origH <= 0) return nullptr;
    const double sc = std::min({1.0, static_cast<double>(maxW) / origW, static_cast<double>(maxH) / origH});
    const int tw = std::max(1, static_cast<int>(std::lround(origW * sc)));
    const int th = std::max(1, static_cast<int>(std::lround(origH * sc)));
    GError* err = nullptr;
    GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_scale(resolved.c_str(), tw, th, TRUE, &err);
    if (!pb) { if (err) g_error_free(err); return nullptr; }
    if (GdkPixbuf* rot = gdk_pixbuf_apply_embedded_orientation(pb)) {
        if (rot != pb && ((gdk_pixbuf_get_width(rot) > gdk_pixbuf_get_height(rot)) != (tw > th))) std::swap(origW, origH);
        g_object_unref(pb);
        pb = rot;
    }
    const int pw = gdk_pixbuf_get_width(pb), ph = gdk_pixbuf_get_height(pb);
    const int nch = gdk_pixbuf_get_n_channels(pb), rs = gdk_pixbuf_get_rowstride(pb);
    const guchar* px = gdk_pixbuf_get_pixels(pb);
    cairo_surface_t* img = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw, ph);
    if (!img || cairo_surface_status(img) != CAIRO_STATUS_SUCCESS || !cairo_image_surface_get_data(img)) {
        if (img) cairo_surface_destroy(img);
        g_object_unref(pb);
        return nullptr;
    }
    unsigned char* dst = cairo_image_surface_get_data(img);
    const int drs = cairo_image_surface_get_stride(img);
    for (int y = 0; y < ph; y++)
        for (int x = 0; x < pw; x++) {
            const guchar* q = px + y * rs + x * nch;
            const unsigned a = nch == 4 ? q[3] : 255;
            *reinterpret_cast<uint32_t*>(dst + y * drs + x * 4) =
                (a << 24) | (((q[0] * a + 127) / 255) << 16) | (((q[1] * a + 127) / 255) << 8) | ((q[2] * a + 127) / 255);
        }
    cairo_surface_mark_dirty(img);
    g_object_unref(pb);
    return img;
}

const MdImg* loadMdImage(const t3::Doc& d, const std::string& raw) {
    const std::string resolved = resolveMdImagePath(d, raw);
    if (resolved.empty()) return nullptr;
    const size_t docId = reinterpret_cast<size_t>(&d);
    const time_t mt = mtimeOf(resolved);
    auto it = g.mdImages.find(resolved);
    if (it != g.mdImages.end() && it->second.tried && it->second.mtime == mt) {
        addMdImgOwner(it->second, docId);
        it->second.lastUse = ++g.mdImageClock;
        return it->second.surf ? &it->second : nullptr;
    }
    MdImg& entry = g.mdImages[resolved];
    destroyMdImg(entry);
    addMdImgOwner(entry, docId);
    entry.lastUse = ++g.mdImageClock;
    entry.tried = true;
    entry.mtime = mt;
    entry.w = entry.h = entry.origW = entry.origH = 0;
    if (mt == 0) { evictMdImages(resolved); return nullptr; }
    struct stat st{};
    if (stat(resolved.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > 16L * 1024 * 1024) {
        evictMdImages(resolved);
        return nullptr;
    }

    const std::string ext = t3::lowerStr(fs::path(resolved).extension().string());
    cairo_surface_t* s = nullptr;
    int origW = 0, origH = 0;
    if (ext == ".svg") {
        RsvgHandle* h = rsvg_handle_new_from_file(resolved.c_str(), nullptr);
        if (h) {
            double dw = 0, dh = 0;
            rsvg_handle_get_intrinsic_size_in_pixels(h, &dw, &dh);
            if (dw < 1 || dh < 1) { dw = 480; dh = 270; }
            origW = std::max(1, static_cast<int>(std::lround(dw)));
            origH = std::max(1, static_cast<int>(std::lround(dh)));
            const double sc = std::min({1.0, static_cast<double>(kMaxMdImgW) / dw, static_cast<double>(kMaxMdImgH) / dh});
            const int iw = std::max(1, static_cast<int>(std::lround(dw * sc)));
            const int ih = std::max(1, static_cast<int>(std::lround(dh * sc)));
            s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, iw, ih);
            if (s && cairo_surface_status(s) == CAIRO_STATUS_SUCCESS) {
                cairo_t* cr = mkcr(s);
                RsvgRectangle vp{0, 0, static_cast<double>(iw), static_cast<double>(ih)};
                rsvg_handle_render_document(h, cr, &vp, nullptr);
                cairo_destroy(cr);
            } else {
                if (s) cairo_surface_destroy(s);
                s = nullptr;
            }
            g_object_unref(h);
        }
    } else {
        s = decodeRasterScaled(resolved, kMaxMdImgW, kMaxMdImgH, origW, origH);
    }
    if (!s) { evictMdImages(resolved); return nullptr; }
    entry.surf = s;
    entry.w = cairo_image_surface_get_width(s);
    entry.h = cairo_image_surface_get_height(s);
    entry.origW = origW > 0 ? origW : entry.w;
    entry.origH = origH > 0 ? origH : entry.h;
    entry.bytes = static_cast<size_t>(cairo_image_surface_get_stride(s)) * static_cast<size_t>(entry.h);
    g.mdImageBytes += entry.bytes;
    evictMdImages(resolved);
    auto cur = g.mdImages.find(resolved);
    return (cur != g.mdImages.end() && cur->second.surf) ? &cur->second : nullptr;
}

double headingScale(int level) {
    switch (level) {
        case 1: return 1.56;
        case 2: return 1.32;
        case 3: return 1.16;
        case 4: return 1.07;
        default: return 1.02;
    }
}
double mdTableRowH() { return std::ceil(g.fontPx * 2.0); }

// Column widths and wrapped row heights of a table, shared by the height pass
// (computeSingleLineHeight) and the drawing pass so both agree exactly.
struct MdTableGeom {
    std::vector<double> colW, rowH;
    double totalW = 0, totalH = 0;
};

MdTableGeom mdTableGeom(const t3::MdTable& tbl, double maxW, double fontPx, double minRowH) {
    MdTableGeom geo;
    const size_t cols = tbl.header.size();
    if (cols == 0) return geo;
    const double viewW = std::max(140.0, maxW - 12.0);  // gutter for the horizontal scrollbar
    geo.colW.assign(cols, 84.0);
    for (size_t c = 0; c < cols; c++) {
        geo.colW[c] = std::max(geo.colW[c], textWidth(notes_ui::mdPlain(tbl.header[c]), fontPx, true) + 26.0);
        for (const auto& r : tbl.rows)
            if (c < r.size()) geo.colW[c] = std::max(geo.colW[c], textWidth(notes_ui::mdPlain(r[c]), fontPx, false) + 26.0);
        geo.colW[c] = std::min(geo.colW[c], 360.0);
    }
    geo.colW = t3::mdFitTableCols(std::move(geo.colW), viewW, 56.0);
    for (double w : geo.colW) geo.totalW += w;
    auto rowHeight = [&](const std::vector<std::string>& cells, bool bold) {
        double h = minRowH;
        for (size_t c = 0; c < cols && c < cells.size(); c++) {
            if (cells[c].empty()) continue;
            const double th = textHeight(notes_ui::mdPlain(cells[c]), fontPx, bold, std::max(10.0, geo.colW[c] - 18.0));
            h = std::max(h, std::ceil(th + 10.0));
        }
        return h;
    };
    geo.rowH.push_back(rowHeight(tbl.header, true));
    for (const auto& r : tbl.rows) geo.rowH.push_back(rowHeight(r, false));
    for (double h : geo.rowH) geo.totalH += h;
    return geo;
}

const t3::Lang* fenceLangOf(const std::string& name) {
    if (name.empty()) return &t3::languages().at("plain");
    const std::string low = t3::lowerStr(name);
    const auto& all = t3::languages();
    if (auto it = all.find(low); it != all.end()) return &it->second;
    static const std::map<std::string, const char*> alias = {
        {"c++", "cpp"}, {"cc", "cpp"}, {"cxx", "cpp"}, {"hpp", "cpp"}, {"h", "c"},
        {"py", "python"}, {"python3", "python"}, {"sh", "shell"}, {"bash", "shell"},
        {"zsh", "shell"}, {"fish", "shell"}, {"js", "js"}, {"javascript", "js"},
        {"jsx", "js"}, {"ts", "ts"}, {"typescript", "ts"}, {"tsx", "ts"}, {"rs", "rust"},
        {"golang", "go"}, {"yml", "yaml"}, {"md", "markdown"}, {"cs", "cs"}, {"csharp", "cs"},
        {"kt", "kotlin"}, {"htm", "html"}, {"cfg", "conf"}, {"makefile", "make"},
    };
    if (auto it = alias.find(low); it != alias.end()) {
        if (auto l = all.find(it->second); l != all.end()) return &l->second;
    }
    return &all.at("plain");
}

// True overflow-based wrap height: returns `minH` unchanged whenever the text fits on one line.
double measureWrapHeight(const std::string& txt, double px, bool bold, bool mono, double wrapW, double minH) {
    if (txt.empty() || !g.wordWrap || wrapW <= 40 || txt.size() > 4000) return minH;
    if (mono) {
        PangoFontDescription* d = monoFont(px);
        pango_layout_set_font_description(g_measure, d);
        pango_font_description_free(d);
    } else {
        setFont(g_measure, px, bold);
    }
    pango_layout_set_width(g_measure, static_cast<int>(wrapW * PANGO_SCALE));
    pango_layout_set_wrap(g_measure, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_text(g_measure, txt.c_str(), static_cast<int>(txt.size()));
    if (pango_layout_get_line_count(g_measure) <= 1) return minH;
    int pw = 0, ph = 0;
    pango_layout_get_pixel_size(g_measure, &pw, &ph);
    return std::max(minH, std::ceil(ph + 6.0));
}

// Helper: draws Pango x-ranges for a byte span [a, b) inside layout `l` (works across wrapped lines!).
void drawLayoutRange(cairo_t* cr, PangoLayout* l, int a, int b, double ox, double oy, const Color& c, double alpha, double minLineH) {
    if (b <= a) return;
    src(cr, c, alpha);
    PangoLayoutIter* it = pango_layout_get_iter(l);
    do {
        PangoLayoutLine* pl = pango_layout_iter_get_line_readonly(it);
        const int ls = pl->start_index, le = ls + pl->length;
        const int ra = std::max(a, ls), rb = std::min(b, le);
        if (ra < rb) {
            PangoRectangle ext{};
            pango_layout_iter_get_line_extents(it, nullptr, &ext);
            int* ranges = nullptr;
            int n = 0;
            pango_layout_line_get_x_ranges(pl, ra, rb, &ranges, &n);
            const double ry = oy + ext.y / static_cast<double>(PANGO_SCALE);
            const double rh = std::max(minLineH, ext.height / static_cast<double>(PANGO_SCALE));
            for (int i = 0; i < n; i++) {
                const double rx = ox + ranges[2 * i] / static_cast<double>(PANGO_SCALE);
                const double rw = std::max(2.0, (ranges[2 * i + 1] - ranges[2 * i]) / static_cast<double>(PANGO_SCALE));
                cairo_rectangle(cr, rx, ry, rw, rh);
                cairo_fill(cr);
            }
            g_free(ranges);
        }
    } while (pango_layout_iter_next_line(it));
    pango_layout_iter_free(it);
}

// Content-keyed caches: blink/scroll/hover frames redraw the same lines; formatting them again is waste.
uint64_t fnvHash(const std::string& s, uint64_t h) {
    for (const unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
    return h;
}
struct MdFmtEntry { std::string raw, out; size_t from = 0; int curCol = -999; bool reveal = false; std::vector<int> disp; std::vector<t3::InlineSpan> spans; };
void mdFormatCached(const std::string& raw, size_t from, bool revealAll, int curCol,
                    std::string& out, std::vector<int>& disp, std::vector<t3::InlineSpan>& spans) {
    static std::unordered_map<uint64_t, MdFmtEntry> cache;
    uint64_t h = fnvHash(raw, 1469598103934665603ULL);
    h ^= from + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    h ^= static_cast<uint64_t>(curCol + 2) * 0x100000001b3ULL + (revealAll ? 0x2545F4914F6CDD1DULL : 0);
    const auto it = cache.find(h);
    if (it != cache.end() && it->second.raw == raw && it->second.from == from && it->second.curCol == curCol && it->second.reveal == revealAll) {
        out = it->second.out; disp = it->second.disp; spans = it->second.spans;
        return;
    }
    out.clear(); disp.clear(); spans.clear();
    t3::mdFormatInlineMapped(raw, from, raw.size(), out, disp, spans, revealAll, curCol);
    if (cache.size() > 512) cache.clear();
    cache[h] = {raw, out, from, curCol, revealAll, disp, spans};
}

// Measures height for a single line (used incrementally on edits/cursor moves).
double computeSingleLineHeight(t3::Doc& d, int l, bool md, int fmEnd, double baseWrapW) {
    const bool hasSel = d.hasSelection();
    const t3::Pos selA = d.selStart(), selB = d.selEnd();
    const std::string& s = d.lines[static_cast<size_t>(l)];
    const bool lineSel = hasSel && l >= selA.line && l <= selB.line;
    bool rawLine = lineSel;
    if (!rawLine && md && static_cast<size_t>(l) < g.mdTableOfLine.size()) {
        const int ti = g.mdTableOfLine[static_cast<size_t>(l)];
        if (ti >= 0) {
            const auto& tbl = g.mdTables[static_cast<size_t>(ti)];
            rawLine = hasSel && selA.line <= tbl.endLine && selB.line >= tbl.startLine;
        }
    }
    if (!md) {
        return (g.wordWrap && s.size() > 20) ? measureWrapHeight(s, g.fontPx, false, true, baseWrapW, g.lineH) : g.lineH;
    }
    if (rawLine) {
        const bool inTable = static_cast<size_t>(l) < g.mdTableOfLine.size() && g.mdTableOfLine[static_cast<size_t>(l)] >= 0;
        const bool inFence = static_cast<size_t>(l) < g.mdFenceStart.size() && g.mdFenceStart[static_cast<size_t>(l)] >= 0;
        if (inTable || inFence) return (g.wordWrap && s.size() > 20) ? measureWrapHeight(s, g.fontPx, false, true, baseWrapW, g.lineH) : g.lineH;
        // Keep formatted height for selected text lines to avoid selection flicker.
    }
    if (l <= fmEnd) return g.lineH;
    if (g.mdFenceStart[static_cast<size_t>(l)] >= 0) {
        const int fs_ = g.mdFenceStart[static_cast<size_t>(l)], fe_ = g.mdFenceEnd[static_cast<size_t>(l)];
        const bool inBlock = !hasSel && d.cur.line >= fs_ && d.cur.line <= fe_;
        if (!inBlock && (l == fs_ || l == fe_)) return std::max(10.0, g.lineH * 0.65);
        return g.lineH;  // keep code block lines aligned/unwrapped internally
    }
    if (g.mdTableOfLine[static_cast<size_t>(l)] >= 0) {
        const auto& tbl = g.mdTables[static_cast<size_t>(g.mdTableOfLine[static_cast<size_t>(l)])];
        if (l == tbl.startLine) {
            const double maxW = g.textRect.w > 0 ? g.textRect.w - 28.0 : 600.0;
            return mdTableGeom(tbl, maxW, g.fontPx * 0.96, mdTableRowH()).totalH + 14.0;
        }
        return 0.0;
    }
    const int curCol = (!hasSel && l == d.cur.line) ? d.cur.col : -1;
    std::string alt, imgPath;
    size_t hStart = 0;
    notes_ui::ListLine li;
    const size_t q = s.find_first_not_of(' ');
    if (t3::mdIsRuleLine(s)) return g.lineH;
    if (t3::mdParseImageLine(s, alt, imgPath)) {
        if (l == d.cur.line && !lineSel) return g.lineH;
        const MdImg* img = loadMdImage(d, imgPath);
        if (img && img->origW > 0 && img->origH > 0) {
            const double sc = std::min({1.0, (baseWrapW - 16.0) / img->origW, 240.0 / img->origH});
            return std::ceil(img->origH * sc) + 18.0;
        }
        return 46.0;
    }
    if (int hl = t3::mdHeadingLevel(s, &hStart); hl > 0) {
        const double hpx = g.fontPx * headingScale(hl);
        const double minH = std::ceil(g.lineH * headingScale(hl)) + (hl <= 2 ? 6.0 : 2.0);
        std::string disp; std::vector<int> m; std::vector<t3::InlineSpan> sp;
        mdFormatCached(s, hStart, false, -1, disp, m, sp);
        double h = measureWrapHeight(disp, hpx, true, false, baseWrapW, minH);
        if (hl <= 2 && h > minH) h += 4.0;
        return h;
    }
    if (notes_ui::mdListLine(s, li)) {
        const double indentW = li.indent * 8.0 + (li.kind == notes_ui::BlockKind::Number ? 26.0 : 24.0);
        std::string disp; std::vector<int> m; std::vector<t3::InlineSpan> sp;
        mdFormatCached(s, li.content, false, -1, disp, m, sp);
        return measureWrapHeight(disp, g.fontPx, false, false, std::max(60.0, baseWrapW - indentW), g.lineH);
    }
    if (q != std::string::npos && q <= 3 && s[q] == '>') {
        const size_t body = q + 1 + (q + 1 < s.size() && s[q + 1] == ' ' ? 1 : 0);
        std::string disp; std::vector<int> m; std::vector<t3::InlineSpan> sp;
        mdFormatCached(s, body, false, -1, disp, m, sp);
        return measureWrapHeight(disp, g.fontPx, false, false, std::max(60.0, baseWrapW - 15.0), g.lineH);
    }
    if (!s.empty()) {
        std::string disp; std::vector<int> m; std::vector<t3::InlineSpan> sp;
        mdFormatCached(s, 0, false, curCol, disp, m, sp);
        return measureWrapHeight(disp, g.fontPx, false, false, baseWrapW, g.lineH);
    }
    return g.lineH;
}

// ---- Incremental layout cache for Markdown live preview + wrapped lines ----------------------------------------------------------------
void ensureLineLayout(t3::Doc& d) {
    const bool md = liveMd(d);
    if (!md && !g.wordWrap) { d.editLo = d.editHi = -1; d.editCount = 0; return; }
    const int eLo = d.editLo, eHi = d.editHi, eCnt = d.editCount;  // lines the document changed since the last layout
    d.editLo = d.editHi = -1;
    d.editCount = 0;
    const auto& pm = docPresMeta(d);
    const size_t id = reinterpret_cast<size_t>(&d);
    const bool hasSel = d.hasSelection();
    const t3::Pos selA = d.selStart(), selB = d.selEnd();
    const int selAL = hasSel ? selA.line : -1;
    const int selBL = hasSel ? selB.line : -1;
    const int curW = static_cast<int>(g.textRect.w);
    const int n = d.lineCount();
    const int fmEnd = (md && pm.hasFrontmatter) ? pm.fmEndLine : -1;
    const double baseWrapW = std::max(80.0, g.textRect.w > 0 ? g.textRect.w - 20.0 : 600.0);

    // 1. Structural pass (fences & tables): ONLY runs when document revision or doc/mode changes.
    bool structChanged = false;
    std::vector<int> structTouched;  // lines whose fence/table class changed: their heights may have changed too
    if (md && (g.mdStructRev != d.revision || g.mdStructDoc != id || g.mdFenceStart.size() != static_cast<size_t>(n))) {
        const bool sameDoc = g.mdStructDoc == id;
        std::vector<int> oldFenceS = std::move(g.mdFenceStart), oldFenceE = std::move(g.mdFenceEnd), oldTable = std::move(g.mdTableOfLine);
        g.mdFenceStart.assign(static_cast<size_t>(n), -1);
        g.mdFenceEnd.assign(static_cast<size_t>(n), -1);
        g.mdTableOfLine.assign(static_cast<size_t>(n), -1);
        g.mdTables.clear();
        int fStart = -1; char fCh = 0;
        for (int l = fmEnd + 1; l < n; l++) {
            const std::string& s = d.lines[static_cast<size_t>(l)];
            char ch = 0;
            if (t3::mdIsFenceLine(s, &ch)) {
                if (fStart < 0) { fStart = l; fCh = ch; }
                else if (ch == fCh) {
                    for (int k = fStart; k <= l; k++) { g.mdFenceStart[static_cast<size_t>(k)] = fStart; g.mdFenceEnd[static_cast<size_t>(k)] = l; }
                    fStart = -1;
                }
                continue;
            }
            if (fStart >= 0) continue;
            t3::MdTable tbl;
            if (t3::mdParseTableAt(d.lines, l, tbl)) {
                const int ti = static_cast<int>(g.mdTables.size());
                for (int k = tbl.startLine; k <= tbl.endLine; k++) g.mdTableOfLine[static_cast<size_t>(k)] = ti;
                l = tbl.endLine;
                g.mdTables.push_back(std::move(tbl));
            }
        }
        if (fStart >= 0) {
            for (int k = fStart; k < n; k++) { g.mdFenceStart[static_cast<size_t>(k)] = fStart; g.mdFenceEnd[static_cast<size_t>(k)] = n - 1; }
        }
        g.mdStructRev = d.revision;
        g.mdStructDoc = id;
        structChanged = true;
        if (sameDoc && oldFenceS.size() == static_cast<size_t>(n) && oldTable.size() == static_cast<size_t>(n))
            for (int l = 0; l < n; l++)
                if (oldFenceS[static_cast<size_t>(l)] != g.mdFenceStart[static_cast<size_t>(l)] ||
                    oldFenceE[static_cast<size_t>(l)] != g.mdFenceEnd[static_cast<size_t>(l)] ||
                    oldTable[static_cast<size_t>(l)] != g.mdTableOfLine[static_cast<size_t>(l)])
                    structTouched.push_back(l);
    }

    // Fast path: nothing changed since last draw.
    const bool selChanged = g.mdLaySel != hasSel || g.mdLaySelA != selAL || g.mdLaySelB != selBL;
    const bool paramsChanged = g.mdLayDoc != id || g.mdLayFont != g.fontPx ||
                               g.mdLayWidth != curW || g.mdLayRaw != g.mdRaw ||
                               g.mdLayWrap != g.wordWrap || g.mdLayFmEnd != fmEnd;
    if (!paramsChanged && !selChanged && !structChanged && eCnt == 0 && g.mdLayRev == d.revision &&
        g.mdLayCurLine == d.cur.line && g.mdLayCurCol == d.cur.col && g.mdLineY.size() == static_cast<size_t>(n)) {
        return;
    }

    // A single edit that only added/removed lines (Enter, dd, paste): splice the height arrays at the
    // edit instead of re-measuring every line. Anything wider falls back to a full pass below.
    const int delta = n - g.mdLayLineCount;
    bool spliced = false;
    if (!paramsChanged && g.mdLayLineCount > 0 && g.mdLineY.size() == static_cast<size_t>(g.mdLayLineCount)) {
        if (delta == 0) spliced = true;
        else if (eCnt == 1 && std::abs(delta) <= 64 && eLo >= 0) {
            const int at = std::clamp(eLo, 0, g.mdLayLineCount);
            if (delta > 0) {
                g.mdLineY.insert(g.mdLineY.begin() + at, static_cast<size_t>(delta), 0.0);
                g.mdLineH.insert(g.mdLineH.begin() + at, static_cast<size_t>(delta), g.lineH);
            } else {
                const int cnt = std::min(-delta, g.mdLayLineCount - at);
                g.mdLineY.erase(g.mdLineY.begin() + at, g.mdLineY.begin() + at + cnt);
                g.mdLineH.erase(g.mdLineH.begin() + at, g.mdLineH.begin() + at + cnt);
            }
            spliced = g.mdLineY.size() == static_cast<size_t>(n);
        }
    }

    // Lines added/removed next to fences/tables can re-pair everything below: measure again (rare: only
    // on line-count-changing edits, and only in documents structured at all).
    const bool structShift = structChanged && delta != 0 && md &&
                             (!g.mdTables.empty() || std::any_of(g.mdFenceStart.begin(), g.mdFenceStart.end(), [](int v) { return v >= 0; }));
    int selTouchLo = INT_MAX, selTouchHi = -1;
    if (selChanged) {
        if (g.mdLaySel && g.mdLaySelA >= 0) { selTouchLo = std::min(selTouchLo, g.mdLaySelA); selTouchHi = std::max(selTouchHi, g.mdLaySelB); }
        if (hasSel) { selTouchLo = std::min(selTouchLo, selAL); selTouchHi = std::max(selTouchHi, selBL); }
    }
    const bool bigSelChange = selChanged && selTouchLo != INT_MAX && (selTouchHi - selTouchLo > 400);
    const bool needFull = paramsChanged || !spliced || structShift || (eLo >= 0 && eHi - eLo > 400) || structTouched.size() > 400 ||
                          bigSelChange || g.mdLineY.size() != static_cast<size_t>(n);
    if (needFull) {
        g.mdLineY.resize(static_cast<size_t>(n));
        g.mdLineH.resize(static_cast<size_t>(n));
        double y = 0;
        for (int l = 0; l < n; l++) {
            g.mdLineY[static_cast<size_t>(l)] = y;
            const double h = computeSingleLineHeight(d, l, md, fmEnd, baseWrapW);
            g.mdLineH[static_cast<size_t>(l)] = h;
            y += h;
        }
    } else {
        // Incremental: re-measure the edited lines, the old/new cursor lines, their fence endpoints and
        // table starts, and any line whose fence/table class just changed. Nothing else can have moved.
        std::vector<int> touched;
        auto addTouched = [&](int l) { if (l >= 0 && l < n) touched.push_back(l); };
        addTouched(g.mdLayCurLine);
        addTouched(d.cur.line);
        if (eLo >= 0) for (int l = std::max(0, eLo); l <= std::min(n - 1, eHi); l++) addTouched(l);
        if (selChanged && selTouchLo != INT_MAX)
            for (int l = std::max(0, selTouchLo); l <= std::min(n - 1, selTouchHi); l++) addTouched(l);
        auto addFenceEnds = [&](int line) {
            if (md && line >= 0 && line < n && g.mdFenceStart.size() == static_cast<size_t>(n) && g.mdFenceStart[static_cast<size_t>(line)] >= 0) {
                addTouched(g.mdFenceStart[static_cast<size_t>(line)]);
                addTouched(g.mdFenceEnd[static_cast<size_t>(line)]);
            }
        };
        auto addTableRange = [&](int line) {
            if (md && line >= 0 && line < n && g.mdTableOfLine.size() == static_cast<size_t>(n) && g.mdTableOfLine[static_cast<size_t>(line)] >= 0) {
                const auto& tbl = g.mdTables[static_cast<size_t>(g.mdTableOfLine[static_cast<size_t>(line)])];
                for (int k = tbl.startLine; k <= tbl.endLine; k++) addTouched(k);
            }
        };
        addFenceEnds(g.mdLayCurLine); addFenceEnds(d.cur.line);
        addTableRange(g.mdLayCurLine); addTableRange(d.cur.line);
        if (selChanged && selTouchLo != INT_MAX) {
            addTableRange(selTouchLo); addTableRange(selTouchHi);
        }
        for (int l : structTouched) addTouched(l);
        std::sort(touched.begin(), touched.end());
        touched.erase(std::unique(touched.begin(), touched.end()), touched.end());
        bool anyDiff = delta != 0;
        for (int tl : touched) {
            const double nh = computeSingleLineHeight(d, tl, md, fmEnd, baseWrapW);
            if (nh != g.mdLineH[static_cast<size_t>(tl)]) { g.mdLineH[static_cast<size_t>(tl)] = nh; anyDiff = true; }
        }
        if (anyDiff) {
            double y = 0;
            for (int l = 0; l < n; l++) { g.mdLineY[static_cast<size_t>(l)] = y; y += g.mdLineH[static_cast<size_t>(l)]; }
        }
    }

    g.mdLayRev = d.revision;
    g.mdLayDoc = id;
    g.mdLayLineCount = n;
    g.mdLayCurLine = d.cur.line;
    g.mdLayCurCol = d.cur.col;
    g.mdLayFont = g.fontPx;
    g.mdLayWidth = curW;
    g.mdLayRaw = g.mdRaw;
    g.mdLaySel = hasSel;
    g.mdLaySelA = selAL;
    g.mdLaySelB = selBL;
    g.mdLayWrap = g.wordWrap;
    g.mdLayFmEnd = fmEnd;
}

double lineTop(const t3::Doc& d, int l) {
    if ((liveMd(d) || g.wordWrap) && !g.mdLineY.empty()) {
        l = std::clamp(l, 0, static_cast<int>(g.mdLineY.size()) - 1);
        return g.mdLineY[static_cast<size_t>(l)];
    }
    return l * g.lineH;
}
double lineHeightAt(const t3::Doc& d, int l) {
    if ((liveMd(d) || g.wordWrap) && !g.mdLineH.empty()) {
        l = std::clamp(l, 0, static_cast<int>(g.mdLineH.size()) - 1);
        return g.mdLineH[static_cast<size_t>(l)];
    }
    return g.lineH;
}
double totalDocHeight(const t3::Doc& d) {
    if ((liveMd(d) || g.wordWrap) && !g.mdLineY.empty()) return g.mdLineY.back() + g.mdLineH.back();
    return d.lineCount() * g.lineH;
}
int lineAtDocY(const t3::Doc& d, double docY) {
    const int n = d.lineCount();
    if (n <= 1) return 0;
    if ((!liveMd(d) && !g.wordWrap) || g.mdLineY.size() != static_cast<size_t>(n)) {
        return std::clamp(static_cast<int>(std::floor(docY / g.lineH)), 0, n - 1);
    }
    if (docY <= 0) return 0;
    auto it = std::upper_bound(g.mdLineY.begin(), g.mdLineY.end(), docY);
    return std::clamp(static_cast<int>(it - g.mdLineY.begin()) - 1, 0, n - 1);
}

// A line as the text on screen: tabs become spaces up to the next stop; map[i] is where byte i of the line starts in it.
void expandLine(const std::string& s, std::string& out, std::vector<int>& map) {
    static std::unordered_map<uint64_t, std::tuple<std::string, std::string, std::vector<int>>> cache;
    const uint64_t h = fnvHash(s, 1469598103934665603ULL);
    if (const auto it = cache.find(h); it != cache.end() && std::get<0>(it->second) == s) {
        out = std::get<1>(it->second);
        map = std::get<2>(it->second);
        return;
    }
    out.clear();
    map.assign(s.size() + 1, 0);
    int vis = 0;
    for (size_t i = 0; i < s.size();) {
        map[i] = static_cast<int>(out.size());
        if (s[i] == '\t') { const int n = t3::kTabWidth - vis % t3::kTabWidth; out.append(static_cast<size_t>(n), ' '); vis += n; i++; }
        else {
            const size_t e = static_cast<size_t>(t3::nextCol(s, static_cast<int>(i)));
            for (size_t k = i + 1; k < e; k++) map[k] = static_cast<int>(out.size());
            out.append(s, i, e - i);
            vis++;
            i = e;
        }
    }
    map[s.size()] = static_cast<int>(out.size());
    if (cache.size() > 512) cache.clear();
    cache[h] = {s, out, map};
}

void drawInlineAttrs(PangoAttrList* attrs, const std::vector<t3::InlineSpan>& spans, const Color& accent, const Color& muted, const Color& codeBg,
                     int selA = -1, int selB = -1) {
    auto c16 = [](double v) { return static_cast<guint16>(std::clamp(v, 0.0, 1.0) * 65535); };
    auto put = [&](PangoAttribute* a, int s, int e) {
        if (e <= s) { pango_attribute_destroy(a); return; }
        a->start_index = static_cast<guint>(s);
        a->end_index = static_cast<guint>(e);
        pango_attr_list_insert(attrs, a);
    };
    // Backgrounds are opaque, so a selected code/highlight span gets a tinted
    // background instead of hiding the selection rectangle drawn underneath.
    auto putBg = [&](const Color& base, int a, int b) {
        auto part = [&](int p, int q, bool selected) {
            if (q <= p) return;
            const Color c = selected ? mix(color("primary"), base, 0.38) : base;
            put(pango_attr_background_new(c16(c.r), c16(c.g), c16(c.b)), p, q);
        };
        const int sa = std::max(a, selA), sb = std::min(b, selB);
        if (selB > selA && sa < sb) {
            part(a, sa, false);
            part(sa, sb, true);
            part(sb, b, false);
        } else part(a, b, false);
    };
    for (const auto& sp : spans) {
        switch (sp.kind) {
            case t3::InlineKind::Bold: put(pango_attr_weight_new(PANGO_WEIGHT_BOLD), sp.start, sp.end); break;
            case t3::InlineKind::Italic: put(pango_attr_style_new(PANGO_STYLE_ITALIC), sp.start, sp.end); break;
            case t3::InlineKind::Strike: put(pango_attr_strikethrough_new(TRUE), sp.start, sp.end); break;
            case t3::InlineKind::Highlight: {
                const Color hbg = color("tertiary_container"), hfg = color("on_tertiary_container");
                putBg(hbg, sp.start, sp.end);
                put(pango_attr_foreground_new(c16(hfg.r), c16(hfg.g), c16(hfg.b)), sp.start, sp.end);
                break;
            }
            case t3::InlineKind::Code:
                put(pango_attr_family_new(kMonoFamily), sp.start, sp.end);
                putBg(codeBg, sp.start, sp.end);
                put(pango_attr_foreground_new(c16(accent.r), c16(accent.g), c16(accent.b)), sp.start, sp.end);
                break;
            case t3::InlineKind::Link:
                put(pango_attr_underline_new(PANGO_UNDERLINE_SINGLE), sp.start, sp.end);
                put(pango_attr_foreground_new(c16(accent.r), c16(accent.g), c16(accent.b)), sp.start, sp.end);
                break;
            case t3::InlineKind::Syntax:
                put(pango_attr_foreground_new(c16(muted.r), c16(muted.g), c16(muted.b)), sp.start, sp.end);
                break;
        }
    }
}

void drawHighlightedLine(cairo_t* cr, const std::string& s, const std::vector<uint8_t>& toks, double x, double y, double lineH,
                         double wrapW = -1, int caretCol = -1, int selC0 = -1, int selC1 = -1, const std::string& needle = "", PangoLayout* lay = nullptr) {
    static std::string disp;
    static std::vector<int> map;
    expandLine(s, disp, map);
    PangoLayout* l = lay ? lay : pango_cairo_create_layout(cr);  // one layout reused for every code line of a frame
    if (!lay) {
        PangoFontDescription* fd = monoFont();
        pango_layout_set_font_description(l, fd);
        pango_font_description_free(fd);
    }
    if (wrapW > 40) {
        pango_layout_set_width(l, static_cast<int>(wrapW * PANGO_SCALE));
        pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    } else {
        pango_layout_set_width(l, -1);
        pango_layout_set_wrap(l, PANGO_WRAP_WORD);
    }
    pango_layout_set_text(l, disp.c_str(), static_cast<int>(disp.size()));
    const int nLines = pango_layout_get_line_count(l);
    int pw = 0, ph = 0;
    pango_layout_get_pixel_size(l, &pw, &ph);
    const double ty = (nLines > 1) ? y + 3.0 : y + (lineH - ph) / 2.0;

    if (!needle.empty() && !s.empty()) {
        const std::string nd = g.matchCase ? needle : t3::lowerStr(needle);
        for (size_t p = g.matchCase ? s.find(nd) : t3::findCI(s, nd, 0); p != std::string::npos;
             p = g.matchCase ? s.find(nd, p + nd.size()) : t3::findCI(s, nd, p + nd.size())) {
            const int da = map[std::min(p, s.size())], db = map[std::min(p + nd.size(), s.size())];
            drawLayoutRange(cr, l, da, db, x, ty, color("tertiary"), 0.35, g.fontPx * 1.25);
        }
    }
    if (selC0 >= 0 && selC1 > selC0) {
        const int da = map[std::clamp(static_cast<size_t>(selC0), size_t{0}, s.size())];
        const int db = map[std::clamp(static_cast<size_t>(selC1), size_t{0}, s.size())];
        drawLayoutRange(cr, l, da, db, x, ty, color("primary"), 0.28, g.fontPx * 1.25);
    }

    {
        PangoAttrList* attrs = pango_attr_list_new();
        size_t i = 0;
        while (i < s.size()) {
            size_t j = i + 1;
            while (j < s.size() && toks[j] == toks[i]) j++;
            if (toks[i] != t3::TPlain) {
                const Color c = tokenColor(toks[i]);
                PangoAttribute* a = pango_attr_foreground_new(static_cast<guint16>(c.r * 65535), static_cast<guint16>(c.g * 65535), static_cast<guint16>(c.b * 65535));
                a->start_index = static_cast<guint>(map[i]);
                a->end_index = static_cast<guint>(map[j]);
                pango_attr_list_insert(attrs, a);
                if (toks[i] == t3::TComment || toks[i] == t3::TEmphasis) {
                    PangoAttribute* it = pango_attr_style_new(PANGO_STYLE_ITALIC);
                    it->start_index = static_cast<guint>(map[i]);
                    it->end_index = static_cast<guint>(map[j]);
                    pango_attr_list_insert(attrs, it);
                }
                if (toks[i] == t3::THeading) {
                    PangoAttribute* b = pango_attr_weight_new(PANGO_WEIGHT_BOLD);
                    b->start_index = static_cast<guint>(map[i]);
                    b->end_index = static_cast<guint>(map[j]);
                    pango_attr_list_insert(attrs, b);
                }
            }
            i = j;
        }
        pango_layout_set_attributes(l, attrs);  // always set: a reused layout must not keep the previous line's colours
        pango_attr_list_unref(attrs);
    }
    src(cr, color("on_surface"));
    cairo_move_to(cr, x, ty);
    pango_cairo_show_layout(cr, l);
    if (caretCol >= 0 && g.focus == 0 && (g.caretOn || g.vim.isBlockCursor())) {
        const int di = map[std::clamp(static_cast<size_t>(caretCol), size_t{0}, s.size())];
        PangoRectangle cr_{};
        pango_layout_get_cursor_pos(l, di, &cr_, nullptr);
        const double cx = x + cr_.x / static_cast<double>(PANGO_SCALE);
        const double cy = ty + cr_.y / static_cast<double>(PANGO_SCALE);
        const double ch = std::max(g.fontPx * 1.25, cr_.height / static_cast<double>(PANGO_SCALE));
        if (g.vim.isBlockCursor()) {
            src(cr, color("primary"), 0.55);
            cairo_rectangle(cr, cx, cy, std::max(g.charW, 7.0), ch);
            cairo_fill(cr);
            src(cr, color("primary"), 0.95);
            cairo_set_line_width(cr, 1.0);
            cairo_rectangle(cr, cx + 0.5, cy + 0.5, std::max(g.charW, 7.0) - 1.0, ch - 1.0);
            cairo_stroke(cr);
        } else {
            src(cr, color("primary"));
            cairo_rectangle(cr, cx - 0.5, cy, 2.0, ch);
            cairo_fill(cr);
        }
    }
    if (!lay) g_object_unref(l);
}

void drawCodeLine(cairo_t* cr, t3::Doc& d, int line, double x, double y, double lineH,
                  double wrapW = -1, int caretCol = -1, int selC0 = -1, int selC1 = -1, const std::string& needle = "", PangoLayout* lay = nullptr) {
    static std::vector<uint8_t> toks;
    d.tokens(line, toks);
    drawHighlightedLine(cr, d.lines[static_cast<size_t>(line)], toks, x, y, lineH, wrapW, caretCol, selC0, selC1, needle, lay);
}

// Draws an inline-formatted Markdown fragment using strictly Rei's active theme palette,
// with exact Pango selection and find highlights mapped from raw Markdown byte offsets.
void drawMdText(cairo_t* cr, const std::string& raw, size_t from, double x, double y, double h, double px, bool bold, bool italic,
                const Color& fg, double alpha, bool strikeAll, int curCol, bool revealAll, double wrapW, bool drawCaret,
                const std::string& needle = "", int selC0 = -1, int selC1 = -1, bool selTrailingNl = false, PangoLayout* lay = nullptr) {
    std::string out;
    std::vector<int> dispToRaw;
    std::vector<t3::InlineSpan> spans;
    mdFormatCached(raw, from, revealAll, curCol, out, dispToRaw, spans);

    PangoLayout* l = lay ? lay : pango_cairo_create_layout(cr);  // one layout reused for every Markdown line of a frame
    setFont(l, px, bold);
    if (wrapW > 40) {
        pango_layout_set_width(l, static_cast<int>(wrapW * PANGO_SCALE));
        pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    } else {
        pango_layout_set_width(l, -1);
        pango_layout_set_wrap(l, PANGO_WRAP_WORD);
    }
    pango_layout_set_text(l, out.c_str(), static_cast<int>(out.size()));
    int pw = 0, ph = 0;
    pango_layout_get_pixel_size(l, &pw, &ph);
    const int nLines = pango_layout_get_line_count(l);
    const double ty = (nLines > 1) ? y + 3.0 : y + (h - ph) / 2.0;

    auto rawToDisp = [&](int rc) {
        for (size_t i = 0; i < dispToRaw.size(); i++) {
            if (dispToRaw[i] >= rc) return static_cast<int>(i);
        }
        return static_cast<int>(out.size());
    };

    int selDa = -1, selDb = -1;
    if (selC0 >= 0 && selC1 >= selC0) {
        selDa = rawToDisp(selC0);
        selDb = rawToDisp(selC1);
    }

    PangoAttrList* attrs = pango_attr_list_new();
    const Color codeBg = color("surface_container_low");
    drawInlineAttrs(attrs, spans, color("primary"), color("on_surface_variant"), codeBg, selDa, selDb);
    if (italic && !out.empty()) {
        PangoAttribute* a = pango_attr_style_new(PANGO_STYLE_ITALIC);
        a->start_index = 0; a->end_index = static_cast<guint>(out.size());
        pango_attr_list_insert(attrs, a);
    }
    if (strikeAll && !out.empty()) {
        PangoAttribute* a = pango_attr_strikethrough_new(TRUE);
        a->start_index = 0; a->end_index = static_cast<guint>(out.size());
        pango_attr_list_insert(attrs, a);
    }
    pango_layout_set_attributes(l, attrs);
    pango_attr_list_unref(attrs);

    // Highlights come after the attributes so their x-ranges match the final fonts.
    if (!needle.empty() && !out.empty()) {
        const std::string nd = g.matchCase ? needle : t3::lowerStr(needle);
        for (size_t p = g.matchCase ? out.find(nd) : t3::findCI(out, nd, 0); p != std::string::npos;
             p = g.matchCase ? out.find(nd, p + nd.size()) : t3::findCI(out, nd, p + nd.size())) {
            drawLayoutRange(cr, l, static_cast<int>(p), static_cast<int>(p + nd.size()), x, ty, color("tertiary"), 0.35, px * 1.25);
        }
    }
    if (selDa >= 0 && selDb > selDa) drawLayoutRange(cr, l, selDa, selDb, x, ty, color("primary"), 0.28, px * 1.25);
    if (selDa >= 0 && selTrailingNl) {
        PangoRectangle endR{};
        pango_layout_get_cursor_pos(l, static_cast<int>(out.size()), &endR, nullptr);
        src(cr, color("primary"), 0.28);
        cairo_rectangle(cr, x + endR.x / static_cast<double>(PANGO_SCALE), ty + endR.y / static_cast<double>(PANGO_SCALE), 7.0, std::max(px * 1.25, endR.height / static_cast<double>(PANGO_SCALE)));
        cairo_fill(cr);
    }

    if (!out.empty()) {
        src(cr, fg, alpha);
        cairo_move_to(cr, x, ty);
        pango_cairo_show_layout(cr, l);
    }
    if (drawCaret && curCol >= 0 && g.focus == 0 && (g.caretOn || g.vim.isBlockCursor())) {
        int dispIdx = static_cast<int>(out.size());
        for (size_t i = 0; i < dispToRaw.size(); i++) {
            if (dispToRaw[i] >= curCol) { dispIdx = static_cast<int>(i); break; }
        }
        PangoRectangle cr_{};
        pango_layout_get_cursor_pos(l, dispIdx, &cr_, nullptr);
        const double cx = x + cr_.x / static_cast<double>(PANGO_SCALE);
        const double cy = ty + cr_.y / static_cast<double>(PANGO_SCALE);
        const double ch = std::max(px * 1.25, cr_.height / static_cast<double>(PANGO_SCALE));
        if (g.vim.isBlockCursor()) {
            const double bw = std::max(px * 0.56, 7.0);
            src(cr, color("primary"), 0.50);
            cairo_rectangle(cr, cx, cy, bw, ch);
            cairo_fill(cr);
            src(cr, color("primary"), 0.95);
            cairo_set_line_width(cr, 1.0);
            cairo_rectangle(cr, cx + 0.5, cy + 0.5, bw - 1.0, ch - 1.0);
            cairo_stroke(cr);
        } else {
            src(cr, color("primary"));
            cairo_rectangle(cr, cx - 0.5, cy, 2.0, ch);
            cairo_fill(cr);
        }
    }
    if (!lay) g_object_unref(l);
}

// Draws a formatted Markdown table with crisp 1px borders, wrapped rows, horizontal scrolling
// when columns hit their floor, in-place cell editing with selection, and hover/focus contextual
// +Row/+Col controls.
void drawMdTable(cairo_t* cr, const t3::MdTable& tbl, int tblIdx, double x, double y, double maxW, double minRowH, double fontPx,
                 const Color& fg, const Color& bg, const Color& accent, const Color& border, bool interactive) {
    const size_t cols = tbl.header.size();
    if (cols == 0) return;
    const double viewW = std::max(140.0, maxW - 12.0);
    MdTableGeom geo = mdTableGeom(tbl, maxW, fontPx, minRowH);
    const bool editingThis = interactive && g.tableEdit.active && g.tableEdit.docPtr == reinterpret_cast<size_t>(&doc()) && g.tableEdit.startLine == tbl.startLine;
    // While a cell is edited, widen its column to the field (up to the view) so the text stays readable;
    // the horizontal scroll below keeps it on screen and the field slides only past that.
    if (editingThis && g.tableEdit.col >= 0 && g.tableEdit.col < static_cast<int>(cols)) {
        double& cw = geo.colW[static_cast<size_t>(g.tableEdit.col)];
        const double need = std::min(viewW, textWidth(g.tableEdit.cell.s, fontPx, g.tableEdit.row == 0) + 26.0);
        if (need > cw) { geo.totalW += need - cw; cw = need; }
    }
    const std::vector<double>& colW = geo.colW;
    const std::vector<double>& rowH = geo.rowH;
    const double sumW = geo.totalW, totalH = geo.totalH;
    std::vector<double> rowY(rowH.size());
    for (size_t r = 1; r < rowH.size(); r++) rowY[r] = rowY[r - 1] + rowH[r - 1];

    double scrollX = 0;
    if (interactive) {
        g.tableMaxScrollX = std::max(0.0, sumW - viewW);
        // Auto-scroll active cell into view horizontally when navigating cells.
        if (editingThis && g.tableMaxScrollX > 0 && g.tableEdit.col >= 0 && g.tableEdit.col < static_cast<int>(cols)) {
            double cStart = 0;
            for (int c = 0; c < g.tableEdit.col; c++) cStart += colW[static_cast<size_t>(c)];
            const double cEnd = cStart + colW[static_cast<size_t>(g.tableEdit.col)];
            if (cStart < g.tableScrollX) g.tableScrollX = cStart;
            else if (cEnd > g.tableScrollX + viewW) g.tableScrollX = cEnd - viewW;
        }
        g.tableScrollX = std::clamp(g.tableScrollX, 0.0, g.tableMaxScrollX);
        scrollX = g.tableScrollX;
    }

    const Rect clipBox{x, y, std::min(sumW, viewW), totalH};
    const Rect box{x - scrollX, y, sumW, totalH};
    if (interactive) g.mdTableRects.push_back(clipBox);

    cairo_save(cr);
    cairo_rectangle(cr, clipBox.x, clipBox.y, clipBox.w, clipBox.h);
    cairo_clip(cr);

    src(cr, bg);
    cairo_rectangle(cr, box.x, box.y, box.w, box.h);
    cairo_fill(cr);
    src(cr, color("surface_container_high"));
    cairo_rectangle(cr, box.x, box.y, box.w, rowH[0]);
    cairo_fill(cr);

    src(cr, border, 0.55);
    cairo_set_line_width(cr, 1.0);
    for (size_t r = 1; r < rowH.size(); r++) {
        const double ly = box.y + rowY[r] + 0.5;
        cairo_move_to(cr, box.x, ly); cairo_line_to(cr, box.x + box.w, ly); cairo_stroke(cr);
    }
    double cx = box.x;
    for (size_t c = 0; c + 1 < cols; c++) {
        cx += colW[c];
        cairo_move_to(cr, cx + 0.5, box.y); cairo_line_to(cr, cx + 0.5, box.y + box.h); cairo_stroke(cr);
    }

    auto drawCell = [&](const std::string& raw, double cellX, double cellY, double cellW, int rowIdx, int colIdx, bool bold, int align) {
        const double ch = rowH[static_cast<size_t>(rowIdx)];
        const Rect cr_{cellX, cellY, cellW, ch};
        if (interactive) {
            const int hi = static_cast<int>(g.mdTableCells.size());
            g.mdTableCells.push_back({cr_, tblIdx, rowIdx, colIdx});
            const Rect visClip{std::max(clipBox.x, g.textRect.x), std::max(clipBox.y, g.textRect.y),
                               std::min(clipBox.x + clipBox.w, g.textRect.x + g.textRect.w) - std::max(clipBox.x, g.textRect.x),
                               std::min(clipBox.y + clipBox.h, g.textRect.y + g.textRect.h) - std::max(clipBox.y, g.textRect.y)};
            const bool hov = visClip.w > 0 && visClip.h > 0 && hotIn(cr_, visClip, TblCell, hi);
            const bool activeCell = editingThis && g.tableEdit.row == rowIdx && g.tableEdit.col == colIdx;
            if (activeCell) {
                g.tableEdit.cellRect = cr_;
                src(cr, color("surface_container_highest"));
                cairo_rectangle(cr, cr_.x + 1, cr_.y + 1, cr_.w - 2, cr_.h - 2);
                cairo_fill(cr);
                strokeBorder(cr, cr_, 0, accent, 0.95, 1.5);
                const double tx = cr_.x + 8.0, tw = std::max(8.0, cr_.w - 16.0);
                const Field& f = g.tableEdit.cell;
                const size_t lo = std::min(g.tableEdit.cellAnc, f.cur), hiS = std::max(g.tableEdit.cellAnc, f.cur);
                const double caretX = textWidth(f.s.substr(0, std::min(f.cur, f.s.size())), fontPx, bold);
                // Slide the field under the cell instead of ellipsizing it, so the caret stays in view while editing.
                const double off = std::max(0.0, caretX - tw + 6.0);
                cairo_save(cr);
                cairo_rectangle(cr, cr_.x + 6, cr_.y + 1, cr_.w - 12, cr_.h - 2);
                cairo_clip(cr);
                if (hiS > lo) {
                    const double sx0 = textWidth(f.s.substr(0, std::min(lo, f.s.size())), fontPx, bold);
                    const double sx1 = textWidth(f.s.substr(0, std::min(hiS, f.s.size())), fontPx, bold);
                    const double a = std::max(0.0, sx0 - off), b = std::max(0.0, std::min(sx1 - off, tw));
                    if (b > a) {
                        src(cr, accent, 0.28);
                        cairo_rectangle(cr, tx + a, cr_.y + 4, b - a, ch - 8);
                        cairo_fill(cr);
                    }
                }
                text(cr, f.s, tx - off, cr_.y + (ch - fontPx * 1.3) / 2.0, fontPx, bold, fg);
                if (g.focus == 6 && g.caretOn) {
                    src(cr, accent);
                    cairo_rectangle(cr, tx + caretX - off, cr_.y + (ch - fontPx - 4) / 2.0, 1.8, fontPx + 4);
                    cairo_fill(cr);
                }
                cairo_restore(cr);
                return;
            }
            if (hov) {
                src(cr, accent, 0.08);
                cairo_rectangle(cr, cr_.x + 1, cr_.y + 1, cr_.w - 2, cr_.h - 2);
                cairo_fill(cr);
            }
        }
        std::string plain; std::vector<int> map; std::vector<t3::InlineSpan> spans;
        mdFormatCached(raw, 0, false, -1, plain, map, spans);
        if (plain.empty()) return;
        PangoLayout* l = pango_cairo_create_layout(cr);
        setFont(l, fontPx, bold);
        pango_layout_set_width(l, static_cast<int>(std::max(10.0, cellW - 18.0) * PANGO_SCALE));
        pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_alignment(l, align == 1 ? PANGO_ALIGN_CENTER : align == 2 ? PANGO_ALIGN_RIGHT : PANGO_ALIGN_LEFT);
        pango_layout_set_text(l, plain.c_str(), static_cast<int>(plain.size()));
        PangoAttrList* attrs = pango_attr_list_new();
        drawInlineAttrs(attrs, spans, accent, mix(fg, bg, 0.55), color("surface_container_low"));
        pango_layout_set_attributes(l, attrs);
        pango_attr_list_unref(attrs);
        int pw = 0, ph = 0;
        pango_layout_get_pixel_size(l, &pw, &ph);
        src(cr, fg, bold ? 1.0 : 0.94);
        cairo_move_to(cr, cellX + 9.0, cellY + (ch - ph) / 2.0);
        pango_cairo_show_layout(cr, l);
        g_object_unref(l);
    };
    cx = box.x;
    for (size_t c = 0; c < cols; c++) {
        drawCell(tbl.header[c], cx, box.y, colW[c], 0, static_cast<int>(c), true, tbl.aligns[c]);
        cx += colW[c];
    }
    for (size_t r = 0; r < tbl.rows.size(); r++) {
        cx = box.x;
        for (size_t c = 0; c < cols; c++) {
            drawCell(c < tbl.rows[r].size() ? tbl.rows[r][c] : std::string(), cx, box.y + rowY[r + 1], colW[c], static_cast<int>(r) + 1, static_cast<int>(c), false, tbl.aligns[c]);
            cx += colW[c];
        }
    }
    cairo_restore(cr);
    strokeBorder(cr, clipBox, 0, border, 0.65);

    // Subtle horizontal scrollbar indicator when table overflows horizontally.
    if (interactive && g.tableMaxScrollX > 0) {
        const double barY = clipBox.y + clipBox.h - 3.0;
        const double thumbW = std::max(32.0, clipBox.w * (viewW / sumW));
        const double thumbX = clipBox.x + (clipBox.w - thumbW) * (scrollX / g.tableMaxScrollX);
        src(cr, border, 0.35); cairo_rectangle(cr, clipBox.x, barY, clipBox.w, 2.5); cairo_fill(cr);
        src(cr, accent, 0.75); cairo_rectangle(cr, thumbX, barY, thumbW, 2.5); cairo_fill(cr);
    }
}

void drawMdImageBox(cairo_t* cr, const t3::Doc& d, const std::string& alt, const std::string& rawPath, double x, double y, double maxW, double maxH, bool center = false) {
    const MdImg* img = loadMdImage(d, rawPath);
    if (img && img->surf && img->w > 0 && img->h > 0 && img->origW > 0 && img->origH > 0) {
        const double sc = std::min({1.0, maxW / img->origW, maxH / img->origH});
        const double dw = std::max(1.0, img->origW * sc), dh = std::max(1.0, img->origH * sc);
        const double dx = center ? x + (maxW - dw) / 2.0 : x;
        cairo_save(cr);
        cairo_rectangle(cr, dx, y, dw, dh);
        cairo_clip(cr);
        cairo_translate(cr, dx, y);
        cairo_scale(cr, dw / img->w, dh / img->h);
        cairo_set_source_surface(cr, img->surf, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
        strokeBorder(cr, {dx, y, dw, dh}, 0, color("outline_variant"), 0.45);
        return;
    }
    const std::string label = alt.empty() ? rawPath : (alt + "  (" + rawPath + ")");
    const double bw = std::min(maxW, std::max(160.0, textWidth(label, 12.5, false) + 46.0));
    const double dx = center ? x + (maxW - bw) / 2.0 : x;
    const Rect r{dx, y, bw, 32.0};
    src(cr, color("surface_container_high"));
    rrect(cr, r.x, r.y, r.w, r.h, uimetric::kSmall);
    cairo_fill(cr);
    strokeBorder(cr, r, uimetric::kSmall, color("outline_variant"), 0.5);
    icon(cr, "gallery-wide", r.x + 10, r.y + 8, 16, color("on_surface_variant"), 0.8);
    text(cr, label, r.x + 32, r.y + 8, 12.5, false, color("on_surface_variant"), 0.9, r.w - 40);
}

// ---- Hit-testing helpers (exact for both wrapped and element-level live Markdown) ------------------------------------------------------
double colX(const t3::Doc& d, int line, int col) { return t3::visualColumn(d.lines[static_cast<size_t>(line)], col) * g.charW; }

int mdRawColAtXY(t3::Doc& d, int line, double localX, double localY) {
    const std::string& s = d.lines[static_cast<size_t>(line)];
    if (s.empty() || (localX <= 0 && localY <= 0)) return 0;
    const bool md = liveMd(d);
    const double baseWrapW = std::max(80.0, g.textRect.w > 0 ? g.textRect.w - 20.0 : 600.0);
    const auto& pm = docPresMeta(d);
    const int fmEnd = (md && pm.hasFrontmatter) ? pm.fmEndLine : -1;
    const bool inCode = md && g.mdFenceStart.size() == static_cast<size_t>(d.lineCount()) && g.mdFenceStart[static_cast<size_t>(line)] >= 0;
    const bool hasSel = d.hasSelection();
    const t3::Pos selA = d.selStart(), selB = d.selEnd();
    bool rawMdLine = md && hasSel && line >= selA.line && line <= selB.line;
    if (!rawMdLine && md && static_cast<size_t>(line) < g.mdTableOfLine.size()) {
        const int ti = g.mdTableOfLine[static_cast<size_t>(line)];
        if (ti >= 0) {
            const auto& tbl = g.mdTables[static_cast<size_t>(ti)];
            rawMdLine = hasSel && selA.line <= tbl.endLine && selB.line >= tbl.startLine;
        }
    }

    // One layout kept for hit tests: a wrapped j/k probes this function many times for the same line,
    // and reshaping it per probe (plus reformatting) was the whole cost of the motion.
    static PangoLayout* hitLay = nullptr;
    static size_t hitDoc = 0;
    static int hitLine = -1, hitKind = -1, hitCurCol = -999, hitFrom = -1, hitWidth = -1, hitFont = -1;
    static uint64_t hitRev = ~0ull;
    static bool hitWrap = false, hitBold = false;
    static double hitXOff = 0, hitPx = 0;
    static std::string hitDisp, hitOut;
    static std::vector<int> hitMap, hitDispToRaw;
    static std::vector<t3::InlineSpan> hitSpans;
    const size_t id = reinterpret_cast<size_t>(&d);
    auto hitLayout = [&]() -> PangoLayout* {
        if (!hitLay) {
            cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
            cairo_t* cr = cairo_create(surf);
            hitLay = pango_cairo_create_layout(cr);
        }
        return hitLay;
    };

    if (!md || line <= fmEnd || inCode || rawMdLine) {
        const double xOff = (line <= fmEnd) ? 8.0 : (inCode ? 10.0 : 0.0);
        if (!g.wordWrap || s.size() > 4000) {
            return t3::colFromVisual(s, std::max(0, static_cast<int>(std::lround((localX - xOff) / g.charW))));
        }
        const bool sameMono = hitKind == 1 && hitDoc == id && hitLine == line && hitRev == d.revision &&
                              hitWidth == static_cast<int>(baseWrapW) && hitFont == g.fontPx && hitXOff == xOff;
        if (!sameMono) {
            expandLine(s, hitDisp, hitMap);
            PangoLayout* hl = hitLayout();
            PangoFontDescription* fd = monoFont();
            pango_layout_set_font_description(hl, fd);
            pango_font_description_free(fd);
            pango_layout_set_width(hl, static_cast<int>((baseWrapW - xOff) * PANGO_SCALE));
            pango_layout_set_wrap(hl, PANGO_WRAP_WORD_CHAR);
            pango_layout_set_text(hl, hitDisp.c_str(), static_cast<int>(hitDisp.size()));
            hitKind = 1; hitDoc = id; hitLine = line; hitRev = d.revision;
            hitWidth = static_cast<int>(baseWrapW); hitFont = g.fontPx; hitXOff = xOff;
        }
        int idx = 0, trailing = 0;
        pango_layout_xy_to_index(hitLay, std::max(0, static_cast<int>((localX - xOff) * PANGO_SCALE)), std::max(0, static_cast<int>((localY - 3.0) * PANGO_SCALE)), &idx, &trailing);
        for (size_t i = 0; i < s.size(); i++) {
            if (hitMap[i] >= idx) { return trailing > 0 ? t3::nextCol(s, static_cast<int>(i)) : static_cast<int>(i); }
        }
        return static_cast<int>(s.size());
    }

    const int curCol = (!d.hasSelection() && line == d.cur.line) ? d.cur.col : -1;
    size_t from = 0;
    double px = g.fontPx, xOff = 0;
    bool bold = false;
    if (int hl = t3::mdHeadingLevel(s, &from); hl > 0) {
        if (curCol >= 0 && curCol <= static_cast<int>(from)) from = 0;
        px = g.fontPx * headingScale(hl); bold = true;
    } else {
        notes_ui::ListLine li;
        if (notes_ui::mdListLine(s, li)) {
            if (curCol >= 0 && curCol <= static_cast<int>(li.content)) from = 0;
            else { from = li.content; xOff = li.indent * 8.0 + (li.kind == notes_ui::BlockKind::Number ? 26.0 : 24.0); }
        } else {
            const size_t q = s.find_first_not_of(' ');
            if (q != std::string::npos && q <= 3 && s[q] == '>') {
                const size_t body = q + 1 + (q + 1 < s.size() && s[q + 1] == ' ' ? 1 : 0);
                if (curCol >= 0 && curCol <= static_cast<int>(body)) from = 0;
                else { from = body; xOff = 15.0; }
            }
        }
    }
    const bool sameMd = hitKind == 2 && hitDoc == id && hitLine == line && hitRev == d.revision &&
                        hitWidth == static_cast<int>(baseWrapW) && hitFont == g.fontPx && hitCurCol == curCol &&
                        hitFrom == static_cast<int>(from) && hitXOff == xOff && hitPx == px && hitBold == bold && hitWrap == g.wordWrap;
    if (!sameMd) {
        mdFormatCached(s, from, false, curCol, hitOut, hitDispToRaw, hitSpans);
        if (hitOut.empty()) return static_cast<int>(from);
        PangoLayout* hl = hitLayout();
        setFont(hl, px, bold);
        pango_layout_set_width(hl, g.wordWrap ? static_cast<int>(std::max(60.0, baseWrapW - xOff) * PANGO_SCALE) : -1);
        pango_layout_set_wrap(hl, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_text(hl, hitOut.c_str(), static_cast<int>(hitOut.size()));
        hitKind = 2; hitDoc = id; hitLine = line; hitRev = d.revision;
        hitWidth = static_cast<int>(baseWrapW); hitFont = g.fontPx; hitCurCol = curCol;
        hitFrom = static_cast<int>(from); hitXOff = xOff; hitPx = px; hitBold = bold; hitWrap = g.wordWrap;
    }
    int idx = 0, trailing = 0;
    const double qy = g.wordWrap ? std::max(0.0, localY - 3.0) : 0.0;
    pango_layout_xy_to_index(hitLay, std::max(0, static_cast<int>((localX - xOff) * PANGO_SCALE)), static_cast<int>(qy * PANGO_SCALE), &idx, &trailing);
    if (idx < 0) return static_cast<int>(from);
    if (idx >= static_cast<int>(hitDispToRaw.size())) return static_cast<int>(s.size());
    int raw = hitDispToRaw[static_cast<size_t>(idx)];
    if (trailing > 0) raw = t3::nextCol(s, raw);
    return std::clamp(raw, 0, static_cast<int>(s.size()));
}

int matchesOf(t3::Doc& d) {
    if (!g.findOpen || g.find.s.empty()) return 0;
    const size_t id = reinterpret_cast<size_t>(&d);
    if (g.matchKeyRev != d.revision || g.matchKeyDoc != id || g.matchKeyNeedle != g.find.s || g.matchKeyCase != g.matchCase) {
        g.matchCount = d.countMatches(g.find.s, g.matchCase);
        g.matchKeyRev = d.revision; g.matchKeyDoc = id; g.matchKeyNeedle = g.find.s; g.matchKeyCase = g.matchCase;
    }
    return g.matchCount;
}

void drawFindBar(cairo_t* cr, const Rect& card);

void drawEditor(cairo_t* cr, const Rect& card) {
    t3::Doc& d = doc();
    src(cr, color("surface_container"));
    cairo_rectangle(cr, card.x, card.y, card.w, card.h);
    cairo_fill(cr);
    measureFont();
    const Rect inner{card.x, card.y + 4, card.w, card.h - 4 - kStatusH};
    const int digits = std::max(2, static_cast<int>(std::to_string(d.lineCount()).size()));
    g.gutterW = std::ceil(digits * g.charW) + 24;
    g.textRect = {inner.x + g.gutterW, inner.y, inner.w - g.gutterW, inner.h};
    g.viewLines = std::max(1, static_cast<int>(inner.h / g.lineH));

    const bool md = liveMd(d);
    const auto& pm = docPresMeta(d);
    const int fmEnd = (md && pm.hasFrontmatter) ? pm.fmEndLine : -1;
    if (md || g.wordWrap) ensureLineLayout(d);
    g.mdTasks.clear();
    g.mdTableCells.clear();
    g.mdTableRects.clear();

    g.longestBytes = static_cast<double>(d.longestLine);  // maintained by the document per edit, not rescanned per frame
    g.scrollMaxY = std::max(0.0, totalDocHeight(d) - inner.h + g.lineH * 4);
    g.scrollMaxX = g.wordWrap ? 0.0 : std::max(0.0, g.longestBytes * g.charW - g.textRect.w + 60);
    d.scrollY = std::clamp(d.scrollY, 0.0, g.scrollMaxY);
    d.scrollTarget = std::clamp(d.scrollTarget, 0.0, g.scrollMaxY);
    d.scrollX = g.wordWrap ? 0.0 : std::clamp(d.scrollX, 0.0, g.scrollMaxX);
    const double offY = d.scrollY + g.band.over;
    const int first = lineAtDocY(d, offY), last = lineAtDocY(d, offY + inner.h + 4);
    d.ensureStates(first);

    hotIn(g.textRect, g.textRect, TextArea);
    hotIn({inner.x, inner.y, g.gutterW, inner.h}, inner, Gutter);
    cairo_save(cr);
    cairo_rectangle(cr, inner.x, inner.y, inner.w, inner.h);
    cairo_clip(cr);
    const t3::Pos selA = d.selStart(), selB = d.selEnd();
    const bool hasSel = d.hasSelection();
    const std::string needle = g.findOpen ? g.find.s : "";
    const double wrapW = g.wordWrap ? std::max(80.0, g.textRect.w - 20.0) : -1.0;
    // One Pango layout per kind for the whole frame, reset per line by the draw calls (was: create/destroy per line).
    PangoLayout* codeLay = pango_cairo_create_layout(cr);
    { PangoFontDescription* fd = monoFont(); pango_layout_set_font_description(codeLay, fd); pango_font_description_free(fd); }
    PangoLayout* mdLay = pango_cairo_create_layout(cr);
    struct FenceRun { int fs = -1, next = 0; t3::LineState st{}; const t3::Lang* lang = nullptr; };
    std::vector<FenceRun> fenceRuns;  // highlighter state advancing through each visible fence block (was: up to 200 lines re-scanned per line)
    std::vector<uint8_t> fenceScratch;

    for (int l = first; l <= last; l++) {
        const double y = inner.y + lineTop(d, l) - offY;
        const double lh = lineHeightAt(d, l);
        if (lh <= 0.0) continue;
        const std::string& s = d.lines[static_cast<size_t>(l)];
        const bool caretLine = l == d.cur.line && !hasSel;
        const bool vimVisual = g.vim.enabled && (g.vim.mode == t3::VimMode::Visual || g.vim.mode == t3::VimMode::VisualLine);
        const bool lineSel = hasSel && l >= selA.line && l <= selB.line;
        int curCol = (caretLine && g.focus == 0) ? d.cur.col : -1;
        if (curCol < 0 && vimVisual && g.focus == 0) {
            if (g.vim.mode == t3::VimMode::VisualLine) {
                int cursorLine = d.cur.line;
                if (d.cur.col == 0 && d.cur.line > d.anchor.line) cursorLine = d.cur.line - 1;
                if (l == cursorLine) curCol = 0;
            } else if (l == d.cur.line) {
                curCol = d.cur.col;
            }
        }
        bool rawMdLine = md && lineSel;
        if (!rawMdLine && md && static_cast<size_t>(l) < g.mdTableOfLine.size()) {
            const int ti = g.mdTableOfLine[static_cast<size_t>(l)];
            if (ti >= 0) {
                const auto& tbl = g.mdTables[static_cast<size_t>(ti)];
                rawMdLine = hasSel && selA.line <= tbl.endLine && selB.line >= tbl.startLine;
            }
        }

        if (caretLine) {
            src(cr, color("on_surface"), 0.045);
            cairo_rectangle(cr, inner.x, y, inner.w, lh);
            cairo_fill(cr);
        }

        cairo_save(cr);
        cairo_rectangle(cr, g.textRect.x, y, g.textRect.w, lh);
        cairo_clip(cr);
        const double tx = g.textRect.x + 8 - d.scrollX;

        bool drewCustom = false;
        if (md && !rawMdLine) {
            // 1. YAML Frontmatter block
            if (l <= fmEnd) {
                const bool isTop = l == 0, isBot = l == fmEnd;
                const double bw = std::max(80.0, g.textRect.w - 24.0);
                src(cr, color("surface_container_high"), 0.72);
                cairo_rectangle(cr, tx - 2, y, bw, lh);
                cairo_fill(cr);
                src(cr, color("outline_variant"), 0.5);
                cairo_set_line_width(cr, 1.0);
                cairo_move_to(cr, tx - 1.5, y); cairo_line_to(cr, tx - 1.5, y + lh); cairo_stroke(cr);
                cairo_move_to(cr, tx + bw - 2.5, y); cairo_line_to(cr, tx + bw - 2.5, y + lh); cairo_stroke(cr);
                if (isTop) { cairo_move_to(cr, tx - 2, y + 0.5); cairo_line_to(cr, tx + bw - 2, y + 0.5); cairo_stroke(cr); }
                if (isBot) { cairo_move_to(cr, tx - 2, y + lh - 0.5); cairo_line_to(cr, tx + bw - 2, y + lh - 0.5); cairo_stroke(cr); }
                std::vector<uint8_t> ytoks(s.size(), t3::TPlain);
                t3::highlightYaml(t3::languages().at("yaml"), s, t3::LineState{}, ytoks);
                const int c0 = lineSel ? (l == selA.line ? selA.col : 0) : -1;
                const int c1 = lineSel ? (l == selB.line ? selB.col : static_cast<int>(s.size())) : -1;
                drawHighlightedLine(cr, s, ytoks, tx + 8, y, lh, -1, curCol, c0, c1, "", codeLay);
                drewCustom = true;
            }
            // 2. Fenced code block
            else if (g.mdFenceStart[static_cast<size_t>(l)] >= 0) {
                const int fs_ = g.mdFenceStart[static_cast<size_t>(l)], fe_ = g.mdFenceEnd[static_cast<size_t>(l)];
                const bool inBlock = !hasSel && d.cur.line >= fs_ && d.cur.line <= fe_;
                const double bx = tx - 2, bw = std::max(80.0, g.textRect.w - 24.0);
                src(cr, color("surface_container_low"));
                cairo_rectangle(cr, bx, y, bw, lh);
                cairo_fill(cr);
                src(cr, color("outline_variant"), 0.45);
                cairo_set_line_width(cr, 1.0);
                cairo_move_to(cr, bx + 0.5, y); cairo_line_to(cr, bx + 0.5, y + lh); cairo_stroke(cr);
                cairo_move_to(cr, bx + bw - 0.5, y); cairo_line_to(cr, bx + bw - 0.5, y + lh); cairo_stroke(cr);
                if (l == fs_) { cairo_move_to(cr, bx, y + 0.5); cairo_line_to(cr, bx + bw, y + 0.5); cairo_stroke(cr); }
                if (l == fe_) { cairo_move_to(cr, bx, y + lh - 0.5); cairo_line_to(cr, bx + bw, y + lh - 0.5); cairo_stroke(cr); }
                if (!inBlock && (l == fs_ || l == fe_)) {
                    if (l == fs_) {
                        std::string langName;
                        t3::mdIsFenceLine(d.lines[static_cast<size_t>(fs_)], nullptr, &langName);
                        if (!langName.empty()) text(cr, langName, bx + bw - 10 - textWidth(langName, 11, true), y + 2, 11, true, color("primary"), 0.78);
                    }
                    drewCustom = true;
                } else if (l > fs_ && l < fe_) {
                    FenceRun* run = nullptr;
                    for (auto& r : fenceRuns) if (r.fs == fs_) { run = &r; break; }
                    if (!run) {
                        std::string langName;
                        t3::mdIsFenceLine(d.lines[static_cast<size_t>(fs_)], nullptr, &langName);
                        // shortcut: cap lookback to 200 lines so huge fenced blocks stay fast; state advances once per line per frame.
                        fenceRuns.push_back({fs_, std::max(fs_ + 1, l - 200), t3::LineState{}, fenceLangOf(langName)});
                        run = &fenceRuns.back();
                    }
                    while (run->next < l) { run->st = t3::highlightLine(*run->lang, d.lines[static_cast<size_t>(run->next)], run->st, fenceScratch); run->next++; }
                    run->st = t3::highlightLine(*run->lang, s, run->st, fenceScratch);
                    run->next = l + 1;
                    const int c0 = lineSel ? (l == selA.line ? selA.col : 0) : -1;
                    const int c1 = lineSel ? (l == selB.line ? selB.col : static_cast<int>(s.size())) : -1;
                    drawHighlightedLine(cr, s, fenceScratch, tx + 10, y, lh, -1.0, curCol, c0, c1, needle, codeLay);
                    drewCustom = true;
                }
            }
            // 3. Editable formatted table block (always rendered in Live Preview!)
            else if (g.mdTableOfLine[static_cast<size_t>(l)] >= 0) {
                const int ti = g.mdTableOfLine[static_cast<size_t>(l)];
                const auto& tbl = g.mdTables[static_cast<size_t>(ti)];
                if (l == tbl.startLine) {
                    drawMdTable(cr, tbl, ti, tx, y + 6.0, g.textRect.w - 28.0, mdTableRowH(), g.fontPx * 0.96,
                                color("on_surface"), color("surface_container"), color("primary"), color("outline_variant"), true);
                    drewCustom = true;
                }
            }
            // 4. Element-level live preview lines (stays visually stable during drag selection!)
            else {
                const int sc0 = lineSel ? (l == selA.line ? selA.col : 0) : -1;
                const int sc1 = lineSel ? (l == selB.line ? selB.col : static_cast<int>(s.size())) : -1;
                const bool sNl = lineSel && l < selB.line;
                std::string alt, imgPath;
                size_t hStart = 0;
                notes_ui::ListLine li;
                const size_t q = s.find_first_not_of(' ');
                if (t3::mdIsRuleLine(s) && !caretLine) {
                    if (lineSel) { src(cr, color("primary"), 0.22); cairo_rectangle(cr, tx, y, std::max(80.0, g.textRect.w - 32.0), lh); cairo_fill(cr); }
                    src(cr, color("outline_variant"), 0.85);
                    cairo_rectangle(cr, tx, y + lh / 2.0, std::max(80.0, g.textRect.w - 32.0), 1.0);
                    cairo_fill(cr);
                    drewCustom = true;
                } else if (t3::mdParseImageLine(s, alt, imgPath) && !caretLine) {
                    if (lineSel) { src(cr, color("primary"), 0.22); cairo_rectangle(cr, tx, y, std::max(80.0, g.textRect.w - 32.0), lh); cairo_fill(cr); }
                    drawMdImageBox(cr, d, alt, imgPath, tx, y + 8.0, std::max(160.0, g.textRect.w - 40.0), 240.0, false);
                    drewCustom = true;
                } else if (int hl = t3::mdHeadingLevel(s, &hStart); hl > 0) {
                    const bool showPrefix = (curCol >= 0 && curCol <= static_cast<int>(hStart));
                    const double hpx = g.fontPx * headingScale(hl);
                    drawMdText(cr, s, showPrefix ? 0 : hStart, tx, y, lh - (hl <= 2 ? 4.0 : 0.0), hpx, true, false,
                               hl <= 2 ? color("primary") : color("on_surface"), 1.0, false, curCol, false, wrapW, caretLine, needle, sc0, sc1, sNl, mdLay);
                    if (hl <= 2) {
                        src(cr, color("outline_variant"), hl == 1 ? 0.65 : 0.4);
                        cairo_rectangle(cr, tx, y + lh - 2.0, std::max(80.0, g.textRect.w - 36.0), 1.0);
                        cairo_fill(cr);
                    }
                    drewCustom = true;
                } else if (notes_ui::mdListLine(s, li)) {
                    const bool showPrefix = (curCol >= 0 && curCol <= static_cast<int>(li.content));
                    if (!showPrefix) {
                        const double mx = tx + li.indent * 8.0;
                        if (li.kind == notes_ui::BlockKind::Bullet) {
                            src(cr, color("primary"), 0.9);
                            cairo_arc(cr, mx + 9.0, y + (lh > g.lineH + 2 ? g.fontPx * 0.8 : lh / 2.0), 2.8, 0, 2 * M_PI);
                            cairo_fill(cr);
                            drawMdText(cr, s, li.content, mx + 24.0, y, lh, g.fontPx, false, false, color("on_surface"), 1.0, false, curCol, false, wrapW > 40 ? wrapW - li.indent * 8.0 - 24.0 : -1.0, caretLine, needle, sc0, sc1, sNl, mdLay);
                        } else if (li.kind == notes_ui::BlockKind::Number) {
                            text(cr, std::to_string(li.number) + ".", mx, y + (lh > g.lineH + 2 ? 3.0 : (lh - g.fontPx * 1.3) / 2.0), g.fontPx, true, color("primary"), 0.9, 26.0);
                            drawMdText(cr, s, li.content, mx + 26.0, y, lh, g.fontPx, false, false, color("on_surface"), 1.0, false, curCol, false, wrapW > 40 ? wrapW - li.indent * 8.0 - 26.0 : -1.0, caretLine, needle, sc0, sc1, sNl, mdLay);
                        } else {
                            const Rect cb{mx + 2.0, y + (lh > g.lineH + 2 ? 4.0 : (lh - 16.0) / 2.0), 16.0, 16.0};
                            rrect(cr, cb.x, cb.y, cb.w, cb.h, 4.0);
                            if (li.checked) {
                                src(cr, color("primary")); cairo_fill(cr);
                                src(cr, color("on_primary")); cairo_set_line_width(cr, 2.0);
                                cairo_move_to(cr, cb.x + 4, cb.y + 8.5);
                                cairo_line_to(cr, cb.x + 7, cb.y + 11.5);
                                cairo_line_to(cr, cb.x + 12.5, cb.y + 5.0);
                                cairo_stroke(cr);
                            } else {
                                src(cr, color("outline_variant")); cairo_set_line_width(cr, 1.5); cairo_stroke(cr);
                            }
                            const int ti = static_cast<int>(g.mdTasks.size());
                            g.mdTasks.push_back({cb, l, li.checkOff});
                            hotIn(cb, g.textRect, MdTask, ti);
                            drawMdText(cr, s, li.content, mx + 24.0, y, lh, g.fontPx, false, false, color("on_surface"), li.checked ? 0.55 : 1.0, li.checked, curCol, false, wrapW > 40 ? wrapW - li.indent * 8.0 - 24.0 : -1.0, caretLine, needle, sc0, sc1, sNl, mdLay);
                        }
                        drewCustom = true;
                    } else {
                        drawMdText(cr, s, 0, tx, y, lh, g.fontPx, false, false, color("on_surface"), 1.0, false, curCol, false, wrapW, caretLine, needle, sc0, sc1, sNl, mdLay);
                        drewCustom = true;
                    }
                } else if (q != std::string::npos && q <= 3 && s[q] == '>') {
                    const size_t body = q + 1 + (q + 1 < s.size() && s[q + 1] == ' ' ? 1 : 0);
                    const bool showPrefix = (curCol >= 0 && curCol <= static_cast<int>(body));
                    src(cr, color("primary"), 0.65);
                    cairo_rectangle(cr, tx + 2.0, y + 1.0, 3.0, lh - 2.0);
                    cairo_fill(cr);
                    drawMdText(cr, s, showPrefix ? 0 : body, tx + 15.0, y, lh, g.fontPx, false, true, color("on_surface_variant"), 0.92, false, curCol, false, wrapW > 40 ? wrapW - 15.0 : -1.0, caretLine, needle, sc0, sc1, sNl, mdLay);
                    drewCustom = true;
                } else if (!s.empty()) {
                    drawMdText(cr, s, 0, tx, y, lh, g.fontPx, false, false, color("on_surface"), 1.0, false, curCol, false, wrapW, caretLine, needle, sc0, sc1, sNl, mdLay);
                    drewCustom = true;
                }
            }
        }

        if (!drewCustom) {
            const int c0 = lineSel ? (l == selA.line ? selA.col : 0) : -1;
            const int c1 = lineSel ? (l == selB.line ? selB.col : static_cast<int>(s.size())) : -1;
            drawCodeLine(cr, d, l, tx, y, lh, wrapW, curCol, c0, c1, needle, codeLay);
        }
        cairo_restore(cr);

        const std::string num = std::to_string(l + 1);
        text(cr, num, inner.x, y + (g.wordWrap ? 4.0 : (lh - g.fontPx * 1.3) / 2), g.fontPx - 1, l == d.cur.line, color("on_surface_variant"), l == d.cur.line ? 0.95 : 0.42, g.gutterW - 12, 2);
    }
    cairo_restore(cr);
    g_object_unref(codeLay);
    g_object_unref(mdLay);

    // Scrollbar
    g.scrollTrack = {};
    if (g.scrollMaxY > 0) {
        const double h = inner.h;
        g.thumbH = std::max(40.0, h * h / (h + g.scrollMaxY));
        g.thumbTop = inner.y + (h - g.thumbH) * (d.scrollY / g.scrollMaxY);
        g.scrollTrack = {inner.x + inner.w - 12, inner.y, 12, h};
        const bool over = hotIn({g.scrollTrack.x, g.thumbTop, g.scrollTrack.w, g.thumbH}, g.scrollTrack, Scrollbar);
        const double alpha = (over || g.dragScroll) ? 1.0 : g.band.thumbAlpha();
        if (alpha > 0) {
            src(cr, color(g.dragScroll ? "primary" : "on_surface_variant"), (g.dragScroll ? 0.9 : over ? 0.7 : 0.4) * alpha);
            const double bw = over || g.dragScroll ? 7 : 4;
            rrect(cr, g.scrollTrack.x + (g.scrollTrack.w - bw) / 2, g.thumbTop, bw, g.thumbH, bw / 2);
            cairo_fill(cr);
        }
    }

    // ---- Minimal Status Bar ------------------------------------------------------------------------------------------------------------
    const Rect bar{card.x, card.y + card.h - kStatusH, card.w, kStatusH};
    src(cr, color("background"), 0.55);
    cairo_rectangle(cr, bar.x, bar.y, bar.w, bar.h);
    cairo_fill(cr);
    src(cr, color("outline_variant"), 0.45);
    cairo_rectangle(cr, bar.x, bar.y, bar.w, 1.0);
    cairo_fill(cr);

    // Left: sidebar toggle + Vim mode badge when enabled
    std::string tipText;
    Rect tipAnchor{};
    auto trackTip = [&](const Rect& r, int id, const char* msg) {
        if (g.hoverId == id) { tipText = msg; tipAnchor = r; }
    };
    const Rect sbR{bar.x + 6, bar.y + (bar.h - 22) / 2, 24, 22};
    miniIconButton(cr, sbR, SideToggle, "sidebar-minimalistic", g.sidebar, 15);
    trackTip(sbR, SideToggle, g.sidebar ? "Hide sidebar (Ctrl+B)" : "Show sidebar (Ctrl+B)");
    if (g.vim.enabled) {
        const char* vm = g.vim.modeLabel();
        const double vw = std::max(48.0, textWidth(vm, 10.5, true) + 10.0);
        const Rect vr{bar.x + 34, bar.y + (bar.h - 18) / 2, vw, 18};
        const bool active = g.vim.mode != t3::VimMode::Normal;
        src(cr, active ? color("secondary_container") : color("surface_container_high"));
        rrect(cr, vr.x, vr.y, vr.w, vr.h, uimetric::kSmall);
        cairo_fill(cr);
        strokeBorder(cr, vr, uimetric::kSmall, color(active ? "primary" : "outline_variant"), active ? 0.7 : 0.5);
        text(cr, vm, vr.x, vr.y + 2.5, 10.5, true, color(active ? "on_secondary_container" : "on_surface_variant"), 0.95, vr.w, 1);
    }

    // Center: file name when a single file is open (no tabs then), then Ln/Col
    const int vcol = t3::visualColumn(d.lines[static_cast<size_t>(d.cur.line)], d.cur.col) + 1;
    std::string center = g.docs.size() == 1 ? d.title() + "  ·  " : "";
    center += "Ln " + std::to_string(d.cur.line + 1) + ", Col " + std::to_string(vcol);
    if (hasSel) center += "  ·  " + std::to_string(d.selectedBytes()) + " sel";
    text(cr, center, bar.x, bar.y + (bar.h - 15) / 2, 12, false, color("on_surface_variant"), 0.92, bar.w, 1);

    // Right: Help, Vim, Wrap, Raw/Live Markdown icons (if md), Play (if valid presentation), Read only (if ro)
    double rx = bar.x + bar.w - 6;
    auto iconBtn = [&](int id, const char* ic, bool active, const char* tip) {
        const Rect r{rx - 24, bar.y + (bar.h - 22) / 2, 24, 22};
        miniIconButton(cr, r, id, ic, active, 15, id == MdModeBtn);
        trackTip(r, id, tip);
        rx = r.x - 4;
    };
    iconBtn(HelpBtn, "help", g.helpOpen, "Shortcuts & Slides help (F1)");
    iconBtn(VimToggle, "vim", g.vim.enabled, g.vim.enabled ? "Disable Vim mode (Ctrl+Alt+V)" : "Enable Vim mode (Ctrl+Alt+V)");
    iconBtn(WrapToggle, "wrap-text", g.wordWrap, g.wordWrap ? "Text wrap: On (Alt+Z)" : "Text wrap: Off (Alt+Z)");
    if (isMdDoc(d)) {
        iconBtn(MdModeBtn, g.mdRaw ? "code" : "markdown", true,
                g.mdRaw ? "Raw Markdown (Ctrl+Shift+M)" : "Markdown Live Preview (Ctrl+Shift+M)");
        if (pm.valid) {
            const Rect pr{rx - 24, bar.y + (bar.h - 22) / 2, 24, 22};
            const bool hovP = hot(pr, PresPlay);
            src(cr, hovP ? color("primary") : color("primary_container"));
            rrect(cr, pr.x, pr.y, pr.w, pr.h, uimetric::kSmall);
            cairo_fill(cr);
            strokeBorder(cr, pr, uimetric::kSmall, color("primary"), 0.6);
            icon(cr, "play", pr.x + 5, pr.y + 4, 14, color(hovP ? "on_primary" : "on_primary_container"), 1.0);
            trackTip(pr, PresPlay, "Present slides (Ctrl+Shift+P)");
            rx = pr.x - 4;
        }
    }
    if (d.readOnly) {
        const std::string ro = "Read only";
        const double rw = textWidth(ro, 12, false);
        text(cr, ro, rx - rw - 4, bar.y + (bar.h - 15) / 2, 12, false, color("error"), 0.95);
    }

    drawFindBar(cr, card);
    if (!tipText.empty() && !g.helpOpen && !g.ctxMenu.open && g.dialog == Dlg::None) {
        const double tw = textWidth(tipText, 11.5, false) + 16.0;
        const double tx = std::clamp(tipAnchor.x + tipAnchor.w / 2.0 - tw / 2.0, bar.x + 4.0, bar.x + bar.w - tw - 4.0);
        const Rect tr{tx, bar.y - 28.0, tw, 24.0};
        src(cr, color("inverse_surface"));
        rrect(cr, tr.x, tr.y, tr.w, tr.h, uimetric::kSmall);
        cairo_fill(cr);
        text(cr, tipText, tr.x + 8.0, tr.y + 4.5, 11.5, false, color("inverse_on_surface"), 1.0, tr.w - 12.0);
    }
}

void drawFindBar(cairo_t* cr, const Rect& card) {
    if (!g.findOpen) return;
    const double h = g.replaceOpen ? 98 : 50, w = std::min(card.w - 28, 520.0), x = card.x + card.w - w - 14, y = card.y + 8;
    src(cr, color("surface_container_high"));
    rrect(cr, x, y, w, h, uimetric::kControl);
    cairo_fill(cr);
    strokeBorder(cr, {x, y, w, h}, uimetric::kControl, color("outline_variant"), 0.65);
    hot({x, y, w, h}, Scrim, 2);
    const double bw = 34;
    const Rect field{x + 8, y + 8, w - 16 - 6 - 4 * bw - 3 * 4, 34};
    drawField(cr, field, FindField, g.find, 1, "Find", 13.5);
    const int count = matchesOf(doc());
    const std::string cnt = g.find.s.empty() ? "" : std::to_string(count);
    text(cr, cnt, field.x + field.w - 52, y + 17, 11.5, false, color(count || g.find.s.empty() ? "on_surface_variant" : "error"), 0.9, 44, 2);
    double bx = field.x + field.w + 6;
    {
        const Rect r{bx, y + 8, bw, 34};
        const bool hov = hot(r, FindCase), on = g.matchCase;
        src(cr, on ? color("secondary_container") : (hov ? color("surface_container_highest") : color("surface_container")));
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kSmall);
        cairo_fill(cr);
        strokeBorder(cr, r, uimetric::kSmall, color(on ? "primary" : "outline_variant"), 0.5);
        text(cr, "Aa", r.x, r.y + 8, 12.5, true, color(on ? "on_secondary_container" : "on_surface"), 1, r.w, 1);
    }
    bx += bw + 4;
    miniIconButton(cr, {bx, y + 8, bw, 34}, FindPrev, "alt-arrow-up", false, 16);
    bx += bw + 4;
    miniIconButton(cr, {bx, y + 8, bw, 34}, FindNext, "alt-arrow-down", false, 16);
    bx += bw + 4;
    miniIconButton(cr, {bx, y + 8, bw, 34}, FindClose, "close-circle", false, 16);
    if (g.replaceOpen) {
        const Rect rf{x + 8, y + 50, w - 16 - 2 * 84 - 8, 34};
        drawField(cr, rf, ReplaceField, g.replace, 2, "Replace with", 13.5);
        double rx = rf.x + rf.w + 8;
        for (auto [label, id] : {std::pair<const char*, int>{"Replace", ReplaceOne}, {"All", ReplaceAllBtn}}) {
            const Rect b{rx, y + 50, 80, 34};
            const bool hov = hot(b, id);
            src(cr, color("secondary_container"));
            rrect(cr, b.x, b.y, b.w, b.h, uimetric::kSmall);
            cairo_fill(cr);
            if (hov) { src(cr, color("on_secondary_container"), 0.1); rrect(cr, b.x, b.y, b.w, b.h, uimetric::kSmall); cairo_fill(cr); }
            text(cr, label, b.x, b.y + 8, 12.5, true, color("on_secondary_container"), 1, b.w, 1);
            rx += 84;
        }
    }
}

// ---- Flush continuous tab strip --------------------------------------------------------------------------------------------------------
void drawTabs(cairo_t* cr, double x0, double x1) {
    const double avail = x1 - x0;
    src(cr, color("background"));
    cairo_rectangle(cr, x0, 0, avail, kTabH);
    cairo_fill(cr);
    const int n = static_cast<int>(g.docs.size());
    std::vector<double> w(static_cast<size_t>(n));
    double total = 0;
    static std::unordered_map<std::string, double> tabWCache;  // tab titles are measured once, not per frame
    for (int i = 0; i < n; i++) {
        const std::string title = g.docs[static_cast<size_t>(i)]->title();
        const auto it = tabWCache.find(title);
        double tw;
        if (it == tabWCache.end()) {
            tw = std::clamp(textWidth(title, 14, false) + 52, 92.0, 210.0);
            if (tabWCache.size() > 256) tabWCache.clear();
            tabWCache[title] = tw;
        } else tw = it->second;
        w[static_cast<size_t>(i)] = tw;
        total += tw;
    }
    if (total > avail) {
        const double each = std::max(84.0, avail / n);
        total = 0;
        for (int i = 0; i < n; i++) { w[static_cast<size_t>(i)] = std::min(w[static_cast<size_t>(i)], each); total += w[static_cast<size_t>(i)]; }
    }
    g.tabScroll = std::clamp(g.tabScroll, 0.0, std::max(0.0, total - avail));
    cairo_save(cr);
    cairo_rectangle(cr, x0, 0, avail, kTabH);
    cairo_clip(cr);
    double x = x0 - g.tabScroll;
    for (int i = 0; i < n; i++) {
        t3::Doc& d = *g.docs[static_cast<size_t>(i)];
        const Rect r{x, 0, w[static_cast<size_t>(i)], kTabH};
        x += r.w;
        if (r.x + r.w < x0 || r.x > x1) continue;
        const bool on = i == g.active, hov = hotIn(r, {x0, 0, avail, kTabH}, TabItem, i);
        src(cr, on ? color("surface_container") : (hov ? mix(color("on_surface"), color("background"), 0.06) : color("background")));
        cairo_rectangle(cr, r.x, r.y, r.w, r.h);
        cairo_fill(cr);
        if (on) {
            src(cr, color("primary"));
            cairo_rectangle(cr, r.x, 0, r.w, 2.0);
            cairo_fill(cr);
        }
        src(cr, color("outline_variant"), 0.45);
        cairo_rectangle(cr, r.x + r.w - 1, 0, 1.0, kTabH);
        cairo_fill(cr);
        const Rect closeR{r.x + r.w - 28, (kTabH - 20) / 2, 20, 20};
        const bool closeHot = hotIn(closeR, {x0, 0, avail, kTabH}, TabClose, i);
        if (closeHot) { src(cr, color("on_surface"), 0.12); rrect(cr, closeR.x, closeR.y, 20, 20, uimetric::kSmall); cairo_fill(cr); }
        const Color fg = on ? color("on_surface") : color("on_surface_variant");
        if (d.modified && !closeHot && !hov) { src(cr, color("primary")); cairo_arc(cr, closeR.x + 10, closeR.y + 10, 3.8, 0, 2 * M_PI); cairo_fill(cr); }
        else if (hov || closeHot || on) icon(cr, "close-circle", closeR.x + 3, closeR.y + 3, 14, fg, closeHot ? 1.0 : 0.65);
        text(cr, d.title(), r.x + 12, (kTabH - 18) / 2.0, 14, on, fg, on ? 1.0 : 0.85, r.w - 42);
    }
    cairo_restore(cr);
    src(cr, color("outline_variant"), 0.45);
    cairo_rectangle(cr, x0, kTabH - 1, avail, 1.0);
    cairo_fill(cr);
}

// ---- Multi-root collapsible directory tree sidebar (full height, flush, 1px separators) ------------------------------------------------
void drawSidebar(cairo_t* cr, const Rect& card) {
    src(cr, color("background"));
    cairo_rectangle(cr, card.x, card.y, card.w, card.h);
    cairo_fill(cr);
    // Crisp 1px right separator
    src(cr, color("outline_variant"), 0.5);
    cairo_rectangle(cr, card.x + card.w - 1, card.y, 1.0, card.h);
    cairo_fill(cr);

    const double pad = 8.0, x = card.x + pad, w = card.w - 2 * pad - 1.0;
    double y = card.y + 6.0;

    // Compact action toolbar (single header row)
    text(cr, "Text", x + 4, y + 4, 12.5, true, color("on_surface_variant"), 0.9);
    const double btnSz = 24.0, btnGap = 2.0, actionsW = 4 * btnSz + 3 * btnGap;
    double bx = card.x + card.w - pad - 1.0 - actionsW;
    miniIconButton(cr, {bx, y, btnSz, btnSz}, SideNewFile, "document-add", g.sideInput == SideInput::NewFile, 16);
    bx += btnSz + btnGap;
    miniIconButton(cr, {bx, y, btnSz, btnSz}, SideNewDir, "add-folder", g.sideInput == SideInput::NewDir, 16);
    bx += btnSz + btnGap;
    miniIconButton(cr, {bx, y, btnSz, btnSz}, SideSearchBtn, "magnifer", g.sideInput == SideInput::Search, 16);
    bx += btnSz + btnGap;
    miniIconButton(cr, {bx, y, btnSz, btnSz}, SideDirPick, "folder-open", false, 16);

    y += 30.0;
    src(cr, color("outline_variant"), 0.4);
    cairo_rectangle(cr, card.x, y, card.w - 1, 1.0);
    cairo_fill(cr);
    y += 5.0;

    // At most ONE inline input row visible at a time
    if (g.sideInput != SideInput::None) {
        const char* ph = g.sideInput == SideInput::NewFile ? "New file name..."
                       : g.sideInput == SideInput::NewDir  ? "New folder name..."
                       : g.sideInput == SideInput::Rename  ? "Rename..."
                                                           : "Search files...";
        Field& f = g.sideInput == SideInput::Search ? g.sideSearch : g.sideField;
        drawField(cr, {x, y, w, 28.0}, SideInputField, f, 3, ph, 13.0);
        y += 34.0;
    }

    const Rect area{card.x, y, card.w - 1.0, card.y + card.h - y};
    if (area.h < 28.0) return;

    const double rowH = 29.0, stepH = rowH;
    const double content = g.sideEntries.size() * stepH + 8.0;
    g.sideMax = std::max(0.0, content - area.h);
    g.sidePos = std::clamp(g.sidePos, 0.0, g.sideMax);

    cairo_save(cr);
    cairo_rectangle(cr, area.x, area.y, area.w, area.h);
    cairo_clip(cr);
    const double off = g.sidePos + g.sideBand.over;
    const int i0 = std::max(0, static_cast<int>(std::floor(off / stepH)));
    const int i1 = std::min(static_cast<int>(g.sideEntries.size()) - 1, static_cast<int>(std::ceil((off + area.h) / stepH)));
    const bool searching = g.sideInput == SideInput::Search && !t3::mdTrim(g.sideSearch.s).empty();

    if (g.sideEntries.empty()) {
        text(cr, searching ? "No matches" : "No folders open", area.x + 12, area.y + 10, 13, false, color("on_surface_variant"), 0.7, area.w - 24);
    }

    for (int i = i0; i <= i1; i++) {
        const SideEntry& e = g.sideEntries[static_cast<size_t>(i)];
        const double ry = area.y + i * stepH - off;
        const Rect r{area.x, ry, area.w - (g.sideMax > 0 ? 5.0 : 0.0), rowH};
        const bool isDropTarget = g.sideDrag.active && e.dir && g.sideDrag.dropDir == e.path;
        if (e.isRoot) {
            const bool collapsed = g.sideCollapsedRoots.count(e.path) > 0;
            const bool hov = hotIn(r, area, SideRoot, i);
            if (isDropTarget) {
                src(cr, color("primary"), 0.16);
                cairo_rectangle(cr, r.x, r.y, r.w, r.h);
                cairo_fill(cr);
                strokeBorder(cr, r, 0, color("primary"), 0.9, 1.5);
            } else if (hov || g.sideSelDir == e.path) {
                src(cr, mix(color("on_surface"), color("background"), hov ? 0.07 : 0.03));
                cairo_rectangle(cr, r.x, r.y, r.w, r.h);
                cairo_fill(cr);
            }
            if (i > 0) {
                src(cr, color("outline_variant"), 0.35);
                cairo_rectangle(cr, r.x, r.y, r.w, 1.0);
                cairo_fill(cr);
            }
            icon(cr, collapsed ? "alt-arrow-right" : "alt-arrow-down", r.x + 6, r.y + (rowH - 13) / 2, 13, color("on_surface_variant"), 0.9);
            text(cr, e.name, r.x + 22, r.y + (rowH - 16) / 2, 13.5, true, color("on_surface"), 0.95, r.w - 28);
            continue;
        }

        const bool isActiveDoc = !e.dir && !doc().path.empty() && doc().path == e.path;
        const bool isOpenDoc = !e.dir && std::any_of(g.docs.begin(), g.docs.end(), [&](const auto& d) { return d->path == e.path; });
        const bool isModDoc = !e.dir && std::any_of(g.docs.begin(), g.docs.end(), [&](const auto& d) { return d->path == e.path && d->modified; });
        const bool isSel = !e.dir && g.sideSelected.count(e.path) > 0;
        const bool isExp = e.dir && g.sideExpanded.count(e.path) > 0;
        const bool hov = hotIn(r, area, e.dir ? SideFolder : SideTreeFile, i);

        if (isDropTarget) {
            src(cr, color("primary"), 0.16);
            cairo_rectangle(cr, r.x, r.y, r.w, r.h);
            cairo_fill(cr);
            strokeBorder(cr, r, 0, color("primary"), 0.9, 1.5);
        } else if (isActiveDoc) {
            src(cr, color("secondary_container"));
            cairo_rectangle(cr, r.x, r.y, r.w, r.h);
            cairo_fill(cr);
        } else if (isSel) {
            src(cr, color("primary"), 0.14);
            cairo_rectangle(cr, r.x, r.y, r.w, r.h);
            cairo_fill(cr);
            src(cr, color("primary"), 0.9);
            cairo_rectangle(cr, r.x, r.y, 3.0, r.h);
            cairo_fill(cr);
        } else if (hov || (e.dir && g.sideSelDir == e.path)) {
            src(cr, mix(color("on_surface"), color("background"), hov ? 0.08 : 0.035));
            cairo_rectangle(cr, r.x, r.y, r.w, r.h);
            cairo_fill(cr);
        }
        // Faint 1px indent guides
        if (!searching) {
            src(cr, color("outline_variant"), 0.35);
            for (int d = 0; d < e.depth; d++) {
                cairo_rectangle(cr, r.x + 12.0 + d * 13.0, r.y, 1.0, stepH);
                cairo_fill(cr);
            }
        }
        const Color fg = isActiveDoc ? color("on_secondary_container") : color("on_surface");
        double ix = r.x + 8.0 + (searching ? 0.0 : e.depth * 13.0);
        if (e.dir) {
            icon(cr, isExp ? "alt-arrow-down" : "alt-arrow-right", ix, r.y + (rowH - 12) / 2, 12, color("on_surface_variant"), 0.85);
            ix += 14.0;
            icon(cr, isExp ? "folder-open" : "folder", ix, r.y + (rowH - 15) / 2, 15, isExp ? color("primary") : fg, 0.82);
            ix += 20.0;
        } else {
            ix += searching ? 4.0 : 12.0;
            const char* fic = (e.name.ends_with(".md") || e.name.ends_with(".markdown")) ? "file-text" : (e.name.ends_with(".txt") ? "document" : "code-file");
            icon(cr, fic, ix, r.y + (rowH - 15) / 2, 15, isOpenDoc ? color("primary") : fg, isOpenDoc ? 0.95 : 0.72);
            ix += 20.0;
        }
        const std::string label = (searching && !e.rel.empty()) ? e.rel : e.name;
        const double maxTW = std::max(10.0, r.x + r.w - ix - (isModDoc ? 16.0 : 6.0));
        text(cr, label, ix, r.y + (rowH - 16) / 2, 13.5, isActiveDoc, fg, isActiveDoc || e.dir ? 0.98 : 0.9, maxTW);
        if (isModDoc) {
            src(cr, color("primary"));
            cairo_arc(cr, r.x + r.w - 9, r.y + rowH / 2, 3.2, 0, 2 * M_PI);
            cairo_fill(cr);
        }
    }
    cairo_restore(cr);

    if (g.sideMax > 0 && g.sideBand.thumbAlpha() > 0) {
        const double th = std::max(36.0, area.h * area.h / (area.h + g.sideMax)), ty = area.y + (area.h - th) * (g.sidePos / g.sideMax);
        src(cr, color("on_surface_variant"), 0.35 * g.sideBand.thumbAlpha());
        cairo_rectangle(cr, area.x + area.w - 4, ty, 3, th);
        cairo_fill(cr);
    }
}

void drawContextMenu(cairo_t* cr, int W, int H) {
    if (!g.ctxMenu.open || g.ctxMenu.items.empty()) return;
    const double mw = 196.0, rowH = 28.0, pad = 4.0, mh = g.ctxMenu.items.size() * rowH + 2 * pad;
    const double mx = std::clamp(g.ctxMenu.x, 4.0, std::max(4.0, W - mw - 4.0));
    const double my = std::clamp(g.ctxMenu.y, 4.0, std::max(4.0, H - mh - 4.0));
    src(cr, color("surface_container_high"));
    rrect(cr, mx, my, mw, mh, uimetric::kSmall);
    cairo_fill(cr);
    strokeBorder(cr, {mx, my, mw, mh}, uimetric::kSmall, color("outline_variant"), 0.75);
    hot({mx, my, mw, mh}, Scrim, 5);
    for (size_t i = 0; i < g.ctxMenu.items.size(); i++) {
        const auto& it = g.ctxMenu.items[i];
        const Rect r{mx + pad, my + pad + i * rowH, mw - 2 * pad, rowH};
        const bool hov = hot(r, CtxItem, static_cast<int>(i));
        const Color fg = it.danger ? color("error") : color("on_surface");
        if (hov) {
            src(cr, it.danger ? color("error_container") : color("secondary_container"));
            rrect(cr, r.x, r.y, r.w, r.h, uimetric::kSmall);
            cairo_fill(cr);
        }
        icon(cr, it.ic, r.x + 8, r.y + (rowH - 14) / 2, 14, hov && it.danger ? color("on_error_container") : fg, 0.9);
        text(cr, it.label, r.x + 28, r.y + (rowH - 15) / 2, 12.5, false, hov && it.danger ? color("on_error_container") : fg, 0.95, r.w - 34);
    }
}

void drawDragGhost(cairo_t* cr) {
    if (!g.sideDrag.active || g.sideDrag.srcPath.empty()) return;
    const std::string name = fs::path(g.sideDrag.srcPath).filename().string();
    const double gw = std::min(220.0, textWidth(name, 12.5, false) + 34.0);
    const Rect r{g.px + 12, g.py + 8, gw, 24.0};
    src(cr, color("surface_container_highest"), 0.94);
    rrect(cr, r.x, r.y, r.w, r.h, uimetric::kSmall);
    cairo_fill(cr);
    strokeBorder(cr, r, uimetric::kSmall, color("primary"), 0.85);
    icon(cr, g.sideDrag.srcDir ? "folder" : "file-text", r.x + 6, r.y + 5, 14, color("primary"), 0.95);
    text(cr, name, r.x + 24, r.y + 4, 12.5, false, color("on_surface"), 0.95, r.w - 30);
}

// ---- Presentation mode (reusing notes_ui::MdDoc + tables + images) ---------------------------------------------------------------------
struct PresPalette { Color bg, fg, muted, accent, onAccent, codeBg, border; };
PresPalette paletteForTheme(const std::string& theme) {
    const Color bg0 = color("background"), fg0 = color("on_surface"), acc = color("primary"), onAcc = color("on_primary");
    const bool isDark = (0.2126 * bg0.r + 0.7152 * bg0.g + 0.0722 * bg0.b) < 0.5;
    if (theme == "dark") {
        const Color dbg = isDark ? bg0 : fg0, dfg = isDark ? fg0 : bg0;
        return {dbg, dfg, mix(dfg, dbg, 0.58), acc, onAcc, mix(dfg, dbg, 0.12), mix(dfg, dbg, 0.25)};
    }
    if (theme == "light") {
        const Color lbg = isDark ? fg0 : bg0, lfg = isDark ? bg0 : fg0;
        return {lbg, lfg, mix(lfg, lbg, 0.55), acc, onAcc, mix(lfg, lbg, 0.08), mix(lfg, lbg, 0.22)};
    }
    if (theme == "accent" || theme == "primary") {
        const Color pbg = color("primary_container"), pfg = color("on_primary_container");
        return {pbg, pfg, mix(pfg, pbg, 0.62), acc, onAcc, mix(pfg, pbg, 0.12), mix(pfg, pbg, 0.28)};
    }
    if (theme == "minimal" || theme == "surface") {
        const Color sbg = color("surface_container"), sfg = color("on_surface");
        return {sbg, sfg, color("on_surface_variant"), color("on_surface_variant"), sbg, mix(sfg, sbg, 0.10), color("outline_variant")};
    }
    return {bg0, fg0, color("on_surface_variant"), acc, onAcc, mix(fg0, bg0, 0.12), color("outline_variant")};
}

void drawSlideContent(cairo_t* cr, const std::string& slideSrc, int W, int H, const PresPalette& pal, double tx, double alpha) {
    if (alpha <= 0.01) return;
    cairo_save(cr);
    cairo_translate(cr, tx, 0);
    if (alpha < 0.999) cairo_push_group(cr);
    const double padX = std::max(56.0, W * 0.10);
    const double contentW = std::min(1080.0, W - 2.0 * padX);
    const double startX = (W - contentW) / 2.0;
    const double topPad = std::max(48.0, H * 0.09);
    const double bottomPad = 68.0;
    const double px = std::clamp(std::min(W / 44.0, H / 26.0), 18.0, 30.0);

    std::vector<std::string> lines;
    {
        std::stringstream ss(slideSrc);
        std::string line;
        while (std::getline(ss, line)) { if (!line.empty() && line.back() == '\r') line.pop_back(); lines.push_back(std::move(line)); }
    }
    struct Seg { int kind; std::string text, alt, path; t3::MdTable tbl; };
    std::vector<Seg> segs;
    std::string mdBuf;
    auto flushMd = [&] { if (!t3::mdTrim(mdBuf).empty()) segs.push_back({0, mdBuf, "", "", {}}); mdBuf.clear(); };
    bool fenced = false; char fCh = 0;
    for (int i = 0; i < static_cast<int>(lines.size()); i++) {
        const std::string& l = lines[static_cast<size_t>(i)];
        char ch = 0;
        if (t3::mdIsFenceLine(l, &ch)) {
            if (!fenced) { fenced = true; fCh = ch; } else if (ch == fCh) fenced = false;
            mdBuf += l + "\n"; continue;
        }
        if (!fenced) {
            t3::MdTable tbl; std::string alt, imgPath;
            if (t3::mdParseTableAt(lines, i, tbl)) { flushMd(); segs.push_back({1, "", "", "", std::move(tbl)}); i = segs.back().tbl.endLine; continue; }
            if (t3::mdParseImageLine(l, alt, imgPath)) { flushMd(); segs.push_back({2, "", alt, imgPath, {}}); continue; }
        }
        mdBuf += l + "\n";
    }
    flushMd();

    const notes_ui::MdStyle mdSt{pal.fg, pal.bg, pal.accent, pal.onAccent, pal.codeBg};
    std::vector<std::unique_ptr<notes_ui::MdDoc>> mdDocs(segs.size());
    std::vector<double> heights(segs.size(), 0);
    double totalH = 0;
    const double segGap = px * 0.8;
    for (size_t i = 0; i < segs.size(); i++) {
        if (segs[i].kind == 0) {
            mdDocs[i] = std::make_unique<notes_ui::MdDoc>();
            mdDocs[i]->build(segs[i].text);
            mdDocs[i]->layout(contentW, px, mdSt, static_cast<unsigned>(g_colorsStamp));
            heights[i] = mdDocs[i]->height;
        } else if (segs[i].kind == 1) {
            heights[i] = mdTableGeom(segs[i].tbl, contentW, px * 0.88, px * 1.9).totalH;
        } else {
            const MdImg* img = loadMdImage(doc(), segs[i].path);
            if (img && img->origW > 0 && img->origH > 0) {
                const double maxH = std::max(140.0, H * 0.48);
                heights[i] = img->origH * std::min({1.0, contentW / img->origW, maxH / img->origH});
            } else heights[i] = 36.0;
        }
        totalH += heights[i] + (i ? segGap : 0);
    }
    const double availH = H - topPad - bottomPad;
    double y = topPad + std::max(0.0, (availH - totalH) * 0.42);
    cairo_save(cr);
    cairo_rectangle(cr, startX - 8, topPad - 12, contentW + 16, availH + 24);
    cairo_clip(cr);
    for (size_t i = 0; i < segs.size(); i++) {
        if (segs[i].kind == 0 && mdDocs[i]) mdDocs[i]->draw(cr, startX, y, -1e6, 1e6, px, mdSt);
        else if (segs[i].kind == 1) drawMdTable(cr, segs[i].tbl, -1, startX, y, contentW, px * 1.9, px * 0.88, pal.fg, pal.bg, pal.accent, pal.border, false);
        else drawMdImageBox(cr, doc(), segs[i].alt, segs[i].path, startX, y, contentW, std::max(140.0, H * 0.48), true);
        y += heights[i] + segGap;
    }
    cairo_restore(cr);
    if (alpha < 0.999) { cairo_pop_group_to_source(cr); cairo_paint_with_alpha(cr, std::clamp(alpha, 0.0, 1.0)); }
    cairo_restore(cr);
}

void drawPresentation(cairo_t* cr, int W, int H) {
    const PresPalette pal = paletteForTheme(g.presActiveMeta.theme);
    cairo_rectangle(cr, 0, 0, W, H);
    src(cr, pal.bg);
    cairo_fill(cr);
    if (g.presSlides.empty()) {
        text(cr, "No slides found", 0, H / 2.0 - 16, 24, true, pal.muted, 0.8, W, 1);
    } else {
        const double t = std::clamp(g.presTrans, 0.0, 1.0);
        const double ease = 1.0 - std::pow(1.0 - t, 3.0);
        const std::string& tr = g.presActiveMeta.transition;
        if (t < 1.0 && g.presPrevIdx != g.presIdx && (tr == "fade" || tr == "slide")) {
            const int dir = g.presIdx > g.presPrevIdx ? 1 : -1;
            if (tr == "fade") {
                drawSlideContent(cr, g.presSlides[static_cast<size_t>(g.presPrevIdx)], W, H, pal, 0, 1.0 - ease);
                drawSlideContent(cr, g.presSlides[static_cast<size_t>(g.presIdx)], W, H, pal, 0, ease);
            } else {
                drawSlideContent(cr, g.presSlides[static_cast<size_t>(g.presPrevIdx)], W, H, pal, -dir * W * 0.28 * ease, 1.0 - ease);
                drawSlideContent(cr, g.presSlides[static_cast<size_t>(g.presIdx)], W, H, pal, dir * W * 0.28 * (1.0 - ease), ease);
            }
        } else {
            drawSlideContent(cr, g.presSlides[static_cast<size_t>(g.presIdx)], W, H, pal, 0, 1.0);
        }
    }
    const double fy = H - 36.0;
    std::string meta = g.presActiveMeta.title;
    if (!g.presActiveMeta.author.empty()) meta += (meta.empty() ? "" : "  ·  ") + g.presActiveMeta.author;
    if (!meta.empty()) text(cr, meta, 28, fy, 12.5, false, pal.muted, 0.65, W * 0.6);
    const std::string counter = g.presSlides.empty() ? "0 / 0" : (std::to_string(g.presIdx + 1) + " / " + std::to_string(g.presSlides.size()));
    text(cr, counter, W - 160, fy, 12.5, true, pal.muted, 0.78, 132, 2);
    if (!g.presSlides.empty()) {
        src(cr, pal.border, 0.3);
        cairo_rectangle(cr, 0, H - 3, W, 3);
        cairo_fill(cr);
        src(cr, pal.accent);
        cairo_rectangle(cr, 0, H - 3, W * (static_cast<double>(g.presIdx + 1) / static_cast<double>(g.presSlides.size())), 3);
        cairo_fill(cr);
    }
}

// ---- Dialogs, toast, shortcuts popup ---------------------------------------------------------------------------------------------------
void drawDialog(cairo_t* cr, int W, int H) {
    if (g.dialog == Dlg::None) return;
    src(cr, color("scrim"), 0.36);
    cairo_rectangle(cr, 0, 0, W, H);
    cairo_fill(cr);
    hot({0, 0, static_cast<double>(W), static_cast<double>(H)}, Scrim);
    const double w = std::min(430.0, W - 48.0), h = 176, x = (W - w) / 2, y = (H - h) / 2 - 20;
    src(cr, color("surface_container_high"));
    rrect(cr, x, y, w, h, uimetric::kControl);
    cairo_fill(cr);
    strokeBorder(cr, {x, y, w, h}, uimetric::kControl, color("outline_variant"), 0.7);
    hot({x, y, w, h}, Scrim, 1);

    const bool isDel = g.dialog == Dlg::DeleteEntry;
    const auto target = g.dialogDoc.lock();
    std::string heading = "Save changes?";
    std::string name = target ? target->title() : "";
    std::string body = "This file has changes that are not saved.";
    if (isDel) {
        const size_t n = g.deleteTargets.size();
        bool anyDir = false;
        std::error_code ec;
        for (const auto& p : g.deleteTargets) if (fs::is_directory(p, ec)) { anyDir = true; break; }
        heading = n > 1 ? "Move " + std::to_string(n) + " items to Trash?" : (anyDir ? "Move folder to Trash?" : "Move file to Trash?");
        name = g.deleteTargets.empty() ? "" : fs::path(g.deleteTargets.front()).filename().string();
        if (n > 1) name += " and " + std::to_string(n - 1) + " more";
        body = n > 1 ? "They will be moved to your system Trash and can be restored." : "It will be moved to your system Trash and can be restored.";
    }
    text(cr, heading, x + 22, y + 18, 20, true, color("on_surface"));
    text(cr, name, x + 22, y + 52, 14, true, color("on_surface"), 1, w - 44);
    text(cr, body, x + 22, y + 76, 13.5, false, color("on_surface_variant"), 1, w - 44, 0, true);

    const double bh = 34, by = y + h - 20 - bh;
    double rx = x + w - 22;
    auto drawBtn = [&](const char* label, int id, bool primary, bool danger) {
        const double bwid = textWidth(label, 13.5, true) + 32;
        const Rect b{rx - bwid, by, bwid, bh};
        rx -= bwid + 8;
        const bool hov = hot(b, id);
        if (primary || danger) {
            src(cr, color(danger ? "error" : "primary"));
            rrect(cr, b.x, b.y, b.w, b.h, uimetric::kSmall);
            cairo_fill(cr);
            if (hov) { src(cr, color(danger ? "on_error" : "on_primary"), 0.12); rrect(cr, b.x, b.y, b.w, b.h, uimetric::kSmall); cairo_fill(cr); }
        } else if (hov) {
            src(cr, color("on_surface"), 0.08); rrect(cr, b.x, b.y, b.w, b.h, uimetric::kSmall); cairo_fill(cr);
        }
        text(cr, label, b.x, b.y + (bh - 16) / 2, 13.5, true, color(danger ? "on_error" : (primary ? "on_primary" : "on_surface")), 1, b.w, 1);
    };
    if (isDel) {
        drawBtn("Move to Trash", DlgDiscard, false, true);
        drawBtn("Cancel", DlgCancel, false, false);
    } else {
        drawBtn("Save", DlgSave, true, false);
        drawBtn("Discard (N)", DlgDiscard, false, false);
        drawBtn("Cancel", DlgCancel, false, false);
    }
}

void drawToast(cairo_t* cr, int W, int H) {
    if (g.toast.empty()) return;
    if (std::chrono::duration<double>(Clock::now() - g.toastAt).count() > 4) { g.toast.clear(); return; }
    const double w = std::min(W - 48.0, textWidth(g.toast, 13.5, false) + 36), x = (W - w) / 2, y = H - kStatusH - 46;
    src(cr, color("inverse_surface"));
    rrect(cr, x, y, w, 36, uimetric::kSmall);
    cairo_fill(cr);
    text(cr, g.toast, x + 18, y + 10, 13.5, false, color("inverse_on_surface"), 1, w - 36);
}

void drawHelp(cairo_t* cr, int W, int H) {
    if (!g.helpOpen) return;
    src(cr, color("scrim"), 0.44);
    cairo_rectangle(cr, 0, 0, W, H);
    cairo_fill(cr);
    hot({0, 0, static_cast<double>(W), static_cast<double>(H)}, Scrim, 3);
    const double w = std::min(860.0, W - 40.0), h = std::min(700.0, H - 32.0), x = (W - w) / 2, y = (H - h) / 2;
    src(cr, color("surface_container_high"));
    rrect(cr, x, y, w, h, uimetric::kControl);
    cairo_fill(cr);
    strokeBorder(cr, {x, y, w, h}, uimetric::kControl, color("outline_variant"), 0.7);
    hot({x, y, w, h}, Scrim, 4);

    text(cr, "Help", x + 22, y + 14, 20, true, color("on_surface"));
    text(cr, "F1 or Esc closes  ·  Tab switches tabs", x + 22, y + 40, 13, false, color("on_surface_variant"), 0.85);
    drawField(cr, {x + w - 260, y + 14, 238, 34}, HelpSearch, g.helpSearch, 5, "Filter shortcuts...", 13.5);

    // Three compact tabs, each with its own list of shortcuts.
    const int tab = std::clamp(g.helpTab, 0, 2);
    static const char* kTabNames[3] = {"Editing", "Vim", "Slides"};
    double tx = x + 22;
    for (int i = 0; i < 3; i++) {
        const double tw = textWidth(kTabNames[i], 14, true) + 32.0;
        const Rect r{tx, y + 60, tw, 32};
        const bool on = tab == i, hov = hot(r, HelpTab, i);
        src(cr, on ? color("secondary_container") : (hov ? color("surface_container_highest") : color("surface_container")));
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kSmall);
        cairo_fill(cr);
        strokeBorder(cr, r, uimetric::kSmall, color(on ? "primary" : "outline_variant"), on ? 0.9 : 0.5);
        text(cr, kTabNames[i], r.x, r.y + 7, 14, true, color(on ? "on_secondary_container" : "on_surface_variant"), on ? 1.0 : 0.9, r.w, 1);
        tx += tw + 8;
    }

    src(cr, color("outline_variant"), 0.45);
    cairo_rectangle(cr, x + 1, y + 100, w - 2, 1.0);
    cairo_fill(cr);

    struct ScItem { const char* group; const char* key; const char* desc; };
    static const ScItem kEditing[] = {
        {"File", "Ctrl+N / Ctrl+O", "New file / open files"},
        {"File", "Ctrl+S / Ctrl+Shift+S", "Save / save as"},
        {"File", "Ctrl+W / Ctrl+Q", "Close tab / quit"},
        {"Search", "Ctrl+F / Ctrl+H", "Find / replace"},
        {"Search", "F3 / Shift+F3", "Next / previous match"},
        {"Tabs & view", "Ctrl+Tab / Shift+Tab", "Next / previous active tab"},
        {"Tabs & view", "Ctrl+Shift+T", "Reopen closed tab"},
        {"Tabs & view", "Ctrl+PgUp / PgDn", "Previous / next tab"},
        {"Tabs & view", "Ctrl+B / Alt+Z", "Sidebar / text wrap"},
        {"Tabs & view", "Ctrl++ / Ctrl+- / Ctrl+0", "Zoom text"},
        {"Tabs & view", "F1", "This help"},
        {"Editing", "Ctrl+Z / Ctrl+Y", "Undo / redo"},
        {"Editing", "Ctrl+A / C / X / V", "Select all, copy, cut, paste"},
        {"Editing", "Ctrl+/", "Toggle comment"},
        {"Editing", "Ctrl+D", "Duplicate line or selection"},
        {"Editing", "Alt+Up / Down", "Move line up or down"},
        {"Editing", "Tab / Shift+Tab", "Indent / outdent"},
        {"Editing", "Ctrl+Bksp / Del", "Delete word"},
        {"Navigation", "Home / End", "Line start / end (Ctrl: document)"},
        {"Navigation", "Ctrl+Left / Right", "Move by word"},
        {"Navigation", "PgUp / PgDn", "Page up / down"},
        {"Navigation", "Esc", "Clear selection / close"},
        {"Sidebar", "Click", "Open a file"},
        {"Sidebar", "Ctrl+Click", "Add or remove from selection"},
        {"Sidebar", "Shift+Click", "Select a range"},
        {"Sidebar", "Enter", "Open all selected files"},
        {"Sidebar", "Right-click", "Menu for the selection"},
        {"Markdown", "Ctrl+Shift+M", "Live preview / raw Markdown"},
        {"Markdown", "Enter", "Continue list, quote or table row"},
        {"Markdown", "Tab / Shift+Tab", "Next / previous table cell"},
    };
    static const ScItem kVim[] = {
        {"Control", "Ctrl+Alt+V", "Toggle Vim mode"},
        {"Control", "Esc / jk / kj", "Leave Insert mode"},
        {"Modes", "i a I A", "Insert before / after, line start / end"},
        {"Modes", "o O", "New line below / above"},
        {"Modes", "v V", "Visual mode / Visual line mode"},
        {"Motions", "h j k l", "Move left, down, up, right"},
        {"Motions", "w b e", "Next word, back, word end"},
        {"Motions", "0 ^ $", "Line start, first non-blank, end"},
        {"Motions", "gg / G", "Top / bottom of file"},
        {"Motions", "f F t T ; ,", "Find character, repeat"},
        {"Motions", "( ) { }", "Sentence / paragraph"},
        {"Motions", "Ctrl+D / Ctrl+U", "Half page down / up"},
        {"Editing", "d c y > <", "Operators + motion or text object"},
        {"Editing", "iw aw iW i\" i( ip", "Text objects (inner / around)"},
        {"Editing", "x s r D C S J", "Delete, substitute, replace, change to end, join"},
        {"Editing", "p P u Ctrl+R .", "Paste, undo / redo, repeat change"},
        {"Editing", "yy / dd / cc", "Yank / delete / change line"},
        {"Editing", "/", "Find"},
    };
    static const ScItem kSlides[] = {
        {"Presentation", "Ctrl+Shift+P", "Start presentation"},
        {"Presentation", "← → / Space / Enter", "Previous / next slide"},
        {"Presentation", "PgUp / PgDn", "Previous / next slide"},
        {"Presentation", "Home / End", "First / last slide"},
        {"Presentation", "Esc / Q", "Exit presentation"},
    };
    static const ScItem* const kTabItems[3] = {kEditing, kVim, kSlides};
    static const int kTabCounts[3] = {static_cast<int>(sizeof(kEditing) / sizeof(kEditing[0])),
                                      static_cast<int>(sizeof(kVim) / sizeof(kVim[0])),
                                      static_cast<int>(sizeof(kSlides) / sizeof(kSlides[0]))};

    double listTop = y + 110;
    if (tab == 2) {
        // Brief presentation setup above the shortcuts, with a ready template.
        const Rect pBox{x + 22, listTop, w - 44, 64};
        src(cr, color("surface_container"));
        rrect(cr, pBox.x, pBox.y, pBox.w, pBox.h, uimetric::kSmall);
        cairo_fill(cr);
        strokeBorder(cr, pBox, uimetric::kSmall, color("outline_variant"), 0.5);
        text(cr, "Frontmatter: presentation: true (plus title, author, theme, transition).", pBox.x + 12, pBox.y + 10, 12.5, false, color("on_surface"), 0.92, pBox.w - 160);
        text(cr, "Separate slides with --- (ignored inside code fences). Play with Ctrl+Shift+P.", pBox.x + 12, pBox.y + 32, 12.5, false, color("on_surface_variant"), 0.9, pBox.w - 160);
        const Rect csBtn{pBox.x + pBox.w - 134, pBox.y + (pBox.h - 34) / 2, 122, 34};
        const bool csHov = hot(csBtn, CreateSlidesBtn);
        src(cr, csHov ? color("primary") : color("primary_container"));
        rrect(cr, csBtn.x, csBtn.y, csBtn.w, csBtn.h, uimetric::kSmall);
        cairo_fill(cr);
        strokeBorder(cr, csBtn, uimetric::kSmall, color("primary"), 0.6);
        icon(cr, "presentation-graph", csBtn.x + 10, csBtn.y + 9, 15, color(csHov ? "on_primary" : "on_primary_container"));
        text(cr, "Create Slides", csBtn.x + 30, csBtn.y + 9, 12.5, true, color(csHov ? "on_primary" : "on_primary_container"), 1.0, csBtn.w - 36);
        listTop = pBox.y + pBox.h + 12.0;
    }

    const std::string q = t3::lowerStr(t3::mdTrim(g.helpSearch.s));
    struct Group { std::string name; std::vector<const ScItem*> items; };
    std::vector<Group> groups;
    for (int i = 0; i < kTabCounts[tab]; i++) {
        const ScItem& it = kTabItems[tab][i];
        if (!q.empty()) {
            const std::string hay = t3::lowerStr(std::string(it.group) + " " + it.key + " " + it.desc);
            if (hay.find(q) == std::string::npos) continue;
        }
        if (groups.empty() || groups.back().name != it.group) groups.push_back({it.group, {}});
        groups.back().items.push_back(&it);
    }
    if (groups.empty()) {
        text(cr, "No shortcuts match \"" + g.helpSearch.s + "\"", x + 22, listTop + 10, 14, false, color("on_surface_variant"), 0.85, w - 44, 1);
        return;
    }
    const double colW = (w - 44.0 - 28.0) / 2.0;
    const bool dense = h < 620.0;
    const double rowStep = dense ? 20.0 : 24.0, groupStep = dense ? 17.0 : 20.0, chipH = dense ? 18.0 : 20.0;
    double colY[2] = {listTop, listTop};
    const double maxY = y + h - 16.0;
    for (const auto& grp : groups) {
        const int col = colY[0] <= colY[1] ? 0 : 1;
        double ry = colY[col];
        if (ry + groupStep + 4.0 > maxY) continue;
        const double gx = x + 22.0 + col * (colW + 28.0);
        text(cr, grp.name, gx, ry, 12.5, true, color("primary"), 0.95, colW);
        ry += groupStep;
        for (const ScItem* it : grp.items) {
            if (ry + rowStep > maxY) break;
            const double kw = std::min(160.0, std::max(58.0, textWidth(it->key, 12, true) + 14.0));
            const Rect kr{gx, ry + (rowStep - chipH) / 2.0, kw, chipH};
            src(cr, color("surface_container_highest"));
            rrect(cr, kr.x, kr.y, kr.w, kr.h, uimetric::kSmall);
            cairo_fill(cr);
            strokeBorder(cr, kr, uimetric::kSmall, color("outline_variant"), 0.65);
            text(cr, it->key, kr.x + 7, kr.y + (chipH - 14.0) / 2.0, 12, true, color("on_surface"), 0.96, kr.w - 12);
            text(cr, it->desc, gx + kw + 10.0, ry + (rowStep - 15.0) / 2.0, 13, false, color("on_surface_variant"), 0.96, colW - kw - 10.0);
            ry += rowStep;
        }
        colY[col] = ry + 6.0;
    }
}

void drawWindow(cairo_t* cr, int W, int H) {
    g.hits.clear();
    if (g.presenting) {
        drawPresentation(cr, W, H);
        drawToast(cr, W, H);
        return;
    }
    cairo_rectangle(cr, 0, 0, W, H);
    src(cr, color("surface_container"));
    cairo_fill(cr);

    double left = 0;
    if (g.sidebar) {
        g.sideRect = {0, 0, kSideW, static_cast<double>(H)};
        drawSidebar(cr, g.sideRect);
        left = kSideW;
    } else g.sideRect = {};

    double top = 0;
    if (g.docs.size() > 1) {
        drawTabs(cr, left, W);
        top = kTabH;
    }
    drawEditor(cr, {left, top, W - left, H - top});
    drawToast(cr, W, H);
    drawDragGhost(cr);
    drawContextMenu(cr, W, H);
    drawDialog(cr, W, H);
    drawHelp(cr, W, H);
}
