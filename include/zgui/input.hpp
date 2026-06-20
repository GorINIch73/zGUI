#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <zgui/ids.hpp>
#include <zgui/layout.hpp>

namespace zgui {

enum class Key {
    unknown,
    tab,
    enter,
    escape,
    backspace,
    left,
    right,
    up,
    down,
    home,
    end,
    space,
};

enum class MouseButton : std::uint8_t {
    left = 0,
    right = 1,
    middle = 2,
};

enum class CursorKind {
    arrow,
    hand,
    h_resize,
    v_resize,
};

struct InputSnapshot {
    Vec2 mouse_position {};
    Vec2 scroll_delta {};
    std::array<bool, 3> mouse_down {};
    std::array<bool, 3> mouse_pressed {};
    std::array<bool, 3> mouse_released {};
    std::vector<Key> keys_pressed;
    std::string text_input_utf8;
    bool shift_down = false;
    float dpi_scale = 1.0f;

    [[nodiscard]] bool key_pressed(Key key) const noexcept;
};

class InputRouter {
public:
    void begin_frame(const InputSnapshot& input);
    void offer(WidgetId id, Rect bounds, bool focusable);
    void offer(WidgetId id, Rect bounds, CursorKind cursor);
    void activate(WidgetId id);
    void focus(WidgetId id);

    [[nodiscard]] bool hovered(WidgetId id) const noexcept;
    [[nodiscard]] bool active(WidgetId id) const noexcept;
    [[nodiscard]] bool focused(WidgetId id) const noexcept;
    [[nodiscard]] bool hover_focusable() const noexcept;
    [[nodiscard]] CursorKind cursor_kind() const noexcept;
    [[nodiscard]] std::optional<WidgetId> hovered_id() const noexcept;
    [[nodiscard]] std::optional<WidgetId> focused_id() const noexcept;
    [[nodiscard]] const InputSnapshot& input() const noexcept;
    [[nodiscard]] Vec2 mouse_delta() const noexcept;

private:
    InputSnapshot input_ {};
    Vec2 previous_mouse_position_ {};
    Vec2 mouse_delta_ {};
    std::optional<WidgetId> hovered_;
    std::optional<WidgetId> active_;
    std::optional<WidgetId> focused_;
    bool hover_focusable_ = false;
    CursorKind cursor_kind_ = CursorKind::arrow;
};

} // namespace zgui
