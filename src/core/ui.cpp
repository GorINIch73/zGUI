#include <zgui/ui.hpp>

#include <zgui/text.hpp>

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <unordered_map>
#include <utility>
#include <vector>

namespace zgui {
namespace {

enum class NodeKind {
    container,
    modal_overlay,
    dialog,
    splitter,
    label,
    button,
    checkbox,
    radio,
    text_input,
    multiline_text,
    combo_box,
    slider,
    table,
    form,
    status,
};

enum class ContainerLayout {
    stack,
    grid,
    form_grid,
};

struct UiNode {
    NodeKind kind = NodeKind::container;
    WidgetId id = 0;
    std::size_t parent = 0;
    std::vector<std::size_t> children;
    std::string text;
    Rect bounds {};
    LayoutItem layout {};
    ContainerLayout container_layout = ContainerLayout::stack;
    Axis layout_axis = Axis::vertical;
    std::vector<LayoutItem> grid_columns;
    std::vector<LayoutItem> grid_rows;
    FormGridSpec form_grid_spec {};
    std::size_t form_grid_rows = 0;
    bool scroll_container = false;
    float scroll_offset_y = 0.0f;
    float scroll_content_height = 0.0f;
    bool enabled = true;
    bool focusable = false;
    bool pressed = false;
    int splitter_side = 0;
};

std::pair<std::size_t, std::size_t> selected_range(const TextInputState& state) noexcept {
    return {std::min(state.cursor, state.selection_anchor), std::max(state.cursor, state.selection_anchor)};
}

void clamp_text_input_state(TextInputState& state, std::size_t size) noexcept {
    state.cursor = std::min(state.cursor, size);
    state.selection_anchor = std::min(state.selection_anchor, size);
}

bool erase_selection(std::string& value, TextInputState& state) {
    const auto [begin, end] = selected_range(state);
    if (begin == end) {
        return false;
    }
    value.erase(begin, end - begin);
    state.cursor = begin;
    state.selection_anchor = begin;
    return true;
}

void move_text_cursor(TextInputState& state, std::size_t position, std::size_t size, bool extend_selection) noexcept {
    state.cursor = std::min(position, size);
    if (!extend_selection) {
        state.selection_anchor = state.cursor;
    }
}

bool edit_text_value(std::string& value, TextInputState& state, const InputSnapshot& input) {
    bool changed = false;
    clamp_text_input_state(state, value.size());

    if (input.key_pressed(Key::home)) {
        move_text_cursor(state, 0u, value.size(), input.shift_down);
    }
    if (input.key_pressed(Key::end)) {
        move_text_cursor(state, value.size(), value.size(), input.shift_down);
    }
    if (input.key_pressed(Key::left)) {
        move_text_cursor(state, state.cursor == 0u ? 0u : state.cursor - 1u, value.size(), input.shift_down);
    }
    if (input.key_pressed(Key::right)) {
        move_text_cursor(state, state.cursor + 1u, value.size(), input.shift_down);
    }

    if (input.key_pressed(Key::backspace)) {
        if (!erase_selection(value, state) && state.cursor > 0u) {
            value.erase(state.cursor - 1u, 1u);
            --state.cursor;
            state.selection_anchor = state.cursor;
        }
        changed = true;
    }

    if (!input.text_input_utf8.empty()) {
        erase_selection(value, state);
        value.insert(state.cursor, input.text_input_utf8);
        state.cursor += input.text_input_utf8.size();
        state.selection_anchor = state.cursor;
        changed = true;
    }

    clamp_text_input_state(state, value.size());
    return changed;
}

std::string table_summary_text(const TableAdapter& adapter, const TableState* state, std::size_t matched_rows, std::size_t visible_begin, std::size_t visible_end) {
    std::string text = "Rows: " + std::to_string(adapter.row_count()) + ", Columns: " + std::to_string(adapter.column_count());
    if (state == nullptr) {
        return text;
    }

    text += ", Matched: " + std::to_string(matched_rows)
        + ", Visible: " + std::to_string(visible_begin) + "-" + std::to_string(visible_end);
    if (state->selected_row < adapter.row_count()) {
        text += ", Selected: " + std::to_string(state->selected_row);
    }
    if (state->editing.has_value()) {
        text += ", Editing: " + std::to_string(state->editing->row) + ":" + std::to_string(state->editing->column) + "=" + state->edit_value;
    }
    if (state->sync.dirty) {
        text += " *";
    }
    if (!state->sync.message.empty()) {
        text += ": " + state->sync.message;
    }
    return text;
}

std::string table_header_text(const TableAdapter& adapter) {
    std::string text;
    for (std::size_t column = 0; column < adapter.column_count(); ++column) {
        if (column > 0u) {
            text += " | ";
        }
        const auto spec = adapter.column_spec(column);
        text += spec.label.empty() ? adapter.column_name(column) : spec.label;
        if (spec.sortable) {
            text += "^";
        }
    }
    return text;
}

std::string table_row_text(const TableAdapter& adapter, std::size_t row, const TableState* state) {
    std::string text;
    if (state != nullptr) {
        text += row == state->selected_row ? "> " : "  ";
    }
    text += "#" + std::to_string(row + 1u) + " ";
    for (std::size_t column = 0; column < adapter.column_count(); ++column) {
        if (column > 0u) {
            text += " | ";
        }
        if (state != nullptr && state->editing.has_value() && state->editing->row == row && state->editing->column == column) {
            text += state->edit_value;
            text += "_";
        } else {
            text += adapter.cell_text(row, column);
        }
    }
    return text;
}

float stacked_label_pitch(const Theme& theme) noexcept {
    return 22.0f + theme.metrics.spacing;
}

std::optional<std::size_t> first_editable_column(const TableAdapter& adapter) {
    for (std::size_t column = 0; column < adapter.column_count(); ++column) {
        if (adapter.column_spec(column).editable) {
            return column;
        }
    }
    return std::nullopt;
}

class UiRecorder {
public:
    void reset(Rect viewport) {
        nodes.clear();
        stack.clear();
        UiNode root;
        root.kind = NodeKind::container;
        root.id = 1;
        root.parent = 0;
        root.bounds = viewport;
        root.layout = LayoutItem {viewport.height, viewport.height, 1.0f};
        nodes.push_back(std::move(root));
        stack.push_back(0);
    }

