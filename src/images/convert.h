// Image Convert & Batch Convert integrated directly into Images: reuses src/tools/converter_queue.inc with zero duplicated conversion logic.
// Included once by images.cpp, inside its anonymous namespace.
#pragma once

void say(const std::string& msg);

enum ConvHit {
    ConvChoose = 100,
    ConvAdd,
    ConvAddCurrent,
    ConvClear,
    ConvFormat,
    ConvQuality,
    ConvSize,
    ConvOut,
    ConvPickDir,
    ConvStrip,
    ConvRun,
    ConvCancel,
    ConvOpenDir,
    ConvRow,
    ConvRemove
};

struct ConvertState {
    bool active = false;
    bool probed = false;
    bool dragQuality = false;
    int destMode = 0;  // 0: next to source, 1: ~/Pictures/Converted, 2: custom folder
    std::string customDir, editedTmp;
    conv::Engine eng;
    conv::Proc pick, pickDir, paste;
    Rect listRect, sliderRect;
    double scrollY = 0, contentH = 0;
    Clock::time_point started = Clock::now();
} g_conv;

bool convActive() { return g_conv.active; }

void convClearTmp() {
    if (!g_conv.editedTmp.empty()) {
        unlink(g_conv.editedTmp.c_str());
        g_conv.editedTmp.clear();
    }
}

void convSyncDest() {
    g_conv.eng.opt.nextToSource = g_conv.destMode == 0;
    g_conv.eng.opt.customDir = g_conv.destMode == 2 ? g_conv.customDir : "";
}

void convAddPaths(const std::vector<std::string>& raw) {
    const auto files = conv::expandInputs(raw);
    if (g_conv.eng.running()) { say("Wait for the conversion to finish"); return; }
    if (files.empty() || g_conv.eng.add(files) == 0) say("No supported images found");
    g.dirty = true;
}

void convAddCurrent() {
    if (!g.image || g.path.empty() || g_conv.eng.running()) return;
    if (g_conv.eng.add({g.path}) > 0) g.dirty = true;
}

void convPickFiles() {
    if (g_conv.pick.active() || g_conv.eng.running()) return;
    const std::string files = filesProgram();
    if (files.empty()) { say("The Files app is not installed"); return; }
    const std::string exts = "*.png;*.jpg;*.jpeg;*.webp;*.avif;*.bmp;*.gif;*.tif;*.tiff;*.heic;*.heif;*.jxl;*.svg";
    const std::string pics = homeDir() + "/Pictures";
    const std::string dir = !g.path.empty() ? conv::dirOf(g.path) : access(pics.c_str(), R_OK) == 0 ? pics : homeDir();
    if (!g_conv.pick.start({files, "--pick", "--multiple", "--title", "Choose images", "--filter", exts, "--", dir}, false))
        say("Could not open the file dialog");
}

void convPickDestDir() {
    if (g_conv.pickDir.active() || g_conv.eng.running()) return;
    const std::string files = filesProgram();
    if (files.empty()) { say("The Files app is not installed"); return; }
    const std::string pics = homeDir() + "/Pictures";
    const std::string dir = !g_conv.customDir.empty() ? g_conv.customDir : access(pics.c_str(), R_OK) == 0 ? pics : homeDir();
    if (!g_conv.pickDir.start({files, "--pick", "--dir", "--title", "Output folder", "--", dir}, false))
        say("Could not open the folder dialog");
}

void convPastePaths() {
    if (g_conv.paste.active()) return;
    if (!g_conv.paste.start({"wl-paste", "--no-newline"}, false, 3.0)) say("wl-paste not found");
}

