#include <zgui/text.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <optional>
#include <stdexcept>

#define STB_TRUETYPE_IMPLEMENTATION
#include <stb/stb_truetype.h>

#if ZGUI_HAS_FREETYPE
#include <ft2build.h>
#include FT_FREETYPE_H
#endif

#if ZGUI_HAS_HARFBUZZ
#include <hb.h>
#include <hb-ot.h>
#endif

namespace zgui {
namespace {

bool is_emoji_codepoint(char32_t codepoint) noexcept {
    for (const auto range : emoji_ranges()) {
        if (range_contains(range, codepoint)) {
            return true;
        }
    }
    return false;
}

struct RasterizedGlyph {
    GlyphMetrics metrics;
    std::vector<std::byte> pixels;
};

void place_glyph_pixels(FontAtlas& atlas, GlyphAtlasEntry& entry, std::span<const std::byte> glyph_pixels, std::uint32_t glyph_stride) {
    for (std::uint32_t y = 0; y < entry.height; ++y) {
        for (std::uint32_t x = 0; x < entry.width; ++x) {
            const auto dst = static_cast<std::size_t>(entry.y + y) * atlas.config.width + (entry.x + x);
            const auto src = static_cast<std::size_t>(y) * glyph_stride + x;
            atlas.pixels[dst] = src < glyph_pixels.size() ? glyph_pixels[src] : std::byte {0};
        }
    }
}

std::vector<std::byte> make_placeholder_glyph_pixels(GlyphMetrics metrics, char32_t codepoint) {
    std::vector<std::byte> pixels(static_cast<std::size_t>(metrics.width) * metrics.height, std::byte {0});
    if (metrics.width == 0 || metrics.height == 0) {
        return pixels;
    }

    const auto set = [&](std::uint32_t x, std::uint32_t y, unsigned char alpha) {
        if (x < metrics.width && y < metrics.height) {
            pixels[static_cast<std::size_t>(y) * metrics.width + x] = std::byte {alpha};
        }
    };

    for (std::uint32_t y = 0; y < metrics.height; ++y) {
        for (std::uint32_t x = 0; x < metrics.width; ++x) {
            const bool border = x == 0 || y == 0 || x + 1 == metrics.width || y + 1 == metrics.height;
            const bool diagonal = x == y || x + y + 1 == metrics.width;
            const bool emoji_face = is_emoji_codepoint(codepoint)
                && ((x == metrics.width / 3 && y == metrics.height / 3)
                    || (x == (metrics.width * 2) / 3 && y == metrics.height / 3)
                    || (y == (metrics.height * 2) / 3 && x > metrics.width / 3 && x < (metrics.width * 2) / 3));
            if (border || diagonal || emoji_face) {
                set(x, y, 230);
            }
        }
    }
    return pixels;
}

void append_cache_key(std::string& key, const FontFallbackChain& chain, std::string_view text) {
    key.append(text);
    key.push_back('\0');
    for (const auto& font : chain.fonts) {
        key.append(font.path);
        key.push_back('\0');
        key.append(std::to_string(static_cast<int>(font.role)));
        key.push_back(':');
        key.append(std::to_string(font.size_px));
        key.push_back(':');
        for (const auto range : font.ranges) {
            key.append(std::to_string(static_cast<std::uint32_t>(range.first)));
            key.push_back('-');
            key.append(std::to_string(static_cast<std::uint32_t>(range.last)));
            key.push_back(',');
        }
        key.push_back('\0');
    }
}

void append_stb_pair_adjustments(FontAtlas& atlas, const FontBook& book) {
    for (std::size_t font_index = 0; font_index < book.font_count(); ++font_index) {
        const auto& loaded = book.font(font_index);
        if (loaded.bytes.empty()) {
            continue;
        }

        const auto* bytes = reinterpret_cast<const unsigned char*>(loaded.bytes.data());
        const int offset = stbtt_GetFontOffsetForIndex(bytes, 0);
        if (offset < 0) {
            continue;
        }

        stbtt_fontinfo font {};
        if (stbtt_InitFont(&font, bytes, offset) == 0) {
            continue;
        }

        const float scale = stbtt_ScaleForPixelHeight(&font, std::max(1.0f, loaded.source.size_px));
        for (const auto& left : atlas.entries) {
            if (left.glyph.font_index != font_index || left.glyph.glyph_id != 0u || left.glyph.codepoint == 0) {
                continue;
            }
            for (const auto& right : atlas.entries) {
                if (right.glyph.font_index != font_index || right.glyph.glyph_id != 0u || right.glyph.codepoint == 0) {
                    continue;
                }
                const int kern = stbtt_GetCodepointKernAdvance(&font, static_cast<int>(left.glyph.codepoint), static_cast<int>(right.glyph.codepoint));
                const float advance = static_cast<float>(kern) * scale;
                if (std::abs(advance) > 0.01f) {
                    atlas.pair_adjustments.push_back({
                        .left = left.glyph,
                        .right = right.glyph,
                        .advance_x = advance,
                    });
                }
            }
        }
    }
}

char32_t glyph_display_codepoint(GlyphKey glyph) noexcept {
    return glyph.codepoint != 0 ? glyph.codepoint : static_cast<char32_t>(glyph.glyph_id);
}

std::optional<RasterizedGlyph> rasterize_stb_glyph(const LoadedFont& loaded, GlyphKey glyph) {
    if (loaded.bytes.empty()) {
        return std::nullopt;
    }

    const auto* bytes = reinterpret_cast<const unsigned char*>(loaded.bytes.data());
    const int offset = stbtt_GetFontOffsetForIndex(bytes, 0);
    if (offset < 0) {
        return std::nullopt;
    }

    stbtt_fontinfo font {};
    if (stbtt_InitFont(&font, bytes, offset) == 0) {
        return std::nullopt;
    }

    const int glyph_index = glyph.glyph_id != 0u ? static_cast<int>(glyph.glyph_id) : stbtt_FindGlyphIndex(&font, static_cast<int>(glyph.codepoint));
    if (glyph_index == 0) {
        return std::nullopt;
    }

    const float pixel_height = std::max(1.0f, loaded.source.size_px);
    const float scale = stbtt_ScaleForPixelHeight(&font, pixel_height);
    int advance = 0;
    int left_bearing = 0;
    stbtt_GetGlyphHMetrics(&font, glyph_index, &advance, &left_bearing);

    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
    stbtt_GetGlyphBitmapBox(&font, glyph_index, scale, scale, &x0, &y0, &x1, &y1);
    const auto width = static_cast<std::uint32_t>(std::max(0, x1 - x0));
    const auto height = static_cast<std::uint32_t>(std::max(0, y1 - y0));
    if (width == 0 || height == 0) {
        return RasterizedGlyph {
            .metrics = {
                .advance_x = std::max(1.0f, static_cast<float>(advance) * scale),
                .bearing_x = static_cast<float>(left_bearing) * scale,
                .bearing_y = static_cast<float>(-y0),
                .width = 0,
                .height = 0,
            },
            .pixels = {},
        };
    }

    std::vector<unsigned char> alpha(static_cast<std::size_t>(width) * height, 0u);
    stbtt_MakeGlyphBitmap(&font, alpha.data(), static_cast<int>(width), static_cast<int>(height), static_cast<int>(width), scale, scale, glyph_index);

    std::vector<std::byte> pixels(alpha.size(), std::byte {0});
    for (std::size_t index = 0; index < alpha.size(); ++index) {
        pixels[index] = std::byte {alpha[index]};
    }

    return RasterizedGlyph {
        .metrics = {
            .advance_x = std::max(1.0f, static_cast<float>(advance) * scale),
            .bearing_x = static_cast<float>(left_bearing) * scale,
            .bearing_y = static_cast<float>(-y0),
            .width = width,
            .height = height,
        },
        .pixels = std::move(pixels),
    };
}

FontAtlas build_stb_font_atlas(const FontBook& book, std::span<const GlyphKey> glyphs, FontAtlasConfig config) {
    FontAtlas atlas;
    atlas.config = config;
    atlas.pixels.assign(static_cast<std::size_t>(config.width) * static_cast<std::size_t>(config.height), std::byte {0});

    std::uint32_t cursor_x = config.padding;
    std::uint32_t cursor_y = config.padding;
    std::uint32_t row_height = 0;

    for (const auto glyph : glyphs) {
        if (glyph.font_index >= book.font_count()) {
            continue;
        }

        const auto& loaded = book.font(glyph.font_index);
        GlyphMetrics metrics = estimate_glyph_metrics(loaded.source, glyph.codepoint);
        std::vector<std::byte> glyph_pixels;
        if (const auto stb = rasterize_stb_glyph(loaded, glyph); stb.has_value() && !stb->pixels.empty()) {
            metrics = stb->metrics;
            glyph_pixels = stb->pixels;
        }

        if (glyph_pixels.empty() && (loaded.source.role == FontRole::emoji || loaded.source.role == FontRole::icon || is_emoji_codepoint(glyph_display_codepoint(glyph)))) {
            metrics.width = std::max<std::uint32_t>(metrics.width, static_cast<std::uint32_t>(std::max(12.0f, loaded.source.size_px * 0.9f)));
            metrics.height = std::max<std::uint32_t>(metrics.height, static_cast<std::uint32_t>(std::max(12.0f, loaded.source.size_px * 0.9f)));
            metrics.advance_x = static_cast<float>(metrics.width) + 2.0f;
            metrics.bearing_y = static_cast<float>(metrics.height);
            glyph_pixels = make_placeholder_glyph_pixels(metrics, glyph_display_codepoint(glyph));
        }

        if (glyph_pixels.empty() || metrics.width == 0 || metrics.height == 0) {
            continue;
        }

        const std::uint32_t packed_width = metrics.width + config.padding * 2;
        const std::uint32_t packed_height = metrics.height + config.padding * 2;
        if (cursor_x + packed_width > config.width) {
            cursor_x = config.padding;
            cursor_y += row_height + config.padding;
            row_height = 0;
        }
        if (cursor_y + packed_height > config.height) {
            break;
        }

        GlyphAtlasEntry entry;
        entry.glyph = glyph;
        entry.x = cursor_x + config.padding;
        entry.y = cursor_y + config.padding;
        entry.width = metrics.width;
        entry.height = metrics.height;
        entry.metrics = metrics;
        atlas.entries.push_back(entry);
        place_glyph_pixels(atlas, atlas.entries.back(), glyph_pixels, metrics.width);
        cursor_x += packed_width + config.padding;
        row_height = std::max(row_height, packed_height);
    }

    if (atlas.entries.empty() && !glyphs.empty()) {
        return build_placeholder_font_atlas(book, glyphs, config);
    }
    append_stb_pair_adjustments(atlas, book);
    return atlas;
}

} // namespace

std::size_t utf8_codepoint_count(std::string_view text) noexcept {
    std::size_t count = 0;
    for (const unsigned char ch : text) {
        if ((ch & 0xC0u) != 0x80u) {
            ++count;
        }
    }
    return count;
}

const std::vector<GlyphRunItem>& GlyphRunCache::get(const FontFallbackChain& chain, std::string_view text) {
    std::string key;
    key.reserve(text.size() + chain.fonts.size() * 48u);
    append_cache_key(key, chain, text);

    const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& entry) {
        return entry.key == key;
    });
    if (found != entries_.end()) {
        return found->run;
    }

    entries_.push_back({
        .key = std::move(key),
        .run = build_glyph_run(chain, text),
    });
    return entries_.back().run;
}

