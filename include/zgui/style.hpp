#pragma once

#include <cstdint>
#include <string>
#include <zgui/layout.hpp>

namespace zgui {

struct Color {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

struct Theme {
    std::string name = "dark";
    Color window_bg {0.10f, 0.11f, 0.12f, 1.0f};
    Color panel_bg {0.14f, 0.15f, 0.16f, 1.0f};
    Color control_bg {0.20f, 0.21f, 0.22f, 1.0f};
    Color control_hot {0.28f, 0.34f, 0.42f, 1.0f};
    Color control_active {0.16f, 0.55f, 0.72f, 1.0f};
    Color accent {0.16f, 0.55f, 0.72f, 1.0f};
    Color text {0.91f, 0.92f, 0.93f, 1.0f};
    Color muted_text {0.62f, 0.65f, 0.68f, 1.0f};
    LayoutMetrics metrics {};
};

[[nodiscard]] Theme dark_theme();
[[nodiscard]] Theme light_theme();

} // namespace zgui