void convStart() {
    auto& c = g_conv;
    if (c.eng.running() || c.eng.items.empty()) return;
    if (c.destMode == 2 && c.customDir.empty()) { convPickDestDir(); return; }
    convSyncDest();
    convClearTmp();
    for (auto& it : c.eng.items) it->srcOverride.clear();
    // Preserve unsaved annotations/crop/rotation when converting the currently open edited image.
    if (g.image && g.edits.dirty()) {
        for (auto& it : c.eng.items) {
            if (it->path != g.path) continue;
            const std::string tmpl = "/tmp/rei-imgconv-XXXXXX.png";
            std::vector<char> buf(tmpl.begin(), tmpl.end());
            buf.push_back('\0');
            const int fd = mkstemps(buf.data(), 4);
            if (fd >= 0) {
                close(fd);
                cairo_surface_t* flat = flatten(g.image, g.edits);
                const bool ok = cairo_surface_write_to_png(flat, buf.data()) == CAIRO_STATUS_SUCCESS;
                cairo_surface_destroy(flat);
                if (ok) { c.editedTmp = buf.data(); it->srcOverride = c.editedTmp; }
                else unlink(buf.data());
            }
            break;
        }
    }
    c.started = Clock::now();
    c.eng.start();
    g.dirty = true;
}

void convCancel() {
    if (!g_conv.eng.running()) return;
    g_conv.eng.cancel();
    convClearTmp();
    g.dirty = true;
}

void toggleConvert() {
    auto& c = g_conv;
    if (!c.probed) { c.eng.probeTools(); c.probed = true; }
    c.active = !c.active;
    c.dragQuality = false;
    if (c.active) {
        if (g.fullscreen) { g.fullscreen = false; xdg_toplevel_unset_fullscreen(g.toplevel); }
        if (g.image && !g.path.empty() && c.eng.items.empty()) c.eng.add({g.path});
    }
    g.dirty = true;
}

bool convHasCurrent() {
    if (!g.image || g.path.empty()) return true;
    return std::any_of(g_conv.eng.items.begin(), g_conv.eng.items.end(), [](const auto& it) { return it->path == g.path; });
}

cairo_surface_t* convMakeThumb(const std::string& path) {
    GError* err = nullptr;
    GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_scale(path.c_str(), 112, 112, TRUE, &err);
    if (err) g_error_free(err);
    if (!pb) return nullptr;
    const int w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb), n = gdk_pixbuf_get_n_channels(pb), rs = gdk_pixbuf_get_rowstride(pb);
    const guchar* px = gdk_pixbuf_get_pixels(pb);
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(s); g_object_unref(pb); return nullptr; }
    auto* dst = reinterpret_cast<uint32_t*>(cairo_image_surface_get_data(s));
    const int ds = cairo_image_surface_get_stride(s) / 4;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const guchar* p = px + y * rs + x * n;
            const unsigned a = n == 4 ? p[3] : 255;
            dst[y * ds + x] = (a << 24) | ((p[0] * a / 255) << 16) | ((p[1] * a / 255) << 8) | (p[2] * a / 255);
        }
    cairo_surface_mark_dirty(s);
    g_object_unref(pb);
    return s;
}

bool convLoadOneThumb() {
    for (auto& it : g_conv.eng.items) {
        if (it->thumbTried) continue;
        it->thumbTried = true;
        it->thumb = convMakeThumb(it->path);
        return true;
    }
    return false;
}

bool convThumbsPending() {
    return std::any_of(g_conv.eng.items.begin(), g_conv.eng.items.end(), [](const auto& i) { return !i->thumbTried; });
}

bool convBusy() {
    return g_conv.eng.running() || g_conv.pick.active() || g_conv.pickDir.active() || g_conv.paste.active() || (g_conv.active && convThumbsPending());
}

bool convTick() {
    auto& c = g_conv;
    bool changed = false;
    if (c.eng.tick()) {
        if (!c.eng.running()) convClearTmp();
        changed = true;
    }
    if (c.pick.finished()) {
        const auto files = conv::parsePaths(c.pick.output());
        if (!files.empty()) convAddPaths(files);
        changed = true;
    }
    if (c.pickDir.finished()) {
        const auto dirs = conv::parsePaths(c.pickDir.output());
        if (!dirs.empty() && conv::isDir(dirs[0])) { c.customDir = dirs[0]; c.destMode = 2; convSyncDest(); }
        changed = true;
    }
    if (c.paste.finished()) {
        const std::string& t = c.paste.output();
        if (c.paste.exitCode() == 0 && !t.empty() && t.size() <= 65536 && t.find('\0') == std::string::npos)
            convAddPaths(conv::parsePaths(t));
        else say("Clipboard has no image path");
        changed = true;
    }
    if (c.active && convLoadOneThumb()) changed = true;
    if (c.eng.running()) changed = true;  // animate progress spinner
    return changed;
}