    std::size_t add(UiNode node) {
        node.parent = stack.back();
        const auto index = nodes.size();
        nodes.push_back(std::move(node));
        nodes[node.parent].children.push_back(index);
        return index;
    }

    void push(std::size_t index) {
        stack.push_back(index);
    }

    void pop() {
        assert(stack.size() > 1);
        stack.pop_back();
    }

    std::vector<UiNode> nodes;
    std::vector<std::size_t> stack;
};

} // namespace

struct Ui::Impl {
    Theme theme = dark_theme();
    DrawList draw_list;
    InputRouter input;
    IdStack ids;
    Rect viewport {};
    UiRecorder recorder;
    std::unordered_map<WidgetId, Rect> previous_bounds;
    std::unordered_map<WidgetId, Rect> current_bounds;
    PaneSplitState* active_split = nullptr;
    Rect active_split_bounds {};

    [[nodiscard]] std::string next_scope(std::string_view name) const {
        return std::string(name) + "#" + std::to_string(recorder.nodes.size());
    }

    void push_scope(std::string_view part) {
        ids.push(part);
    }

    void pop_scope() {
        ids.pop();
    }

    void add_interaction_probe(WidgetId id, bool focusable) {
        if (const auto found = previous_bounds.find(id); found != previous_bounds.end()) {
            input.offer(id, found->second, focusable);
        }
    }

    void add_interaction_probe(WidgetId id, CursorKind cursor) {
        if (const auto found = previous_bounds.find(id); found != previous_bounds.end()) {
            input.offer(id, found->second, cursor);
        }
    }
};

void DrawList::clear() {
    commands_.clear();
}

void DrawList::rect(Rect bounds, Color color, float radius) {
    DrawCommand command;
    command.kind = DrawCommand::Kind::rect;
    command.bounds = bounds;
    command.color = color;
    command.radius = radius;
    commands_.push_back(std::move(command));
}

void DrawList::text(Vec2 origin, std::string_view text, Color color, float max_width) {
    DrawCommand command;
    command.kind = DrawCommand::Kind::text;
    command.bounds = Rect {origin.x, origin.y, std::max(0.0f, max_width), 0.0f};
    command.color = color;
    command.text = std::string(text);
    commands_.push_back(std::move(command));
}

void DrawList::image(Rect bounds, Rect uv, std::uint32_t texture_id, Color tint) {
    DrawCommand command;
    command.kind = DrawCommand::Kind::image;
    command.bounds = bounds;
    command.color = tint;
    command.uv = uv;
    command.texture_id = texture_id;
    commands_.push_back(std::move(command));
}

void DrawList::glyphs(std::span<const GlyphQuad> glyphs, std::uint32_t texture_id, Color tint) {
    for (const auto& glyph : glyphs) {
        image(glyph.bounds, glyph.uv, texture_id, tint);
    }
}

void DrawList::push_clip(Rect bounds) {
    DrawCommand command;
    command.kind = DrawCommand::Kind::clip_push;
    command.bounds = bounds;
    commands_.push_back(std::move(command));
}

void DrawList::pop_clip() {
    DrawCommand command;
    command.kind = DrawCommand::Kind::clip_pop;
    commands_.push_back(std::move(command));
}

const std::vector<DrawCommand>& DrawList::commands() const noexcept {
    return commands_;
}

struct TextFitResources {
    FontBook book;
    FontFallbackChain chain;
    FontAtlas atlas;
    GlyphRunCache runs;