void GlyphRunCache::clear() noexcept {
    entries_.clear();
}

std::size_t GlyphRunCache::size() const noexcept {
    return entries_.size();
}

std::vector<DecodedCodepoint> decode_utf8(std::string_view text) {
    std::vector<DecodedCodepoint> result;
    for (std::size_t offset = 0; offset < text.size();) {
        const auto byte0 = static_cast<unsigned char>(text[offset]);
        DecodedCodepoint decoded;
        decoded.offset = offset;

        if (byte0 < 0x80) {
            decoded.codepoint = byte0;
            decoded.length = 1;
            decoded.valid = true;
        } else if ((byte0 & 0xE0u) == 0xC0u && offset + 1 < text.size()) {
            const auto byte1 = static_cast<unsigned char>(text[offset + 1]);
            decoded.codepoint = static_cast<char32_t>(((byte0 & 0x1Fu) << 6u) | (byte1 & 0x3Fu));
            decoded.length = 2;
            decoded.valid = (byte1 & 0xC0u) == 0x80u && decoded.codepoint >= 0x80;
        } else if ((byte0 & 0xF0u) == 0xE0u && offset + 2 < text.size()) {
            const auto byte1 = static_cast<unsigned char>(text[offset + 1]);
            const auto byte2 = static_cast<unsigned char>(text[offset + 2]);
            decoded.codepoint = static_cast<char32_t>(((byte0 & 0x0Fu) << 12u) | ((byte1 & 0x3Fu) << 6u) | (byte2 & 0x3Fu));
            decoded.length = 3;
            decoded.valid = (byte1 & 0xC0u) == 0x80u && (byte2 & 0xC0u) == 0x80u && decoded.codepoint >= 0x800;
        } else if ((byte0 & 0xF8u) == 0xF0u && offset + 3 < text.size()) {
            const auto byte1 = static_cast<unsigned char>(text[offset + 1]);
            const auto byte2 = static_cast<unsigned char>(text[offset + 2]);
            const auto byte3 = static_cast<unsigned char>(text[offset + 3]);
            decoded.codepoint = static_cast<char32_t>(((byte0 & 0x07u) << 18u) | ((byte1 & 0x3Fu) << 12u) | ((byte2 & 0x3Fu) << 6u) | (byte3 & 0x3Fu));
            decoded.length = 4;
            decoded.valid = (byte1 & 0xC0u) == 0x80u && (byte2 & 0xC0u) == 0x80u && (byte3 & 0xC0u) == 0x80u && decoded.codepoint >= 0x10000 && decoded.codepoint <= 0x10FFFF;
        } else {
            decoded.codepoint = 0xFFFD;
            decoded.length = 1;
            decoded.valid = false;
        }

        if (!decoded.valid) {
            decoded.codepoint = 0xFFFD;
            decoded.length = std::max<std::size_t>(1, decoded.length);
        }
        result.push_back(decoded);
        offset += decoded.length;
    }
    return result;
}

