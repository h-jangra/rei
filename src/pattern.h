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

inline const char* const kStyles[] = {"solid", "sunflower", "penrose"};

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
// mark (a dot's diameter, a tiling's line weight). Both generated patterns are centered on the rectangle.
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
    const double alpha = std::clamp(opacity, 0.0, 1.0);
    const double cx = x + w * 0.5, cy = y + h * 0.5;
    const double halfW = w * 0.5, halfH = h * 0.5;

    if (style == "penrose" || style == "hexagons") {  // legacy "hexagons" maps to Penrose tiling
        // Penrose P3 rhombus tiling by Robinson triangle subdivision around the center.
        struct Pt { double x, y; };
        struct Tri { bool obtuse; Pt a, b, c; };
        struct Edge {
            int64_t x0, y0, x1, y1;
            bool operator<(const Edge& o) const {
                return x0 != o.x0 ? x0 < o.x0 : y0 != o.y0 ? y0 < o.y0 : x1 != o.x1 ? x1 < o.x1 : y1 < o.y1;
            }
            bool operator==(const Edge& o) const { return x0 == o.x0 && y0 == o.y0 && x1 == o.x1 && y1 == o.y1; }
        };
        static constexpr double kPhi = 1.6180339887498948482;
        const double edge = spacing * 1.9;
        const double lw = std::max(0.75, size * 0.25);
        const double pad = lw + 1.0;
        const double minX = -halfW - pad, maxX = halfW + pad, minY = -halfH - pad, maxY = halfH + pad;
        const double needR = std::hypot(halfW, halfH) + edge;
        int steps = 0;
        while (edge * std::pow(kPhi, steps) * 0.9510565162951535 < needR && steps < 12) steps++;
        const double R = edge * std::pow(kPhi, steps);
        auto inView = [&](const Pt& a, const Pt& b, const Pt& c) {
            return std::max({a.x, b.x, c.x}) >= minX && std::min({a.x, b.x, c.x}) <= maxX &&
                   std::max({a.y, b.y, c.y}) >= minY && std::min({a.y, b.y, c.y}) <= maxY;
        };
        auto lerp = [](const Pt& u, const Pt& v, double t) { return Pt{u.x + (v.x - u.x) * t, u.y + (v.y - u.y) * t}; };
        const double invPhi = 1.0 / kPhi;

        std::vector<Tri> tris, next;
        tris.reserve(10);
        for (int i = 0; i < 10; i++) {
            const double a0 = i * M_PI / 5.0 - M_PI * 0.5, a1 = (i + 1) * M_PI / 5.0 - M_PI * 0.5;
            Pt p0{R * std::cos(a0), R * std::sin(a0)}, p1{R * std::cos(a1), R * std::sin(a1)};
            if (i % 2 == 1) std::swap(p0, p1);
            if (inView({0, 0}, p0, p1)) tris.push_back({false, {0, 0}, p0, p1});
        }
        for (int s = 0; s < steps; s++) {
            next.clear();
            next.reserve(tris.size() * 2 + tris.size() / 2);
            auto push = [&](bool obtuse, const Pt& a, const Pt& b, const Pt& c) {
                if (inView(a, b, c)) next.push_back({obtuse, a, b, c});
            };
            for (const Tri& t : tris) {
                if (!t.obtuse) {
                    const Pt p = lerp(t.a, t.b, invPhi);
                    push(false, t.c, p, t.b);
                    push(true, p, t.c, t.a);
                } else {
                    const Pt q = lerp(t.b, t.a, invPhi), rv = lerp(t.b, t.c, invPhi);
                    push(true, rv, t.c, t.a);
                    push(true, q, rv, t.b);
                    push(false, rv, q, t.a);
                }
            }
            tris.swap(next);
        }
        // Only the two equal legs (A-B, A-C) are rhombus edges; B-C is the hidden diagonal.
        std::vector<Edge> edges;
        edges.reserve(tris.size() * 2);
        auto addEdge = [&](const Pt& u, const Pt& v) {
            int64_t x0 = std::llround(u.x * 64.0), y0 = std::llround(u.y * 64.0);
            int64_t x1 = std::llround(v.x * 64.0), y1 = std::llround(v.y * 64.0);
            if (x1 < x0 || (x1 == x0 && y1 < y0)) { std::swap(x0, x1); std::swap(y0, y1); }
            edges.push_back({x0, y0, x1, y1});
        };
        for (const Tri& t : tris) {
            addEdge(t.a, t.b);
            addEdge(t.a, t.c);
        }
        std::sort(edges.begin(), edges.end());
        cairo_set_source_rgba(cr, r, g, b, alpha);
        cairo_set_line_width(cr, lw);
        for (size_t i = 0; i < edges.size(); i++) {
            if (i > 0 && edges[i] == edges[i - 1]) continue;
            cairo_move_to(cr, cx + edges[i].x0 / 64.0, cy + edges[i].y0 / 64.0);
            cairo_line_to(cr, cx + edges[i].x1 / 64.0, cy + edges[i].y1 / 64.0);
        }
        cairo_stroke(cr);
    } else if (style != "solid") {  // sunflower spiral (and legacy "dots" / unknown styles)
        // Vogel phyllotaxis spiral: r = c * sqrt(n), theta = n * golden angle; c = spacing / 1.68 sets nearest-neighbor distance ≈ spacing.
        // Second layer at (k + 0.5) fills between the main dots at half opacity without overlapping them.
        static constexpr double kGoldenAngle = 2.39996322972865332;
        const double dotR = size * 0.5;
        const double c = spacing / 1.68;
        const bool checkOverlap = size > spacing * 0.41;
        const double maxR = std::hypot(halfW, halfH) + dotR + (checkOverlap ? size : 0.0);
        const int maxN = static_cast<int>(std::ceil((maxR / c) * (maxR / c)));
        const double limX = halfW + dotR, limY = halfH + dotR;
        struct Dot { double x, y; };
        std::vector<Dot> mainDots;
        cairo_set_source_rgba(cr, r, g, b, alpha);
        for (int n = 0; n <= maxN; n++) {
            const double rad = c * std::sqrt(static_cast<double>(n));
            const double ang = n * kGoldenAngle;
            const double dx = rad * std::cos(ang), dy = rad * std::sin(ang);
            if (std::abs(dx) > limX + (checkOverlap ? size : 0.0) || std::abs(dy) > limY + (checkOverlap ? size : 0.0)) continue;
            if (checkOverlap) mainDots.push_back({dx, dy});
            if (std::abs(dx) > limX || std::abs(dy) > limY) continue;
            cairo_new_sub_path(cr);
            cairo_arc(cr, cx + dx, cy + dy, dotR, 0, 2.0 * M_PI);
        }
        cairo_fill(cr);
        if (checkOverlap) {
            std::sort(mainDots.begin(), mainDots.end(), [](const Dot& a, const Dot& b) { return a.x < b.x; });
        }
        const double minDist2 = size * size;
        cairo_set_source_rgba(cr, r, g, b, alpha * 0.5);
        for (int k = 0; k <= maxN; k++) {
            const double t = static_cast<double>(k) + 0.5;
            const double rad = c * std::sqrt(t);
            const double ang = t * kGoldenAngle;
            const double dx = rad * std::cos(ang), dy = rad * std::sin(ang);
            if (std::abs(dx) > limX || std::abs(dy) > limY) continue;
            if (checkOverlap) {
                bool hit = false;
                auto it = std::lower_bound(mainDots.begin(), mainDots.end(), dx - size, [](const Dot& d, double x) { return d.x < x; });
                for (; it != mainDots.end() && it->x <= dx + size; ++it) {
                    const double ox = it->x - dx, oy = it->y - dy;
                    if (ox * ox + oy * oy < minDist2) { hit = true; break; }
                }
                if (hit) continue;
            }
            cairo_new_sub_path(cr);
            cairo_arc(cr, cx + dx, cy + dy, dotR, 0, 2.0 * M_PI);
        }
        cairo_fill(cr);
    }
    // solid: only the background the caller paints
    cairo_restore(cr);
}

}  // namespace pattern