void convSetQuality(double x) {
    if (g_conv.sliderRect.w <= 0) return;
    const double f = std::clamp((x - g_conv.sliderRect.x) / g_conv.sliderRect.w, 0.0, 1.0);
    g_conv.eng.opt.quality = 1 + static_cast<int>(std::lround(f * 99));
    g.dirty = true;
}

bool convClick(int id, int arg, double x) {
    auto& c = g_conv;
    switch (id) {
        case ConvChoose: case ConvAdd: convPickFiles(); return true;
        case ConvAddCurrent: convAddCurrent(); return true;
        case ConvClear: c.eng.clear(); c.scrollY = 0; g.dirty = true; return true;
        case ConvFormat: c.eng.opt.format = arg; g.dirty = true; return true;
        case ConvSize: c.eng.opt.size = arg; g.dirty = true; return true;
        case ConvOut:
            if (arg == 2 && c.customDir.empty()) { convPickDestDir(); return true; }
            c.destMode = arg;
            convSyncDest();
            g.dirty = true;
            return true;
        case ConvPickDir: convPickDestDir(); return true;
        case ConvStrip: c.eng.opt.strip = !c.eng.opt.strip; g.dirty = true; return true;
        case ConvQuality: c.dragQuality = true; convSetQuality(x); return true;
        case ConvRun: convStart(); return true;
        case ConvCancel: convCancel(); return true;
        case ConvOpenDir:
            if (!c.eng.lastDir().empty()) conv::spawnDetached({"xdg-open", c.eng.lastDir()});
            return true;
        case ConvRow:
            if (arg >= 0 && static_cast<size_t>(arg) < c.eng.items.size() && c.eng.items[static_cast<size_t>(arg)]->st == conv::St::Ok)
                conv::spawnDetached({"xdg-open", conv::dirOf(c.eng.items[static_cast<size_t>(arg)]->out)});
            return true;
        case ConvRemove:
            c.eng.remove(static_cast<size_t>(arg));
            g.dirty = true;
            return true;
        default: return false;
    }
}

bool convKey(xkb_keysym_t sym, bool ctrl) {
    if (ctrl && (sym == XKB_KEY_v || sym == XKB_KEY_V)) { convPastePaths(); return true; }
    if (ctrl && (sym == XKB_KEY_o || sym == XKB_KEY_O)) { convPickFiles(); return true; }
    if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) { convStart(); return true; }
    if (sym == XKB_KEY_Escape) {
        if (g_conv.eng.running()) convCancel();
        else toggleConvert();
        return true;
    }
    return false;
}

bool convWheel(double dy) {
    if (!g_conv.listRect.contains(g.px, g.py)) return false;
    const double maxScroll = std::max(0.0, g_conv.contentH - g_conv.listRect.h);
    if (maxScroll <= 0) return false;
    g_conv.scrollY = std::clamp(g_conv.scrollY + (dy > 0 ? 48.0 : -48.0), 0.0, maxScroll);
    g.dirty = true;
    return true;
}

// ---- drawing ---------------------------------------------------------------------------------------------------------------------------
void convChip(cairo_t* cr, const Rect& r, const std::string& label, bool on, int id, int arg, bool enabled = true) {
    const bool h = enabled && hot(r, id, arg);
    const Color base = color(on ? "secondary_container" : "surface_container_highest");
    const Color fg = color(on ? "on_secondary_container" : "on_surface_variant");
    rrect(cr, r.x, r.y, r.w, r.h, uimetric::kControl);
    src(cr, h ? mix(fg, base, 0.12) : base, enabled ? 1.0 : 0.45);
    cairo_fill(cr);
    text(cr, label, r.x, r.y + (r.h - textHeight(label, 13.5, on)) / 2, 13.5, on, fg, enabled ? 1.0 : 0.5, r.w, 1);
}

