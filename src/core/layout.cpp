#include <zgui/layout.hpp>

#include <cmath>

namespace zgui {
namespace {

std::vector<float> resolve_track_sizes(const std::vector<LayoutItem>& items, float available) {
    std::vector<float> sizes;
    sizes.reserve(items.size());

    float fixed = 0.0f;
    float stretch = 0.0f;
    for (const auto& item : items) {
        const float size = std::max(item.min_size, item.preferred_size);
        sizes.push_back(size);
        fixed += size;
        stretch += std::max(0.0f, item.stretch);
    }

    const float extra = std::max(0.0f, available - fixed);
    if (stretch > 0.0f && extra > 0.0f) {
        for (std::size_t index = 0; index < items.size(); ++index) {
            if (items[index].stretch > 0.0f) {
                sizes[index] += extra * (items[index].stretch / stretch);
            }
        }
    }
    return sizes;
}

} // namespace

bool Rect::contains(Vec2 point) const noexcept {
    return point.x >= x && point.x < right() && point.y >= y && point.y < bottom();
}

std::vector<Rect> stack_layout(Rect bounds, Axis axis, const std::vector<LayoutItem>& items, float spacing) {
    std::vector<Rect> result;
    result.reserve(items.size());
    if (items.empty()) {
        return result;
    }

    const float total_spacing = spacing * static_cast<float>(items.size() - 1);
    const float available = std::max(0.0f, (axis == Axis::horizontal ? bounds.width : bounds.height) - total_spacing);
    const auto sizes = resolve_track_sizes(items, available);

    float cursor = axis == Axis::horizontal ? bounds.x : bounds.y;
    for (const auto size : sizes) {
        if (axis == Axis::horizontal) {
            result.push_back(Rect {cursor, bounds.y, size, bounds.height});
        } else {
            result.push_back(Rect {bounds.x, cursor, bounds.width, size});
        }
        cursor += size + spacing;
    }
    return result;
}

std::vector<Rect> grid_layout(
    Rect bounds,
    const std::vector<LayoutItem>& columns,
    const std::vector<LayoutItem>& rows,
    float column_spacing,
    float row_spacing) {
    std::vector<Rect> result;
    result.reserve(columns.size() * rows.size());
    if (columns.empty() || rows.empty()) {
        return result;
    }

    const float total_column_spacing = column_spacing * static_cast<float>(columns.size() - 1);
    const float total_row_spacing = row_spacing * static_cast<float>(rows.size() - 1);
    const auto column_sizes = resolve_track_sizes(columns, std::max(0.0f, bounds.width - total_column_spacing));
    const auto row_sizes = resolve_track_sizes(rows, std::max(0.0f, bounds.height - total_row_spacing));

    float y = bounds.y;
    for (const auto row_height : row_sizes) {
        float x = bounds.x;
        for (const auto column_width : column_sizes) {
            result.push_back(Rect {x, y, column_width, row_height});
            x += column_width + column_spacing;
        }
        y += row_height + row_spacing;
    }
    return result;
}

std::vector<std::pair<Rect, Rect>> form_grid_layout(Rect bounds, std::size_t row_count, FormGridSpec spec) {
    std::vector<std::pair<Rect, Rect>> result;
    result.reserve(row_count);
    if (row_count == 0) {
        return result;
    }

    const float label_width = std::max(0.0f, spec.label_width);
    const float row_height = std::max(0.0f, spec.row_height);
    const float column_spacing = std::max(0.0f, spec.column_spacing);
    const float row_spacing = std::max(0.0f, spec.row_spacing);
    const float field_x = bounds.x + label_width + column_spacing;
    const float field_width = std::max(0.0f, bounds.right() - field_x);

    float y = bounds.y;
    for (std::size_t index = 0; index < row_count; ++index) {
        result.push_back({
            Rect {bounds.x, y, label_width, row_height},
            Rect {field_x, y, field_width, row_height},
        });
        y += row_height + row_spacing;
    }
    return result;
}

std::optional<Rect> intersect_rect(Rect lhs, Rect rhs) noexcept {
    const float x0 = std::max(lhs.x, rhs.x);
    const float y0 = std::max(lhs.y, rhs.y);
    const float x1 = std::min(lhs.right(), rhs.right());
    const float y1 = std::min(lhs.bottom(), rhs.bottom());
    if (x1 <= x0 || y1 <= y0) {
        return std::nullopt;
    }
    return Rect {x0, y0, x1 - x0, y1 - y0};
}

std::pair<std::size_t, std::size_t> visible_range(float scroll_offset, float row_height, float viewport_height, std::size_t row_count) {
    if (row_height <= 0.0f || viewport_height <= 0.0f || row_count == 0) {
        return {0, 0};
    }
    const auto first = static_cast<std::size_t>(std::max(0.0f, std::floor(scroll_offset / row_height)));
    const auto visible = static_cast<std::size_t>(std::ceil(viewport_height / row_height)) + 1;
    const auto begin = std::min(first, row_count);
    const auto end = std::min(row_count, begin + visible);
    return {begin, end};
}

float clamp_scroll_offset(float offset_y, float content_height, float viewport_height) noexcept {
    const float max_offset = std::max(0.0f, content_height - viewport_height);
    return std::clamp(offset_y, 0.0f, max_offset);
}

void clamp_pane_split(PaneSplitState& state) noexcept {
    const float min_value = std::clamp(state.min_fraction, 0.0f, 0.95f);
    const float max_value = std::clamp(std::max(state.max_fraction, min_value), min_value, 0.95f);
    state.min_fraction = min_value;
    state.max_fraction = max_value;
    state.left_fraction = std::clamp(state.left_fraction, min_value, max_value);
    state.right_fraction = std::clamp(state.right_fraction, min_value, max_value);
    state.top_fraction = std::clamp(state.top_fraction, min_value, max_value);
    state.bottom_fraction = std::clamp(state.bottom_fraction, min_value, max_value);
    if (state.left_fraction + state.right_fraction > 0.90f) {
        const float scale = 0.90f / (state.left_fraction + state.right_fraction);
        state.left_fraction *= scale;
        state.right_fraction *= scale;
    }
    if (state.top_fraction + state.bottom_fraction > 0.90f) {
        const float scale = 0.90f / (state.top_fraction + state.bottom_fraction);
        state.top_fraction *= scale;
        state.bottom_fraction *= scale;
    }
}

} // namespace zgui
