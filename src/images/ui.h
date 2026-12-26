// What Images draws. Included once by images.cpp, inside its anonymous namespace.
#pragma once

bool convActive();
void drawConvertView(cairo_t* cr, const Rect& area);

bool hot(const Rect& r, int id, int arg = 0) {
    g.hits.push_back({r, id, arg});
    return g.hoverId == id && g.hoverArg == arg;
}

void discButton(cairo_t* cr, const Rect& r, int id, const char* ic, bool active = false, bool danger = false, int arg = 0, bool enabled = true) {
    const bool hov = enabled && hot(r, id, arg);
    Color bg = active ? color("secondary_container") : color("surface_container_high");
    const Color fg = danger && hov ? color("on_error_container") : active ? color("on_secondary_container") : color("on_surface");
    if (danger && hov) bg = color("error_container");
    src(cr, hov ? mix(fg, bg, 0.12) : bg, enabled ? 1.0 : 0.5);
    cairo_arc(cr, r.x + r.w / 2, r.y + r.h / 2, r.w / 2, 0, 2 * M_PI);
    cairo_fill(cr);
    icon(cr, ic, r.x + (r.w - 22) / 2, r.y + (r.h - 22) / 2, 22, fg, enabled ? 1.0 : 0.38);
}

// ---- the view --------------------------------------------------------------------------------------------------------------------------
im::Pt imageSize() { return g.image ? im::Pt{double(cairo_image_surface_get_width(g.image)), double(cairo_image_surface_get_height(g.image))} : im::Pt{1, 1}; }
im::Pt shownSize() { const im::Pt s = imageSize(); return im::croppedSize(s.x, s.y, g.edits.crop, g.edits.rot); }
double fitZoom() {
    const im::Pt d = shownSize();
    return std::max(0.01, std::min(1.0, std::min(g.canvas.w / d.x, g.canvas.h / d.y)));
}
// Point of the cropped, turned picture -> point of the window.
im::Aff viewTransform() {
    const im::Pt d = shownSize();
    return {g.zoom, 0, 0, g.zoom, g.canvas.x + g.canvas.w / 2 - g.zoom * d.x / 2 + g.panX, g.canvas.y + g.canvas.h / 2 - g.zoom * d.y / 2 + g.panY};
}
// Picture point -> point of the window.
im::Aff viewMatrix() {
    const im::Pt s = imageSize();
    return im::pictureMatrix(s.x, s.y, g.edits.crop, g.edits.rot, g.edits.flip).then(viewTransform());
}
im::Pt toImage(double x, double y) {
    im::Aff inv;
    if (!viewMatrix().invert(inv)) return {0, 0};
    return inv.apply({x, y});
}
im::Pt toDisplay(double x, double y) {
    im::Aff inv;
    if (!viewTransform().invert(inv)) return {0, 0};
    return inv.apply({x, y});
}
// The eight places of the crop box one can grab, clockwise from the top left (in window coordinates).
constexpr int kCropZones = 8, kCropHandleSize = 10;
Rect cropHandleRect(int i) {
    static const double hx[kCropZones] = {0, 0.5, 1, 1, 1, 0.5, 0, 0};
    static const double hy[kCropZones] = {0, 0, 0, 0.5, 1, 1, 1, 0.5};
    const im::Pt p = viewTransform().apply({g.cropSel.x + g.cropSel.w * hx[i], g.cropSel.y + g.cropSel.h * hy[i]});
    const double s = kCropHandleSize + 12;  // the grabbable area is bigger than the mark
    return {p.x - s / 2, p.y - s / 2, s, s};
}
// Keeps some of the picture inside the window when it is dragged far away.
void clampPan() {
    const im::Pt d = shownSize();
    const double keep = 80;
    const double mx = g.canvas.w / 2 + g.zoom * d.x / 2 - keep, my = g.canvas.h / 2 + g.zoom * d.y / 2 - keep;
    g.panX = std::clamp(g.panX, -std::max(0.0, mx), std::max(0.0, mx));
    g.panY = std::clamp(g.panY, -std::max(0.0, my), std::max(0.0, my));
}
// Zoom to `z`, keeping the point of the picture under (cx, cy) where it is.
void zoomAt(double z, double cx, double cy) {
    if (!g.image) return;
    z = std::clamp(z, std::max(0.02, fitZoom() * 0.5), 40.0);
    const im::Pt p = toImage(cx, cy);
    g.fit = false;
    g.zoom = z;
    g.panX = g.panY = 0;
    const im::Pt q = viewMatrix().apply(p);
    g.panX = cx - q.x;
    g.panY = cy - q.y;
    clampPan();
    g.dirty = true;
}
void zoomFit() { g.fit = true; g.panX = g.panY = 0; g.dirty = true; }

