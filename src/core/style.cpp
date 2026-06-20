#include <zgui/style.hpp>

namespace zgui {

Theme dark_theme() {
    return Theme {};
}

Theme light_theme() {
    Theme theme;
    theme.name = "light";
    theme.window_bg = {0.94f, 0.95f, 0.96f, 1.0f};
    theme.panel_bg = {0.99f, 0.99f, 0.98f, 1.0f};
    theme.control_bg = {0.88f, 0.90f, 0.91f, 1.0f};
    theme.control_hot = {0.78f, 0.84f, 0.88f, 1.0f};
    theme.control_active = {0.05f, 0.42f, 0.62f, 1.0f};
    theme.accent = {0.05f, 0.42f, 0.62f, 1.0f};
    theme.text = {0.10f, 0.12f, 0.14f, 1.0f};
    theme.muted_text = {0.38f, 0.42f, 0.45f, 1.0f};
    return theme;
}

} // namespace zgui
