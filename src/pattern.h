// The repeating patterns of the generated Pattern Wallpaper (Settings > Desktop, and the shell's wallpaper).
// Header only, so Settings and the shell draw exactly the same thing; colors and opacity come from the caller.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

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
        // The generated wallpaper of yami: a Bayer-dithered accent glow from the bottom-right corner
        // (and a weaker one top-left), with a sparse grid of square dots over it. Drawn in the chunky
        // cells of the quarter-resolution picture it is, so it reads pixel-art like there.
        const double alpha = std::clamp(opacity, 0.0, 1.0), cell = 4.0, levels = 7.0, peak = alpha * 0.2;
        static const double kBayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
        const double diag = std::hypot(w, h), r1 = diag * 0.75, r2 = diag * 0.45;
        const int cols = static_cast<int>(std::ceil(w / cell)), rows = static_cast<int>(std::ceil(h / cell));
        std::vector<unsigned char> level(static_cast<size_t>(cols) * rows, 0);
        for (int j = 0; j < rows; j++)
            for (int i = 0; i < cols; i++) {
                const double fx = (i + 0.5) * cell, fy = (j + 0.5) * cell;
                const double a = std::max(0.0, 1.0 - std::hypot(w - fx, h - fy) / r1);
                const double b = std::max(0.0, 1.0 - std::hypot(fx, fy) / r2);
                const double gl = a * a + b * b * 0.4;
                level[static_cast<size_t>(j) * cols + i] =
                    static_cast<unsigned char>(std::min(levels, std::trunc(gl * levels + kBayer[(j & 3) * 4 + (i & 3)] / 16.0)));
            }
        for (int l = 1; l <= 7; l++) {  // one path per level: 7 fills, not one per cell
            cairo_set_source_rgba(cr, r, g, b, l / levels * peak);
            for (int j = 0; j < rows; j++)
                for (int i = 0; i < cols; i++)
                    if (level[static_cast<size_t>(j) * cols + i] == l) cairo_rectangle(cr, x + i * cell, y + j * cell, cell, cell);
            cairo_fill(cr);
        }
        // The dots: one square cell every `spacing`, `size` wide, six tenths of the way to the color.
        const int step = std::max(1, static_cast<int>(std::lround(spacing / cell)));
        cairo_set_source_rgba(cr, r, g, b, alpha * 0.6);
        for (int j = 0; j * step * cell < h; j++)
            for (int i = 0; i * step * cell < w; i++)
                cairo_rectangle(cr, x + (i * step + step * 0.5) * cell - size * 0.5, y + (j * step + step * 0.5) * cell - size * 0.5, size, size);
        cairo_fill(cr);
    }
    // solid: only the background the caller paints
    cairo_restore(cr);
}

}  // namespace pattern
