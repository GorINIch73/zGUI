#include <zgui/zgui.hpp>

#include <filesystem>
#include <string_view>

namespace {

bool has_arg(int argc, char** argv, std::string_view wanted) {
    for (int index = 1; index < argc; ++index) {
        if (argv[index] == wanted) {
            return true;
        }
    }
    return false;
}

} // namespace

int main(int argc, char** argv) {
    const bool stress = has_arg(argc, argv, "--stress");

    zgui::Application app({
        .title = stress ? "zGUI Font Atlas Smoke Stress" : "zGUI Font Atlas Smoke",
        .width = 820,
        .height = 360,
        .enable_vsync = !stress,
    });

    std::uint32_t texture_id = 0;
    std::vector<zgui::GlyphQuad> glyphs;

    const std::filesystem::path dejavu = "/usr/share/fonts/TTF/DejaVuSans.ttf";
    if (std::filesystem::exists(dejavu)) {
        zgui::FontBook book;
        const auto loaded = book.load({dejavu.string(), zgui::FontRole::ui, 42.0f, {}});
        if (loaded.ok) {
            const auto run = zgui::build_glyph_run(book.fallback_chain(), "AЖ😀");
            const auto unique = zgui::unique_glyphs(run);
            const auto atlas = zgui::build_font_atlas(book, unique, {.width = 256, .height = 128, .padding = 2});
            glyphs = zgui::layout_glyph_quads(atlas, run, {80.0f, 130.0f}, 52.0f);
            texture_id = app.upload_font_atlas(atlas);
        }
    }

    app.run([&](zgui::Ui& ui) {
        if (stress && app.frame_info().index >= 1u) {
            app.request_close();
        }

        ui.app_shell([&] {
            ui.toolbar([&] {
                if (ui.button("Close")) {
                    app.request_close();
                }
            });
            ui.label("Font atlas smoke: FreeType glyph quads");
            ui.draw_list().glyphs(glyphs, texture_id, ui.theme().text);
            ui.status_bar(texture_id == 0 ? "Font atlas unavailable" : "Font atlas uploaded");
        });
    });
}