std::vector<GlyphRunItem> build_glyph_run(const FontFallbackChain& chain, std::string_view text) {
    std::vector<GlyphRunItem> run;
    for (const auto& decoded : decode_utf8(text)) {
        const auto font_index = find_font_for_codepoint(chain, decoded.codepoint);
        run.push_back({
            .glyph = GlyphKey {
                .font_index = font_index.value_or(0),
                .codepoint = decoded.codepoint,
            },
            .byte_offset = decoded.offset,
            .byte_length = decoded.length,
            .missing = !font_index.has_value() || !decoded.valid,
        });
    }
    return run;
}

ShapedText shape_text(const FontBook& book, std::size_t font_index, std::string_view text) {
    ShapedText shaped;
    if (font_index >= book.font_count() || text.empty()) {
        return shaped;
    }

    const auto& loaded = book.font(font_index);
#if ZGUI_HAS_HARFBUZZ
    if (!loaded.bytes.empty()) {
        hb_blob_t* blob = hb_blob_create(
            reinterpret_cast<const char*>(loaded.bytes.data()),
            static_cast<unsigned int>(loaded.bytes.size()),
            HB_MEMORY_MODE_READONLY,
            nullptr,
            nullptr);
        hb_face_t* face = hb_face_create(blob, 0);
        if (hb_face_get_glyph_count(face) > 0u) {
            hb_font_t* font = hb_font_create(face);
            const int scale = static_cast<int>(std::max(1.0f, loaded.source.size_px) * 64.0f);
            hb_font_set_scale(font, scale, scale);
            hb_ot_font_set_funcs(font);

            hb_buffer_t* buffer = hb_buffer_create();
            hb_buffer_add_utf8(buffer, text.data(), static_cast<int>(text.size()), 0, static_cast<int>(text.size()));
            hb_buffer_guess_segment_properties(buffer);
            hb_shape(font, buffer, nullptr, 0);

            unsigned int glyph_count = 0;
            const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buffer, &glyph_count);
            const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(buffer, &glyph_count);
            shaped.glyphs.reserve(glyph_count);
            for (unsigned int index = 0; index < glyph_count; ++index) {
                shaped.glyphs.push_back({
                    .font_index = font_index,
                    .glyph_id = infos[index].codepoint,
                    .codepoint = 0,
                    .cluster = infos[index].cluster,
                    .advance_x = static_cast<float>(positions[index].x_advance) / 64.0f,
                    .offset_x = static_cast<float>(positions[index].x_offset) / 64.0f,
                    .offset_y = static_cast<float>(positions[index].y_offset) / 64.0f,
                });
            }
            shaped.used_harfbuzz = true;

            hb_buffer_destroy(buffer);
            hb_font_destroy(font);
        }

        hb_face_destroy(face);
        hb_blob_destroy(blob);
        if (shaped.used_harfbuzz) {
            return shaped;
        }
    }
#endif

    for (const auto& decoded : decode_utf8(text)) {
        const auto metrics = estimate_glyph_metrics(loaded.source, decoded.codepoint);
        shaped.glyphs.push_back({
            .font_index = font_index,
            .glyph_id = static_cast<std::uint32_t>(decoded.valid ? decoded.codepoint : U'?'),
            .codepoint = decoded.valid ? decoded.codepoint : U'?',
            .cluster = decoded.offset,
            .advance_x = metrics.advance_x,
            .offset_x = 0.0f,
            .offset_y = 0.0f,
        });
    }
    return shaped;
}

ShapedText shape_text(const FontBook& book, std::string_view text) {
    ShapedText shaped;
    if (book.font_count() == 0u || text.empty()) {
        return shaped;
    }

    const auto decoded = decode_utf8(text);
    std::size_t segment_begin = 0;
    std::size_t segment_end = 0;
    std::size_t segment_font = 0;
    bool has_segment = false;

    const auto flush_segment = [&] {
        if (!has_segment || segment_end <= segment_begin) {
            return;
        }
        auto segment = shape_text(book, segment_font, text.substr(segment_begin, segment_end - segment_begin));
        for (auto& glyph : segment.glyphs) {
            glyph.cluster += segment_begin;
            shaped.glyphs.push_back(glyph);
        }
        shaped.used_harfbuzz = shaped.used_harfbuzz || segment.used_harfbuzz;
    };

    for (const auto& codepoint : decoded) {
        const auto font_index = book.find_font(codepoint.codepoint).value_or(0u);
        if (!has_segment) {
            segment_begin = codepoint.offset;
            segment_end = codepoint.offset + codepoint.length;
            segment_font = font_index;
            has_segment = true;
            continue;
        }
        if (font_index != segment_font) {
            flush_segment();
            segment_begin = codepoint.offset;
            segment_font = font_index;
        }
        segment_end = codepoint.offset + codepoint.length;
    }
    flush_segment();
    return shaped;
}