std::string zoomLabel() { return std::to_string(static_cast<int>(std::lround(g.zoom * 100))) + "%"; }

// ---- the canvas ------------------------------------------------------------------------------------------------------------------------
size_t stableMarks() { return g.typing ? (g.edits.marks.empty() ? 0 : g.edits.marks.size() - 1) : g.edits.marks.size(); }
void invalidateScene() {
    if (g.scene) { cairo_surface_destroy(g.scene); g.scene = nullptr; }
    g.sceneMarks = 0;
}
void ensureScene() {
    if (!g.image) { invalidateScene(); return; }
    const size_t want = stableMarks();
    if (want == 0) { invalidateScene(); return; }  // no committed marks: draw g.image directly
    if (g.scene && g.sceneMarks > want) invalidateScene();  // undo/redo/clear
    if (!g.scene) {
        g.scene = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, cairo_image_surface_get_width(g.image), cairo_image_surface_get_height(g.image));
        if (cairo_surface_status(g.scene) != CAIRO_STATUS_SUCCESS) { invalidateScene(); return; }
        cairo_t* cr = cairo_create(g.scene);
        cairo_set_source_surface(cr, g.image, 0, 0);
        cairo_paint(cr);
        for (size_t i = 0; i < want; i++) {
            im::Mark& m = g.edits.marks[i];
            if (!(m.tool == im::Tool::Text && m.text.empty())) drawMark(cr, m, g.image);
        }
        cairo_destroy(cr);
        cairo_surface_flush(g.scene);
        g.sceneMarks = want;
        return;
    }
    if (g.sceneMarks == want) return;
    cairo_t* cr = cairo_create(g.scene);
    for (size_t i = g.sceneMarks; i < want; i++) {
        im::Mark& m = g.edits.marks[i];
        if (!(m.tool == im::Tool::Text && m.text.empty())) drawMark(cr, m, g.image);
    }
    cairo_destroy(cr);
    cairo_surface_flush(g.scene);
    g.sceneMarks = want;
}

void caretOf(const im::Mark& m, double& x, double& y, double& h) {
    double w, th;
    textExtent(m, w, th, x, y, h);
    x += m.pts[0].x;
    y += m.pts[0].y;
}

