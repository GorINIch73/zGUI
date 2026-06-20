#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <zgui/text.hpp>
#include <zgui/ui.hpp>

namespace zgui {

struct ApplicationDesc {
    std::string title = "zGUI";
    std::uint32_t width = 1280;
    std::uint32_t height = 800;
    bool resizable = true;
    bool enable_vsync = true;
};

struct FrameInfo {
    std::uint64_t index = 0;
    double delta_seconds = 0.0;
    double elapsed_seconds = 0.0;
};

class Application {
public:
    explicit Application(ApplicationDesc desc);
    ~Application();

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;
    Application(Application&&) noexcept;
    Application& operator=(Application&&) noexcept;

    void run(const std::function<void(Ui&)>& frame);
    void request_close();
    void set_window_size(std::uint32_t width, std::uint32_t height);
    void minimize_window();
    void restore_window();
    [[nodiscard]] std::uint32_t upload_font_atlas(const FontAtlas& atlas);

    [[nodiscard]] const ApplicationDesc& desc() const noexcept;
    [[nodiscard]] const FrameInfo& frame_info() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace zgui