std::vector<GlyphKey> unique_glyphs(std::span<const GlyphRunItem> run) {
    std::vector<GlyphKey> glyphs;
    for (const auto& item : run) {
        if (item.missing) {
            continue;
        }
        if (std::find(glyphs.begin(), glyphs.end(), item.glyph) == glyphs.end()) {
            glyphs.push_back(item.glyph);
        }
    }
    return glyphs;
}

std::vector<GlyphKey> shaped_glyph_keys(std::span<const ShapedGlyph> glyphs) {
    std::vector<GlyphKey> keys;
    for (const auto& glyph : glyphs) {
        GlyphKey key {
            .font_index = glyph.font_index,
            .codepoint = glyph.codepoint,
            .glyph_id = glyph.glyph_id,
        };
        if (std::find(keys.begin(), keys.end(), key) == keys.end()) {
            keys.push_back(key);
        }
    }
    return keys;
}

GlyphMetrics estimate_glyph_metrics(const FontSource& source, char32_t codepoint) noexcept {
    const float size = std::max(1.0f, source.size_px);
    const bool wide = codepoint >= 0x1100 && (codepoint <= 0x11FF || codepoint >= 0x1F000);
    const auto width = static_cast<std::uint32_t>(std::max(1.0f, size * (wide ? 0.95f : 0.58f)));
    const auto height = static_cast<std::uint32_t>(std::max(1.0f, size));
    return {
        .advance_x = static_cast<float>(width) + std::max(1.0f, size * 0.12f),
        .bearing_x = 0.0f,
        .bearing_y = static_cast<float>(height),
        .width = width,
        .height = height,
    };
}

FontAtlas build_font_atlas(const FontBook& book, std::span<const GlyphKey> glyphs, FontAtlasConfig config) {
#if ZGUI_HAS_FREETYPE
    FontAtlas atlas;
    atlas.config = config;
    atlas.pixels.assign(static_cast<std::size_t>(config.width) * static_cast<std::size_t>(config.height), std::byte {0});

    FT_Library library = nullptr;
    if (FT_Init_FreeType(&library) != 0) {
        return build_stb_font_atlas(book, glyphs, config);
    }

    std::uint32_t cursor_x = config.padding;
    std::uint32_t cursor_y = config.padding;
    std::uint32_t row_height = 0;

    for (const auto glyph : glyphs) {
        if (glyph.font_index >= book.font_count()) {
            continue;
        }
        const auto& loaded = book.font(glyph.font_index);
        GlyphMetrics metrics = estimate_glyph_metrics(loaded.source, glyph_display_codepoint(glyph));
        std::vector<std::byte> glyph_pixels;

        FT_Face face = nullptr;
        const auto* bytes = reinterpret_cast<const FT_Byte*>(loaded.bytes.data());
        if (FT_New_Memory_Face(library, bytes, static_cast<FT_Long>(loaded.bytes.size()), 0, &face) == 0) {
            if (FT_HAS_FIXED_SIZES(face) && face->num_fixed_sizes > 0) {
                FT_Int best = 0;
                FT_Pos best_distance = std::numeric_limits<FT_Pos>::max();
                const auto target = static_cast<FT_Pos>(std::max(1.0f, loaded.source.size_px) * 64.0f);
                for (FT_Int index = 0; index < face->num_fixed_sizes; ++index) {
                    const auto distance = std::abs(face->available_sizes[index].y_ppem - target);
                    if (distance < best_distance) {
                        best_distance = distance;
                        best = index;
                    }
                }
                FT_Select_Size(face, best);
            } else {
                FT_Set_Pixel_Sizes(face, 0, static_cast<FT_UInt>(std::max(1.0f, loaded.source.size_px)));
            }

            const auto glyph_index = glyph.glyph_id != 0u ? static_cast<FT_UInt>(glyph.glyph_id) : FT_Get_Char_Index(face, static_cast<FT_ULong>(glyph.codepoint));
            if (glyph_index != 0 && FT_Load_Glyph(face, glyph_index, FT_LOAD_RENDER | FT_LOAD_COLOR) == 0) {
                const auto& bitmap = face->glyph->bitmap;
                const auto width = static_cast<std::uint32_t>(bitmap.width);
                const auto height = static_cast<std::uint32_t>(bitmap.rows);
                glyph_pixels.assign(static_cast<std::size_t>(width) * height, std::byte {0});
                const auto pitch = static_cast<std::size_t>(std::abs(bitmap.pitch));
                if (bitmap.pixel_mode == FT_PIXEL_MODE_GRAY) {
                    for (std::uint32_t y = 0; y < height; ++y) {
                        for (std::uint32_t x = 0; x < width; ++x) {
                            const auto src = static_cast<std::size_t>(y) * pitch + x;
                            glyph_pixels[static_cast<std::size_t>(y) * width + x] = std::byte {bitmap.buffer[src]};
                        }
                    }
                } else if (bitmap.pixel_mode == FT_PIXEL_MODE_MONO) {
                    for (std::uint32_t y = 0; y < height; ++y) {
                        for (std::uint32_t x = 0; x < width; ++x) {
                            const auto byte = bitmap.buffer[static_cast<std::size_t>(y) * pitch + x / 8u];
                            const bool set = (byte & (0x80u >> (x % 8u))) != 0;
                            glyph_pixels[static_cast<std::size_t>(y) * width + x] = std::byte {static_cast<unsigned char>(set ? 255 : 0)};
                        }
                    }
                } else if (bitmap.pixel_mode == FT_PIXEL_MODE_BGRA) {
                    for (std::uint32_t y = 0; y < height; ++y) {
                        for (std::uint32_t x = 0; x < width; ++x) {
                            const auto src = static_cast<std::size_t>(y) * pitch + static_cast<std::size_t>(x) * 4u;
                            const auto alpha = bitmap.buffer[src + 3u];
                            glyph_pixels[static_cast<std::size_t>(y) * width + x] = std::byte {alpha};
                        }
                    }
                } else {
                    glyph_pixels.clear();
                }

                if (!glyph_pixels.empty()) {
                    metrics = {
                        .advance_x = static_cast<float>(face->glyph->advance.x) / 64.0f,
                        .bearing_x = static_cast<float>(face->glyph->bitmap_left),
                        .bearing_y = static_cast<float>(face->glyph->bitmap_top),
                        .width = width,
                        .height = height,
                    };
                }
            }
            FT_Done_Face(face);
        }

        if (glyph_pixels.empty()) {
            if (const auto stb = rasterize_stb_glyph(loaded, glyph); stb.has_value() && !stb->pixels.empty()) {
                metrics = stb->metrics;
                glyph_pixels = stb->pixels;
            }
        }

        if (glyph_pixels.empty() && (loaded.source.role == FontRole::emoji || loaded.source.role == FontRole::icon || is_emoji_codepoint(glyph_display_codepoint(glyph)))) {
            metrics = estimate_glyph_metrics(loaded.source, glyph_display_codepoint(glyph));
            metrics.width = std::max<std::uint32_t>(metrics.width, static_cast<std::uint32_t>(std::max(12.0f, loaded.source.size_px * 0.9f)));
            metrics.height = std::max<std::uint32_t>(metrics.height, static_cast<std::uint32_t>(std::max(12.0f, loaded.source.size_px * 0.9f)));
            metrics.advance_x = static_cast<float>(metrics.width) + 2.0f;
            metrics.bearing_y = static_cast<float>(metrics.height);
            glyph_pixels = make_placeholder_glyph_pixels(metrics, glyph_display_codepoint(glyph));
        }

        if (glyph_pixels.empty() || metrics.width == 0 || metrics.height == 0) {
            continue;
        }

        const std::uint32_t packed_width = metrics.width + config.padding * 2;
        const std::uint32_t packed_height = metrics.height + config.padding * 2;
        if (cursor_x + packed_width > config.width) {
            cursor_x = config.padding;
            cursor_y += row_height + config.padding;
            row_height = 0;
        }
        if (cursor_y + packed_height > config.height) {
            break;
        }

        GlyphAtlasEntry entry;
        entry.glyph = glyph;
        entry.x = cursor_x + config.padding;
        entry.y = cursor_y + config.padding;
        entry.width = metrics.width;
        entry.height = metrics.height;
        entry.metrics = metrics;

        atlas.entries.push_back(entry);
        place_glyph_pixels(atlas, atlas.entries.back(), glyph_pixels, metrics.width);
        cursor_x += packed_width + config.padding;
        row_height = std::max(row_height, packed_height);
    }

    FT_Done_FreeType(library);
    if (atlas.entries.empty() && !glyphs.empty()) {
        return build_placeholder_font_atlas(book, glyphs, config);
    }
    append_stb_pair_adjustments(atlas, book);
    return atlas;
#else
    return build_stb_font_atlas(book, glyphs, config);
#endif
}

