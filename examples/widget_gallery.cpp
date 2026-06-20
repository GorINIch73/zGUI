#include <zgui/zgui.hpp>

#include <chrono>
#include <string>
#include <vector>

int main() {
    zgui::Application app({
        .title = "zGUI Widget Gallery",
        .width = 1100,
        .height = 760,
    });

    bool enabled = true;
    bool dark_mode = true;
    std::size_t tab = 0;
    zgui::PaneSplitState split;
    std::string search;
    std::string notes = "Multiline notes wrap in the text renderer layer. Кириллица рендерится backend atlas.";
    zgui::ScrollState inspector_scroll;
    zgui::TreeState navigation_state;
    zgui::DialogState about_dialog;
    std::optional<std::size_t> selected_status;
    zgui::TableState table_state;
    std::vector<std::string> statuses {"Ready", "Saving", "Error", "Archived"};
    zgui::InMemoryTable table({"ID", "Name", "Status"});
    table.set_column_editable(1u, true);
    table.set_column_editable(2u, true);
    table.add_row({"1", "Alpha", "Ready"});
    table.add_row({"2", "Beta", "Saving"});

    zgui::FormState form;
    form.fields = {{"name", "Name", zgui::FieldKind::text, true}, {"email", "Email", zgui::FieldKind::text, false}};
    form.values = {"Ada", "ada@example.test"};
    zgui::TextInputState name_input {.cursor = form.values[0].size(), .selection_anchor = form.values[0].size()};
    zgui::TextInputState email_input {.cursor = form.values[1].size(), .selection_anchor = form.values[1].size()};
    form.clean_values = form.values;
    form.commit = [](const zgui::FormState&) {
        return zgui::CommitResult {.ok = true, .message = "saved"};
    };

    app.run([&](zgui::Ui& ui) {
        ui.set_theme(dark_mode ? zgui::dark_theme() : zgui::light_theme());
        ui.app_shell([&] {
            ui.toolbar([&] {
                ui.button("Refresh");
                ui.checkbox("Dark", dark_mode);
                if (ui.button("About")) {
                    about_dialog.open = true;
                }
                ui.search_box(search);
            });
            ui.split_view(split, [&] {
                ui.left_pane("Navigation", [&] {
                    ui.tree({"Customers", "Orders", "Reports", "Invoices", "Vendors", "Products", "Tasks", "Audit", "Settings"}, navigation_state, 6);
                });
                ui.main_pane([&] {
                    ui.tabs({"Table", "Form", "Settings"}, tab);
                    ui.row([&] {
                        ui.checkbox("Enabled", enabled);
                        ui.combo_box("Status", statuses, search, selected_status);
                    });
                    table_state.quick_filter = search;
                    ui.data_table(table, table_state);
                });
                ui.right_pane("Inspector", [&] {
                    ui.scroll_area(inspector_scroll, 360.0f, [&] {
                        ui.form_grid(2u, [&] {
                            ui.label("Name");
                            if (ui.text_input("name", form.values[0], name_input)) {
                                zgui::mark_form_edited(form, std::chrono::steady_clock::now());
                            }
                            ui.label("Email");
                            if (ui.text_input("email", form.values[1], email_input)) {
                                zgui::mark_form_edited(form, std::chrono::steady_clock::now());
                            }
                        });
                        ui.multiline_text(notes, 5);
                        ui.form(form, true);
                    });
                });
            });
            ui.dialog("About zGUI", about_dialog, [&] {
                ui.label("zGUI widget gallery");
                ui.label("Modal dialog base");
                if (ui.button("Close")) {
                    about_dialog.open = false;
                    about_dialog.close_requested = true;
                }
            });
            ui.status_bar("Ready");
        });
    });
}