void convPill(cairo_t* cr, const Rect& r, const std::string& label, const char* ic, bool filled, int id, int arg = 0, bool enabled = true) {
    const bool h = enabled && hot(r, id, arg);
    const Color base = color(filled ? "primary" : "secondary_container");
    const Color fg = color(filled ? "on_primary" : "on_secondary_container");
    rrect(cr, r.x, r.y, r.w, r.h, uimetric::kControl);
    src(cr, h ? mix(fg, base, 0.12) : base, enabled ? 1.0 : 0.4);
    cairo_fill(cr);
    const double px = r.h > 60 ? 19 : 14.5;
    const int is = r.h > 60 ? 24 : 18;
    const double tw = label.empty() ? 0 : textWidth(label, px, true);
    const double lead = ic ? is + (label.empty() ? 0 : 8) : 0;
    const double x0 = r.x + (r.w - (lead + tw)) / 2;
    if (ic) icon(cr, ic, x0, r.y + (r.h - is) / 2, is, fg, enabled ? 1.0 : 0.5);
    if (!label.empty()) text(cr, label, x0 + lead, r.y + (r.h - textHeight(label, px, true)) / 2, px, true, fg, enabled ? 1.0 : 0.5);
}

std::string convSizeLine(const conv::Item& it) {
    if (it.st == conv::St::Ok && it.after == conv::kMerged) return conv::humanSize(it.before) + "  →  PDF";
    if (it.st != conv::St::Ok) return conv::humanSize(it.before);
    const int pct = it.before > 0 ? static_cast<int>(std::lround(100.0 * (it.after - it.before) / it.before)) : 0;
    return conv::humanSize(it.before) + "  →  " + conv::humanSize(it.after) + "   " + (pct > 0 ? "+" : "") + std::to_string(pct) + "%";
}

