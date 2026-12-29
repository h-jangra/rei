#pragma once

#include "anim.h"

#include <cairo.h>
#include <pango/pangocairo.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>

struct BubbleColor { double r = 0, g = 0, b = 0; };
struct BubbleBounds { double left = 0, top = 0, right = 0, bottom = 0; };

struct Bubble {
    std::string key, text;
    double ax = 0, ay = 0, aw = 0, ah = 0;
    double viewW = 0, viewH = 0;
    std::chrono::steady_clock::time_point since{};
};

inline void bubbleShow(Bubble& b, const std::string& key, const std::string& text, double ax, double ay, double aw, double ah, double viewW, double viewH) {
    if (b.key != key) b.since = std::chrono::steady_clock::now();
    b.key = key; b.text = text;
    b.ax = ax; b.ay = ay; b.aw = aw; b.ah = ah;
    b.viewW = viewW; b.viewH = viewH;
}
inline void bubbleHide(Bubble& b) { b.key.clear(); }

inline double bubbleSpring(double t) {
    if (t <= 0) return 0;
    double x = 0, v = 0;
    // Controlled tooltip boing (~6.3% overshoot, settles by t=0.70 without wobble).
    rei::anim::springEval(0.0, 0.0, 1.0, t, rei::anim::kTau / 0.58, 0.66, x, v);
    return x;
}

inline bool bubbleDraw(cairo_t* cr, const Bubble& b, BubbleColor bg, BubbleColor fg,
                       BubbleBounds* animationBounds = nullptr, double duration = 0.7, bool grow = true) {
    if (animationBounds) *animationBounds = {};
    if (b.key.empty()) return false;
    const bool animOn = rei::anim::g_config.enabled;
    const double elapsed = animOn ? std::chrono::duration<double>(std::chrono::steady_clock::now() - b.since).count() * rei::anim::g_config.speed : duration;
    const double t = elapsed * (0.7 / duration);
    PangoLayout* layout = pango_cairo_create_layout(cr);
    thread_local PangoFontDescription* f = [] {
        PangoFontDescription* d = pango_font_description_from_string("Sans Bold");
        pango_font_description_set_absolute_size(d, 13 * PANGO_SCALE);
        return d;
    }();
    pango_layout_set_font_description(layout, f);
    pango_layout_set_text(layout, b.text.c_str(), -1);
    int tw = 0, th = 0;
    pango_layout_get_pixel_size(layout, &tw, &th);
    const double bw = tw + 26, bh = th + 16, tip = 7, gap = 4;
    const double tcx = b.ax + b.aw / 2;
    const bool above = b.ay - bh - tip - gap >= 6;
    const double bx = std::clamp(tcx - bw / 2, 8.0, std::max(8.0, b.viewW - bw - 8));
    const double by = above ? b.ay - bh - tip - gap : b.ay + b.ah + tip + gap;
    const double tipY = above ? by + bh + tip : by - tip;
    const double s = animOn && grow && t < 0.7 ? std::max(0.0, bubbleSpring(t)) : 1.0;
    const double alpha = animOn ? std::min(1.0, grow ? t / 0.09 : elapsed / duration) : 1.0;

    cairo_save(cr);
    // Keep the temporary Cairo group to the unscaled tooltip so Pango/Cairo never builds a new scaled-font cache per frame.
    const double left = std::min(bx, tcx - tip) - 2;
    const double top = std::min(by, tipY) - 2;
    const double right = std::max(bx + bw + 1, tcx + tip) + 2;
    const double bottom = std::max(by + bh + 3, tipY) + 2;
    // The spring starts at the tip and its overshoot stays below 1.5×.
    if (animationBounds) {
        *animationBounds = {
            tcx + 1.5 * (std::min(left, tcx) - tcx) - 2,
            tipY + 1.5 * (std::min(top, tipY) - tipY) - 2,
            tcx + 1.5 * (std::max(right, tcx) - tcx) + 2,
            tipY + 1.5 * (std::max(bottom, tipY) - tipY) + 2,
        };
    }
    cairo_rectangle(cr, left, top, right - left, bottom - top);
    cairo_clip(cr);
    auto box = [&](double x, double y, double w, double h, double r) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
        cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
        cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
        cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
        cairo_close_path(cr);
    };
    cairo_push_group(cr);
    box(bx + 1, by + 3, bw, bh, 12);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.22);
    cairo_fill(cr);
    box(bx, by, bw, bh, 12);
    cairo_set_source_rgb(cr, bg.r, bg.g, bg.b);
    cairo_fill(cr);
    cairo_move_to(cr, tcx - tip, above ? by + bh - 0.5 : by + 0.5);
    cairo_line_to(cr, tcx, tipY);
    cairo_line_to(cr, tcx + tip, above ? by + bh - 0.5 : by + 0.5);
    cairo_close_path(cr);
    cairo_set_source_rgb(cr, bg.r, bg.g, bg.b);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, fg.r, fg.g, fg.b);
    cairo_move_to(cr, bx + 13, by + (bh - th) / 2.0);
    pango_cairo_show_layout(cr, layout);
    cairo_pattern_t* group = cairo_pop_group(cr);
    cairo_restore(cr);
    if (s > 0.001) {
        cairo_matrix_t m;
        cairo_matrix_init(&m, 1.0 / s, 0, 0, 1.0 / s, tcx * (1.0 - 1.0 / s), tipY * (1.0 - 1.0 / s));
        cairo_pattern_set_matrix(group, &m);
        cairo_set_source(cr, group);
        cairo_paint_with_alpha(cr, alpha);
    }
    cairo_pattern_destroy(group);
    g_object_unref(layout);
    return animOn && t < 0.7;
}
