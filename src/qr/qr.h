// QR codes from text, in process (qrcodegen, no qrencode program): the matrix, a Cairo image of it, and drawing it.
// Shared by the QR card of the shell, the launcher's clipboard QR and Phone Share in Tools.
#pragma once

#include <cairo.h>
#include <cstdint>
#include <string>

#include "qrcodegen.h"

struct QrCode {
    bool ok = false;
    int size = 0;  // modules per side
    uint8_t data[qrcodegen_BUFFER_LEN_MAX];
};

// The smallest QR code that holds the text, at medium error correction (ok is false when the text is too long).
inline QrCode qrEncode(const std::string& text) {
    QrCode q;
    uint8_t temp[qrcodegen_BUFFER_LEN_MAX];
    q.ok = qrcodegen_encodeText(text.c_str(), temp, q.data, qrcodegen_Ecc_MEDIUM,
                               qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true);
    if (q.ok) q.size = qrcodegen_getSize(q.data);
    return q;
}

// The code as an image, dark on white, with a quiet zone: for the clipboard and for PNG files.
inline cairo_surface_t* qrImage(const QrCode& q, int module = 1, int margin = 4) {
    const int side = (q.size + margin * 2) * module;
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, side, side);
    cairo_t* cr = cairo_create(s);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    for (int y = 0; y < q.size; y++)
        for (int x = 0; x < q.size; x++)
            if (qrcodegen_getModule(q.data, x, y)) cairo_rectangle(cr, (margin + x) * module, (margin + y) * module, module, module);
    cairo_fill(cr);
    cairo_destroy(cr);
    return s;
}

// The dark modules in the box, in the current source color (the caller paints the light background first).
inline void qrPaint(cairo_t* cr, const QrCode& q, double x, double y, double side) {
    if (!q.ok) return;
    const double cell = side / q.size;
    cairo_save(cr);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
    for (int my = 0; my < q.size; my++) {
        for (int mx = 0; mx < q.size;) {
            if (!qrcodegen_getModule(q.data, mx, my)) {
                mx++;
                continue;
            }
            int run = 1;  // one rectangle for a run of modules: no seams inside a row
            while (mx + run < q.size && qrcodegen_getModule(q.data, mx + run, my)) run++;
            cairo_rectangle(cr, x + mx * cell, y + my * cell, run * cell, cell);
            mx += run;
        }
    }
    cairo_fill(cr);
    cairo_restore(cr);
}
