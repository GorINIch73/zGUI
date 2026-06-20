#include "test_harness.hpp"

#include <zgui/input.hpp>

void run_input_tests() {
    zgui::InputSnapshot keys;
    keys.keys_pressed = {zgui::Key::space, zgui::Key::enter};
    EXPECT_TRUE(keys.key_pressed(zgui::Key::space));
    EXPECT_TRUE(!keys.key_pressed(zgui::Key::escape));

    zgui::InputRouter router;
    zgui::InputSnapshot input;
    input.mouse_position = {5.0f, 5.0f};
    input.mouse_pressed[0] = true;
    router.begin_frame(input);
    router.offer(42, {0.0f, 0.0f, 10.0f, 10.0f}, true);
    EXPECT_TRUE(router.hovered(42));
    EXPECT_TRUE(router.active(42));
    EXPECT_TRUE(router.focused(42));
    EXPECT_TRUE(router.hover_focusable());
    EXPECT_TRUE(router.cursor_kind() == zgui::CursorKind::hand);

    input.mouse_pressed[0] = false;
    router.begin_frame(input);
    router.offer(7, {0.0f, 0.0f, 10.0f, 10.0f}, false);
    EXPECT_TRUE(router.hovered(7));
    EXPECT_TRUE(!router.hover_focusable());
    EXPECT_TRUE(router.cursor_kind() == zgui::CursorKind::arrow);

    input.mouse_position = {9.0f, 3.0f};
    router.begin_frame(input);
    EXPECT_EQ(router.mouse_delta().x, 4.0f);
    EXPECT_EQ(router.mouse_delta().y, -2.0f);

    router.offer(11, {0.0f, 0.0f, 12.0f, 8.0f}, zgui::CursorKind::h_resize);
    EXPECT_TRUE(router.hovered(11));
    EXPECT_TRUE(router.cursor_kind() == zgui::CursorKind::h_resize);
}