void drawCanvas(cairo_t* cr, const Rect& r) {
    g.canvas = r;
    if (!g.fullscreen) {
        src(cr, color("surface_container_low"));
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
        cairo_fill(cr);
    }
    hot(r, Canvas);
    if (!g.image) {
        // Nothing to show yet: a big Material shape with the icon of the program, and what to do.
        const double size = 128, cx = r.x + r.w / 2, top = r.y + r.h / 2 - size / 2 - 24;
        shapePath(cr, "Cookie12Sided", cx - size / 2, top, size);
        src(cr, color("primary_container"));
        cairo_fill(cr);
        icon(cr, "gallery", cx - 32, top + size / 2 - 32, 64, color("on_primary_container"));
        const char* msg = g.loading ? ("Loading…") : ("Open a picture to see it here");
        text(cr, msg, r.x, top + size + 22, 18, false, color("on_surface_variant"), 1, r.w, 1);
        return;
    }
    if (g.fit) { g.zoom = fitZoom(); g.panX = g.panY = 0; }
    else clampPan();
    cairo_save(cr);
    if (!g.fullscreen) { rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow); cairo_clip(cr); }
    else { cairo_rectangle(cr, r.x, r.y, r.w, r.h); cairo_clip(cr); }
    const im::Aff v = viewMatrix();
    const cairo_matrix_t mtx = {v.a, v.b, v.c, v.d, v.e, v.f};
    const im::Pt s = imageSize();
    const im::Box kept = g.edits.bounds(s.x, s.y);
    cairo_save(cr);
    cairo_set_matrix(cr, &mtx);
    cairo_rectangle(cr, kept.x, kept.y, kept.w, kept.h);
    cairo_clip(cr);
    src(cr, color("surface_container_highest"));  // (what shows through a transparent picture)
    cairo_rectangle(cr, kept.x, kept.y, kept.w, kept.h);
    cairo_fill(cr);
    ensureScene();
    cairo_surface_t* base = g.scene ? g.scene : g.image;
    cairo_set_source_surface(cr, base, 0, 0);
    const std::string sourceExt = lowerExt(g.path);
    const bool vectorSource = sourceExt == "svg" || sourceExt == "svgz";
    cairo_pattern_set_filter(cairo_get_source(cr), !vectorSource && g.zoom >= 2 ? CAIRO_FILTER_NEAREST : CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    if (g.typing && !g.edits.marks.empty()) {
        im::Mark& tm = g.edits.marks.back();
        drawMark(cr, tm, g.image);
        if (g.caretOn) {
            double cx, cy, ch;
            caretOf(tm, cx, cy, ch);
            cairo_set_source_rgb(cr, tm.rgb[0], tm.rgb[1], tm.rgb[2]);
            cairo_rectangle(cr, cx, cy, std::max(1.5 / g.zoom, 1.0), ch);
            cairo_fill(cr);
        }
    }
    if (g.drawing) drawMark(cr, g.current, g.image);
    cairo_restore(cr);
    if (g.cropping) {  // the dimmed part outside the chosen rectangle, and its border
        const im::Pt d = shownSize();
        const im::Aff vt = viewTransform();
        const cairo_matrix_t cm = {vt.a, vt.b, vt.c, vt.d, vt.e, vt.f};
        cairo_save(cr);
        cairo_set_matrix(cr, &cm);
        if (g.cropHasSel || g.cropDragging) {
            const im::Box sel = g.cropSel;
            cairo_save(cr);
            cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
            cairo_rectangle(cr, 0, 0, d.x, d.y);
            cairo_rectangle(cr, sel.x, sel.y, sel.w, sel.h);
            cairo_set_source_rgba(cr, 0, 0, 0, 0.52);
            cairo_fill(cr);
            cairo_restore(cr);
            cairo_set_line_width(cr, 4.0 / g.zoom);
            cairo_rectangle(cr, sel.x, sel.y, sel.w, sel.h);
            cairo_set_source_rgba(cr, 0, 0, 0, 0.55);
            cairo_stroke(cr);
            cairo_set_line_width(cr, 2.0 / g.zoom);
            cairo_rectangle(cr, sel.x, sel.y, sel.w, sel.h);
            cairo_set_source_rgb(cr, 1, 1, 1);
            cairo_stroke(cr);
        }
        cairo_restore(cr);
        if (g.cropHasSel || g.cropDragging) {  // the handles of the box, in window space so they keep their size
            const double hs = kCropHandleSize;
            for (int i = 0; i < kCropZones; i++) {
                const Rect hr = cropHandleRect(i);
                hot(hr, CropHandle, i);
                const double x = hr.x + (hr.w - hs) / 2, y = hr.y + (hr.h - hs) / 2;
                src(cr, color("primary"));
                rrect(cr, x, y, hs, hs, 3);
                cairo_fill(cr);
                src(cr, color("on_primary"), 0.9);
                rrect(cr, x + 3, y + 3, hs - 6, hs - 6, 1.5);
                cairo_fill(cr);
            }
        }
    }
    cairo_restore(cr);

    // The arrows to the pictures beside this one, while the pointer is over the picture.
    const bool near = g.inside && (g.hoverId == Canvas || g.hoverId == NavLeft || g.hoverId == NavRight);
    if (g.siblings.size() > 1 && !g.editing && near) {
        for (int side = 0; side < 2; side++) {
            const Rect b{side == 0 ? r.x + 16 : r.x + r.w - 16 - 48, r.y + r.h / 2 - 24, 48, 48};
            const bool hov = hot(b, side == 0 ? NavLeft : NavRight);
            src(cr, color("surface_container_high"), hov ? 0.96 : 0.82);
            cairo_arc(cr, b.x + 24, b.y + 24, 24, 0, 2 * M_PI);
            cairo_fill(cr);
            icon(cr, side == 0 ? "arrow-left" : "arrow-right", b.x + 12, b.y + 12, 24, color("on_surface"));
        }
    }
    // The zoom, top left: a click goes between "fit" and 100%.
    {
        const std::string label = zoomLabel();
        const double w = textWidth(label, 14, true) + 28, h = 32;
        const Rect z{r.x + 16, r.y + 16, w, h};
        const bool hov = hot(z, ZoomChip);
        src(cr, color("surface_container_high"), hov ? 0.98 : 0.86);
        rrect(cr, z.x, z.y, z.w, z.h, uimetric::kControl);
        cairo_fill(cr);
        text(cr, label, z.x, z.y + 6, 14, true, color("on_surface"), 1, z.w, 1);
        if (g.anim) {  // a picture that moves: play and pause
            const Rect b{z.x + z.w + 8, z.y, 32, 32};
            const bool ahov = hot(b, AnimBtn);
            src(cr, color("surface_container_high"), ahov ? 0.98 : 0.86);
            cairo_arc(cr, b.x + 16, b.y + 16, 16, 0, 2 * M_PI);
            cairo_fill(cr);
            icon(cr, g.animPlaying ? "pause" : "play", b.x + 6, b.y + 6, 20, color("on_surface"));
        }
    }
    if (g.cropping) {  // cancel and apply, top right
        const double bs = 36, gap = 6, pad = 6, w = 2 * bs + gap + 2 * pad, h = bs + 2 * pad;
        const Rect bar{r.x + r.w - 16 - w, r.y + 16, w, h};
        src(cr, color("surface_container_high"), 0.97);
        rrect(cr, bar.x, bar.y, bar.w, bar.h, uimetric::kControl);
        cairo_fill(cr);
        hot(bar, Scrim, 2);
        discButton(cr, {bar.x + pad, bar.y + pad, bs, bs}, BtnCropCancel, "close-circle");
        discButton(cr, {bar.x + pad + bs + gap, bar.y + pad, bs, bs}, BtnCropApply, "check-circle", false, false, 0, g.cropHasSel);
    }
}

