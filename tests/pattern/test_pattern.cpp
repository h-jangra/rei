// The Pattern Wallpaper styles (src/pattern.h): solid paints nothing, sunflower draws a golden-angle
// spiral of dots around the center, penrose draws a P3 rhombus tiling around the center.
#include "../../src/pattern.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static int g_fail = 0, g_run = 0;
#define CHECK(c) do { g_run++; if (!(c)) { g_fail++; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static std::vector<unsigned> render(const std::string& style, int w, int h, double spacing, double size, double opacity) {
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t* cr = cairo_create(s);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_paint(cr);
    pattern::paint(cr, 0, 0, w, h, style, spacing, size, 1, 1, 1, opacity);
    cairo_destroy(cr);
    cairo_surface_flush(s);
    const unsigned char* data = cairo_image_surface_get_data(s);
    const int stride = cairo_image_surface_get_stride(s);
    std::vector<unsigned> px(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) px[static_cast<size_t>(y) * w + x] = reinterpret_cast<const unsigned*>(data + y * stride)[x];
    cairo_surface_destroy(s);
    return px;
}
static unsigned at(const std::vector<unsigned>& p, int w, int x, int y) { return p[static_cast<size_t>(y) * w + x]; }
static bool lit(unsigned v) { return (v & 0xffffffu) != 0; }
static bool litNear(const std::vector<unsigned>& p, int w, int h, double x, double y, int rad) {
    for (int yy = static_cast<int>(y) - rad; yy <= static_cast<int>(y) + rad; yy++)
        for (int xx = static_cast<int>(x) - rad; xx <= static_cast<int>(x) + rad; xx++)
            if (xx >= 0 && yy >= 0 && xx < w && yy < h && lit(at(p, w, xx, yy))) return true;
    return false;
}

int main() {
    CHECK(sizeof pattern::kStyles / sizeof *pattern::kStyles == 3);
    CHECK(std::string(pattern::kStyles[0]) == "solid");
    CHECK(std::string(pattern::kStyles[1]) == "sunflower");
    CHECK(std::string(pattern::kStyles[2]) == "penrose");

    // Solid Color: the background alone, nothing drawn over it.
    {
        const std::vector<unsigned> px = render("solid", 60, 60, 20, 4, 1.0);
        bool any = false;
        for (const unsigned v : px) any = any || lit(v);
        CHECK(!any);
    }

    // Sunflower spiral: main dot at center, half-step layer at 50% opacity without overlap, and legacy "dots" matches.
    {
        const int w = 120, h = 120;
        const double spacing = 28.0, c = spacing / 1.68, ga = 2.39996322972865332;
        const std::vector<unsigned> px = render("sunflower", w, h, spacing, 4, 1.0);
        const std::vector<unsigned> legacy = render("dots", w, h, spacing, 4, 1.0);
        CHECK(px == legacy);
        CHECK((at(px, w, w / 2, h / 2) & 0xffu) == 255u);  // n = 0 main dot at full opacity
        CHECK(litNear(px, w, h, w * 0.5 + c * std::cos(ga), h * 0.5 + c * std::sin(ga), 1));  // n = 1 dot
        CHECK(litNear(px, w, h, w * 0.5 + c * std::sqrt(2.0) * std::cos(2 * ga), h * 0.5 + c * std::sqrt(2.0) * std::sin(2 * ga), 1));
        const int sx = static_cast<int>(std::lround(w * 0.5 + c * std::sqrt(1.5) * std::cos(1.5 * ga)));
        const int sy = static_cast<int>(std::lround(h * 0.5 + c * std::sqrt(1.5) * std::sin(1.5 * ga)));
        const unsigned secCh = at(px, w, sx, sy) & 0xffu;
        CHECK(secCh >= 115u && secCh <= 140u);  // k = 1 half-step dot at ~50% opacity
        // When size > 0.41 * spacing, colliding half-step dots are skipped so the center dot stays full-bright and separated.
        const std::vector<unsigned> big = render("sunflower", w, h, 20.0, 12.0, 1.0);
        const double bc = 20.0 / 1.68;
        const int bx = static_cast<int>(std::lround(w * 0.5 + bc * std::sqrt(0.5) * std::cos(0.5 * ga)));
        const int by = static_cast<int>(std::lround(h * 0.5 + bc * std::sqrt(0.5) * std::sin(0.5 * ga)));
        CHECK((at(big, w, bx, by) & 0xffu) == 0u);  // k = 0 half-step dot would overlap n = 0 (dist 8.4 < 12)
        int litCount = 0;
        for (const unsigned v : px) if (lit(v)) litCount++;
        CHECK(litCount > 80 && litCount < w * h / 4);  // sparse dots, no full-screen glow
    }

    // Penrose tiling: centered 5-fold bilateral symmetry across x = cx, covers corners, legacy "hexagons" matches.
    {
        const int w = 240, h = 180;
        const std::vector<unsigned> px = render("penrose", w, h, 24.0, 4, 1.0);
        const std::vector<unsigned> legacy = render("hexagons", w, h, 24.0, 4, 1.0);
        CHECK(px == legacy);
        CHECK(litNear(px, w, h, w * 0.5, h * 0.5, 1));  // vertex at center
        int asym = 0, total = 0, cornerLit = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const bool a = lit(at(px, w, x, y)), b = lit(at(px, w, w - 1 - x, y));
                if (a) total++;
                if (a != b) asym++;
                if (x < 40 && y < 40 && a) cornerLit++;
            }
        CHECK(total > 500 && total < w * h / 2);
        CHECK(cornerLit > 20);  // reaches corners with no gaps
        CHECK(asym * 20 < total);  // mirror-symmetric across the vertical centerline
    }

    std::printf("%d/%d checks passed\n", g_run - g_fail, g_run);
    return g_fail ? 1 : 0;
}