    TextFitResources() {
        const auto loaded = book.add_memory({"zgui-ui-fit", FontRole::ui, 14.0f, {}}, {std::byte {1}});
        if (!loaded.ok) {
            return;
        }
        chain = book.fallback_chain();
        std::string glyphs_text;
        glyphs_text.reserve(95);
        for (int ch = 32; ch <= 126; ++ch) {
            glyphs_text.push_back(static_cast<char>(ch));
        }
        const auto glyph_run = build_glyph_run(chain, glyphs_text);
        const auto glyphs = unique_glyphs(glyph_run);
        atlas = build_placeholder_font_atlas(book, glyphs, {.width = 1024, .height = 256, .padding = 1});
    }
};

TextFitResources& text_fit_resources() {
    static TextFitResources resources;
    return resources;
}

std::string fit_single_line_text(std::string_view text, float max_width) {
    if (max_width <= 0.0f || text.empty()) {
        return {};
    }

    auto& resources = text_fit_resources();
    if (resources.chain.fonts.empty() || resources.atlas.entries.empty()) {
        return std::string(text);
    }

    const auto& run = resources.runs.get(resources.chain, text);
    return ellipsize_text(resources.atlas, run, text, max_width);
}

void emit_single_line_text(DrawList& draw_list, Vec2 origin, std::string_view text, Color color, float max_width) {
    draw_list.text(origin, fit_single_line_text(text, max_width), color, max_width);
}

void emit_wrapped_text(DrawList& draw_list, Rect bounds, std::string_view text, Color color) {
    constexpr float line_height = 18.0f;
    constexpr float text_baseline = 18.0f;
    const float max_width = std::max(0.0f, bounds.width - 16.0f);
    const float max_height = std::max(0.0f, bounds.height - 12.0f);
    if (max_width <= 0.0f || max_height <= 0.0f) {
        return;
    }

    const auto content = text.empty() ? std::string_view(" ") : text;
    auto& resources = text_fit_resources();
    if (resources.chain.fonts.empty() || resources.atlas.entries.empty()) {
        emit_single_line_text(draw_list, {bounds.x + 8.0f, bounds.y + text_baseline}, content, color, max_width);
        return;
    }

    const auto& run = resources.runs.get(resources.chain, content);
    const auto lines = wrap_text(resources.atlas, run, content, max_width);
    const auto visible_lines = static_cast<std::size_t>(std::max(1.0f, std::floor(max_height / line_height)));
    const auto count = std::min(visible_lines, lines.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto& line = lines[index];
        const auto line_text = content.substr(line.offset, line.length);
        draw_list.text({bounds.x + 8.0f, bounds.y + text_baseline + static_cast<float>(index) * line_height}, line_text, color, max_width);
    }
}

Ui::Ui()
    : impl_(std::make_unique<Impl>()) {}

Ui::~Ui() = default;
Ui::Ui(Ui&&) noexcept = default;
Ui& Ui::operator=(Ui&&) noexcept = default;

void Ui::begin_frame(Rect viewport, InputSnapshot input) {
    impl_->viewport = viewport;
    impl_->draw_list.clear();
    impl_->input.begin_frame(input);
    impl_->recorder.reset(viewport);
}

void Ui::end_frame() {
    auto& nodes = impl_->recorder.nodes;
    if (nodes.empty()) {
        return;
    }
    impl_->current_bounds.clear();

    // Layout pass: assign final bounds to every recorded node before rendering.
    for (std::size_t index = 0; index < nodes.size(); ++index) {
        auto& node = nodes[index];
        if (node.kind == NodeKind::modal_overlay) {
            node.bounds = impl_->viewport;
        } else if (node.kind == NodeKind::dialog) {
            const float width = std::min(420.0f, std::max(180.0f, impl_->viewport.width - 32.0f));
            const float height = std::min(260.0f, std::max(120.0f, impl_->viewport.height - 32.0f));
            node.bounds = Rect {
                impl_->viewport.x + (impl_->viewport.width - width) * 0.5f,
                impl_->viewport.y + (impl_->viewport.height - height) * 0.5f,
                width,
                height,
            };
        }
        if (node.children.empty()) {
            impl_->input.offer(node.id, node.bounds, node.focusable);
            impl_->current_bounds[node.id] = node.bounds;
            continue;
        }

        Rect content = node.bounds;
        const float pad = impl_->theme.metrics.padding;
        content.x += pad;
        content.y += pad;
        content.width = std::max(0.0f, content.width - pad * 2.0f);
        content.height = std::max(0.0f, content.height - pad * 2.0f);
        if (node.scroll_container) {
            content.y -= node.scroll_offset_y;
            content.height = std::max(content.height, node.scroll_content_height);
        }

        if (node.container_layout == ContainerLayout::grid) {
            const auto rects = grid_layout(content, node.grid_columns, node.grid_rows, impl_->theme.metrics.spacing, impl_->theme.metrics.spacing);
            const auto count = std::min(node.children.size(), rects.size());
            for (std::size_t child_index = 0; child_index < count; ++child_index) {
                nodes[node.children[child_index]].bounds = rects[child_index];
            }
        } else if (node.container_layout == ContainerLayout::form_grid) {
            const auto rows = std::max(node.form_grid_rows, (node.children.size() + 1u) / 2u);
            const auto rects = form_grid_layout(content, rows, node.form_grid_spec);
            for (std::size_t child_index = 0; child_index < node.children.size(); ++child_index) {
                const auto row = child_index / 2u;
                if (row >= rects.size()) {
                    break;
                }
                nodes[node.children[child_index]].bounds = child_index % 2u == 0u ? rects[row].first : rects[row].second;
            }
        } else {
            std::vector<LayoutItem> items;
            items.reserve(node.children.size());
            for (const auto child : node.children) {
                items.push_back(nodes[child].layout);
            }
            const auto rects = stack_layout(content, node.layout_axis, items, impl_->theme.metrics.spacing);
            for (std::size_t child_index = 0; child_index < node.children.size(); ++child_index) {
                nodes[node.children[child_index]].bounds = rects[child_index];
            }
        }
    }

    // Render pass: convert structured UI nodes into one draw list consumed by the backend.
    impl_->draw_list.rect(impl_->viewport, impl_->theme.window_bg);
    const auto render_node = [&](const auto& self, std::size_t index) -> void {
        const auto& node = nodes[index];
        impl_->current_bounds[node.id] = node.bounds;
        bool clip_children = false;
        switch (node.kind) {
        case NodeKind::modal_overlay:
            impl_->draw_list.rect(node.bounds, Color {0.0f, 0.0f, 0.0f, 0.45f}, 0.0f);
            break;
        case NodeKind::container:
            if (node.id != 1) {
                impl_->draw_list.rect(node.bounds, impl_->theme.panel_bg, 6.0f);
            }
            clip_children = node.scroll_container;
            break;
        case NodeKind::dialog:
            impl_->draw_list.rect(node.bounds, impl_->theme.panel_bg, 6.0f);
            if (!node.text.empty()) {
                emit_single_line_text(impl_->draw_list, {node.bounds.x + 10.0f, node.bounds.y + 20.0f}, node.text, impl_->theme.text, node.bounds.width - 20.0f);
            }
            break;
        case NodeKind::splitter: {
            const bool hot = impl_->input.hovered(node.id);
            const bool active = impl_->input.active(node.id);
            impl_->draw_list.rect(node.bounds, active ? impl_->theme.control_active : (hot ? impl_->theme.control_hot : impl_->theme.control_bg), 2.0f);
            break;
        }
        case NodeKind::label:
            emit_single_line_text(impl_->draw_list, {node.bounds.x, node.bounds.y + 18.0f}, node.text, impl_->theme.text, node.bounds.width);
            break;
        case NodeKind::button:
        case NodeKind::checkbox:
        case NodeKind::radio:
        case NodeKind::text_input:
        case NodeKind::combo_box:
        case NodeKind::slider: {
            const bool hot = node.enabled && (impl_->input.hovered(node.id) || impl_->input.focused(node.id));
            const bool active = node.enabled && impl_->input.active(node.id);
            const Color color = !node.enabled ? impl_->theme.panel_bg : (active ? impl_->theme.control_active : (hot ? impl_->theme.control_hot : impl_->theme.control_bg));
            const Color text_color = node.enabled ? impl_->theme.text : impl_->theme.muted_text;
            impl_->draw_list.rect(node.bounds, color, 5.0f);
            emit_single_line_text(impl_->draw_list, {node.bounds.x + 8.0f, node.bounds.y + 18.0f}, node.text, text_color, node.bounds.width - 16.0f);
            break;
        }
        case NodeKind::multiline_text: {
            const bool hot = node.enabled && (impl_->input.hovered(node.id) || impl_->input.focused(node.id));
            const bool active = node.enabled && impl_->input.active(node.id);
            const Color color = !node.enabled ? impl_->theme.panel_bg : (active ? impl_->theme.control_active : (hot ? impl_->theme.control_hot : impl_->theme.control_bg));
            const Color text_color = node.enabled ? impl_->theme.text : impl_->theme.muted_text;
            impl_->draw_list.rect(node.bounds, color, 5.0f);
            impl_->draw_list.push_clip(node.bounds);
            emit_wrapped_text(impl_->draw_list, node.bounds, node.text, text_color);
            impl_->draw_list.pop_clip();
            break;
        }
        case NodeKind::table:
        case NodeKind::form:
        case NodeKind::status:
            impl_->draw_list.rect(node.bounds, impl_->theme.panel_bg, 4.0f);
            if (node.children.empty()) {
                emit_single_line_text(impl_->draw_list, {node.bounds.x + 8.0f, node.bounds.y + 18.0f}, node.text, impl_->theme.text, node.bounds.width - 16.0f);
            }
            break;
        }
        if (clip_children) {
            impl_->draw_list.push_clip(node.bounds);
        }
        for (const auto child : node.children) {
            self(self, child);
        }
        if (clip_children) {
            impl_->draw_list.pop_clip();
        }
    };
    render_node(render_node, 0);
    impl_->previous_bounds = impl_->current_bounds;
}

void Ui::set_theme(Theme theme) {
    impl_->theme = std::move(theme);
}

const Theme& Ui::theme() const noexcept {
    return impl_->theme;
}

DrawList& Ui::draw_list() noexcept {
    return impl_->draw_list;
}

const DrawList& Ui::draw_list() const noexcept {
    return impl_->draw_list;
}

InputRouter& Ui::input() noexcept {
    return impl_->input;
}

void Ui::app_shell(const std::function<void()>& body) {
    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make("app_shell");
    node.layout = LayoutItem {impl_->viewport.height, impl_->viewport.height, 1.0f};
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope("app_shell");
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
}

void Ui::row(const std::function<void()>& body) {
    const auto scope = impl_->next_scope("row");
    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make(scope);
    node.layout = LayoutItem {32.0f, 32.0f, 0.0f};
    node.layout_axis = Axis::horizontal;
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope(scope);
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
}

void Ui::column(const std::function<void()>& body) {
    const auto scope = impl_->next_scope("column");
    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make(scope);
    node.layout = LayoutItem {80.0f, 160.0f, 1.0f};
    node.layout_axis = Axis::vertical;
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope(scope);
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
}

void Ui::grid(const std::vector<LayoutItem>& columns, const std::vector<LayoutItem>& rows, const std::function<void()>& body) {
    const auto scope = impl_->next_scope("grid");
    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make(scope);
    node.layout = LayoutItem {80.0f, 160.0f, 1.0f};
    node.container_layout = ContainerLayout::grid;
    node.grid_columns = columns;
    node.grid_rows = rows;
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope(scope);
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
}

void Ui::form_grid(std::size_t row_count, const FormGridSpec& spec, const std::function<void()>& body) {
    const auto scope = impl_->next_scope("form_grid");
    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make(scope);
    node.layout = LayoutItem {static_cast<float>(std::max<std::size_t>(1, row_count)) * (spec.row_height + spec.row_spacing), 160.0f, 1.0f};
    node.container_layout = ContainerLayout::form_grid;
    node.form_grid_spec = spec;
    node.form_grid_rows = row_count;
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope(scope);
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
}

void Ui::form_grid(std::size_t row_count, const std::function<void()>& body) {
    form_grid(row_count, FormGridSpec {}, body);
}

void Ui::scroll_area(ScrollState& state, float content_height, const std::function<void()>& body) {
    const auto scope = impl_->next_scope("scroll_area");
    const auto id = impl_->ids.make(scope);
    impl_->add_interaction_probe(id, false);
    if (impl_->input.hovered(id)) {
        const auto viewport_height = impl_->previous_bounds.contains(id) ? impl_->previous_bounds[id].height : 0.0f;
        state.offset_y = clamp_scroll_offset(state.offset_y - impl_->input.input().scroll_delta.y * state.wheel_step, content_height, viewport_height);
    }

    UiNode node;
    node.kind = NodeKind::container;
    node.id = id;
    node.layout = LayoutItem {120.0f, 220.0f, 1.0f};
    node.layout_axis = Axis::vertical;
    node.scroll_container = true;
    node.scroll_offset_y = state.offset_y;
    node.scroll_content_height = content_height;
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope(scope);
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
}

void Ui::toolbar(const std::function<void()>& body) {
    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make("toolbar");
    node.layout = LayoutItem {44.0f, 44.0f, 0.0f};
    node.layout_axis = Axis::horizontal;
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope("toolbar");
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
}

void Ui::status_bar(std::string_view text) {
    UiNode node;
    node.kind = NodeKind::status;
    node.id = impl_->ids.make(text);
    node.text = std::string(text);
    node.layout = LayoutItem {26.0f, 26.0f, 0.0f};
    impl_->recorder.add(std::move(node));
}

bool Ui::dialog(std::string_view title, DialogState& state, const std::function<void()>& body) {
    state.close_requested = false;
    if (!state.open) {
        return false;
    }

    if (impl_->input.input().key_pressed(Key::escape)) {
        state.open = false;
        state.close_requested = true;
        return false;
    }

    UiNode overlay;
    overlay.kind = NodeKind::modal_overlay;
    overlay.id = impl_->ids.make(std::string(title) + "#overlay");
    overlay.layout = LayoutItem {impl_->viewport.height, impl_->viewport.height, 0.0f};
    impl_->recorder.add(std::move(overlay));

    UiNode node;
    node.kind = NodeKind::dialog;
    node.id = impl_->ids.make(title);
    node.text = std::string(title);
    node.layout = LayoutItem {220.0f, 260.0f, 0.0f};
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope(title);
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
    return true;
}

void Ui::split_view(const std::function<void()>& body) {
    PaneSplitState default_state;
    split_view(default_state, body);
}

void Ui::split_view(PaneSplitState& state, const std::function<void()>& body) {
    clamp_pane_split(state);
    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make("split_view");
    node.layout = LayoutItem {300.0f, 480.0f, 1.0f};
    node.layout_axis = Axis::horizontal;
    const auto index = impl_->recorder.add(std::move(node));
    auto* previous_split = impl_->active_split;
    const auto previous_bounds = impl_->active_split_bounds;
    impl_->active_split = &state;
    impl_->active_split_bounds = impl_->viewport;
    impl_->recorder.push(index);
    impl_->push_scope("split_view");
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
    impl_->active_split = previous_split;
    impl_->active_split_bounds = previous_bounds;
}

void Ui::vertical_split_view(PaneSplitState& state, const std::function<void()>& body) {
    clamp_pane_split(state);
    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make("vertical_split_view");
    node.layout = LayoutItem {300.0f, 480.0f, 1.0f};
    node.layout_axis = Axis::vertical;
    const auto index = impl_->recorder.add(std::move(node));
    auto* previous_split = impl_->active_split;
    const auto previous_bounds = impl_->active_split_bounds;
    impl_->active_split = &state;
    impl_->active_split_bounds = impl_->viewport;
    impl_->recorder.push(index);
    impl_->push_scope("vertical_split_view");
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
    impl_->active_split = previous_split;
    impl_->active_split_bounds = previous_bounds;
}

void Ui::left_pane(std::string_view title, const std::function<void()>& body) {
    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make(title);
    node.text = std::string(title);
    const float preferred = impl_->active_split != nullptr ? impl_->viewport.width * impl_->active_split->left_fraction : 180.0f;
    node.layout = LayoutItem {120.0f, preferred, 0.0f};
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope(title);
    body();
    impl_->pop_scope();
    impl_->recorder.pop();

    if (impl_->active_split != nullptr) {
        const auto id = impl_->ids.make("left_splitter");
        impl_->add_interaction_probe(id, CursorKind::h_resize);
        if ((impl_->input.active(id) || impl_->input.hovered(id)) && impl_->input.input().mouse_down[0] && impl_->active_split_bounds.width > 0.0f) {
            impl_->active_split->left_fraction += impl_->input.mouse_delta().x / impl_->active_split_bounds.width;
            clamp_pane_split(*impl_->active_split);
        }
        UiNode splitter;
        splitter.kind = NodeKind::splitter;
        splitter.id = id;
        splitter.layout = LayoutItem {impl_->active_split->splitter_thickness, impl_->active_split->splitter_thickness, 0.0f};
        splitter.focusable = true;
        splitter.splitter_side = -1;
        impl_->recorder.add(std::move(splitter));
    }
}

void Ui::top_pane(std::string_view title, const std::function<void()>& body) {
    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make(title);
    node.text = std::string(title);
    const float preferred = impl_->active_split != nullptr ? impl_->viewport.height * impl_->active_split->top_fraction : 180.0f;
    node.layout = LayoutItem {90.0f, preferred, 0.0f};
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope(title);
    body();
    impl_->pop_scope();
    impl_->recorder.pop();

    if (impl_->active_split != nullptr) {
        const auto id = impl_->ids.make("top_splitter");
        impl_->add_interaction_probe(id, CursorKind::v_resize);
        if ((impl_->input.active(id) || impl_->input.hovered(id)) && impl_->input.input().mouse_down[0] && impl_->active_split_bounds.height > 0.0f) {
            impl_->active_split->top_fraction += impl_->input.mouse_delta().y / impl_->active_split_bounds.height;
            clamp_pane_split(*impl_->active_split);
        }
        UiNode splitter;
        splitter.kind = NodeKind::splitter;
        splitter.id = id;
        splitter.layout = LayoutItem {impl_->active_split->splitter_thickness, impl_->active_split->splitter_thickness, 0.0f};
        splitter.focusable = true;
        splitter.splitter_side = -2;
        impl_->recorder.add(std::move(splitter));
    }
}

void Ui::main_pane(const std::function<void()>& body) {
    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make("main_pane");
    node.layout = LayoutItem {220.0f, 320.0f, 2.0f};
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope("main_pane");
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
}

void Ui::right_pane(std::string_view title, const std::function<void()>& body) {
    if (impl_->active_split != nullptr) {
        const auto id = impl_->ids.make("right_splitter");
        impl_->add_interaction_probe(id, CursorKind::h_resize);
        if ((impl_->input.active(id) || impl_->input.hovered(id)) && impl_->input.input().mouse_down[0] && impl_->active_split_bounds.width > 0.0f) {
            impl_->active_split->right_fraction -= impl_->input.mouse_delta().x / impl_->active_split_bounds.width;
            clamp_pane_split(*impl_->active_split);
        }
        UiNode splitter;
        splitter.kind = NodeKind::splitter;
        splitter.id = id;
        splitter.layout = LayoutItem {impl_->active_split->splitter_thickness, impl_->active_split->splitter_thickness, 0.0f};
        splitter.focusable = true;
        splitter.splitter_side = 1;
        impl_->recorder.add(std::move(splitter));
    }

    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make(title);
    node.text = std::string(title);
    const float preferred = impl_->active_split != nullptr ? impl_->viewport.width * impl_->active_split->right_fraction : 180.0f;
    node.layout = LayoutItem {120.0f, preferred, 0.0f};
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope(title);
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
}

void Ui::bottom_pane(std::string_view title, const std::function<void()>& body) {
    if (impl_->active_split != nullptr) {
        const auto id = impl_->ids.make("bottom_splitter");
        impl_->add_interaction_probe(id, CursorKind::v_resize);
        if ((impl_->input.active(id) || impl_->input.hovered(id)) && impl_->input.input().mouse_down[0] && impl_->active_split_bounds.height > 0.0f) {
            impl_->active_split->bottom_fraction -= impl_->input.mouse_delta().y / impl_->active_split_bounds.height;
            clamp_pane_split(*impl_->active_split);
        }
        UiNode splitter;
        splitter.kind = NodeKind::splitter;
        splitter.id = id;
        splitter.layout = LayoutItem {impl_->active_split->splitter_thickness, impl_->active_split->splitter_thickness, 0.0f};
        splitter.focusable = true;
        splitter.splitter_side = 2;
        impl_->recorder.add(std::move(splitter));
    }

    UiNode node;
    node.kind = NodeKind::container;
    node.id = impl_->ids.make(title);
    node.text = std::string(title);
    const float preferred = impl_->active_split != nullptr ? impl_->viewport.height * impl_->active_split->bottom_fraction : 180.0f;
    node.layout = LayoutItem {90.0f, preferred, 0.0f};
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope(title);
    body();
    impl_->pop_scope();
    impl_->recorder.pop();
}

void Ui::label(std::string_view text) {
    UiNode node;
    node.kind = NodeKind::label;
    node.id = impl_->ids.make(text);
    node.text = std::string(text);
    node.layout = LayoutItem {22.0f, 22.0f, 0.0f};
    impl_->recorder.add(std::move(node));
}

bool Ui::button(std::string_view text) {
    return button(text, true);
}

bool Ui::button(std::string_view text, bool enabled) {
    const auto id = impl_->ids.make(text);
    if (enabled) {
        impl_->add_interaction_probe(id, true);
    }
    UiNode node;
    node.kind = NodeKind::button;
    node.id = id;
    node.text = std::string(text);
    node.layout = LayoutItem {30.0f, 30.0f, 0.0f};
    node.enabled = enabled;
    node.focusable = enabled;
    impl_->recorder.add(std::move(node));
    const auto& in = impl_->input.input();
    const bool mouse_clicked = impl_->input.hovered(id) && in.mouse_released[static_cast<std::size_t>(MouseButton::left)];
    const bool key_clicked = impl_->input.focused(id) && (in.key_pressed(Key::enter) || in.key_pressed(Key::space));
    return enabled && (mouse_clicked || key_clicked);
}

bool Ui::checkbox(std::string_view label_text, bool& value) {
    const auto id = impl_->ids.make(label_text);
    impl_->add_interaction_probe(id, true);
    UiNode node;
    node.kind = NodeKind::checkbox;
    node.id = id;
    node.text = std::string(value ? "[x] " : "[ ] ") + std::string(label_text);
    node.layout = LayoutItem {28.0f, 28.0f, 0.0f};
    node.focusable = true;
    impl_->recorder.add(std::move(node));
    const auto& in = impl_->input.input();
    const bool mouse_clicked = impl_->input.hovered(id) && in.mouse_released[0];
    const bool key_clicked = impl_->input.focused(id) && in.key_pressed(Key::space);
    if (mouse_clicked || key_clicked) {
        value = !value;
        return true;
    }
    return false;
}

bool Ui::radio(std::string_view label_text, bool selected) {
    const auto id = impl_->ids.make(label_text);
    impl_->add_interaction_probe(id, true);
    UiNode node;
    node.kind = NodeKind::radio;
    node.id = id;
    node.text = std::string(selected ? "(o) " : "( ) ") + std::string(label_text);
    node.layout = LayoutItem {28.0f, 28.0f, 0.0f};
    node.focusable = true;
    impl_->recorder.add(std::move(node));
    const auto& in = impl_->input.input();
    return (impl_->input.hovered(id) && in.mouse_released[0]) || (impl_->input.focused(id) && in.key_pressed(Key::space));
}

bool Ui::text_input(std::string& value) {
    TextInputState state {.cursor = value.size(), .selection_anchor = value.size()};
    return text_input(value.empty() ? std::string_view("text_input") : std::string_view(value), value, state);
}

bool Ui::text_input(std::string_view id_text, std::string& value, TextInputState& state) {
    const auto id = impl_->ids.make(id_text);
    impl_->add_interaction_probe(id, true);
    clamp_text_input_state(state, value.size());

    UiNode node;
    node.kind = NodeKind::text_input;
    node.id = id;
    const auto [selection_begin, selection_end] = selected_range(state);
    node.text = value.empty() ? std::string(" ") : value;
    if (selection_begin != selection_end) {
        node.text += " [sel " + std::to_string(selection_begin) + "-" + std::to_string(selection_end) + "]";
    } else if (impl_->input.focused(id)) {
        node.text += " |" + std::to_string(state.cursor);
    }
    node.layout = LayoutItem {30.0f, 30.0f, 0.0f};
    node.focusable = true;
    impl_->recorder.add(std::move(node));
    if (impl_->input.focused(id)) {
        return edit_text_value(value, state, impl_->input.input());
    }
    return false;
}

bool Ui::multiline_text(std::string& value, std::size_t visible_lines) {
    const auto id = impl_->ids.make(value.empty() ? "multiline_text" : value);
    impl_->add_interaction_probe(id, true);
    UiNode node;
    node.kind = NodeKind::multiline_text;
    node.id = id;
    const auto lines = std::max<std::size_t>(1, visible_lines);
    node.text = value.empty() ? std::string(" ") : value;
    node.layout = LayoutItem {static_cast<float>(lines) * 22.0f + 12.0f, static_cast<float>(lines) * 22.0f + 12.0f, 0.0f};
    node.focusable = true;
    impl_->recorder.add(std::move(node));
    if (impl_->input.focused(id) && !impl_->input.input().text_input_utf8.empty()) {
        value += impl_->input.input().text_input_utf8;
        return true;
    }
    return false;
}

bool Ui::search_box(std::string& query) {
    return text_input(query);
}

bool Ui::combo_box(std::string_view label, const std::vector<std::string>& options, std::string& query, std::optional<std::size_t>& selected) {
    ComboBoxState state;
    state.query = query;
    state.selected = selected;
    const bool changed = combo_box(label, options, state);
    query = state.query;
    selected = state.selected;
    return changed;
}

bool Ui::combo_box(std::string_view label, const std::vector<std::string>& options, ComboBoxState& state) {
    const auto id = impl_->ids.make(label);
    impl_->add_interaction_probe(id, true);
    const auto& in = impl_->input.input();
    const bool focused = impl_->input.focused(id);
    bool changed = false;

    if (focused) {
        state.open = true;
        if (!in.text_input_utf8.empty()) {
            state.query += in.text_input_utf8;
            state.highlighted.reset();
        }
    }

    auto matches = combo_matches(options, state.query);
    if (state.highlighted.has_value() && std::find(matches.begin(), matches.end(), *state.highlighted) == matches.end()) {
        state.highlighted.reset();
    }
    if (!state.highlighted.has_value() && !matches.empty()) {
        state.highlighted = matches.front();
    }

    if (focused && !matches.empty()) {
        auto highlighted_position = std::find(matches.begin(), matches.end(), state.highlighted.value_or(matches.front()));
        if (highlighted_position == matches.end()) {
            highlighted_position = matches.begin();
        }
        if (in.key_pressed(Key::down)) {
            ++highlighted_position;
            if (highlighted_position == matches.end()) {
                highlighted_position = matches.begin();
            }
            state.highlighted = *highlighted_position;
        }
        if (in.key_pressed(Key::up)) {
            if (highlighted_position == matches.begin()) {
                highlighted_position = matches.end();
            }
            --highlighted_position;
            state.highlighted = *highlighted_position;
        }
    }

    if (focused && in.key_pressed(Key::escape)) {
        state.open = false;
    }

    const bool mouse_select = impl_->input.hovered(id) && in.mouse_released[0];
    const bool key_select = focused && in.key_pressed(Key::enter);
    if ((mouse_select || key_select) && state.highlighted.has_value() && *state.highlighted < options.size()) {
        state.selected = state.highlighted;
        state.query = options[*state.highlighted];
        state.open = false;
        changed = true;
        matches = combo_matches(options, state.query);
    }

    UiNode node;
    node.kind = NodeKind::combo_box;
    node.id = id;
    node.text = std::string(label) + ": " + (state.query.empty() ? std::string("<filter>") : state.query);
    if (state.highlighted.has_value() && *state.highlighted < options.size()) {
        node.text += state.open ? " => " : " -> ";
        node.text += options[*state.highlighted];
    }
    if (state.open) {
        node.text += " (" + std::to_string(matches.size()) + ")";
    }
    node.layout = LayoutItem {32.0f, 32.0f, 0.0f};
    node.focusable = true;
    impl_->recorder.add(std::move(node));

    return changed;
}

bool Ui::slider(std::string_view label, float& value, float min_value, float max_value) {
    const auto id = impl_->ids.make(label);
    impl_->add_interaction_probe(id, true);
    const auto lo = std::min(min_value, max_value);
    const auto hi = std::max(min_value, max_value);
    const auto clamped = std::clamp(value, lo, hi);
    const float normalized = hi > lo ? (clamped - lo) / (hi - lo) : 0.0f;

    UiNode node;
    node.kind = NodeKind::slider;
    node.id = id;
    node.text = std::string(label) + ": " + std::to_string(static_cast<int>(std::round(normalized * 100.0f))) + "%";
    node.layout = LayoutItem {30.0f, 30.0f, 0.0f};
    node.focusable = true;
    impl_->recorder.add(std::move(node));

    if ((impl_->input.hovered(id) || impl_->input.active(id)) && impl_->input.input().mouse_down[0]) {
        if (const auto found = impl_->previous_bounds.find(id); found != impl_->previous_bounds.end() && found->second.width > 0.0f) {
            const float t = std::clamp((impl_->input.input().mouse_position.x - found->second.x) / found->second.width, 0.0f, 1.0f);
            value = lo + (hi - lo) * t;
            return true;
        }
    }
    value = clamped;
    return false;
}

void Ui::filter_bar(std::string_view summary) {
    label(summary);
}

void Ui::tree(const std::vector<std::string>& nodes) {
    TreeState state;
    (void)tree(nodes, state, nodes.size());
}

bool Ui::tree(const std::vector<std::string>& nodes, TreeState& state, std::size_t visible_rows) {
    const auto id = impl_->ids.make("tree");
    impl_->add_interaction_probe(id, true);
    const auto rows = std::max<std::size_t>(1u, visible_rows);
    const float row_height = impl_->theme.metrics.row_height;
    const float viewport_height = static_cast<float>(rows) * row_height;
    const float content_height = static_cast<float>(nodes.size()) * row_height;
    bool changed = false;

    if (const auto found = impl_->previous_bounds.find(id); found != impl_->previous_bounds.end()) {
        const auto bounds = found->second;
        if (impl_->input.hovered(id)) {
            state.scroll.offset_y = clamp_scroll_offset(
                state.scroll.offset_y - impl_->input.input().scroll_delta.y * state.scroll.wheel_step,
                content_height,
                bounds.height);
        }
        if (impl_->input.hovered(id) && impl_->input.input().mouse_released[0] && row_height > 0.0f) {
            const float content_top = bounds.y + impl_->theme.metrics.padding;
            const float local_y = std::max(0.0f, impl_->input.input().mouse_position.y - content_top);
            const auto row = static_cast<std::size_t>((local_y + state.scroll.offset_y) / row_height);
            if (row < nodes.size() && state.selected != row) {
                state.selected = row;
                changed = true;
            }
        }
    }

    state.visible = visible_range(state.scroll.offset_y, row_height, viewport_height, nodes.size());

    UiNode node;
    node.kind = NodeKind::container;
    node.id = id;
    node.text = "tree";
    node.layout = LayoutItem {viewport_height, viewport_height, 0.0f};
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope("tree");
    for (std::size_t row = state.visible.first; row < state.visible.second; ++row) {
        label((row == state.selected ? std::string("> ") : std::string("  ")) + nodes[row]);
    }
    impl_->pop_scope();
    impl_->recorder.pop();

    return changed;
}

void Ui::tabs(const std::vector<std::string>& labels, std::size_t& selected) {
    row([&] {
        for (std::size_t index = 0; index < labels.size(); ++index) {
            if (button(labels[index])) {
                selected = index;
            }
        }
    });
}

void Ui::data_table(TableAdapter& adapter) {
    const auto summary = table_summary_text(adapter, nullptr, adapter.row_count(), 0u, std::min<std::size_t>(adapter.row_count(), 8u));
    UiNode node;
    node.kind = NodeKind::table;
    node.id = impl_->ids.make("data_table");
    node.text = summary;
    node.layout = LayoutItem {120.0f, 220.0f, 1.0f};
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope("data_table");

    const auto add_line = [&](std::string text, float height = 22.0f) {
        UiNode line;
        line.kind = NodeKind::label;
        line.id = impl_->ids.make(text);
        line.text = std::move(text);
        line.layout = LayoutItem {height, height, 0.0f};
        impl_->recorder.add(std::move(line));
    };

    add_line(summary);
    add_line(table_header_text(adapter));
    const auto visible_end = std::min<std::size_t>(adapter.row_count(), 8u);
    for (std::size_t row = 0; row < visible_end; ++row) {
        add_line(table_row_text(adapter, row, nullptr));
    }

    impl_->pop_scope();
    impl_->recorder.pop();
}

bool Ui::data_table(TableAdapter& adapter, TableState& state) {
    const auto id = impl_->ids.make("data_table");
    impl_->add_interaction_probe(id, true);
    bool changed = false;
    float viewport_height = 220.0f;

    const auto row_count = adapter.row_count();
    auto ordered_rows = table_row_order(adapter, state);
    const auto& in = impl_->input.input();
    if (const auto found = impl_->previous_bounds.find(id); found != impl_->previous_bounds.end()) {
        const auto bounds = found->second;
        const float table_header_height = stacked_label_pitch(impl_->theme) * 2.0f;
        const float table_padding = impl_->theme.metrics.padding;
        viewport_height = std::max(0.0f, bounds.height - table_padding * 2.0f - table_header_height);
        if (impl_->input.hovered(id)) {
            const float content_height = static_cast<float>(ordered_rows.size()) * impl_->theme.metrics.row_height;
            state.scroll_offset = clamp_scroll_offset(state.scroll_offset - impl_->input.input().scroll_delta.y * 40.0f, content_height, viewport_height);
        }
        if (impl_->input.hovered(id) && impl_->input.input().mouse_released[0] && impl_->theme.metrics.row_height > 0.0f) {
            const float rows_top = bounds.y + table_padding + table_header_height;
            const float local_y = impl_->input.input().mouse_position.y - rows_top;
            if (local_y >= 0.0f) {
                const auto visible_row = static_cast<std::size_t>((local_y + state.scroll_offset) / impl_->theme.metrics.row_height);
                if (visible_row < ordered_rows.size() && state.selected_row != ordered_rows[visible_row]) {
                    state.selected_row = ordered_rows[visible_row];
                    changed = true;
                }
            }
        }
    }

    if (impl_->input.focused(id)) {
        if (state.editing.has_value()) {
            if (!in.text_input_utf8.empty()) {
                update_table_cell_edit(state, state.edit_value + in.text_input_utf8, std::chrono::steady_clock::now());
                changed = true;
            }
            if (in.key_pressed(Key::backspace) && !state.edit_value.empty()) {
                auto value = state.edit_value;
                value.pop_back();
                update_table_cell_edit(state, std::move(value), std::chrono::steady_clock::now());
                changed = true;
            }
            if (in.key_pressed(Key::enter)) {
                const auto result = commit_table_cell_edit(adapter, state);
                changed = changed || result.ok;
            }
            if (in.key_pressed(Key::escape)) {
                cancel_table_cell_edit(state);
                changed = true;
            }
        } else if (in.key_pressed(Key::enter) && state.selected_row < row_count) {
            if (const auto editable_column = first_editable_column(adapter)) {
                changed = begin_table_cell_edit(adapter, state, state.selected_row, *editable_column);
            }
        }
    }

    const auto [visible_begin, visible_end] = visible_range(state.scroll_offset, impl_->theme.metrics.row_height, viewport_height, ordered_rows.size());
    const auto summary = table_summary_text(adapter, &state, ordered_rows.size(), visible_begin, visible_end);
    UiNode node;
    node.kind = NodeKind::table;
    node.id = id;
    node.text = summary;
    node.layout = LayoutItem {120.0f, 220.0f, 1.0f};
    node.focusable = true;
    const auto index = impl_->recorder.add(std::move(node));
    impl_->recorder.push(index);
    impl_->push_scope("data_table");

    const auto add_line = [&](std::string text, float height = 22.0f) {
        UiNode line;
        line.kind = NodeKind::label;
        line.id = impl_->ids.make(text);
        line.text = std::move(text);
        line.layout = LayoutItem {height, height, 0.0f};
        impl_->recorder.add(std::move(line));
    };

    add_line(summary);
    add_line(table_header_text(adapter));
    for (std::size_t visible = visible_begin; visible < visible_end && visible < ordered_rows.size(); ++visible) {
        add_line(table_row_text(adapter, ordered_rows[visible], &state));
    }

    impl_->pop_scope();
    impl_->recorder.pop();
    return changed;
}

void Ui::form(FormState& form) {
    (void)this->form(form, false);
}

FormActions Ui::form(FormState& form, bool show_actions) {
    FormActions actions;
    const bool dirty = form.dirty || form.sync.dirty;
    const bool saving = form.saving || form.sync.saving || form.sync.save_pending;

    UiNode node;
    node.kind = NodeKind::form;
    node.id = impl_->ids.make("form");
    node.text = "Fields: " + std::to_string(form.fields.size());
    if (dirty) {
        node.text += " *";
    }
    if (saving) {
        node.text += " saving";
    }
    if (form.sync.last_save_failed) {
        node.text += " error";
    }
    if (!form.sync.message.empty()) {
        node.text += ": " + form.sync.message;
    }
    node.layout = show_actions ? LayoutItem {44.0f, 64.0f, 0.0f} : LayoutItem {100.0f, 180.0f, 1.0f};
    impl_->recorder.add(std::move(node));

    if (show_actions) {
        row([&] {
            if (button("Save", dirty && !saving)) {
                const auto result = commit_form(form);
                actions.saved = result.ok;
            }
            if (button("Cancel", dirty && !saving)) {
                cancel_form(form);
                actions.canceled = true;
            }
        });
    }
    return actions;
}

} // namespace zgui
