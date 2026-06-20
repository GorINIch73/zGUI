# zGUI: техническое задание и план реализации

## 1. Назначение

`zGUI` - C++20 application framework для быстрых плотных desktop-интерфейсов:
базы данных, редакторы, формы, отчеты, панели операторских и внутренних инструментов.

Цель первой версии - получить небольшой, тестируемый framework с GPU-first
архитектурой, Vulkan + GLFW backend-ом и публичным API в namespace `zgui`.

## 2. Архитектурные принципы

### Подход в духе Zed

`zGUI` не копирует внутреннюю реализацию Zed, но следует тем же инженерным
принципам:

- маленькое ядро;
- явное состояние приложения;
- быстрый frame-based UI;
- CPU-логика отделена от GPU backend-а;
- layout, input, state и data adapters тестируются без окна;
- renderer получает подготовленный пакет команд, а не вызывается из каждого widget-а.

### Batching

Widget-функции вроде `button`, `checkbox`, `panel`, `data_table` не должны
рисовать напрямую.

Они записывают структурированные UI nodes:

- stable id;
- тип элемента;
- желаемые размеры;
- текст/данные;
- состояние focus/hover/active;
- style роли.

В конце кадра `Ui::end_frame()` собирает единый `DrawList`.

`DrawList` содержит batched команды:

- прямоугольники;
- цвет;
- радиус скругления;
- текстовые команды;
- будущие texture/font atlas ссылки.

Backend получает один общий список команд за кадр и дальше может оптимально
упаковать его в vertex/index buffers и отправить в shader pipeline.

### Разделение layout и rendering

Кадр делится на фазы:

1. Record pass: пользовательский код вызывает `ui.button(...)`, `ui.data_table(...)`
   и другие функции. Они только регистрируют элементы.
2. Layout pass: framework считает финальные размеры и позиции элементов.
3. Render pass: framework превращает рассчитанные nodes в batched `DrawList`.
4. Backend pass: Vulkan backend отправляет пакет команд на GPU.

Это принципиально: layout не должен зависеть от конкретного GPU backend-а, а
widget-и не должны вызывать Vulkan/GLFW напрямую.

## 3. Выбранные технологии

- Язык: C++20.
- Build system: CMake 3.24+.
- Backend по умолчанию: Vulkan + GLFW.
- Text MVP: vendored `stb_truetype` path first.
- Public namespace: `zgui`.
- Tests: небольшой C++ test harness через CTest.

Core не должен зависеть от SQL clients, FreeType, HarfBuzz, IME или accessibility
модулей в первой версии. Эти части добавляются позже отдельными слоями.

## 4. Public API направление

```cpp
zgui::Application app({
    .title = "Customers",
    .width = 1280,
    .height = 800,
});

app.run([&](zgui::Ui& ui) {
    ui.app_shell([&] {
        ui.toolbar([&] {
            if (ui.button("Refresh")) {
                reload();
            }
            ui.search_box(query);
            ui.combo_box("Status", status_options, status_query, selected_status);
        });

        ui.split_view(split_state, [&] {
            ui.left_pane("Navigation", [&] {
                ui.tree(database_tree);
            });

            ui.main_pane([&] {
                ui.filter_bar(filters);
                ui.data_table(customers_adapter);
            });

            ui.right_pane("Inspector", [&] {
                ui.multiline_text(notes, 6);
                ui.form(customer_draft);
            });
        });

        ui.status_bar(status_message);
    });
});
```

## 5. Модули первой версии

### Build и структура проекта

- `CMakeLists.txt`
- `include/zgui/`
- `src/`
- `src/core/`
- `src/backend/`
- `src/data/`
- `src/text/`
- `src/widgets/`
- `examples/`
- `tests/`
- `shaders/`
- `third_party/`

CMake targets:

- `zgui`
- `zgui::zgui`
- `zgui_shaders`
- examples
- tests

CMake options:

- `ZGUI_BUILD_EXAMPLES`
- `ZGUI_BUILD_TESTS`
- `ZGUI_ENABLE_VALIDATION`
- `ZGUI_BUILD_DEMOS`
- `ZGUI_ENABLE_FREETYPE`
- `ZGUI_ENABLE_HARFBUZZ`