FontAtlas build_placeholder_font_atlas(const FontBook& book, std::span<const GlyphKey> glyphs, FontAtlasConfig config) {
    FontAtlas atlas;
    atlas.config = config;
    atlas.pixels.assign(static_cast<std::size_t>(config.width) * static_cast<std::size_t>(config.height), std::byte {0});

    std::uint32_t cursor_x = config.padding;
    std::uint32_t cursor_y = config.padding;
    std::uint32_t row_height = 0;

    for (const auto glyph : glyphs) {
        if (glyph.font_index >= book.font_count()) {
            continue;
        }
        const auto& source = book.font(glyph.font_index).source;
        const auto metrics = estimate_glyph_metrics(source, glyph_display_codepoint(glyph));
        const std::uint32_t packed_width = metrics.width + config.padding * 2;
        const std::uint32_t packed_height = metrics.height + config.padding * 2;

        if (cursor_x + packed_width > config.width) {
            cursor_x = config.padding;
            cursor_y += row_height + config.padding;
            row_height = 0;
        }
        if (cursor_y + packed_height > config.height) {
            break;
        }

        GlyphAtlasEntry entry;
        entry.glyph = glyph;
        entry.x = cursor_x + config.padding;
        entry.y = cursor_y + config.padding;
        entry.width = metrics.width;
        entry.height = metrics.height;
        entry.metrics = metrics;
        atlas.entries.push_back(entry);

        for (std::uint32_t y = 0; y < metrics.height; ++y) {
            for (std::uint32_t x = 0; x < metrics.width; ++x) {
                const bool border = x == 0 || y == 0 || x + 1 == metrics.width || y + 1 == metrics.height;
                const bool mark = ((x + y + static_cast<std::uint32_t>(glyph_display_codepoint(glyph))) % 7u) == 0u;
                const auto index = static_cast<std::size_t>(entry.y + y) * config.width + (entry.x + x);
                atlas.pixels[index] = std::byte {static_cast<unsigned char>(border || mark ? 220 : 64)};
            }
        }

        cursor_x += packed_width + config.padding;
        row_height = std::max(row_height, packed_height);
    }
    return atlas;
}

const GlyphAtlasEntry* find_atlas_entry(const FontAtlas& atlas, GlyphKey glyph) noexcept {
    const auto found = std::find_if(atlas.entries.begin(), atlas.entries.end(), [&](const GlyphAtlasEntry& entry) {
        return entry.glyph == glyph;
    });
    return found == atlas.entries.end() ? nullptr : &*found;
}

float glyph_pair_adjustment(const FontAtlas& atlas, GlyphKey left, GlyphKey right) noexcept {
    const auto found = std::find_if(atlas.pair_adjustments.begin(), atlas.pair_adjustments.end(), [&](const GlyphPairAdjustment& adjustment) {
        return adjustment.left == left && adjustment.right == right;
    });
    return found == atlas.pair_adjustments.end() ? 0.0f : found->advance_x;
}

