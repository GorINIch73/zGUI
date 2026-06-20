#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <zgui/layout.hpp>

namespace zgui {

enum class FontRole {
    ui,
    monospace,
    icon,
    emoji,
};

struct UnicodeRange {
    char32_t first = 0;
    char32_t last = 0;
};

struct FontSource {
    std::string path;
    FontRole role = FontRole::ui;
    float size_px = 14.0f;
    std::vector<UnicodeRange> ranges;
};

struct FontFallbackChain {
    std::vector<FontSource> fonts;
};

struct LoadedFont {
    FontSource source;
    std::vector<std::byte> bytes;
};

struct FontLoadResult {
    bool ok = false;
    std::size_t font_index = 0;
    std::string message;
};

struct DecodedCodepoint {
    char32_t codepoint = 0;
    std::size_t offset = 0;
    std::size_t length = 0;
    bool valid = false;
};

struct GlyphKey {
    std::size_t font_index = 0;
    char32_t codepoint = 0;
    std::uint32_t glyph_id = 0;

    [[nodiscard]] friend bool operator==(GlyphKey lhs, GlyphKey rhs) noexcept {
        return lhs.font_index == rhs.font_index && lhs.codepoint == rhs.codepoint && lhs.glyph_id == rhs.glyph_id;
    }
};

struct GlyphRunItem {
    GlyphKey glyph;
    std::size_t byte_offset = 0;
    std::size_t byte_length = 0;
    bool missing = false;
};

struct FontAtlasConfig {
    std::uint32_t width = 1024;
    std::uint32_t height = 1024;
    std::uint32_t padding = 1;
};

struct GlyphMetrics {
    float advance_x = 0.0f;
    float bearing_x = 0.0f;
    float bearing_y = 0.0f;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct GlyphAtlasEntry {
    GlyphKey glyph;
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    GlyphMetrics metrics;
};

struct GlyphPairAdjustment {
    GlyphKey left;
    GlyphKey right;
    float advance_x = 0.0f;
};

struct ShapedGlyph {
    std::size_t font_index = 0;
    std::uint32_t glyph_id = 0;
    char32_t codepoint = 0;
    std::size_t cluster = 0;
    float advance_x = 0.0f;
    float offset_x = 0.0f;
    float offset_y = 0.0f;
};

struct ShapedText {
    std::vector<ShapedGlyph> glyphs;
    bool used_harfbuzz = false;
};

struct FontAtlas {
    FontAtlasConfig config;
    std::vector<std::byte> pixels;
    std::vector<GlyphAtlasEntry> entries;
    std::vector<GlyphPairAdjustment> pair_adjustments;
};

struct GlyphQuad {
    GlyphKey glyph;
    Rect bounds;
    Rect uv;
};

struct WrappedLine {
    std::size_t offset = 0;
    std::size_t length = 0;
};

struct TextMetrics {
    float width = 0.0f;
    float height = 0.0f;
};

class FontBook {
public:
    [[nodiscard]] FontLoadResult load(FontSource source);
    [[nodiscard]] FontLoadResult add_memory(FontSource source, std::vector<std::byte> bytes);
    [[nodiscard]] std::size_t font_count() const noexcept;
    [[nodiscard]] const LoadedFont& font(std::size_t index) const;
    [[nodiscard]] FontFallbackChain fallback_chain() const;
    [[nodiscard]] std::optional<std::size_t> find_font(char32_t codepoint) const noexcept;

private:
    std::vector<LoadedFont> fonts_;
};

class GlyphRunCache {
public:
    [[nodiscard]] const std::vector<GlyphRunItem>& get(const FontFallbackChain& chain, std::string_view text);
    void clear() noexcept;
    [[nodiscard]] std::size_t size() const noexcept;

private:
    struct Entry {
        std::string key;
        std::vector<GlyphRunItem> run;
    };