// ---- the tools -------------------------------------------------------------------------------------------------------------------------
void drawToolGlyph(cairo_t* cr, im::Tool t, double cx, double cy, const Color& fg) {
    cairo_save(cr);
    src(cr, fg);
    cairo_set_line_width(cr, 2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    switch (t) {
        case im::Tool::Pen: icon(cr, "pen", cx - 11, cy - 11, 22, fg); break;
        case im::Tool::Text: icon(cr, "text", cx - 11, cy - 11, 22, fg); break;
        case im::Tool::Marker:
            src(cr, fg, 0.45);
            cairo_set_line_width(cr, 9);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_SQUARE);
            cairo_move_to(cr, cx - 8, cy + 4);
            cairo_line_to(cr, cx + 8, cy - 4);
            cairo_stroke(cr);
            src(cr, fg);
            cairo_set_line_width(cr, 2);
            cairo_move_to(cr, cx - 9, cy + 10);
            cairo_line_to(cr, cx + 9, cy + 10);
            cairo_stroke(cr);
            break;
        case im::Tool::Arrow:
            cairo_move_to(cr, cx - 8, cy + 8);
            cairo_line_to(cr, cx + 8, cy - 8);
            cairo_move_to(cr, cx + 1, cy - 8);
            cairo_line_to(cr, cx + 8, cy - 8);
            cairo_line_to(cr, cx + 8, cy - 1);
            cairo_stroke(cr);
            break;
        case im::Tool::Rect:
            rrect(cr, cx - 8, cy - 6, 16, 12, 2.5);
            cairo_stroke(cr);
            break;
        case im::Tool::Ellipse:
            cairo_save(cr);
            cairo_translate(cr, cx, cy);
            cairo_scale(cr, 9, 6.5);
            cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);
            cairo_restore(cr);
            cairo_stroke(cr);
            break;
        case im::Tool::Pixelate:
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++) {
                    src(cr, fg, (i + j) % 2 ? 0.35 : 1.0);
                    cairo_rectangle(cr, cx - 9 + i * 6.2, cy - 9 + j * 6.2, 5.6, 5.6);
                    cairo_fill(cr);
                }
            break;
    }
    cairo_restore(cr);
}

