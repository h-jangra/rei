#pragma once
// Colour, source and text helpers shared by the lock screen and the login screen.
#include <cairo.h>
#include <pango/pangocairo.h>
#include <string>

struct Color { double r = 0, g = 0, b = 0; };

inline void src(cairo_t* cr, const Color& c, double a = 1) { cairo_set_source_rgba(cr, c.r, c.g, c.b, a); }

struct TextSize { int w = 0, h = 0; double baseline = 0; };
inline TextSize text(cairo_t* cr, const std::string& s, double x, double y, double px, bool bold, const Color& c, double alpha = 1, bool draw = true, double spacingEm = 0) {
    PangoLayout* l = pango_cairo_create_layout(cr);
    PangoFontDescription* d = pango_font_description_from_string(bold ? "Sans Bold" : "Sans");
    pango_font_description_set_absolute_size(d, px * PANGO_SCALE);
    pango_layout_set_font_description(l, d);
    pango_font_description_free(d);
    if (spacingEm != 0) {
        PangoAttrList* attrs = pango_attr_list_new();
        pango_attr_list_insert(attrs, pango_attr_letter_spacing_new(static_cast<int>(spacingEm * px * PANGO_SCALE)));
        pango_layout_set_attributes(l, attrs);
        pango_attr_list_unref(attrs);
    }
    pango_layout_set_text(l, s.c_str(), -1);
    TextSize ts;
    pango_layout_get_pixel_size(l, &ts.w, &ts.h);
    ts.baseline = pango_layout_get_baseline(l) / double(PANGO_SCALE);
    if (draw) {
        src(cr, c, alpha);
        cairo_move_to(cr, x, y);
        pango_cairo_show_layout(cr, l);
    }
    g_object_unref(l);
    return ts;
}
