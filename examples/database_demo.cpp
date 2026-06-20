#include <zgui/zgui.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace {

struct StressState {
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

void run_resize_minimize_stress(zgui::Application& app, StressState& state) {
    if (app.frame_info().index == 0u) {
        return;
    }
    if (!state.window_ops_done) {
        app.set_window_size(960, 600);
        app.set_window_size(1440, 900);
        app.minimize_window();
        app.restore_window();
        app.set_window_size(1180, 720);
        app.request_close();
        state.window_ops_done = true;
        return;
    }
    if (app.frame_info().index >= 3u) {
        app.request_close();
        return;
    }
}

} // namespace

int main(int argc, char** argv) {
    const bool stress = has_arg(argc, argv, "--stress");
    zgui::Application app({
        .title = stress ? "zGUI Database Demo Stress" : "zGUI Database Demo",
        .width = 1280,
        .height = 800,
        .enable_vsync = !stress,
    });

    zgui::InMemoryTable customers({"ID", "Customer", "Balance", "State"});
    for (int row = 0; row < 5000; ++row) {
        customers.add_row({
            std::to_string(row + 1),
            "Customer " + std::to_string(row + 1),
            std::to_string((row * 17) % 10000),
            row % 3 == 0 ? "Dirty" : "Clean",
        });
    }

    zgui::TableState table_state;
    std::string search_query;
    std::string filter_query;
    std::optional<std::size_t> selected_filter;
    const std::vector<std::string> filter_options {"Clean", "Dirty"};
    zgui::PaneSplitState split;
    std::string notes = "Autosave and refresh policies are owned by app data state.";
    zgui::FormState draft;
    draft.fields = {{"customer", "Customer", zgui::FieldKind::text, true}, {"balance", "Balance", zgui::FieldKind::decimal, true}};
    draft.values = {"Customer 1", "1200"};
    StressState stress_state;

    app.run([&](zgui::Ui& ui) {
        if (stress) {
            run_resize_minimize_stress(app, stress_state);
        }

        table_state.quick_filter = selected_filter.has_value() && *selected_filter < filter_options.size()
            ? filter_options[*selected_filter]
            : search_query;

        ui.app_shell([&] {
            ui.toolbar([&] {
                ui.button("Save");
                ui.search_box(search_query);
            });
            ui.split_view(split, [&] {
                ui.left_pane("Filters", [&] {
                    ui.filter_bar("All customers");
                    ui.combo_box("State", filter_options, filter_query, selected_filter);
                    ui.tree({"All", "Clean", "Dirty", "High balance", "Recently edited"});
                });
                ui.main_pane([&] {
                    ui.data_table(customers, table_state);
                });
                ui.right_pane("Inspector", [&] {
                    ui.multiline_text(notes, 4);
                    ui.form(draft);
                });
            });
            ui.status_bar(stress ? "5000 rows - resize/minimize stress active" : "5000 in-memory rows");
        });
    });
}
