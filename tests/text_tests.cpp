#include "test_harness.hpp"

#include <zgui/text.hpp>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <vector>

void run_text_tests() {
    EXPECT_EQ(zgui::utf8_codepoint_count("abc"), 3u);

    const auto decoded = zgui::decode_utf8("AЖ😀");
    EXPECT_EQ(decoded.size(), 3u);
    EXPECT_EQ(decoded[0].codepoint, U'A');
    EXPECT_EQ(decoded[1].codepoint, U'Ж');
    EXPECT_EQ(decoded[2].codepoint, U'😀');

    const auto wrapped = zgui::wrapped_text_lines("alpha beta gamma", 8);
    EXPECT_TRUE(wrapped.size() >= 2u);
    EXPECT_EQ(wrapped[0], "alpha");

    const auto hard_wrap = zgui::wrapped_text_lines("abcdefghij", 4);
    EXPECT_EQ(hard_wrap[0], "abcd");

    const auto cyrillic_wrap = zgui::wrapped_text_lines("абвг де", 4);
    EXPECT_EQ(cyrillic_wrap[0], "абвг");
    EXPECT_EQ(cyrillic_wrap[1], "де");

    zgui::FontFallbackChain chain;
    chain.fonts.push_back({"Inter.ttf", zgui::FontRole::ui, 14.0f, zgui::latin_ranges()});
    chain.fonts.push_back({"NotoSansCyrillic.ttf", zgui::FontRole::ui, 14.0f, zgui::cyrillic_ranges()});
    chain.fonts.push_back({"NotoColorEmoji.ttf", zgui::FontRole::emoji, 14.0f, zgui::emoji_ranges()});
    EXPECT_EQ(*zgui::find_font_for_codepoint(chain, U'A'), 0u);
    EXPECT_EQ(*zgui::find_font_for_codepoint(chain, U'Ж'), 1u);
    EXPECT_EQ(*zgui::find_font_for_codepoint(chain, U'😀'), 2u);

    const auto run = zgui::build_glyph_run(chain, "AAЖ😀");
    EXPECT_EQ(run.size(), 4u);
    EXPECT_EQ(run[0].glyph.font_index, 0u);
    EXPECT_EQ(run[2].glyph.font_index, 1u);
    EXPECT_EQ(run[3].glyph.font_index, 2u);
    const auto glyphs = zgui::unique_glyphs(run);
    EXPECT_EQ(glyphs.size(), 3u);

    zgui::GlyphRunCache cache;
    const auto& cached_run = cache.get(chain, "AAЖ😀");
    EXPECT_EQ(cached_run.size(), run.size());
    EXPECT_EQ(cache.size(), 1u);
    const auto& cached_again = cache.get(chain, "AAЖ😀");
    EXPECT_EQ(cache.size(), 1u);
    EXPECT_TRUE(cached_again.data() == cached_run.data());
    zgui::FontFallbackChain monospace_chain = chain;
    monospace_chain.fonts[0].role = zgui::FontRole::monospace;
    const auto& cached_different_chain = cache.get(monospace_chain, "AAЖ😀");
    EXPECT_EQ(cached_different_chain.size(), run.size());
    EXPECT_EQ(cache.size(), 2u);
    cache.clear();
    EXPECT_EQ(cache.size(), 0u);

    zgui::FontBook memory_shape_book;
    const auto memory_shape_font = memory_shape_book.add_memory({"shape-placeholder", zgui::FontRole::ui, 12.0f, {}}, {std::byte {1}});
    EXPECT_TRUE(memory_shape_font.ok);
    const auto fallback_shape = zgui::shape_text(memory_shape_book, 0u, "AV");
    EXPECT_TRUE(!fallback_shape.used_harfbuzz);
    EXPECT_EQ(fallback_shape.glyphs.size(), 2u);
    EXPECT_EQ(fallback_shape.glyphs[0].codepoint, U'A');
    EXPECT_TRUE(fallback_shape.glyphs[0].advance_x > 0.0f);

    zgui::FontBook fallback_chain_shape_book;
    EXPECT_TRUE(fallback_chain_shape_book.add_memory({"latin-placeholder", zgui::FontRole::ui, 12.0f, zgui::latin_ranges()}, {std::byte {1}}).ok);
    EXPECT_TRUE(fallback_chain_shape_book.add_memory({"cyrillic-placeholder", zgui::FontRole::ui, 12.0f, zgui::cyrillic_ranges()}, {std::byte {1}}).ok);
    const auto fallback_chain_shape = zgui::shape_text(fallback_chain_shape_book, "AЖ");
    EXPECT_EQ(fallback_chain_shape.glyphs.size(), 2u);
    EXPECT_EQ(fallback_chain_shape.glyphs[0].font_index, 0u);
    EXPECT_EQ(fallback_chain_shape.glyphs[0].cluster, 0u);
    EXPECT_EQ(fallback_chain_shape.glyphs[1].font_index, 1u);
    EXPECT_EQ(fallback_chain_shape.glyphs[1].cluster, 1u);
    const auto fallback_chain_keys = zgui::shaped_glyph_keys(fallback_chain_shape.glyphs);
    EXPECT_EQ(fallback_chain_keys.size(), 2u);
    const std::vector<zgui::ShapedGlyph> shaped_for_fit {
        {.font_index = 0u, .glyph_id = 1u, .codepoint = U'A', .cluster = 0u, .advance_x = 5.0f},
        {.font_index = 0u, .glyph_id = 2u, .codepoint = U'B', .cluster = 1u, .advance_x = 5.0f},
        {.font_index = 0u, .glyph_id = 3u, .codepoint = U' ', .cluster = 2u, .advance_x = 3.0f},
        {.font_index = 0u, .glyph_id = 4u, .codepoint = U'C', .cluster = 3u, .advance_x = 5.0f},
    };
    const auto shaped_metrics = zgui::measure_shaped_text(shaped_for_fit, 16.0f);
    EXPECT_EQ(shaped_metrics.width, 18.0f);
    EXPECT_EQ(shaped_metrics.height, 16.0f);
    const auto shaped_wrapped = zgui::wrap_shaped_text(shaped_for_fit, "AB C", 11.0f);
    EXPECT_TRUE(shaped_wrapped.size() >= 2u);
    EXPECT_EQ(std::string_view("AB C").substr(shaped_wrapped[0].offset, shaped_wrapped[0].length), "AB");
    const auto shaped_clipped = zgui::ellipsize_shaped_text(shaped_for_fit, "AB C", 14.0f);
    EXPECT_TRUE(shaped_clipped.ends_with("..."));
    EXPECT_TRUE(shaped_clipped.size() < std::string("AB C...").size());

    const char* fake_font_path = "zgui_fake_font.ttf";
    {
        std::ofstream file(fake_font_path, std::ios::binary);
        const char bytes[] = {'z', 'G', 'U', 'I'};
        file.write(bytes, sizeof(bytes));
    }
    zgui::FontBook book;
    auto load = book.load({fake_font_path, zgui::FontRole::ui, 14.0f, zgui::cyrillic_ranges()});
    EXPECT_TRUE(load.ok);
    EXPECT_EQ(book.font_count(), 1u);
    EXPECT_TRUE(book.find_font(U'Я').has_value());

    zgui::FontBook atlas_book;
    const auto atlas_font = atlas_book.add_memory({"Inter.ttf", zgui::FontRole::ui, 14.0f, zgui::latin_ranges()}, {std::byte {1}});
    EXPECT_TRUE(atlas_font.ok);
    const auto atlas_run = zgui::build_glyph_run(atlas_book.fallback_chain(), "ABA...");
    const auto atlas_glyphs = zgui::unique_glyphs(atlas_run);
    const auto atlas = zgui::build_placeholder_font_atlas(atlas_book, atlas_glyphs, {.width = 64, .height = 64, .padding = 1});
    EXPECT_EQ(atlas.entries.size(), 3u);
    EXPECT_TRUE(!atlas.pixels.empty());
    EXPECT_TRUE(zgui::find_atlas_entry(atlas, atlas_glyphs[0]) != nullptr);
    const auto layout_run = zgui::build_glyph_run(atlas_book.fallback_chain(), "ABA");
    const auto quads = zgui::layout_glyph_quads(atlas, layout_run, {4.0f, 8.0f}, 16.0f);
    EXPECT_EQ(quads.size(), 3u);
    EXPECT_TRUE(quads[1].bounds.x > quads[0].bounds.x);
    EXPECT_TRUE(quads[0].uv.width > 0.0f);
    const auto measured = zgui::measure_text(atlas, layout_run, 16.0f);
    EXPECT_TRUE(measured.width > 0.0f);
    EXPECT_EQ(measured.height, 16.0f);

    zgui::FontAtlas kerned_atlas;
    kerned_atlas.config = {.width = 64, .height = 64, .padding = 1};
    kerned_atlas.entries = {
        {
            .glyph = {.font_index = 0u, .codepoint = U'A'},
            .x = 1,
            .y = 1,
            .width = 8,
            .height = 10,
            .metrics = {.advance_x = 10.0f, .bearing_x = 0.0f, .bearing_y = 10.0f, .width = 8, .height = 10},
        },
        {
            .glyph = {.font_index = 0u, .codepoint = U'V'},
            .x = 12,
            .y = 1,
            .width = 8,
            .height = 10,
            .metrics = {.advance_x = 10.0f, .bearing_x = 0.0f, .bearing_y = 10.0f, .width = 8, .height = 10},
        },
    };
    kerned_atlas.pair_adjustments = {{
        .left = {.font_index = 0u, .codepoint = U'A'},
        .right = {.font_index = 0u, .codepoint = U'V'},
        .advance_x = -2.0f,
    }};
    const auto kerned_run = zgui::build_glyph_run(atlas_book.fallback_chain(), "AV");
    EXPECT_EQ(zgui::glyph_pair_adjustment(kerned_atlas, {.font_index = 0u, .codepoint = U'A'}, {.font_index = 0u, .codepoint = U'V'}), -2.0f);
    const auto kerned_metrics = zgui::measure_text(kerned_atlas, kerned_run, 16.0f);
    EXPECT_EQ(kerned_metrics.width, 18.0f);
    const auto kerned_quads = zgui::layout_glyph_quads(kerned_atlas, kerned_run, {4.0f, 8.0f}, 16.0f);
    EXPECT_EQ(kerned_quads.size(), 2u);
    EXPECT_EQ(kerned_quads[1].bounds.x, 12.0f);

    const auto alpha_run = zgui::build_glyph_run(atlas_book.fallback_chain(), "Alpha");
    const auto alpha_width = zgui::measure_text(atlas, alpha_run, 16.0f).width;
    const std::string wrapped_value = "Alpha Beta Gamma";
    const auto wrapped_run = zgui::build_glyph_run(atlas_book.fallback_chain(), wrapped_value);
    const auto pixel_wrapped = zgui::wrap_text(atlas, wrapped_run, wrapped_value, alpha_width + 4.0f);
    EXPECT_TRUE(pixel_wrapped.size() >= 3u);
    EXPECT_EQ(wrapped_value.substr(pixel_wrapped[0].offset, pixel_wrapped[0].length), "Alpha");
    const auto wrapped_metrics = zgui::measure_wrapped_text(atlas, wrapped_run, wrapped_value, alpha_width + 4.0f, 16.0f);
    EXPECT_TRUE(wrapped_metrics.width <= alpha_width + 4.0f);
    EXPECT_EQ(wrapped_metrics.height, static_cast<float>(pixel_wrapped.size()) * 16.0f);

    const auto long_run = zgui::build_glyph_run(atlas_book.fallback_chain(), "ABABAB");
    const auto clipped = zgui::ellipsize_text(atlas, long_run, "ABABAB", measured.width);
    EXPECT_TRUE(clipped.ends_with("..."));
    EXPECT_TRUE(clipped != "ABABAB");

    const std::filesystem::path dejavu = "/usr/share/fonts/TTF/DejaVuSans.ttf";
    if (std::filesystem::exists(dejavu)) {
        zgui::FontBook real_book;
        const auto real_font = real_book.load({dejavu.string(), zgui::FontRole::ui, 18.0f, {}});
        EXPECT_TRUE(real_font.ok);
        const auto real_run = zgui::build_glyph_run(real_book.fallback_chain(), "AЖ");
        const auto real_glyphs = zgui::unique_glyphs(real_run);
        const auto real_atlas = zgui::build_font_atlas(real_book, real_glyphs, {.width = 128, .height = 128, .padding = 1});
        EXPECT_TRUE(real_atlas.entries.size() >= 2u);
        EXPECT_TRUE(!real_atlas.pixels.empty());
        const auto shaped = zgui::shape_text(real_book, 0u, "office");
        EXPECT_TRUE(!shaped.glyphs.empty());
        EXPECT_TRUE(shaped.glyphs[0].advance_x > 0.0f);
        const auto shaped_keys = zgui::shaped_glyph_keys(shaped.glyphs);
        EXPECT_TRUE(!shaped_keys.empty());
        const auto shaped_atlas = zgui::build_font_atlas(real_book, shaped_keys, {.width = 256, .height = 128, .padding = 1});
        EXPECT_TRUE(!shaped_atlas.entries.empty());
        const auto shaped_quads = zgui::layout_shaped_glyph_quads(shaped_atlas, shaped.glyphs, {4.0f, 8.0f}, 20.0f);
        EXPECT_TRUE(!shaped_quads.empty());
        EXPECT_TRUE(shaped_quads[0].uv.width > 0.0f);
    }

    const std::filesystem::path emoji_font = "/usr/share/fonts/noto/NotoColorEmoji.ttf";
    if (std::filesystem::exists(emoji_font)) {
        zgui::FontBook emoji_book;
        const auto emoji_loaded = emoji_book.load({emoji_font.string(), zgui::FontRole::emoji, 32.0f, zgui::emoji_ranges()});
        EXPECT_TRUE(emoji_loaded.ok);
        const auto emoji_run = zgui::build_glyph_run(emoji_book.fallback_chain(), "😀");
        const auto emoji_glyphs = zgui::unique_glyphs(emoji_run);
        const auto emoji_atlas = zgui::build_font_atlas(emoji_book, emoji_glyphs, {.width = 128, .height = 128, .padding = 2});
        EXPECT_TRUE(!emoji_atlas.entries.empty());
        EXPECT_TRUE(zgui::find_atlas_entry(emoji_atlas, emoji_glyphs[0]) != nullptr);
    }
}