### Core UI

- frame lifecycle: `begin_frame`, user frame, `end_frame`;
- stable widget IDs;
- retained widget state поверх immediate-style API;
- focus/hover/active routing;
- record pass для UI nodes;
- layout pass;
- render pass в `DrawList`.

### Layout

Минимум v1:

- stack layout;
- row/column направление;
- shell;
- toolbar;
- status bar;
- split view;
- panes;
- scroll/virtual visible range math.
- draggable splitters for pane sizing.
- horizontal split layout controlled by `PaneSplitState`.
- `PaneSplitState::splitter_thickness` for visual/drag handle size.
- cursor intent for splitters: horizontal and vertical resize cursors.

Дальше:

- flexbox-подобная модель;
- grid;
- form grid;
- resizable split panes;
- tabs layout;
- scroll areas.

### Renderer

MVP:

- GLFW window;
- Vulkan instance;
- Vulkan surface;
- shader compilation через `glslc`;
- batched `DrawList` как boundary между UI и backend-ом.
- logical device, swapchain, render pass, graphics pipeline;
- batched rectangle upload через host-visible vertex buffer;
- textured shader path with sampler/descriptor set;
- `DrawList::image` textured quad command;
- generated `FontAtlas` pixels uploaded as the default backend text texture.
- user-uploaded font atlases stored in separate Vulkan texture slots/descriptors.

Следующий слой:

- batched rectangles;
- CPU tessellated rounded rectangle path using `DrawCommand::radius`;
- scissor clipping;
- texture atlas;
- text atlas upload.

### Text

MVP:

- UTF-8 utilities;
- UTF-8 decode to Unicode codepoints;
- line wrapping helpers independent from renderer;
- public font source and fallback chain descriptors;
- font file loading into `FontBook`;
- Unicode ranges for Latin, Cyrillic, emoji and private-use icon fonts;
- glyph run planning with fallback font selection per codepoint;
- glyph run cache for repeated text/fallback-chain pairs;
- unique glyph collection for future atlas rasterization;
- CPU atlas packing data structures and placeholder rasterization path;
- optional private FreeType rasterization backend when available;
- glyph quad layout from glyph runs and atlas entries;
- atlas glyph-pair adjustments for kerning-aware measurement and layout;
- optional private HarfBuzz shaping planner for glyph IDs, clusters and advances;
- shaped glyph IDs can be collected into atlases and laid out as glyph quads;
- fallback-chain shaping segments text across font ranges for missing glyphs and emoji/icon fonts;
- shaped text measurement, wrapping and ellipsis based on shaped advances;
- real upstream `stb_truetype.h` vendored privately;
- private `stb_truetype` rasterization path used when FreeType is unavailable;
- публичный API не раскрывает `stb`.

Дальше:

- runtime font loading from `.ttf`/`.otf` files;
- fallback lookup per codepoint;
- Cyrillic text rendering for Russian UI;
- emoji/icon font atlas ranges;
- keep FreeType as optional backend for broader font support;
- upload CPU atlas pixels to Vulkan texture slots;
- map glyph atlas entries to `DrawList::glyphs` commands;
- font atlas smoke example using FreeType glyphs and Cyrillic text;
- text measurement;
- multiline text measurement;
- automatic word wrapping;
- clipping;
- ellipsis;
- optional HarfBuzz;
- IME позже отдельным модулем.

### Widgets

MVP:

- label;
- button;
- checkbox;
- radio;
- text input;
- multiline text with automatic wrapping;
- search box;
- combobox with filter/autocomplete;
- tree/list;
- tabs;
- splitters for pane sizes;
- sliders for numeric parameters;
- database-oriented tables;
- status bar;
- toolbar;
- modal/dialog basics later.

Все widgets должны записывать nodes, а не рисовать напрямую.

### Data app layer

Core содержит только C++ adapters:

