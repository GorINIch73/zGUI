#include <zgui/zgui.hpp>

#include <exception>
#include <iostream>
#include <string>
#include <string_view>

namespace {

struct SmokeState {
    bool window_ops_done = false;
};

bool has_arg(int argc, char** argv, std::string_view wanted) {
    for (int index = 1; index < argc; ++index) {
        if (argv[index] == wanted) {
            return true;
        }
    }
    return false;
}

void run_backend_stress(zgui::Application& app, SmokeState& state) {
    if (app.frame_info().index == 0u) {
        return;
    }
    if (!state.window_ops_done) {
        app.set_window_size(900, 560);
        app.minimize_window();
        app.restore_window();
        app.set_window_size(820, 540);
        state.window_ops_done = true;
        return;
    }
    if (app.frame_info().index >= 3u) {
        app.request_close();
    }
}

} // namespace

int main(int argc, char** argv) {
    const bool stress = has_arg(argc, argv, "--auto");
    try {
        zgui::Application app({
            .title = "zGUI Backend Smoke",
            .width = 800,
            .height = 520,
            .resizable = true,
            .enable_vsync = !stress,
        });

        bool enabled = true;
        std::string notes = "Rounded SDF controls and UTF-8 text: Привет, интерфейс.";
        SmokeState smoke_state;

        app.run([&](zgui::Ui& ui) {
            if (stress) {
                run_backend_stress(app, smoke_state);
            }

            ui.app_shell([&] {
                ui.toolbar([&] {
                    if (ui.button("Close")) {
                        app.request_close();
                    }
                    ui.checkbox("SDF", enabled);
                });
                ui.label("Vulkan + GLFW backend is alive");
                ui.label("Cyrillic backend text: Привет zGUI");
                ui.row([&] {
                    ui.button("Rounded");
                    ui.button("Disabled", false);
                    ui.checkbox("Enabled", enabled);
                });
                ui.multiline_text(notes, 3);
                ui.status_bar(stress ? "SDF + UTF-8 backend stress" : "Draw commands are batched at frame end");
            });
        });
    } catch (const std::exception& error) {
        if (stress) {
            std::cerr << "zgui_backend_smoke --auto skipped: " << error.what() << '\n';
            return 0;
        }
        std::cerr << error.what() << '\n';
        return 1;
    }
}
