#include <zgui/input.hpp>

#include <algorithm>

namespace zgui {

bool InputSnapshot::key_pressed(Key key) const noexcept {
    return std::find(keys_pressed.begin(), keys_pressed.end(), key) != keys_pressed.end();
}

void InputRouter::begin_frame(const InputSnapshot& input) {
    previous_mouse_position_ = input_.mouse_position;
    input_ = input;
    mouse_delta_ = {input_.mouse_position.x - previous_mouse_position_.x, input_.mouse_position.y - previous_mouse_position_.y};
    hovered_.reset();
    hover_focusable_ = false;
    cursor_kind_ = CursorKind::arrow;
    if (input.mouse_released[static_cast<std::size_t>(MouseButton::left)]) {
        active_.reset();
    }
}

void InputRouter::offer(WidgetId id, Rect bounds, bool focusable) {
    offer(id, bounds, focusable ? CursorKind::hand : CursorKind::arrow);
}

void InputRouter::offer(WidgetId id, Rect bounds, CursorKind cursor) {
    if (bounds.contains(input_.mouse_position)) {
        hovered_ = id;
        hover_focusable_ = cursor != CursorKind::arrow;
        cursor_kind_ = cursor;
        if (input_.mouse_pressed[static_cast<std::size_t>(MouseButton::left)]) {
            active_ = id;
            if (cursor != CursorKind::arrow) {
                focused_ = id;
            }
        }
    }
}

void InputRouter::activate(WidgetId id) {
    active_ = id;
}

void InputRouter::focus(WidgetId id) {
    focused_ = id;
}

bool InputRouter::hovered(WidgetId id) const noexcept {
    return hovered_ == id;
}

bool InputRouter::active(WidgetId id) const noexcept {
    return active_ == id;
}

bool InputRouter::focused(WidgetId id) const noexcept {
    return focused_ == id;
}

bool InputRouter::hover_focusable() const noexcept {
    return hover_focusable_;
}

CursorKind InputRouter::cursor_kind() const noexcept {
    return cursor_kind_;
}

std::optional<WidgetId> InputRouter::hovered_id() const noexcept {
    return hovered_;
}

std::optional<WidgetId> InputRouter::focused_id() const noexcept {
    return focused_;
}

const InputSnapshot& InputRouter::input() const noexcept {
    return input_;
}

Vec2 InputRouter::mouse_delta() const noexcept {
    return mouse_delta_;
}

} // namespace zgui
