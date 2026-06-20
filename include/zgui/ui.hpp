#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <zgui/data.hpp>
#include <zgui/ids.hpp>
#include <zgui/input.hpp>
#include <zgui/layout.hpp>
#include <zgui/style.hpp>
#include <zgui/text.hpp>

namespace zgui {

struct DrawCommand {
    enum class Kind {
        rect,
        text,
        image,
        clip_push,
        clip_pop,
    };

    Kind kind = Kind::rect;
    Rect bounds {};
    Color color {};
    float radius = 0.0f;
    std::string text;
    Rect uv {};
    std::uint32_t texture_id = 0;
};

class DrawList {
public:
    void clear();
    void rect(Rect bounds, Color color, float radius = 0.0f);
    void text(Vec2 origin, std::string_view text, Color color, float max_width = 0.0f);
    void image(Rect bounds, Rect uv, std::uint32_t texture_id, Color tint = {1.0f, 1.0f, 1.0f, 1.0f});
    void glyphs(std::span<const GlyphQuad> glyphs, std::uint32_t texture_id, Color tint);
    void push_clip(Rect bounds);
    void pop_clip();
    [[nodiscard]] const std::vector<DrawCommand>& commands() const noexcept;

private:
    std::vector<DrawCommand> commands_;
};

struct FormActions {
    bool saved = false;
    bool canceled = false;
};

struct TextInputState {
    std::size_t cursor = 0;
    std::size_t selection_anchor = 0;
};

struct TreeState {
    std::size_t selected = static_cast<std::size_t>(-1);
    ScrollState scroll;
    std::pair<std::size_t, std::size_t> visible {0, 0};
};

struct DialogState {
    bool open = false;
    bool close_requested = false;
};

class Ui {
public:
    Ui();
    ~Ui();

    Ui(const Ui&) = delete;
    Ui& operator=(const Ui&) = delete;
    Ui(Ui&&) noexcept;
    Ui& operator=(Ui&&) noexcept;

    void begin_frame(Rect viewport, InputSnapshot input);
    void end_frame();

    void set_theme(Theme theme);
    [[nodiscard]] const Theme& theme() const noexcept;
    [[nodiscard]] DrawList& draw_list() noexcept;
    [[nodiscard]] const DrawList& draw_list() const noexcept;
    [[nodiscard]] InputRouter& input() noexcept;

    void app_shell(const std::function<void()>& body);
    void row(const std::function<void()>& body);
    void column(const std::function<void()>& body);
    void grid(const std::vector<LayoutItem>& columns, const std::vector<LayoutItem>& rows, const std::function<void()>& body);
    void form_grid(std::size_t row_count, const FormGridSpec& spec, const std::function<void()>& body);
    void form_grid(std::size_t row_count, const std::function<void()>& body);
    void scroll_area(ScrollState& state, float content_height, const std::function<void()>& body);
    void toolbar(const std::function<void()>& body);
    void status_bar(std::string_view text);
    bool dialog(std::string_view title, DialogState& state, const std::function<void()>& body);
    void split_view(const std::function<void()>& body);
    void split_view(PaneSplitState& state, const std::function<void()>& body);
    void vertical_split_view(PaneSplitState& state, const std::function<void()>& body);
    void left_pane(std::string_view title, const std::function<void()>& body);
    void top_pane(std::string_view title, const std::function<void()>& body);
    void main_pane(const std::function<void()>& body);
    void right_pane(std::string_view title, const std::function<void()>& body);
    void bottom_pane(std::string_view title, const std::function<void()>& body);

    void label(std::string_view text);
    bool button(std::string_view text);
    bool button(std::string_view text, bool enabled);
    bool checkbox(std::string_view label, bool& value);
    bool radio(std::string_view label, bool selected);
    bool text_input(std::string& value);
    bool text_input(std::string_view id, std::string& value, TextInputState& state);
    bool multiline_text(std::string& value, std::size_t visible_lines = 4);
    bool search_box(std::string& query);
    bool combo_box(std::string_view label, const std::vector<std::string>& options, std::string& query, std::optional<std::size_t>& selected);
    bool combo_box(std::string_view label, const std::vector<std::string>& options, ComboBoxState& state);
    bool slider(std::string_view label, float& value, float min_value, float max_value);
    void filter_bar(std::string_view summary);
    void tree(const std::vector<std::string>& nodes);
    bool tree(const std::vector<std::string>& nodes, TreeState& state, std::size_t visible_rows = 12);
    void tabs(const std::vector<std::string>& labels, std::size_t& selected);
    void data_table(TableAdapter& adapter);
    bool data_table(TableAdapter& adapter, TableState& state);
    void form(FormState& form);
    FormActions form(FormState& form, bool show_actions);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace zgui
