#include "text.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <harfbuzz/hb-ft.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>

void drawText(ImageBuffer& target, const std::string& text, const std::string& font,
              int size, int x, int baseline, const std::string& alignment, PixelRGBA8 ink) {
    if (size < 1 || size > 4096) throw std::runtime_error("Font size must be 1..4096 pixels");
    if (text.find_first_of("\r\n") != std::string::npos) throw std::runtime_error("Expected single-line text");
    FT_Library library;
    if (FT_Init_FreeType(&library)) throw std::runtime_error("Cannot initialize FreeType");
    std::unique_ptr<FT_LibraryRec_, decltype(&FT_Done_FreeType)> libraryGuard(library, FT_Done_FreeType);
    FT_Face face;
    if (FT_New_Face(library, font.c_str(), 0, &face))
        throw std::runtime_error("Cannot open font: " + font);
    std::unique_ptr<FT_FaceRec_, decltype(&FT_Done_Face)> faceGuard(face, FT_Done_Face);
    if (FT_Set_Pixel_Sizes(face, 0, size)) throw std::runtime_error("Unsupported font size");
    std::unique_ptr<hb_font_t, decltype(&hb_font_destroy)> type(hb_ft_font_create_referenced(face), hb_font_destroy);
    std::unique_ptr<hb_buffer_t, decltype(&hb_buffer_destroy)> buffer(hb_buffer_create(), hb_buffer_destroy);
    hb_buffer_add_utf8(buffer.get(), text.c_str(), -1, 0, -1);
    hb_buffer_guess_segment_properties(buffer.get());
    hb_shape(type.get(), buffer.get(), nullptr, 0);

    unsigned count;
    const auto* glyphs = hb_buffer_get_glyph_infos(buffer.get(), &count);
    const auto* offsets = hb_buffer_get_glyph_positions(buffer.get(), nullptr);
    std::int64_t advance = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (!glyphs[i].codepoint)
            throw std::runtime_error("Missing glyph in " + font + " at UTF-8 byte " + std::to_string(glyphs[i].cluster));
        advance += offsets[i].x_advance;
    }

    // HarfBuzz positions from FreeType use 26.6 fixed-point pixel units.
    std::int64_t pen = std::int64_t(x) * 64;
    if (alignment == "center") pen -= advance / 2;
    else if (alignment == "right") pen -= advance;
    else if (alignment != "left") throw std::runtime_error("Expected left, center or right");

    for (unsigned i = 0; i < count; ++i) {
        if (FT_Load_Glyph(face, glyphs[i].codepoint, FT_LOAD_RENDER | FT_LOAD_NO_BITMAP))
            throw std::runtime_error("Unable to render glyph from " + font);
        auto* glyph = face->glyph;
        const auto& bitmap = glyph->bitmap;
        const auto left = (pen + offsets[i].x_offset) / 64 + glyph->bitmap_left;
        const auto top = std::int64_t(baseline) - glyph->bitmap_top - offsets[i].y_offset / 64;
        pen += offsets[i].x_advance;
        if (!bitmap.width || !bitmap.rows) continue;
        if (bitmap.pixel_mode != FT_PIXEL_MODE_GRAY) throw std::runtime_error("Expected grayscale font outlines");
        for (unsigned j = 0; j < bitmap.rows; ++j) {
            if (top + j < 0 || top + j >= target.height()) continue;
            const auto* row = bitmap.buffer + std::ptrdiff_t(j) * bitmap.pitch;
            for (unsigned k = 0; k < bitmap.width; ++k) {
                if (left + k >= 0 && left + k < target.width())
                    target.paint(left + k, top + j, ink, row[k]);
            }
        }
    }
}
