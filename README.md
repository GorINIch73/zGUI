# zGUI

`zGUI` is a small C++20 desktop UI framework skeleton for fast, dense tools:
database screens, editors, operational dashboards, forms and reports.

The default backend is Vulkan + GLFW. The public API stays in the `zgui`
namespace and keeps backend details private.

## Architecture

- Widgets record structured UI nodes during the user frame.
- `Ui::end_frame()` runs layout first, then emits a batched `DrawList`.
- The backend receives one draw list per frame instead of drawing each widget.
- CPU logic for IDs, layout, input routing, validation and adapters is testable without a window.
- Data access is abstracted through C++ adapters; SQL drivers are intentionally outside core.
- Combobox filtering, table metadata, wrapped multiline text, splitters and data sync policies are modeled in public contracts.
- Text is planned around loadable fonts, fallback chains, Cyrillic coverage and emoji/icon font ranges.

This follows a Zed-style separation of app state, layout and GPU submission while
remaining a compact framework skeleton rather than a clone of Zed internals.

## Build

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Run the visible smoke examples:

```sh
./build/zgui_backend_smoke
./build/zgui_backend_smoke --auto
./build/zgui_widget_gallery
./build/zgui_font_atlas_smoke
./build/zgui_database_demo
./build/zgui_database_demo --stress
```

The current renderer draws batched rectangles and Latin/Cyrillic UI text through a
textured Vulkan pipeline. Rectangles sample a reserved white texel; backend text
uses a shaped glyph-id atlas/layout path with codepoint fallback. Rounded
rectangles are rendered as single quads with shader-side SDF antialiasing.
`zgui_font_atlas_smoke` exercises the FreeType path by uploading a generated
font atlas into a separate backend texture slot and drawing glyph quads,
including a Cyrillic glyph when DejaVu Sans is available.
`zgui_database_demo --stress` runs the large in-memory table demo through a
short resize/minimize/restore sequence and exits automatically.
`zgui_backend_smoke --auto` exercises the rounded-rectangle SDF path and
Latin/Cyrillic backend text through an auto-closing resize/minimize/restore run,
or reports a clean skip if GLFW cannot open a display.
The text module already has CPU atlas packing structures, a private vendored
`stb_truetype` rasterization path, an optional private FreeType backend for
broader font support, and an optional private HarfBuzz shaping planner.
Multiline text measurement and wrapping use glyph atlas advances, atlas pair
adjustments and preserved UTF-8 byte ranges for rendering. Shaped glyph IDs can
be collected into atlases and laid out as glyph quads; shaping can segment text
across font fallback chains for missing glyphs and emoji/icon ranges. Shaped
text measurement, wrapping and ellipsis operate on shaped advances.

Font contracts already support loadable font files:

```cpp
zgui::FontBook fonts;
fonts.load({"Inter.ttf", zgui::FontRole::ui, 14.0f, zgui::latin_ranges()});
fonts.load({"NotoSansCyrillic.ttf", zgui::FontRole::ui, 14.0f, zgui::cyrillic_ranges()});
fonts.load({"NotoColorEmoji.ttf", zgui::FontRole::emoji, 14.0f, zgui::emoji_ranges()});
```

Options:

- `ZGUI_BUILD_EXAMPLES=ON`
- `ZGUI_BUILD_TESTS=ON`
- `ZGUI_ENABLE_VALIDATION=OFF`
- `ZGUI_BUILD_DEMOS=ON`
- `ZGUI_ENABLE_FREETYPE=ON`
- `ZGUI_ENABLE_HARFBUZZ=ON`

## Example

```cpp
zgui::Application app({
    .title = "Customers",
    .width = 1280,
    .height = 800,
});

app.run([&](zgui::Ui& ui) {
    ui.app_shell([&] {
        ui.toolbar([&] {
            ui.button("Refresh");
            ui.combo_box("Status", statuses, status_query, selected_status);
        });

        ui.split_view(split_state, [&] {
            ui.left_pane("Navigation", [&] {
                ui.tree({"Customers", "Orders", "Reports"});
            });

            ui.main_pane([&] {
                ui.data_table(customers_adapter);
            });

            ui.right_pane("Inspector", [&] {
                ui.multiline_text(notes, 6);
            });
        });

        ui.status_bar("Ready");
    });
});
```
