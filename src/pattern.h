// The repeating patterns of the generated Pattern Wallpaper (Settings > Desktop, and the shell's wallpaper).
// Header only, so Settings and the shell draw exactly the same thing; colors and opacity come from the caller.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include <cairo.h>

namespace pattern {

inline const char* const kStyles[] = {"solid", "dots", "hexagons"};

// A flat-top rounded hexagon: the shape of the lock screen's honeycomb.
inline void roundedHex(cairo_t* cr, double cx, double cy, double R, double cornerR) {
    const double d = std::min(cornerR, R * 0.45);
    cairo_new_sub_path(cr);
    for (int i = 0; i < 6; i++) {
        const double a = i * M_PI / 3.0;
        const double vx = cx + R * std::cos(a), vy = cy + R * std::sin(a);
        const double ap = (i + 5) * M_PI / 3.0, an = (i + 1) * M_PI / 3.0;
        const double px = cx + R * std::cos(ap), py = cy + R * std::sin(ap);
        const double nx = cx + R * std::cos(an), ny = cy + R * std::sin(an);
        const double lp = std::hypot(px - vx, py - vy), ln = std::hypot(nx - vx, ny - vy);
        const double ax = vx + (px - vx) / lp * d, ay = vy + (py - vy) / lp * d;
        const double bx = vx + (nx - vx) / ln * d, by = vy + (ny - vy) / ln * d;
        if (i == 0) cairo_move_to(cr, ax, ay);
        else cairo_line_to(cr, ax, ay);
        cairo_curve_to(cr, vx, vy, vx, vy, bx, by);
    }
    cairo_close_path(cr);
}

// Paints `style` over the rectangle (x, y, w, h). spacing is the distance between repeats, size the size of one
// mark (a dot's diameter, a hexagon's line weight). The marks are clipped to the rectangle and laid out from
// the rectangle's origin, so the pattern is seamless across a whole monitor.
inline void paint(cairo_t* cr, double x, double y, double w, double h, const std::string& style,
                  double spacing, double size, double r, double g, double b, double opacity) {
    if (!cr || w <= 0 || h <= 0 || opacity <= 0) return;
    spacing = std::clamp(spacing, 6.0, 160.0);
    size = std::clamp(size, 1.0, spacing * 0.6);
    cairo_save(cr);
    cairo_rectangle(cr, x, y, w, h);
    cairo_clip(cr);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);

    if (style == "hexagons") {
        // The lock screen's honeycomb: flat-top rounded hexagons on the even q + hy lattice, with its
        // gap-to-radius ratio (6 : 44 at 1080p). spacing is the distance between neighbouring centers.
        const double S = spacing / std::sqrt(3.0);
        const double R = S * 44.0 / (44.0 + 6.0 / std::sqrt(3.0));
        const double halfDy = std::sqrt(3.0) * 0.5 * S;
        cairo_set_source_rgba(cr, r, g, b, std::clamp(opacity, 0.0, 1.0));
        cairo_set_line_width(cr, std::max(0.7, size * 0.16));
        const int q0 = static_cast<int>(std::ceil(-R / (1.5 * S))), q1 = static_cast<int>(std::floor((w + R) / (1.5 * S)));
        const int h0 = static_cast<int>(std::ceil(-R / halfDy)), h1 = static_cast<int>(std::floor((h + R) / halfDy));
        for (int q = q0; q <= q1; q++)
            for (int hy = h0; hy <= h1; hy++) {
                if (((q + hy) % 2) != 0) continue;
                roundedHex(cr, x + q * 1.5 * S, y + hy * halfDy, R, R * 9.0 / 44.0);
                cairo_stroke(cr);
            }
    } else if (style != "solid") {  // dots (and any style a config still names from before)
        // A precise square grid; each dot is a little brighter or larger than its neighbours, so the field
        // reads soft and dimensional instead of printed.
        auto noise = [](int a, int b) {
            uint32_t hsh = static_cast<uint32_t>(a) * 0x9e3779b1u ^ static_cast<uint32_t>(b) * 0x85ebca6bu;
            hsh ^= hsh >> 15;
            hsh *= 0x2c1b3c6du;
            hsh ^= hsh >> 12;
            hsh *= 0x297a2d39u;
            hsh ^= hsh >> 15;
            return (hsh & 0xffffu) / 65535.0;
        };
        const double rad = std::max(0.5, size * 0.5);
        int row = 0;
        for (double cy = y + spacing * 0.5; cy < y + h; cy += spacing, row++) {
            int col = 0;
            for (double cx = x + spacing * 0.5; cx < x + w; cx += spacing, col++) {
                const double bright = 0.65 + 0.35 * noise(row, col);
                const double scale = 0.90 + 0.20 * noise(col + 131, row + 71);
                cairo_set_source_rgba(cr, r, g, b, std::clamp(opacity, 0.0, 1.0) * bright);
                cairo_new_sub_path(cr);
                cairo_arc(cr, cx, cy, rad * scale, 0, 2 * M_PI);
                cairo_fill(cr);
            }
        }
    }
    // solid: only the background the caller paints
    cairo_restore(cr);
}

}  // namespace pattern