float glyph_advance(const FontAtlas& atlas, const GlyphRunItem& item, float fallback_advance) {
    if (item.missing) {
        return fallback_advance;
    }
    const auto* entry = find_atlas_entry(atlas, item.glyph);
    return entry != nullptr ? std::max(1.0f, entry->metrics.advance_x) : fallback_advance;
}

TextMetrics measure_text(const FontAtlas& atlas, std::span<const GlyphRunItem> run, float line_height) {
    const float resolved_line_height = std::max(1.0f, line_height);
    float line_width = 0.0f;
    float max_width = 0.0f;
    float height = resolved_line_height;
    std::optional<GlyphKey> previous_glyph;

    for (const auto& item : run) {
        if (item.glyph.codepoint == U'\n') {
            max_width = std::max(max_width, line_width);
            line_width = 0.0f;
            height += resolved_line_height;
            previous_glyph.reset();
            continue;
        }

        if (previous_glyph.has_value()) {
            line_width += glyph_pair_adjustment(atlas, *previous_glyph, item.glyph);
        }
        line_width += glyph_advance(atlas, item, resolved_line_height * 0.5f);
        previous_glyph = item.missing ? std::optional<GlyphKey> {} : std::optional<GlyphKey> {item.glyph};
    }

    return {
        .width = std::max(max_width, line_width),
        .height = run.empty() ? 0.0f : height,
    };
}

std::vector<WrappedLine> wrap_text(const FontAtlas& atlas, std::span<const GlyphRunItem> run, std::string_view text, float max_width) {
    std::vector<WrappedLine> lines;
    if (text.empty()) {
        return lines;
    }
    const float resolved_max_width = std::max(1.0f, max_width);
    const float fallback_advance = 7.0f;

    std::size_t line_start_byte = 0;
    std::size_t line_start_item = 0;
    std::size_t index = 0;
    float line_width = 0.0f;
    std::size_t last_space_byte = std::string_view::npos;
    std::size_t last_space_next_byte = 0;
    std::size_t last_space_next_item = 0;
    std::optional<GlyphKey> previous_glyph;

    while (index < run.size()) {
        const auto& item = run[index];
        if (item.glyph.codepoint == U'\n') {
            lines.push_back({line_start_byte, item.byte_offset - line_start_byte});
            line_start_byte = item.byte_offset + item.byte_length;
            line_start_item = index + 1u;
            line_width = 0.0f;
            last_space_byte = std::string_view::npos;
            previous_glyph.reset();
            ++index;
            continue;
        }

        const float adjustment = previous_glyph.has_value() ? glyph_pair_adjustment(atlas, *previous_glyph, item.glyph) : 0.0f;
        const float advance = adjustment + glyph_advance(atlas, item, fallback_advance);
        if (line_width + advance > resolved_max_width && line_start_byte < item.byte_offset) {
            if (last_space_byte != std::string_view::npos && last_space_byte >= line_start_byte) {
                lines.push_back({line_start_byte, last_space_byte - line_start_byte});
                line_start_byte = last_space_next_byte;
                line_start_item = last_space_next_item;
                index = line_start_item;
            } else {
                lines.push_back({line_start_byte, item.byte_offset - line_start_byte});
                line_start_byte = item.byte_offset;
                line_start_item = index;
            }
            line_width = 0.0f;
            last_space_byte = std::string_view::npos;
            previous_glyph.reset();
            continue;
        }

        if (item.glyph.codepoint == U' ' || item.glyph.codepoint == U'\t') {
            last_space_byte = item.byte_offset;
            last_space_next_byte = item.byte_offset + item.byte_length;
            last_space_next_item = index + 1u;
        }
        line_width += advance;
        previous_glyph = item.missing ? std::optional<GlyphKey> {} : std::optional<GlyphKey> {item.glyph};
        ++index;
    }

    if (line_start_byte <= text.size()) {
        lines.push_back({line_start_byte, text.size() - line_start_byte});
    }
    return lines;
}

TextMetrics measure_wrapped_text(const FontAtlas& atlas, std::span<const GlyphRunItem> run, std::string_view text, float max_width, float line_height) {
    const auto lines = wrap_text(atlas, run, text, max_width);
    const float resolved_line_height = std::max(1.0f, line_height);
    float width = 0.0f;
    for (const auto& line : lines) {
        float line_width = 0.0f;
        const auto line_end = line.offset + line.length;
        std::optional<GlyphKey> previous_glyph;
        for (const auto& item : run) {
            if (item.byte_offset < line.offset || item.byte_offset >= line_end || item.glyph.codepoint == U'\n') {
                continue;
            }
            if (previous_glyph.has_value()) {
                line_width += glyph_pair_adjustment(atlas, *previous_glyph, item.glyph);
            }
            line_width += glyph_advance(atlas, item, resolved_line_height * 0.5f);
            previous_glyph = item.missing ? std::optional<GlyphKey> {} : std::optional<GlyphKey> {item.glyph};
        }
        width = std::max(width, line_width);
    }
    return {
        .width = width,
        .height = lines.empty() ? 0.0f : static_cast<float>(lines.size()) * resolved_line_height,
    };
}

std::string ellipsize_text(const FontAtlas& atlas, std::span<const GlyphRunItem> run, std::string_view text, float max_width) {
    if (max_width <= 0.0f || text.empty()) {
        return {};
    }
    constexpr std::string_view ellipsis = "...";
    const auto full = measure_text(atlas, run, 1.0f);
    if (full.width <= max_width) {
        return std::string(text);
    }

    const auto decoded_ellipsis = decode_utf8(ellipsis);
    std::vector<GlyphRunItem> ellipsis_run;
    ellipsis_run.reserve(decoded_ellipsis.size());
    for (const auto& decoded : decoded_ellipsis) {
        ellipsis_run.push_back({
            .glyph = GlyphKey {.font_index = run.empty() ? 0u : run.front().glyph.font_index, .codepoint = decoded.codepoint},
            .byte_offset = decoded.offset,
            .byte_length = decoded.length,
            .missing = false,
        });
    }
    const float ellipsis_width = measure_text(atlas, ellipsis_run, 1.0f).width;
    if (ellipsis_width > max_width) {
        return {};
    }

    float width = 0.0f;
    std::size_t byte_end = 0;
    std::optional<GlyphKey> previous_glyph;
    for (const auto& item : run) {
        if (item.glyph.codepoint == U'\n') {
            break;
        }
        const float advance = (previous_glyph.has_value() ? glyph_pair_adjustment(atlas, *previous_glyph, item.glyph) : 0.0f) + glyph_advance(atlas, item, 0.5f);
        if (width + advance + ellipsis_width > max_width) {
            break;
        }
        width += advance;
        byte_end = item.byte_offset + item.byte_length;
        previous_glyph = item.missing ? std::optional<GlyphKey> {} : std::optional<GlyphKey> {item.glyph};
    }

    std::string result(text.substr(0, byte_end));
    result += ellipsis;
    return result;
}