constexpr double kToolBtn = 40, kToolGap = 4, kSep = 16, kSwatch = 28;
constexpr im::Tool kTools[] = {im::Tool::Pen, im::Tool::Marker, im::Tool::Arrow, im::Tool::Rect, im::Tool::Ellipse, im::Tool::Text, im::Tool::Pixelate};
constexpr double kToolsRowW = 11 * kToolBtn + 10 * kToolGap + kSep;
constexpr double kOptionsRowW = kColors * kSwatch + (kColors - 1) * 6 + kSep + 3 * kToolBtn + 2 * kToolGap;

void sepLine(cairo_t* cr, double x, double cy) {
    src(cr, color("outline_variant"), 0.7);
    cairo_rectangle(cr, x + kSep / 2 - 0.5, cy - 12, 1, 24);
    cairo_fill(cr);
}
void roundBtn(cairo_t* cr, const Rect& b, int id, int arg, bool active, bool enabled, const std::function<void(const Color&)>& glyph) {
    const bool hov = enabled && hot(b, id, arg);
    const Color fg = active ? color("on_secondary_container") : color("on_surface");
    if (active || hov) { src(cr, active ? color("secondary_container") : color("on_surface"), active ? 1.0 : 0.09); cairo_arc(cr, b.x + b.w / 2, b.y + b.h / 2, b.w / 2, 0, 2 * M_PI); cairo_fill(cr); }
    glyph(enabled ? fg : mix(fg, color("surface_container_high"), 0.4));
}

void drawToolsRow(cairo_t* cr, double x, double y) {
    const double cy = y + kToolBtn / 2;
    auto step = [&](int id, const char* ic, bool enabled, bool active = false) {
        const Rect b{x, y, kToolBtn, kToolBtn};
        roundBtn(cr, b, id, 0, active, enabled, [&](const Color& fg) { icon(cr, ic, b.x + 9, b.y + 9, 22, fg); });
        x += kToolBtn + kToolGap;
    };
    step(BtnUndo, "undo-left", !g.edits.marks.empty());
    step(BtnRedo, "undo-right", !g.edits.undone.empty());
    step(BtnFlip, "flip-horizontal", true);
    step(BtnCrop, "crop", true, g.cropping);
    x += kSep - kToolGap;
    sepLine(cr, x - kSep + kToolGap, cy);
    for (const im::Tool t : kTools) {
        const Rect b{x, y, kToolBtn, kToolBtn};
        roundBtn(cr, b, ToolBtn, static_cast<int>(t), g.tool == t, true, [&](const Color& fg) { drawToolGlyph(cr, t, b.x + kToolBtn / 2, cy, fg); });
        x += kToolBtn + kToolGap;
    }
}

Color paletteColor(int i) { return i == 0 ? color("primary") : Color{kPalette[i][0], kPalette[i][1], kPalette[i][2]}; }

void drawOptionsRow(cairo_t* cr, double x, double y) {
    const double cy = y + kToolBtn / 2;
    for (int i = 0; i < kColors; i++) {
        const Rect b{x, cy - kSwatch / 2, kSwatch, kSwatch};
        const bool hov = hot({b.x - 2, b.y - 2, b.w + 4, b.h + 4}, ColorBtn, i);
        const Color c = paletteColor(i);
        if (g.colorIdx == i) { src(cr, color("primary")); cairo_arc(cr, b.x + 14, cy, 16, 0, 2 * M_PI); cairo_fill(cr); src(cr, color("surface_container_high")); cairo_arc(cr, b.x + 14, cy, 13.5, 0, 2 * M_PI); cairo_fill(cr); }
        src(cr, c);
        cairo_arc(cr, b.x + 14, cy, hov || g.colorIdx == i ? 11 : 10, 0, 2 * M_PI);
        cairo_fill_preserve(cr);
        src(cr, color("outline"), 0.55);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
        x += kSwatch + 6;
    }
    x += kSep - 6;
    sepLine(cr, x - kSep + 6, cy);
    for (int s = 1; s <= 3; s++) {
        const Rect b{x, y, kToolBtn, kToolBtn};
        roundBtn(cr, b, WidthBtn, s, g.widthStep == s, true, [&](const Color& fg) {
            src(cr, fg);
            cairo_arc(cr, b.x + kToolBtn / 2, cy, 2.0 + s * 1.9, 0, 2 * M_PI);
            cairo_fill(cr);
        });
        x += kToolBtn + kToolGap;
    }
}