void drawConvQueue(cairo_t* cr, Rect r) {
    auto& c = g_conv;
    if (c.eng.items.empty()) {
        const bool h = hot(r, ConvChoose);
        const Color fg = color("on_primary_container");
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
        src(cr, h ? mix(fg, color("primary_container"), 0.08) : color("primary_container"));
        cairo_fill(cr);
        cairo_save(cr);
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
        cairo_clip(cr);
        shapePath(cr, "Cookie12Sided", r.x + r.w - 200, r.y + r.h - 190, 320);
        src(cr, fg, 0.08);
        cairo_fill(cr);
        shapePath(cr, "Cookie9Sided", r.x + r.w / 2 - 70, r.y + r.h / 2 - 190, 140);
        src(cr, fg, 0.14);
        cairo_fill(cr);
        cairo_restore(cr);
        icon(cr, "gallery-add", r.x + r.w / 2 - 34, r.y + r.h / 2 - 154, 68, fg);
        text(cr, "Add images to convert", r.x, r.y + r.h / 2 - 30, 26, true, fg, 1, r.w, 1);
        text(cr, "Pick one or many files, or paste paths with Ctrl+V", r.x, r.y + r.h / 2 + 12, 14.5, false, fg, 0.78, r.w, 1);
        convPill(cr, {r.x + r.w / 2 - 110, r.y + r.h / 2 + 58, 220, 52}, "Choose images", "upload", true, ConvChoose);
        return;
    }
    rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
    src(cr, color("surface_container"));
    cairo_fill(cr);
    const std::string count = std::to_string(c.eng.items.size());
    text(cr, count, r.x + 22, r.y + 16, 24, true, color("on_surface"));
    const double cw = textWidth(count, 24, true);
    text(cr, c.eng.items.size() == 1 ? "image" : "images", r.x + 22 + cw + 8, r.y + 23, 14.5, false, color("on_surface_variant"));

    double rx = r.x + r.w - 16;
    convPill(cr, {rx - 86, r.y + 14, 86, 38}, "Add", "add-circle", false, ConvAdd, 0, !c.eng.running());
    rx -= 94;
    convPill(cr, {rx - 90, r.y + 14, 90, 38}, "Clear", "trash-bin-minimalistic", false, ConvClear, 0, !c.eng.running());
    if (!convHasCurrent()) {
        rx -= 98;
        convPill(cr, {rx - 92, r.y + 14, 92, 38}, "Current", "gallery", false, ConvAddCurrent, 0, !c.eng.running());
    }

    const Rect area = {r.x, r.y + 62, r.w, r.h - 62};
    c.listRect = area;
    constexpr double rowH = 66;
    c.contentH = c.eng.items.size() * rowH + 8;
    c.scrollY = std::clamp(c.scrollY, 0.0, std::max(0.0, c.contentH - area.h));
    cairo_save(cr);
    cairo_rectangle(cr, area.x, area.y, area.w, area.h);
    cairo_clip(cr);
    for (size_t i = 0; i < c.eng.items.size(); i++) {
        const auto& it = *c.eng.items[i];
        const double ry = area.y + 4 + i * rowH - c.scrollY;
        if (ry + rowH < area.y || ry > area.y + area.h) continue;
        const Rect row = {area.x + 12, ry, area.w - 24, rowH - 6};
        const bool inView = row.y + row.h / 2 >= area.y && row.y + row.h / 2 <= area.y + area.h;
        const bool h = inView && hot(row, ConvRow, static_cast<int>(i));
        rrect(cr, row.x, row.y, row.w, row.h, uimetric::kControl);
        src(cr, color("surface_container_high"), h ? 1.0 : 0.72);
        cairo_fill(cr);

        const double tx0 = row.x + 8, ty0 = row.y + 6, ts = 48;
        cairo_save(cr);
        rrect(cr, tx0, ty0, ts, ts, uimetric::kControl);
        cairo_clip_preserve(cr);
        src(cr, color("surface_container_highest"));
        cairo_fill(cr);
        if (it.thumb) {
            const double iw = cairo_image_surface_get_width(it.thumb), ih = cairo_image_surface_get_height(it.thumb);
            const double k = std::max(ts / iw, ts / ih);
            cairo_translate(cr, tx0 + (ts - iw * k) / 2, ty0 + (ts - ih * k) / 2);
            cairo_scale(cr, k, k);
            cairo_set_source_surface(cr, it.thumb, 0, 0);
            cairo_paint(cr);
        } else icon(cr, "gallery", tx0 + 12, ty0 + 12, 24, color("on_surface_variant"));
        cairo_restore(cr);

        const double lx = row.x + 66, lw = row.w - 66 - 48;
        const std::string tag = (it.path == g.path && g.edits.dirty()) ? "  (edited)" : "";
        text(cr, it.name + tag, lx, row.y + 9, 14.5, true, color("on_surface"), 1, lw);
        const bool bad = it.st == conv::St::Fail;
        std::string sub = bad ? it.msg : convSizeLine(it);
        if (it.st == conv::St::Running) sub = "Converting…";
        if (it.st == conv::St::Cancelled) sub = "Cancelled";
        text(cr, sub, lx, row.y + 32, 12.5, false, color(bad ? "error" : "on_surface_variant"), 1, lw);

        const Rect sb = {row.x + row.w - 42, row.y + (row.h - 32) / 2, 32, 32};
        if (it.st == conv::St::Running) {
            const double t = std::chrono::duration<double>(Clock::now() - c.started).count();
            cairo_new_sub_path(cr);
            cairo_arc(cr, sb.x + 16, sb.y + 16, 11, t * 6, t * 6 + 4.2);
            cairo_set_line_width(cr, 3.2);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
            src(cr, color("primary"));
            cairo_stroke(cr);
        } else if (it.st == conv::St::Ok) {
            icon(cr, h ? "folder-open" : "check-circle", sb.x + 4, sb.y + 4, 24, color("primary"));
        } else if (it.st == conv::St::Fail) {
            icon(cr, "danger-triangle", sb.x + 4, sb.y + 4, 24, color("error"));
        } else if (!c.eng.running()) {
            const bool rh = inView && hot(sb, ConvRemove, static_cast<int>(i));
            icon(cr, "close-circle", sb.x + 4, sb.y + 4, 24, color(rh ? "error" : "on_surface_variant"));
        }
    }
    if (c.contentH > area.h) {
        const double th = std::max(28.0, area.h * area.h / c.contentH);
        const double ty = area.y + (area.h - th) * c.scrollY / (c.contentH - area.h);
        rrect(cr, area.x + area.w - 6, ty, 3, th, 1.5);
        src(cr, color("on_surface_variant"), 0.4);
        cairo_fill(cr);
    }
    cairo_restore(cr);
}