TextMetrics measure_shaped_text(std::span<const ShapedGlyph> glyphs, float line_height) {
    float width = 0.0f;
    for (const auto& glyph : glyphs) {
        width += std::max(1.0f, glyph.advance_x);
    }
    return {
        .width = width,
        .height = glyphs.empty() ? 0.0f : std::max(1.0f, line_height),
    };
}

std::vector<WrappedLine> wrap_shaped_text(std::span<const ShapedGlyph> glyphs, std::string_view text, float max_width) {
    std::vector<WrappedLine> lines;
    if (text.empty() || glyphs.empty()) {
        return lines;
    }

    const auto decoded = decode_utf8(text);
    const auto codepoint_at = [&](std::size_t offset) {
        const auto found = std::find_if(decoded.begin(), decoded.end(), [&](const DecodedCodepoint& codepoint) {
            return codepoint.offset == offset;
        });
        return found == decoded.end() ? char32_t {} : found->codepoint;
    };

    const float resolved_max_width = std::max(1.0f, max_width);
    std::size_t line_start = glyphs.front().cluster;
    std::size_t previous_cluster = line_start;
    std::size_t last_space = std::string_view::npos;
    std::size_t last_space_next = 0;
    float line_width = 0.0f;

    for (const auto& glyph : glyphs) {
        const auto cluster = std::min(glyph.cluster, text.size());
        if (cluster != previous_cluster) {
            const auto codepoint = codepoint_at(previous_cluster);
            if (codepoint == U'\n') {
                lines.push_back({line_start, previous_cluster - line_start});
                line_start = cluster;
                line_width = 0.0f;
                last_space = std::string_view::npos;
            } else if (codepoint == U' ' || codepoint == U'\t') {
                last_space = previous_cluster;
                last_space_next = cluster;
            }
            previous_cluster = cluster;
        }

        const float advance = std::max(1.0f, glyph.advance_x);
        if (line_width + advance > resolved_max_width && line_start < cluster) {
            if (last_space != std::string_view::npos && last_space >= line_start) {
                lines.push_back({line_start, last_space - line_start});
                line_start = last_space_next;
            } else {
                lines.push_back({line_start, cluster - line_start});
                line_start = cluster;
            }
            line_width = 0.0f;
            last_space = std::string_view::npos;
        }
        line_width += advance;
    }

    if (line_start <= text.size()) {
        lines.push_back({line_start, text.size() - line_start});
    }
    return lines;
}

std::string ellipsize_shaped_text(std::span<const ShapedGlyph> glyphs, std::string_view text, float max_width) {
    if (max_width <= 0.0f || text.empty()) {
        return {};
    }
    if (measure_shaped_text(glyphs, 1.0f).width <= max_width) {
        return std::string(text);
    }

    constexpr std::string_view ellipsis = "...";
    const float ellipsis_width = static_cast<float>(ellipsis.size()) * 4.0f;
    if (ellipsis_width > max_width) {
        return {};
    }

    float width = 0.0f;
    std::size_t byte_end = 0;
    for (std::size_t index = 0; index < glyphs.size(); ++index) {
        const auto& glyph = glyphs[index];
        const float advance = std::max(1.0f, glyph.advance_x);
        if (width + advance + ellipsis_width > max_width) {
            break;
        }
        width += advance;
        const auto next_cluster = index + 1u < glyphs.size() ? glyphs[index + 1u].cluster : text.size();
        byte_end = std::max(byte_end, std::min(next_cluster, text.size()));
    }
    std::string result(text.substr(0, byte_end));
    result += ellipsis;
    return result;
}

std::vector<GlyphQuad> layout_glyph_quads(const FontAtlas& atlas, std::span<const GlyphRunItem> run, Vec2 origin, float line_height) {
    std::vector<GlyphQuad> quads;
    float cursor_x = origin.x;
    float cursor_y = origin.y;
    const float resolved_line_height = std::max(1.0f, line_height);
    std::optional<GlyphKey> previous_glyph;

    for (const auto& item : run) {
        if (item.glyph.codepoint == U'\n') {
            cursor_x = origin.x;
            cursor_y += resolved_line_height;
            previous_glyph.reset();
            continue;
        }
        if (item.missing) {
            cursor_x += resolved_line_height * 0.5f;
            previous_glyph.reset();
            continue;
        }
        const auto* entry = find_atlas_entry(atlas, item.glyph);
        if (entry == nullptr) {
            cursor_x += resolved_line_height * 0.5f;
            previous_glyph.reset();
            continue;
        }

        if (previous_glyph.has_value()) {
            cursor_x += glyph_pair_adjustment(atlas, *previous_glyph, item.glyph);
        }
        const Rect bounds {
            cursor_x + entry->metrics.bearing_x,
            cursor_y + (resolved_line_height - entry->metrics.bearing_y),
            static_cast<float>(entry->width),
            static_cast<float>(entry->height),
        };
        const Rect uv {
            static_cast<float>(entry->x) / static_cast<float>(atlas.config.width),
            static_cast<float>(entry->y) / static_cast<float>(atlas.config.height),
            static_cast<float>(entry->width) / static_cast<float>(atlas.config.width),
            static_cast<float>(entry->height) / static_cast<float>(atlas.config.height),
        };
        quads.push_back({item.glyph, bounds, uv});
        cursor_x += std::max(1.0f, entry->metrics.advance_x);
        previous_glyph = item.glyph;
    }

    return quads;
}

