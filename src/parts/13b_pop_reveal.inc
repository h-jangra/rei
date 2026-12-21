
constexpr double kPopInSeconds = 0.34, kPopSwallowSeconds = 0.17, kPopOvershoot = 1.3, kPopSettleSeconds = 0.08;

bool popStep(int& phase, double& reveal, double from, std::chrono::steady_clock::time_point animStart,
             std::chrono::steady_clock::time_point& settleAt, std::chrono::steady_clock::time_point now, double overshoot = kPopOvershoot, double inSeconds = 0, double outSeconds = 0) {
    const double since = std::chrono::duration<double>(now - animStart).count();
    double speed = g_animSpeed / 100.0;
    if (!g_animEnabled) speed = 1e6;
    if (g_animStyle != "boing") overshoot = 0;
    inSeconds = (inSeconds > 0 ? inSeconds : kPopInSeconds) / speed;
    outSeconds = (outSeconds > 0 ? outSeconds : kPopSwallowSeconds) / speed;
    if (phase == kPopIn) {
        const double t = std::min(1.0, since / inSeconds), u = t - 1;
        reveal = from + (1 - from) * (u * u * ((overshoot + 1) * u + overshoot) + 1);
        if (t >= 1.0) { reveal = 1; phase = kPopOpen; }
    } else if (phase == kPopOut) {
        const double t = std::min(1.0, since / outSeconds);
        reveal = from * (1 - t * t * t);
        if (t >= 1.0) {
            reveal = 0;
            phase = kPopGone;
            settleAt = now + std::chrono::milliseconds(static_cast<long>(kPopSettleSeconds * 1000));
        }
    } else if (phase == kPopGone && now >= settleAt) {
        return true;
    }
    return false;
}

std::chrono::steady_clock::time_point popWake(int phase, std::chrono::steady_clock::time_point settleAt, std::chrono::steady_clock::time_point now) {
    if (phase == kPopIn || phase == kPopOut) return now + std::chrono::milliseconds(16);
    if (phase == kPopGone) return settleAt;
    return std::chrono::steady_clock::time_point::max();
}

std::chrono::steady_clock::time_point popupAnimWake(const hidpi::PopupRender& r, int phase, std::chrono::steady_clock::time_point settleAt, bool extraMoving, const App& app, std::chrono::steady_clock::time_point now) {
    if (g_animStyle == "boing") {
        auto w = popWake(phase, settleAt, now);
        if (extraMoving) w = std::min(w, now + std::chrono::milliseconds(16));
        return w;
    }
    if (phase == kPopGone) return settleAt;
    if (phase == kPopIn || phase == kPopOut || extraMoving)
        return now + std::chrono::milliseconds(r.waiting() ? 100 : frameStepMs(app));
    return std::chrono::steady_clock::time_point::max();
}

void popGroupBegin(cairo_t* cr) { cairo_push_group(cr); }
constexpr double kPopSlidePx = 36, kPopZoomFrom = 0.88;
cairo_matrix_t popSourceMatrix(double rev, double ox, double oy, double cx, double cy) {
    cairo_matrix_t m;
    if (g_animStyle == "boing") {
        cairo_matrix_init(&m, 1 / rev, 0, 0, 1 / rev, ox * (1 - 1 / rev), oy * (1 - 1 / rev));
    } else {
        const double r = std::clamp(rev, 0.0, 1.0);
        cairo_matrix_init_identity(&m);
        if (g_animStyle == "slide") {
            double dx = ox - cx, dy = oy - cy;
            double len = std::hypot(dx, dy);
            if (len < 1) { dx = 0; dy = -1; len = 1; }
            const double off = kPopSlidePx * (1 - r);
            cairo_matrix_init_translate(&m, -dx / len * off, -dy / len * off);
        } else if (g_animStyle == "zoom") {
            const double s = kPopZoomFrom + (1 - kPopZoomFrom) * r;
            cairo_matrix_init(&m, 1 / s, 0, 0, 1 / s, cx * (1 - 1 / s), cy * (1 - 1 / s));
        }
    }
    return m;
}
void popPaintSource(cairo_t* cr, double rev, double ox, double oy, double alpha) {
    double x1, y1, x2, y2;
    cairo_clip_extents(cr, &x1, &y1, &x2, &y2);
    const auto m = popSourceMatrix(rev, ox, oy, (x1 + x2) / 2, (y1 + y2) / 2);
    if (g_animStyle != "boing") alpha *= std::clamp(rev, 0.0, 1.0);
    cairo_pattern_set_matrix(cairo_get_source(cr), &m);
    cairo_paint_with_alpha(cr, alpha);
}