- `TableAdapter`;
- `InMemoryTable`;
- `TableColumnSpec`;
- `TableState`;
- `ComboBoxState`;
- `FormState`;
- `AutoRefreshPolicy`;
- `AutoSavePolicy`;
- `DataSyncState`;
- typed fields;
- validation issues;
- dirty state;
- commit/cancel hooks later;
- automatic refresh and autosave scheduling hooks.

SQL drivers не входят в core.

### Styling

MVP:

- light/dark themes;
- density-oriented spacing;
- color roles;
- control radius;
- font/color роли later.

## 6. Текущий статус реализации

Сейчас создан первый рабочий skeleton:

- CMake project;
- public headers;
- `zgui` static library;
- Vulkan + GLFW backend shell;
- shader target;
- immediate-style public API;
- internal UI node recording;
- RAII scoped IdStack API;
- layout pass;
- CPU grid/form-grid layout helpers;
- public row/column/grid/form_grid/scroll_area UI containers;
- scoped widget IDs inside UI containers;
- disabled button state in public API and rendering;
- text measurement and single-line ellipsis helpers;
- stateful data_table row selection and scroll offset handling;
- data_table sorting/filtering row-order helpers;
- data_table editable cell draft/commit/cancel hooks;
- data_table render surface with summary, header and visible row text;
- form dirty/save/error state display with commit/cancel helpers;
- keyboard activation for focused buttons, checkboxes and radio controls;
- stateful single-line text input cursor and selection editing;
- stateful combo box filtering, highlighted option and keyboard selection;
- stateful virtualized tree/list range, scrolling and row selection;
- modal/dialog base with overlay, body content and Escape close;
- theme switching in widget gallery with light/dark render coverage;
- DrawList clip push/pop commands with scroll container clip ranges and Vulkan scissor batches;
- single-line UI text emission uses text measurement helpers for ellipsis and bounded draw commands;
- tree/list and data_table row hit testing is aligned with padded rendered text rows;
- render pass в batched `DrawList`;
- Vulkan swapchain renderer for rectangles;
- generated Latin/Cyrillic backend text atlas loaded from real system TTF files with placeholder fallback;
- backend UI text renders through shaped glyph-id atlas/layout with codepoint fallback;
- user font atlas uploads use separate backend texture slots, so demo glyphs do not replace UI text;
- examples, including auto-closing backend and database stress modes;
- CTest-based tests.

Важно: текущий Vulkan backend уже показывает базовый интерфейс, но richer text
shaping, emoji and complex-script backend UI text remain future work.

## 7. План работ

### Этап 1: укрепить CPU core

- Довести `IdStack` до scoped API.
- Добавить tree of UI nodes с явными layout constraints.
- Добавить горизонтальные и вертикальные containers.
- Разделить measure и allocate pass.
- Добавить unit tests для nested layout.
- Добавить stable hit testing по bounds прошлого кадра.

### Этап 2: renderer batching

- Описать vertex format для rectangles.
- Добавить shader-side SDF для более качественных rounded rectangles.
- Создать Vulkan device/swapchain.
- Создать pipeline для solid rectangles.
- Загружать весь `DrawList` одним или несколькими buffers за кадр.
- Добавить scissor/clipping stack.
- Проверить resize/minimize.

### Этап 3: text

- Сделать font atlas.
- Добавить glyph cache.
- Реализовать text measurement.
- Реализовать single-line clipping и ellipsis.
- Добавить tests для UTF-8 и measurement.

### Этап 4: layout для desktop tools

- `row`;
- `column`;
- `grid`;
- `form_grid`;
- `split_pane`;
- draggable splitters for user-controlled pane sizes;
- horizontal splitters for top/bottom panes;
- `scroll_area`;
- `tabs`;
- плотные toolbar/status bar layouts.

### Этап 5: widgets

- Button states: normal/hover/active/disabled/focus.
- Checkbox/radio с keyboard navigation.
- Text input с cursor/selection.
- Multiline text input с automatic word wrapping.
- Combo/search box с filter/autocomplete.
- Sliders для размеров панелей и числовых параметров.
- Tree/list virtualization.
- Modal/dialog base.

### Этап 6: data workflows

