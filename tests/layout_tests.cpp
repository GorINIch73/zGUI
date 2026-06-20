#include "test_harness.hpp"

#include <zgui/layout.hpp>

void run_layout_tests() {
    const auto rects = zgui::stack_layout(
        {0.0f, 0.0f, 300.0f, 40.0f},
        zgui::Axis::horizontal,
        {{50.0f, 50.0f, 0.0f}, {50.0f, 50.0f, 1.0f}},
        10.0f);
    EXPECT_EQ(rects.size(), 2u);
    EXPECT_EQ(rects[0].width, 50.0f);
    EXPECT_EQ(rects[1].width, 240.0f);

    const auto [begin, end] = zgui::visible_range(45.0f, 20.0f, 60.0f, 100u);
    EXPECT_EQ(begin, 2u);
    EXPECT_EQ(end, 6u);
    EXPECT_EQ(zgui::clamp_scroll_offset(90.0f, 200.0f, 80.0f), 90.0f);
    EXPECT_EQ(zgui::clamp_scroll_offset(180.0f, 200.0f, 80.0f), 120.0f);
    EXPECT_EQ(zgui::clamp_scroll_offset(-20.0f, 200.0f, 80.0f), 0.0f);

    const auto cells = zgui::grid_layout(
        {0.0f, 0.0f, 320.0f, 90.0f},
        {{80.0f, 80.0f, 0.0f}, {40.0f, 40.0f, 1.0f}},
        {{20.0f, 20.0f, 0.0f}, {20.0f, 20.0f, 1.0f}},
        10.0f,
        5.0f);
    EXPECT_EQ(cells.size(), 4u);
    EXPECT_EQ(cells[0].width, 80.0f);
    EXPECT_EQ(cells[1].x, 90.0f);
    EXPECT_EQ(cells[1].width, 230.0f);
    EXPECT_EQ(cells[2].y, 25.0f);
    EXPECT_EQ(cells[2].height, 65.0f);

    const auto form_rows = zgui::form_grid_layout(
        {10.0f, 20.0f, 300.0f, 100.0f},
        2u,
        {.label_width = 90.0f, .row_height = 24.0f, .column_spacing = 12.0f, .row_spacing = 4.0f});
    EXPECT_EQ(form_rows.size(), 2u);
    EXPECT_EQ(form_rows[0].first.x, 10.0f);
    EXPECT_EQ(form_rows[0].first.width, 90.0f);
    EXPECT_EQ(form_rows[0].second.x, 112.0f);
    EXPECT_EQ(form_rows[0].second.width, 198.0f);
    EXPECT_EQ(form_rows[1].first.y, 48.0f);

    const auto clipped = zgui::intersect_rect({0.0f, 0.0f, 100.0f, 60.0f}, {20.0f, 10.0f, 50.0f, 80.0f});
    EXPECT_TRUE(clipped.has_value());
    EXPECT_EQ(clipped->x, 20.0f);
    EXPECT_EQ(clipped->y, 10.0f);
    EXPECT_EQ(clipped->width, 50.0f);
    EXPECT_EQ(clipped->height, 50.0f);
    EXPECT_TRUE(!zgui::intersect_rect({0.0f, 0.0f, 10.0f, 10.0f}, {20.0f, 20.0f, 5.0f, 5.0f}).has_value());

    zgui::PaneSplitState split;
    split.left_fraction = 0.8f;
    split.right_fraction = 0.8f;
    split.top_fraction = 0.8f;
    split.bottom_fraction = 0.8f;
    split.splitter_thickness = 10.0f;
    zgui::clamp_pane_split(split);
    EXPECT_TRUE(split.left_fraction + split.right_fraction <= 0.91f);
    EXPECT_TRUE(split.top_fraction + split.bottom_fraction <= 0.91f);
    EXPECT_EQ(split.splitter_thickness, 10.0f);
}