// The bar at the bottom while editing: on one row when there is room, on two when the window is narrow.
void drawToolbar(cairo_t* cr, const Rect& area) {
    const double padX = 14, padY = 8;
    const bool one = area.w - 32 >= kToolsRowW + 16 + kOptionsRowW + 2 * padX;
    const double w = (one ? kToolsRowW + 16 + kOptionsRowW : std::max(kToolsRowW, kOptionsRowW)) + 2 * padX;
    const double h = (one ? kToolBtn : 2 * kToolBtn + 6) + 2 * padY;
    const Rect bar{area.x + (area.w - w) / 2, area.y + area.h - 16 - h, w, h};
    src(cr, color("surface_container_high"), 0.97);
    rrect(cr, bar.x, bar.y, bar.w, bar.h, uimetric::kWindow);
    cairo_fill(cr);
    hot(bar, Scrim, 1);  // (a click on the bar is not a click on the picture under it)
    if (one) {
        drawToolsRow(cr, bar.x + padX, bar.y + padY);
        drawOptionsRow(cr, bar.x + padX + kToolsRowW + 16, bar.y + padY);
    } else {
        drawToolsRow(cr, bar.x + (w - kToolsRowW) / 2, bar.y + padY);
        drawOptionsRow(cr, bar.x + (w - kOptionsRowW) / 2, bar.y + padY + kToolBtn + 6);
    }
}

// ---- the window ------------------------------------------------------------------------------------------------------------------------
std::string shortName() { return g.path.empty() ? std::string() : fs::path(g.path).filename().string(); }

void drawHeader(cairo_t* cr, int W) {
    const double y = kPad, h = kHead;
    double x = kPad;
    {  // the mark of the program: a Material shape with the icon of pictures, and its name
        shapePath(cr, "Cookie12Sided", x, y, h);
        src(cr, color("primary_container"));
        cairo_fill(cr);
        icon(cr, "gallery", x + (h - 24) / 2, y + (h - 24) / 2, 24, color("on_primary_container"));
        x += h + 10;
        const double nameW = textWidth("Images", 20, true);
        text(cr, "Images", x, y + (h - textHeight("Images", 20, true)) / 2, 20, true, color("on_surface"));
        x += nameW + 18;
    }
    const bool converting = convActive();
    double rx = W - kPad - h;
    discButton(cr, {rx, y, h, h}, BtnClose, "close-circle", false, true);
    rx -= h + 6;
    if (converting) {
        discButton(cr, {rx, y, h, h}, BtnConvert, "transfer-horizontal", true);
        rx -= 14;
        if (rx - x > 60) {
            text(cr, "Convert & Batch Convert", x, y + (h - textHeight("Convert & Batch Convert", 15, true)) / 2, 15, true, color("on_surface_variant"), 1, rx - x, 1);
        }
        return;
    }
    if (g.editing) {  // the actions of an edit (the tools are on the bar below); Edit stays where it is, to leave again
        discButton(cr, {rx, y, h, h}, BtnSave, "diskette", false, false, 0, g.image && g.edits.dirty());
        rx -= h + 6;
        discButton(cr, {rx, y, h, h}, BtnRotate, "restart", false, false, 0, g.image != nullptr);
        rx -= h + 6;
        discButton(cr, {rx, y, h, h}, BtnEdit, "pen", true, false, 0, g.image != nullptr);
        rx -= h + 6;
        discButton(cr, {rx, y, h, h}, BtnConvert, "transfer-horizontal", false);
        rx -= 14;
    } else {  // the actions of the view (the rest are on the keys)
        discButton(cr, {rx, y, h, h}, BtnTrash, "trash-bin-2", false, false, 0, !g.path.empty());
        rx -= h + 6;
        discButton(cr, {rx, y, h, h}, BtnCopy, "copy", false, false, 0, g.image != nullptr);
        rx -= h + 6;
        discButton(cr, {rx, y, h, h}, BtnEdit, "pen", false, false, 0, g.image != nullptr);
        rx -= 14;
    }
    const double room = rx - x;
    if (room > 60 && g.image) {
        const im::Pt s = imageSize();
        const im::Box kept = g.edits.bounds(s.x, s.y);
        gchar* size = g_format_size(g.bytes);
        std::string meta = std::to_string(static_cast<int>(kept.w)) + " × " + std::to_string(static_cast<int>(kept.h)) + "  ·  " + size;
        if (g.siblings.size() > 1 && g.index >= 0) meta += "  ·  " + std::to_string(g.index + 1) + " / " + std::to_string(g.siblings.size());
        g_free(size);
        const std::string name = shortName() + (g.edits.dirty() ? "  •" : "");
        text(cr, name, x, y + 3, 16, true, color("on_surface"), 1, room, 1);
        text(cr, meta, x, y + 24, 12.5, false, color("on_surface_variant"), 1, room, 1);
    }
}

