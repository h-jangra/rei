#include "../../src/capture_png.h"

#include <cstdint>
#include <memory>

#if defined(PNG_STDIO_SUPPORTED) && defined(PNG_SETJMP_SUPPORTED) && defined(PNG_FIXED_POINT_SUPPORTED) && defined(PNG_WRITE_gAMA_SUPPORTED) && \
    defined(PNG_SIMPLIFIED_READ_BGR_SUPPORTED) && defined(PNG_SIMPLIFIED_READ_AFIRST_SUPPORTED)
static bool writeFixture(std::FILE* file, bool linearGamma) {
    png_structp writer = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!writer) return false;
    png_infop info = png_create_info_struct(writer);
    if (!info || setjmp(png_jmpbuf(writer))) {
        png_destroy_write_struct(&writer, &info);
        return false;
    }
    png_init_io(writer, file);
    png_set_IHDR(writer, info, 2, 1, 8, PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    if (linearGamma) png_set_gAMA_fixed(writer, info, 100000);
    png_write_info(writer, info);
    png_byte pixels[] = {0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc};
    png_write_row(writer, pixels);
    png_write_end(writer, info);
    png_destroy_write_struct(&writer, &info);
    std::rewind(file);
    return true;
}

int main() {
    for (bool linearGamma : {false, true}) {
        std::unique_ptr<std::FILE, int (*)(std::FILE*)> file(std::tmpfile(), std::fclose);
        if (!file || !writeFixture(file.get(), linearGamma)) return 1;
        std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> shot(
            capturepng::readPlainRgb(file.get()), &cairo_surface_destroy);
        if (linearGamma) {
            if (shot) { std::fputs("Tagged RGB must use the regular decoder\n", stderr); return 1; }
        } else {
            if (!shot || cairo_image_surface_get_width(shot.get()) != 2 || cairo_image_surface_get_height(shot.get()) != 1) return 1;
            const auto* pixels = reinterpret_cast<const std::uint32_t*>(cairo_image_surface_get_data(shot.get()));
            if (pixels[0] != 0xff123456 || pixels[1] != 0xff789abc) return 1;
        }
    }
    return 0;
}
#else
int main() { return 77; }
#endif