std::vector<GlyphQuad> layout_shaped_glyph_quads(const FontAtlas& atlas, std::span<const ShapedGlyph> glyphs, Vec2 origin, float line_height) {
    std::vector<GlyphQuad> quads;
    float cursor_x = origin.x;
    const float cursor_y = origin.y;
    const float resolved_line_height = std::max(1.0f, line_height);

    for (const auto& glyph : glyphs) {
        const GlyphKey key {
            .font_index = glyph.font_index,
            .codepoint = glyph.codepoint,
            .glyph_id = glyph.glyph_id,
        };
        const auto* entry = find_atlas_entry(atlas, key);
        if (entry != nullptr) {
            const Rect bounds {
                cursor_x + glyph.offset_x + entry->metrics.bearing_x,
                cursor_y - glyph.offset_y + (resolved_line_height - entry->metrics.bearing_y),
                static_cast<float>(entry->width),
                static_cast<float>(entry->height),
            };
            const Rect uv {
                static_cast<float>(entry->x) / static_cast<float>(atlas.config.width),
                static_cast<float>(entry->y) / static_cast<float>(atlas.config.height),
                static_cast<float>(entry->width) / static_cast<float>(atlas.config.width),
                static_cast<float>(entry->height) / static_cast<float>(atlas.config.height),
            };
            quads.push_back({key, bounds, uv});
        }
        cursor_x += std::max(1.0f, glyph.advance_x);
    }

    return quads;
}

std::vector<WrappedLine> wrap_text(std::string_view text, std::size_t max_columns) {
    std::vector<WrappedLine> lines;
    if (text.empty()) {
        return lines;
    }
    const auto width = std::max<std::size_t>(1, max_columns);
    std::size_t line_start = 0;
    std::size_t last_space = std::string_view::npos;
    std::size_t last_space_next = 0;
    std::size_t column = 0;

    for (const auto& decoded : decode_utf8(text)) {
        if (decoded.codepoint == U'\n') {
            lines.push_back({line_start, decoded.offset - line_start});
            line_start = decoded.offset + decoded.length;
            last_space = std::string_view::npos;
            column = 0;
            continue;
        }
        if (decoded.codepoint == U' ' || decoded.codepoint == U'\t') {
            last_space = decoded.offset;
            last_space_next = decoded.offset + decoded.length;
        }
        ++column;
        if (column > width) {
            const bool can_break_at_space = last_space != std::string_view::npos && last_space >= line_start;
            const std::size_t break_at = can_break_at_space ? last_space : decoded.offset;
            lines.push_back({line_start, break_at - line_start});
            line_start = can_break_at_space ? last_space_next : break_at;
            last_space = std::string_view::npos;
            column = can_break_at_space ? utf8_codepoint_count(text.substr(line_start, decoded.offset + decoded.length - line_start)) : 1u;
        }
    }

    if (line_start <= text.size()) {
        lines.push_back({line_start, text.size() - line_start});
    }
    return lines;
}

std::vector<std::string> wrapped_text_lines(std::string_view text, std::size_t max_columns) {
    std::vector<std::string> result;
    for (const auto& line : wrap_text(text, max_columns)) {
        result.emplace_back(text.substr(line.offset, line.length));
    }
    return result;
}

bool range_contains(UnicodeRange range, char32_t codepoint) noexcept {
    return codepoint >= range.first && codepoint <= range.last;
}

bool font_supports(const FontSource& font, char32_t codepoint) noexcept {
    if (font.ranges.empty()) {
        return true;
    }
    return std::any_of(font.ranges.begin(), font.ranges.end(), [&](UnicodeRange range) {
        return range_contains(range, codepoint);
    });
}

std::optional<std::size_t> find_font_for_codepoint(const FontFallbackChain& chain, char32_t codepoint) noexcept {
    for (std::size_t index = 0; index < chain.fonts.size(); ++index) {
        if (font_supports(chain.fonts[index], codepoint)) {
            return index;
        }
    }
    return std::nullopt;
}

std::vector<std::byte> load_font_file(std::string_view path) {
    std::ifstream file(std::string(path), std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        throw std::runtime_error("Failed to open font file: " + std::string(path));
    }
    const auto size = file.tellg();
    if (size <= 0) {
        throw std::runtime_error("Font file is empty: " + std::string(path));
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()), size);
    return bytes;
}

FontLoadResult FontBook::load(FontSource source) {
    try {
        auto bytes = load_font_file(source.path);
        return add_memory(std::move(source), std::move(bytes));
    } catch (const std::exception& error) {
        return {.ok = false, .font_index = fonts_.size(), .message = error.what()};
    }
}

FontLoadResult FontBook::add_memory(FontSource source, std::vector<std::byte> bytes) {
    if (bytes.empty()) {
        return {.ok = false, .font_index = fonts_.size(), .message = "Font memory is empty"};
    }
    const auto index = fonts_.size();
    fonts_.push_back({std::move(source), std::move(bytes)});
    return {.ok = true, .font_index = index, .message = "ok"};
}

std::size_t FontBook::font_count() const noexcept {
    return fonts_.size();
}

const LoadedFont& FontBook::font(std::size_t index) const {
    return fonts_.at(index);
}

FontFallbackChain FontBook::fallback_chain() const {
    FontFallbackChain chain;
    chain.fonts.reserve(fonts_.size());
    for (const auto& loaded : fonts_) {
        chain.fonts.push_back(loaded.source);
    }
    return chain;
}

std::optional<std::size_t> FontBook::find_font(char32_t codepoint) const noexcept {
    return find_font_for_codepoint(fallback_chain(), codepoint);
}

std::vector<UnicodeRange> latin_ranges() {
    return {
        {0x0020, 0x007E},
        {0x00A0, 0x00FF},
    };
}

std::vector<UnicodeRange> cyrillic_ranges() {
    return {
        {0x0400, 0x04FF},
        {0x0500, 0x052F},
    };
}

std::vector<UnicodeRange> emoji_ranges() {
    return {
        {0x2600, 0x27BF},
        {0x1F000, 0x1FAFF},
    };
}

std::vector<UnicodeRange> icon_private_use_ranges() {
    return {
        {0xE000, 0xF8FF},
        {0xF0000, 0xFFFFD},
        {0x100000, 0x10FFFD},
    };
}

} // namespace zgui