void drawToast(cairo_t* cr, int W, int H) {
    if (g.toast.empty()) return;
    if (std::chrono::duration<double>(Clock::now() - g.toastAt).count() > 5) { g.toast.clear(); return; }
    const double w = std::min(W - 48.0, textWidth(g.toast, 15, false) + 48), x = (W - w) / 2, y = H - kPad - (g.editing ? 110 : 70);
    src(cr, color("inverse_surface"));
    rrect(cr, x, y, w, 48, uimetric::kControl);
    cairo_fill(cr);
    text(cr, g.toast, x + 24, y + 14, 15, false, color("inverse_on_surface"), 1, w - 48);
}

void drawDialog(cairo_t* cr, int W, int H) {
    if (!g.dialog) return;
    cairo_set_source_rgba(cr, 0, 0, 0, 0.32);
    cairo_rectangle(cr, 0, 0, W, H);
    cairo_fill(cr);
    hot({0, 0, double(W), double(H)}, Scrim);
    const double w = std::min(460.0, W - 48.0), h = 176, x = (W - w) / 2, y = (H - h) / 2 - 20;
    src(cr, color("surface_container_high"));
    rrect(cr, x, y, w, h, uimetric::kWindow);
    cairo_fill(cr);
    hot({x, y, w, h}, Scrim, 1);
    text(cr, ("Save a copy?"), x + 24, y + 22, 24, true, color("on_surface"));
    text(cr, ("This picture has changes that are not saved. They are saved in a new file; the original is kept."), x + 24, y + 62, 15, false, color("on_surface_variant"), 1, w - 48, 0, true);
    const double bh = 40, by = y + h - 24 - bh;
    double rx = x + w - 24;
    for (auto [label, id, primary] : {std::tuple<const char*, int, bool>{"Save a copy", DlgSave, true}, {"Discard", DlgDiscard, false}, {"Cancel", DlgCancel, false}}) {
        const double bwid = textWidth((label), 15, true) + (primary ? 48 : 32);
        const Rect b{rx - bwid, by, bwid, bh};
        rx -= bwid + 8;
        const bool hov = hot(b, id);
        if (primary) { src(cr, color("primary")); rrect(cr, b.x, b.y, b.w, b.h, uimetric::kControl); cairo_fill(cr); if (hov) { src(cr, color("on_primary"), 0.1); rrect(cr, b.x, b.y, b.w, b.h, uimetric::kControl); cairo_fill(cr); } }
        else if (hov) { src(cr, color("primary"), 0.08); rrect(cr, b.x, b.y, b.w, b.h, uimetric::kControl); cairo_fill(cr); }
        text(cr, (label), b.x, b.y + (bh - 20) / 2, 15, true, color(primary ? "on_primary" : "primary"), 1, b.w, 1);
    }
}

void drawWindow(cairo_t* cr, int W, int H) {
    g.hits.clear();
    cairo_rectangle(cr, 0, 0, W, H);
    src(cr, color(g.fullscreen ? "surface_container_lowest" : "background"));
    cairo_fill(cr);
    Rect canvas;
    if (g.fullscreen) canvas = {0, 0, double(W), double(H)};
    else { drawHeader(cr, W); canvas = {kPad, kPad + kHead + 12, W - 2 * kPad, H - kPad - (kPad + kHead + 12)}; }
    if (convActive()) {
        drawConvertView(cr, canvas);
        drawToast(cr, W, H);
        return;
    }
    drawCanvas(cr, canvas);
    if (g.editing && g.image) drawToolbar(cr, canvas);
    drawToast(cr, W, H);
    drawDialog(cr, W, H);
}