void drawConvOptions(cairo_t* cr, Rect r) {
    auto& c = g_conv;
    rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
    src(cr, color("surface_container"));
    cairo_fill(cr);
    const double pad = 20, x = r.x + pad, w = r.w - 2 * pad;
    const double extra = std::max(0.0, (r.h - 460) / 4);
    double y = r.y + 18;
    text(cr, "Format", x, y, 13.5, true, color("on_surface_variant"));
    y += 24;
    const double cw = (w - 16) / 3;
    for (int i = 0; i < conv::kFormatCount; i++)
        convChip(cr, {x + (i % 3) * (cw + 8), y + (i / 3) * 40, cw, 34}, conv::kFormats[i].label, c.eng.opt.format == i, ConvFormat, i);
    y += 3 * 40 + 8 + extra;

    const bool lossy = conv::kFormats[c.eng.opt.format].lossy;
    text(cr, "Quality", x, y, 13.5, true, color("on_surface_variant"));
    const std::string qv = lossy ? std::to_string(c.eng.opt.quality) : "Lossless";
    text(cr, qv, x + w - textWidth(qv, 13.5, true), y, 13.5, true, color(lossy ? "primary" : "on_surface_variant"));
    c.sliderRect = {x, y + 32, w, 8};
    const double frac = (c.eng.opt.quality - 1) / 99.0, a = lossy ? 1.0 : 0.35;
    if (lossy) hot({c.sliderRect.x - 8, c.sliderRect.y - 12, c.sliderRect.w + 16, 32}, ConvQuality);
    rrect(cr, c.sliderRect.x, c.sliderRect.y, c.sliderRect.w, c.sliderRect.h, 4);
    src(cr, color("surface_container_highest"));
    cairo_fill(cr);
    rrect(cr, c.sliderRect.x, c.sliderRect.y, std::max(8.0, c.sliderRect.w * frac), c.sliderRect.h, 4);
    src(cr, color("primary"), a);
    cairo_fill(cr);
    cairo_new_sub_path(cr);
    cairo_arc(cr, c.sliderRect.x + c.sliderRect.w * frac, c.sliderRect.y + 4, (g.hoverId == ConvQuality || c.dragQuality) ? 10 : 8, 0, 2 * M_PI);
    src(cr, color("primary"), a);
    cairo_fill(cr);
    y += 54 + extra;

    text(cr, "Max resolution", x, y, 13.5, true, color("on_surface_variant"));
    y += 24;
    const double sw = (w - 24) / 4;
    for (int i = 0; i < 4; i++)
        convChip(cr, {x + i * (sw + 8), y, sw, 34}, i == 0 ? "Original" : std::to_string(conv::kSizeSteps[i]) + "px", c.eng.opt.size == i, ConvSize, i);
    y += 34 + 14 + extra;

    text(cr, "Destination", x, y, 13.5, true, color("on_surface_variant"));
    y += 24;
    const double ow = (w - 16) / 3;
    convChip(cr, {x, y, ow, 34}, "Next to source", c.destMode == 0, ConvOut, 0);
    convChip(cr, {x + ow + 8, y, ow, 34}, "Converted", c.destMode == 1, ConvOut, 1);
    convChip(cr, {x + 2 * (ow + 8), y, ow, 34}, "Custom…", c.destMode == 2, ConvOut, 2);
    y += 40;
    if (c.destMode == 2 && !c.customDir.empty()) {
        const Rect dr = {x, y - 2, w, 22};
        const bool dh = hot(dr, ConvPickDir);
        text(cr, c.customDir, dr.x, dr.y + 2, 12.5, false, color(dh ? "primary" : "on_surface_variant"), 1, dr.w);
    }
    y += 24 + extra;

    const Rect tr = {x, y, w, 34};
    const bool th = hot(tr, ConvStrip);
    text(cr, "Strip metadata", tr.x, tr.y + 7, 14.5, true, color("on_surface"), th ? 1.0 : 0.9);
    const Rect swr = {tr.x + tr.w - 54, tr.y + 3, 54, 28};
    rrect(cr, swr.x, swr.y, swr.w, swr.h, 14);
    src(cr, color(c.eng.opt.strip ? "primary" : "surface_container_highest"));
    cairo_fill(cr);
    cairo_new_sub_path(cr);
    cairo_arc(cr, c.eng.opt.strip ? swr.x + swr.w - 14 : swr.x + 14, swr.y + 14, c.eng.opt.strip ? 10 : 8, 0, 2 * M_PI);
    src(cr, color(c.eng.opt.strip ? "on_primary" : "outline"));
    cairo_fill(cr);
}

