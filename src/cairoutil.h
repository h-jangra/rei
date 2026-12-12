#pragma once
// Cairo helpers shared by the shell, the lock screen and the login screen.
#include <cairo.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

inline cairo_t* mkcr(cairo_surface_t* s) {
    static cairo_font_options_t* fo = nullptr;
    if (!fo) {
        fo = cairo_font_options_create();
        cairo_font_options_set_antialias(fo, CAIRO_ANTIALIAS_GRAY);
        cairo_font_options_set_hint_style(fo, CAIRO_HINT_STYLE_SLIGHT);
        cairo_font_options_set_hint_metrics(fo, CAIRO_HINT_METRICS_OFF);
    }
    cairo_t* c = cairo_create(s);
    cairo_set_font_options(c, fo);
    return c;
}
// A fresh image surface can fail (absurd width/height): get_data() is then NULL and stride 0, so writes through it segfault.
inline bool surfOk(cairo_surface_t* s) {
    return s && cairo_surface_status(s) == CAIRO_STATUS_SUCCESS && cairo_image_surface_get_data(s) != nullptr;
}
inline void rrect(cairo_t* cr, double x, double y, double w, double h, double r) {
    r = std::min(r, std::min(w, h) / 2);
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
}
// The picture at path, cover-fitted to w*h (centre-cropped), as an ARGB32 surface.
inline cairo_surface_t* loadCover(const std::string& path, int w, int h) {
    if (path.empty() || w <= 0 || h <= 0) return nullptr;
    int iw = 0, ih = 0;
    if (!gdk_pixbuf_get_file_info(path.c_str(), &iw, &ih) || iw <= 0 || ih <= 0) return nullptr;
    const double scale = std::max(double(w) / iw, double(h) / ih);
    GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_scale(path.c_str(), std::max(w, int(iw * scale + 0.5)), std::max(h, int(ih * scale + 0.5)), FALSE, nullptr);
    if (!pb) return nullptr;
    const int pw = gdk_pixbuf_get_width(pb), ph = gdk_pixbuf_get_height(pb), nch = gdk_pixbuf_get_n_channels(pb), rs = gdk_pixbuf_get_rowstride(pb);
    cairo_surface_t* img = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw, ph);
    if (!surfOk(img)) { cairo_surface_destroy(img); g_object_unref(pb); return nullptr; }
    unsigned char* dst = cairo_image_surface_get_data(img);
    const int drs = cairo_image_surface_get_stride(img);
    const guchar* px = gdk_pixbuf_get_pixels(pb);
    for (int y = 0; y < ph; y++) {
        const guchar* sp = px + y * rs;
        uint32_t* dp = reinterpret_cast<uint32_t*>(dst + y * drs);
        for (int x = 0; x < pw; x++, sp += nch) {
            const uint32_t a = nch == 4 ? sp[3] : 255;
            dp[x] = (a << 24) | ((sp[0] * a / 255) << 16) | ((sp[1] * a / 255) << 8) | (sp[2] * a / 255);
        }
    }
    cairo_surface_mark_dirty(img);
    g_object_unref(pb);
    cairo_surface_t* out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t* cr = mkcr(out);
    cairo_set_source_surface(cr, img, (w - pw) / 2.0, (h - ph) / 2.0);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(img);
    return out;
}
// Sliding-window box blur over an ARGB32 surface (the backdrop recipe: callers shrink first, so this stays cheap).
inline void boxBlurArgb32(cairo_surface_t* s, int radius, int passes) {
    cairo_surface_flush(s);
    const int w = cairo_image_surface_get_width(s), h = cairo_image_surface_get_height(s), stride = cairo_image_surface_get_stride(s);
    auto* px = cairo_image_surface_get_data(s);
    std::vector<uint8_t> line(static_cast<size_t>(std::max(w, h)) * 4);
    const int win = radius * 2 + 1;
    const auto run = [&](int n, auto at) {
        for (int i = 0; i < n; i++) std::memcpy(&line[i * 4], at(i), 4);
        for (int c = 0; c < 4; c++) {
            int sum = 0;
            for (int k = -radius; k <= radius; k++) sum += line[std::clamp(k, 0, n - 1) * 4 + c];
            for (int i = 0; i < n; i++) {
                at(i)[c] = static_cast<uint8_t>(sum / win);
                sum += line[std::min(n - 1, i + radius + 1) * 4 + c] - line[std::max(0, i - radius) * 4 + c];
            }
        }
    };
    for (int pass = 0; pass < passes; pass++) {
        for (int y = 0; y < h; y++) run(w, [&](int i) { return px + y * stride + i * 4; });
        for (int x = 0; x < w; x++) run(h, [&](int i) { return px + i * stride + x * 4; });
    }
    cairo_surface_mark_dirty(s);
}
