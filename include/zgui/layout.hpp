#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace zgui {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;

    [[nodiscard]] bool contains(Vec2 point) const noexcept;
    [[nodiscard]] float right() const noexcept { return x + width; }
    [[nodiscard]] float bottom() const noexcept { return y + height; }
};

enum class Axis {
    horizontal,
    vertical,
};

struct LayoutMetrics {
    float spacing = 6.0f;
    float padding = 8.0f;
    float row_height = 28.0f;
};

struct LayoutItem {
    float min_size = 0.0f;
    float preferred_size = 0.0f;
    float stretch = 0.0f;
};

struct FormGridSpec {
    float label_width = 120.0f;
    float row_height = 28.0f;
    float column_spacing = 8.0f;
    float row_spacing = 6.0f;
};

struct PaneSplitState {
    float left_fraction = 0.24f;
    float right_fraction = 0.28f;
    float top_fraction = 0.24f;
    float bottom_fraction = 0.28f;
    float min_fraction = 0.12f;
    float max_fraction = 0.60f;
    float splitter_thickness = 6.0f;
};

struct ScrollState {
    float offset_y = 0.0f;
    float wheel_step = 40.0f;
};

[[nodiscard]] std::vector<Rect> stack_layout(Rect bounds, Axis axis, const std::vector<LayoutItem>& items, float spacing);
[[nodiscard]] std::vector<Rect> grid_layout(
    Rect bounds,
    const std::vector<LayoutItem>& columns,
    const std::vector<LayoutItem>& rows,
    float column_spacing,
    float row_spacing);
[[nodiscard]] std::vector<std::pair<Rect, Rect>> form_grid_layout(Rect bounds, std::size_t row_count, FormGridSpec spec = {});
[[nodiscard]] std::optional<Rect> intersect_rect(Rect lhs, Rect rhs) noexcept;
[[nodiscard]] std::pair<std::size_t, std::size_t> visible_range(float scroll_offset, float row_height, float viewport_height, std::size_t row_count);
[[nodiscard]] float clamp_scroll_offset(float offset_y, float content_height, float viewport_height) noexcept;
void clamp_pane_split(PaneSplitState& state) noexcept;

} // namespace zgui
