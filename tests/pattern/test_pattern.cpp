// The Pattern Wallpaper styles (src/pattern.h): solid paints nothing, dots are yami's dithered corner
// glow under a sparse square grid, honeycomb is the lock screen's even lattice.
#include "../../src/pattern.h"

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
    CHECK(std::string(pattern::kStyles[1]) == "dots");
    CHECK(std::string(pattern::kStyles[2]) == "hexagons");

    // Solid Color: the background alone, nothing drawn over it.
    {
        const std::vector<unsigned> px = render("solid", 60, 60, 20, 4, 1.0);
        bool any = false;
        for (const unsigned v : px) any = any || lit(v);
        CHECK(!any);
    }

    // Dots: a precise square grid (no stagger) of pixel squares over yami's Bayer-dithered corner glow
    // (strongest bottom-right, then top-left).
    {
        const int w = 100;
        const std::vector<unsigned> px = render("dots", w, w, 20, 4, 1.0);
        auto ch = [&](int x, int y) { return at(px, w, x, y) & 0xffu; };
        CHECK(ch(10, 10) > ch(20, 10) && ch(10, 10) > ch(10, 20));  // the dots sit on the grid corners
        CHECK(ch(30, 10) > ch(20, 10) && ch(10, 30) > ch(10, 20));  // a staggered grid would put dots here
        CHECK(ch(96, 96) > ch(40, 40));  // the glow is in the bottom-right corner
        CHECK(ch(4, 4) > ch(40, 40));    // and a weaker one top-left
    }

    // Honeycomb: the lock screen's lattice, centers empty, edges inked.
    {
        const int w = 120, h = 120;
        const double spacing = 30.0, S = spacing / std::sqrt(3.0), R = S * 44.0 / (44.0 + 6.0 / std::sqrt(3.0));
        const double dx = 1.5 * S, halfDy = std::sqrt(3.0) * 0.5 * S;
        const std::vector<unsigned> px = render("hexagons", w, h, spacing, 4, 1.0);
        CHECK(!litNear(px, w, h, 0, 0, 1));  // inside the first hexagon
        CHECK(!litNear(px, w, h, dx, halfDy, 1));  // inside its neighbour (even q + hy)
        CHECK(litNear(px, w, h, 0, std::sqrt(3.0) * 0.5 * R, 2));  // its top edge
        CHECK(litNear(px, w, h, R * 0.75, std::sqrt(3.0) * 0.25 * R, 2));  // its upper-right edge
    }

    std::printf("%d/%d checks passed\n", g_run - g_fail, g_run);
    return g_fail ? 1 : 0;
}
