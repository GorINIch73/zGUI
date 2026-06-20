#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <zgui/input.hpp>
#include <zgui/text.hpp>
#include <zgui/ui.hpp>

namespace zgui {

struct BackendDesc {
    std::string title;
    std::uint32_t width = 1280;
    std::uint32_t height = 800;
    bool resizable = true;
    bool vsync = true;
};

class VulkanGlfwBackend {
public:
    explicit VulkanGlfwBackend(const BackendDesc& desc);
    ~VulkanGlfwBackend();

    VulkanGlfwBackend(const VulkanGlfwBackend&) = delete;
    VulkanGlfwBackend& operator=(const VulkanGlfwBackend&) = delete;

    [[nodiscard]] bool should_close() const;
    void request_close();
    void set_window_size(std::uint32_t width, std::uint32_t height);
    void minimize_window();
    void restore_window();
    void poll_events();
    [[nodiscard]] Rect framebuffer_rect() const;
    [[nodiscard]] InputSnapshot input_snapshot();
    [[nodiscard]] std::uint32_t upload_font_atlas(const FontAtlas& atlas);
    void render(const DrawList& draw_list);
    void set_cursor(CursorKind cursor);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace zgui