void popGroupEnd(cairo_t* cr, double rev, double ox, double oy, double alpha) {
    cairo_pop_group_to_source(cr);
    popPaintSource(cr, rev, ox, oy, alpha);
}

template <class Paint>
void popPaintGrown(cairo_t* cr, double rev, double ox, double oy, double alpha, Paint paint) {
    popGroupBegin(cr);
    paint();
    popGroupEnd(cr, rev, ox, oy, alpha);
}

// Reuses a cached offscreen card surface during kPopIn/kPopOut so each vsync frame only transforms
// the snapshot instead of re-running Pango, icons, and cairo_push_group allocation.
// When `box` is smaller than the full surface (e.g. full-screen Power Menu / Polkit), only the card
// bbox is rasterized and blitted, avoiding full-screen resampling.
template <class Paint>
void popPaintCached(hidpi::PopupRender& render, cairo_t* cr, double scale, int phase, double rev,
                    double ox, double oy, double alpha, int bx, int by, int bw, int bh,
                    double centerX, double centerY, Paint paint, bool allowCache = true) {
    if (phase == kPopOpen) {
        render.releaseCache();
        paint(cr);
        return;
    }
    if (g_animStyle == "boing") {
        render.releaseCache();
        if (rev <= 0.001 || alpha <= 0.001) return;
        popPaintGrown(cr, rev, ox, oy, alpha, [&] { paint(cr); });
        return;
    }
    if (bw <= 0 || bh <= 0) return;
    if (rev <= 0.001 && !(allowCache && phase == kPopIn)) return;
    if (!allowCache) {
        render.releaseCache();
        popGroupBegin(cr);
        paint(cr);
        popGroupEnd(cr, rev, ox, oy, alpha);
        return;
    }
    const int pw = hidpi::bufferExtent(bw, scale), ph = hidpi::bufferExtent(bh, scale);
    if (!render.animCache || render.animCacheW != pw || render.animCacheH != ph || render.animCacheScale != scale) {
        render.releaseCache();
        render.animCache = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw, ph);
        cairo_surface_set_device_scale(render.animCache, scale, scale);
        render.animCacheW = pw;
        render.animCacheH = ph;
        render.animCacheScale = scale;
        render.animCacheDirty = true;
    }
    if (render.animCacheDirty) {
        cairo_t* c = cairo_create(render.animCache);
        cairo_set_operator(c, CAIRO_OPERATOR_CLEAR);
        cairo_paint(c);
        cairo_set_operator(c, CAIRO_OPERATOR_OVER);
        cairo_translate(c, -bx, -by);
        paint(c);
        cairo_destroy(c);
        render.animCacheDirty = false;
    }
    if (rev <= 0.001) return;
    const auto m = popSourceMatrix(rev, ox, oy, centerX, centerY);
    double outAlpha = alpha;
    if (g_animStyle != "boing") outAlpha *= std::clamp(rev, 0.0, 1.0);
    cairo_save(cr);
    cairo_matrix_t inv = m;
    if (cairo_matrix_invert(&inv) == CAIRO_STATUS_SUCCESS) {
        double x1 = bx, y1 = by, x2 = bx + bw, y2 = by + bh;
        double qx[4] = {x1, x2, x2, x1}, qy[4] = {y1, y1, y2, y2};
        double minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
        for (int i = 0; i < 4; i++) {
            cairo_matrix_transform_point(&inv, &qx[i], &qy[i]);
            minX = std::min(minX, qx[i]); minY = std::min(minY, qy[i]);
            maxX = std::max(maxX, qx[i]); maxY = std::max(maxY, qy[i]);
        }
        cairo_rectangle(cr, minX - 2, minY - 2, (maxX - minX) + 4, (maxY - minY) + 4);
        cairo_clip(cr);
    }
    cairo_set_source_surface(cr, render.animCache, bx, by);
    cairo_matrix_t srcM;
    cairo_matrix_init_translate(&srcM, -bx, -by);
    cairo_matrix_multiply(&srcM, &m, &srcM);
    cairo_pattern_t* pat = cairo_get_source(cr);
    cairo_pattern_set_filter(pat, CAIRO_FILTER_BILINEAR);
    cairo_pattern_set_matrix(pat, &srcM);
    cairo_paint_with_alpha(cr, outAlpha);
    cairo_restore(cr);
}