void drawConvAction(cairo_t* cr, Rect r) {
    auto& c = g_conv;
    if (c.eng.running()) {
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
        src(cr, color("surface_container"));
        cairo_fill(cr);
        const int done = c.eng.doneCount(), total = static_cast<int>(c.eng.items.size());
        text(cr, std::to_string(done) + " / " + std::to_string(total), r.x + 22, r.y + 14, 19, true, color("on_surface"));
        const Rect bar = {r.x + 22, r.y + r.h - 26, r.w - 44 - 124, 10};
        rrect(cr, bar.x, bar.y, bar.w, bar.h, 5);
        src(cr, color("surface_container_highest"));
        cairo_fill(cr);
        const double f = total ? static_cast<double>(done) / total : 0;
        rrect(cr, bar.x, bar.y, std::max(10.0, bar.w * f), bar.h, 5);
        src(cr, color("primary"));
        cairo_fill(cr);
        convPill(cr, {r.x + r.w - 20 - 112, r.y + (r.h - 46) / 2, 112, 46}, "Cancel", "stop-circle", false, ConvCancel);
        return;
    }
    if (c.eng.finished()) {
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
        src(cr, color("surface_container"));
        cairo_fill(cr);
        long long before = 0;
        const long long after = c.eng.savedBytes(before);
        const int ok = c.eng.okCount(), bad = c.eng.failCount();
        icon(cr, "check-circle", r.x + 20, r.y + 16, 22, color("primary"));
        text(cr, std::to_string(ok), r.x + 48, r.y + 16, 18, true, color("on_surface"));
        if (bad > 0) {
            icon(cr, "danger-triangle", r.x + 92, r.y + 16, 22, color("error"));
            text(cr, std::to_string(bad), r.x + 120, r.y + 16, 18, true, color("on_surface"));
        }
        if (ok > 0 && before > 0) {
            const int pct = static_cast<int>(std::lround(100.0 * (after - before) / before));
            text(cr, conv::humanSize(before) + " → " + conv::humanSize(after) + "  " + (pct > 0 ? "+" : "") + std::to_string(pct) + "%",
                 r.x + 20, r.y + 48, 13.5, false, color("on_surface_variant"), 1, r.w - 240);
        }
        const double by = r.y + (r.h - 52) / 2;
        convPill(cr, {r.x + r.w - 132 - 16, by, 132, 52}, "Again", "restart", true, ConvRun);
        convPill(cr, {r.x + r.w - 132 - 16 - 8 - 52, by, 52, 52}, "", "folder-open", false, ConvOpenDir, 0, !c.eng.lastDir().empty());
        return;
    }
    const bool can = !c.eng.items.empty() && !c.eng.toolsMissing();
    const std::string cap = c.eng.toolsMissing() ? "magick / ffmpeg not found"
                          : c.eng.items.size() > 1 ? "Convert " + std::to_string(c.eng.items.size()) + " images"
                          : "Convert";
    convPill(cr, r, cap, "transfer-horizontal", true, ConvRun, 0, can);
}

void drawConvertView(cairo_t* cr, const Rect& area) {
    const double gap = 12, lw = std::floor((area.w - gap) * 0.52), ah = 82, rw = area.w - lw - gap;
    drawConvQueue(cr, {area.x, area.y, lw, area.h});
    drawConvOptions(cr, {area.x + lw + gap, area.y, rw, area.h - ah - gap});
    drawConvAction(cr, {area.x + lw + gap, area.y + area.h - ah, rw, ah});
}
