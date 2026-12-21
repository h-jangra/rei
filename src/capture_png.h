#pragma once

#include <bit>
#include <cairo.h>
#include <cstdio>
#include <cstring>
#include <png.h>
#include <unistd.h>

namespace capturepng {

// Returns nullptr when the caller should use the regular image loader.
inline cairo_surface_t* readPlainRgb(std::FILE* file) {
#if defined(PNG_STDIO_SUPPORTED) && defined(PNG_SIMPLIFIED_READ_BGR_SUPPORTED) && defined(PNG_SIMPLIFIED_READ_AFIRST_SUPPORTED)
    // grim's plain PNGs start with the 8-byte signature, then the 25-byte IHDR
    // chunk. Color metadata precedes IDAT; let GdkPixbuf interpret any such chunks.
    constexpr off_t nextTypeOffset = 8 + 25 + 4; // skip the next chunk's length
    char type[4];
    if (pread(fileno(file), type, sizeof type, nextTypeOffset) != sizeof type ||
        std::memcmp(type, "IDAT", sizeof type) != 0) return nullptr;

    png_image png{};
    png.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_stdio(&png, file) || png.format != PNG_FORMAT_RGB) {
        png_image_free(&png);
        return nullptr;
    }
    cairo_surface_t* shot = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, png.width, png.height);
    png.format = std::endian::native == std::endian::little ? PNG_FORMAT_BGRA : PNG_FORMAT_ARGB;
    const bool ok = cairo_surface_status(shot) == CAIRO_STATUS_SUCCESS &&
        png_image_finish_read(&png, nullptr, cairo_image_surface_get_data(shot), cairo_image_surface_get_stride(shot), nullptr);
    png_image_free(&png);
    if (!ok) {
        cairo_surface_destroy(shot);
        return nullptr;
    }
    cairo_surface_mark_dirty(shot);
    return shot;
#else
    (void)file;
    return nullptr;
#endif
}

} // namespace capturepng