template <class Paint>
void popPaintMask(cairo_t* cr, double rev, double ox, double oy, double cx, double cy, Paint paint) {
    cairo_matrix_t m = popSourceMatrix(rev, ox, oy, cx, cy);
    if (cairo_matrix_invert(&m) == CAIRO_STATUS_SUCCESS) {
        cairo_save(cr);
        cairo_transform(cr, &m);
        paint();
        cairo_restore(cr);
    }
}

double popReach(const App& app) {
    const double gap = app.cfg.barStyle == "float" || app.cfg.barStyle == "island" ? kBarGap : 0;
    const double widgetOffset = app.cfg.frame + gap + barThickness(app) / 2.0;
    const double cardOffset = sideBar(app) ? sideCardEdge(app) : app.cfg.frame + kBarHeight + 12 + gap;
    return std::max(8.0, cardOffset - widgetOffset);
}

void popGrowOrigin(const App& app, double cx, double cy, double cw, double ch, double along, double& ox, double& oy) {
    const double reach = popReach(app);
    if (sideBar(app)) {
        ox = app.cfg.barPosition == "right" ? cx + cw + reach : cx - reach;
        oy = along < 0 ? cy + ch / 2 : std::clamp(along, cy + 24, std::max(cy + 24, cy + ch - 24));
    } else {
        oy = app.cfg.barPosition == "bottom" ? cy + ch + reach : cy - reach;
        ox = along < 0 ? cx + cw / 2 : std::clamp(along, cx + 24, std::max(cx + 24, cx + cw - 24));
    }
}

void popStart(PopAnim& p) {
    p.phase = kPopIn;
    p.from = 0;
    p.reveal = 0;
}
bool popIsOut(const PopAnim& p) { return p.phase == kPopOut || p.phase == kPopGone; }
bool popRetract(PopAnim& p, std::chrono::steady_clock::time_point now) {
    if (popIsOut(p)) return false;
    p.phase = kPopOut;
    p.from = p.reveal;
    p.animStart = now;
    return true;
}
void popReverse(PopAnim& p, std::chrono::steady_clock::time_point now) {
    p.phase = kPopIn;
    p.from = p.reveal;
    p.animStart = now;
}
bool popTick(PopAnim& p, std::chrono::steady_clock::time_point now, bool& moving) {
    moving = p.phase == kPopIn || p.phase == kPopOut;
    return popStep(p.phase, p.reveal, p.from, p.animStart, p.settleAt, now, p.overshoot, p.inSeconds, p.outSeconds);
}

void popStartQuick(PopAnim& p, double inSeconds, double outSeconds) {
    p.overshoot = 0;
    p.inSeconds = inSeconds;
    p.outSeconds = outSeconds;
    popStart(p);
}
void popSlideEnd(cairo_t* cr, double rev, double dx, double dy) {
    const double r = std::clamp(rev, 0.0, 1.0);
    cairo_pop_group_to_source(cr);
    cairo_matrix_t m;
    cairo_matrix_init_translate(&m, -dx * (1 - r), -dy * (1 - r));
    cairo_pattern_set_matrix(cairo_get_source(cr), &m);
    cairo_paint_with_alpha(cr, r);
}