    std::vector<Entry> entries_;
};

[[nodiscard]] std::size_t utf8_codepoint_count(std::string_view text) noexcept;
[[nodiscard]] std::vector<DecodedCodepoint> decode_utf8(std::string_view text);
[[nodiscard]] std::vector<GlyphRunItem> build_glyph_run(const FontFallbackChain& chain, std::string_view text);
[[nodiscard]] ShapedText shape_text(const FontBook& book, std::size_t font_index, std::string_view text);
[[nodiscard]] ShapedText shape_text(const FontBook& book, std::string_view text);
[[nodiscard]] std::vector<GlyphKey> unique_glyphs(std::span<const GlyphRunItem> run);
[[nodiscard]] std::vector<GlyphKey> shaped_glyph_keys(std::span<const ShapedGlyph> glyphs);
[[nodiscard]] GlyphMetrics estimate_glyph_metrics(const FontSource& source, char32_t codepoint) noexcept;
[[nodiscard]] FontAtlas build_font_atlas(const FontBook& book, std::span<const GlyphKey> glyphs, FontAtlasConfig config = {});
[[nodiscard]] FontAtlas build_placeholder_font_atlas(const FontBook& book, std::span<const GlyphKey> glyphs, FontAtlasConfig config = {});
[[nodiscard]] const GlyphAtlasEntry* find_atlas_entry(const FontAtlas& atlas, GlyphKey glyph) noexcept;
[[nodiscard]] float glyph_pair_adjustment(const FontAtlas& atlas, GlyphKey left, GlyphKey right) noexcept;
[[nodiscard]] TextMetrics measure_text(const FontAtlas& atlas, std::span<const GlyphRunItem> run, float line_height);
[[nodiscard]] TextMetrics measure_wrapped_text(const FontAtlas& atlas, std::span<const GlyphRunItem> run, std::string_view text, float max_width, float line_height);
[[nodiscard]] std::string ellipsize_text(const FontAtlas& atlas, std::span<const GlyphRunItem> run, std::string_view text, float max_width);
[[nodiscard]] TextMetrics measure_shaped_text(std::span<const ShapedGlyph> glyphs, float line_height);
[[nodiscard]] std::vector<WrappedLine> wrap_shaped_text(std::span<const ShapedGlyph> glyphs, std::string_view text, float max_width);
[[nodiscard]] std::string ellipsize_shaped_text(std::span<const ShapedGlyph> glyphs, std::string_view text, float max_width);
[[nodiscard]] std::vector<GlyphQuad> layout_glyph_quads(const FontAtlas& atlas, std::span<const GlyphRunItem> run, Vec2 origin, float line_height);
[[nodiscard]] std::vector<GlyphQuad> layout_shaped_glyph_quads(const FontAtlas& atlas, std::span<const ShapedGlyph> glyphs, Vec2 origin, float line_height);
[[nodiscard]] std::vector<WrappedLine> wrap_text(const FontAtlas& atlas, std::span<const GlyphRunItem> run, std::string_view text, float max_width);
[[nodiscard]] std::vector<WrappedLine> wrap_text(std::string_view text, std::size_t max_columns);
[[nodiscard]] std::vector<std::string> wrapped_text_lines(std::string_view text, std::size_t max_columns);
[[nodiscard]] bool range_contains(UnicodeRange range, char32_t codepoint) noexcept;
[[nodiscard]] bool font_supports(const FontSource& font, char32_t codepoint) noexcept;
[[nodiscard]] std::optional<std::size_t> find_font_for_codepoint(const FontFallbackChain& chain, char32_t codepoint) noexcept;
[[nodiscard]] std::vector<std::byte> load_font_file(std::string_view path);
[[nodiscard]] std::vector<UnicodeRange> latin_ranges();
[[nodiscard]] std::vector<UnicodeRange> cyrillic_ranges();
[[nodiscard]] std::vector<UnicodeRange> emoji_ranges();
[[nodiscard]] std::vector<UnicodeRange> icon_private_use_ranges();

} // namespace zgui
