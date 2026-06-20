#include <zgui/application.hpp>

#include "backend/vulkan_glfw_backend.hpp"

#include <chrono>

namespace zgui {

struct Application::Impl {
    explicit Impl(ApplicationDesc app_desc)
        : desc(std::move(app_desc))
        , backend(BackendDesc {
              .title = desc.title,
              .width = desc.width,
              .height = desc.height,
              .resizable = desc.resizable,
              .vsync = desc.enable_vsync,
          }) {}

    ApplicationDesc desc;
    VulkanGlfwBackend backend;
    Ui ui;
    FrameInfo frame_info;
};

Application::Application(ApplicationDesc desc)
    : impl_(std::make_unique<Impl>(std::move(desc))) {}

Application::~Application() = default;
Application::Application(Application&&) noexcept = default;
Application& Application::operator=(Application&&) noexcept = default;

void Application::run(const std::function<void(Ui&)>& frame) {
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    auto previous = start;

    while (!impl_->backend.should_close()) {
        impl_->backend.poll_events();

        const auto now = clock::now();
        impl_->frame_info.delta_seconds = std::chrono::duration<double>(now - previous).count();
        impl_->frame_info.elapsed_seconds = std::chrono::duration<double>(now - start).count();
        previous = now;

        impl_->ui.begin_frame(impl_->backend.framebuffer_rect(), impl_->backend.input_snapshot());
        frame(impl_->ui);
        impl_->ui.end_frame();
        if (impl_->backend.should_close()) {
            break;
        }
        impl_->backend.set_cursor(impl_->ui.input().cursor_kind());
        impl_->backend.render(impl_->ui.draw_list());

        ++impl_->frame_info.index;
    }
}

void Application::request_close() {
    impl_->backend.request_close();
}

void Application::set_window_size(std::uint32_t width, std::uint32_t height) {
    impl_->backend.set_window_size(width, height);
}

void Application::minimize_window() {
    impl_->backend.minimize_window();
}

void Application::restore_window() {
    impl_->backend.restore_window();
}

std::uint32_t Application::upload_font_atlas(const FontAtlas& atlas) {
    return impl_->backend.upload_font_atlas(atlas);
}

const ApplicationDesc& Application::desc() const noexcept {
    return impl_->desc;
}

const FrameInfo& Application::frame_info() const noexcept {
    return impl_->frame_info;
}

} // namespace zgui