- Virtualized `data_table`.
- Table schema metadata for database-backed adapters.
- Sorting/filtering hooks.
- Row selection.
- Cell editing hooks.
- Dirty state display.
- Save pending/error state.
- Auto-refresh policy for periodically reloading data.
- Autosave debounce policy for dirty forms and edited table rows.
- Form validation and commit/cancel flow.

### Этап 7: demos

- Widget gallery.
- Backend smoke.
- Database demo на in-memory adapter с тысячами строк.
- Theme switching.
- Resize/minimize stress test.

## 8. Test plan

Обязательные команды:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

CPU tests:

- layout math;
- stable IDs;
- input routing;
- UI batching;
- validation;
- data adapters;
- virtual scrolling math.

Backend smoke:

- открыть Vulkan window;
- пережить resize/minimize;
- принять batched `DrawList`;
- отрисовать rectangles/text после реализации swapchain layer.
- `zgui_backend_smoke --auto` exercises rounded SDF controls and Latin/Cyrillic backend text, or cleanly skips when GLFW cannot open a display.

## 9. Ограничения v1

- Нет SQL drivers в core.
- Нет полноценного text shaping.
- Нет IME.
- Нет accessibility layer.
- Нет renderer abstraction ради abstraction.
- Vulkan/GLFW не должны протекать в public API.

## 10. Критерии готовности v1

- Public API позволяет собрать плотное desktop-приложение.
- Widgets не рисуют напрямую.
- Layout и render pass разделены.
- Backend принимает batched `DrawList`.
- Есть working examples.
- CPU tests проходят через CTest.
- Vulkan smoke example не падает при запуске, resize и закрытии окна.

## 11. Checkpoint: 2026-06-15

Текущий рабочий результат:

- CPU core: scoped `IdStack` RAII API, nested layout helpers, stable previous-bounds hit testing, framebuffer-coordinate mouse input routing.
- Layout/UI: row/column/grid/form_grid/scroll_area, splitters, virtualized tree/list, dialog base.
- Widgets: disabled/focused button states, keyboard activation, stateful text input cursor/selection, combo filtering/highlight/keyboard selection, sliders, tabs.
- Data workflows: stateful data table selection, filtering, sorting, virtual rows, rendered headers/visible rows, editable cell draft/commit/cancel hooks, form dirty/save/error state and commit/cancel flow.
- Text: UTF-8 decode/wrapping, font fallback contracts, glyph run cache, atlas packing, vendored `stb_truetype`/FreeType raster paths, text measurement, single-line ellipsis.
- Text: atlas-width multiline wrapping and measurement with UTF-8-aware column wrapping.
- Text: atlas glyph-pair adjustments applied by measurement, wrapping and glyph quad layout.
- Text: optional private HarfBuzz shaping planner with fallback codepoint shaping.
- Text: shaped glyph-id atlas rasterization and shaped glyph quad layout are available for future renderer integration.
- Text: fallback-chain shaping across multiple fonts preserves clusters and font indices.
- Text: shaped measurement, wrapping and ellipsis helpers operate on shaped advances and cluster byte ranges.
- Renderer/backend: Vulkan rectangle/textured path, generated backend `FontAtlas`, bounded single-line text commands, `DrawList` clip push/pop, Vulkan scissor stack for clip ranges.
- Renderer/backend: shader-side rounded-rectangle SDF path for antialiased controls.
- Renderer/backend: UTF-8 decoded Latin/Cyrillic backend UI text, GLFW character input and shaped glyph-id quad layout for backend text.
- Renderer/backend: uploaded font atlases use separate texture slots and per-batch descriptor binding, preserving backend UI text.
- Demos: widget gallery, backend smoke, font atlas smoke, stateful 5000-row database demo with resize/minimize stress mode; backend smoke has auto-closing SDF/UTF-8 stress mode; gallery includes theme switching, modal dialog, stateful tree/table/form.

Последняя зелёная проверка:

```sh
cmake --build build && ctest --test-dir build --output-on-failure
```

Следующие практичные пункты для продолжения:

- integrate shaped multiline wrapping into UI text widgets and scrollable text areas.
