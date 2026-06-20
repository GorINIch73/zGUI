#include "test_harness.hpp"

#include <zgui/ui.hpp>

#include <chrono>
#include <string_view>

namespace {

const zgui::DrawCommand* find_text_command(const zgui::DrawList& draw_list, std::string_view text) {
    for (const auto& command : draw_list.commands()) {
        if (command.kind == zgui::DrawCommand::Kind::text && command.text == text) {
            return &command;
        }
    }
    return nullptr;
}

const zgui::DrawCommand* find_text_command_containing(const zgui::DrawList& draw_list, std::string_view text) {
    for (const auto& command : draw_list.commands()) {
        if (command.kind == zgui::DrawCommand::Kind::text && command.text.find(text) != std::string::npos) {
            return &command;
        }
    }
    return nullptr;
}

bool same_color(zgui::Color lhs, zgui::Color rhs) {
    return lhs.r == rhs.r && lhs.g == rhs.g && lhs.b == rhs.b && lhs.a == rhs.a;
}

std::size_t count_commands(const zgui::DrawList& draw_list, zgui::DrawCommand::Kind kind) {
    std::size_t count = 0;
    for (const auto& command : draw_list.commands()) {
        if (command.kind == kind) {
            ++count;
        }
    }
    return count;
}

} // namespace

void run_ui_tests() {
    zgui::DrawList draw_list;
    draw_list.push_clip({0.0f, 0.0f, 10.0f, 10.0f});
    draw_list.pop_clip();
    EXPECT_EQ(draw_list.commands().size(), 2u);
    EXPECT_TRUE(draw_list.commands()[0].kind == zgui::DrawCommand::Kind::clip_push);
    EXPECT_TRUE(draw_list.commands()[1].kind == zgui::DrawCommand::Kind::clip_pop);
    draw_list.clear();

    const zgui::GlyphQuad glyph {
        .glyph = {.font_index = 0, .codepoint = U'A'},
        .bounds = {1.0f, 2.0f, 3.0f, 4.0f},
        .uv = {0.1f, 0.2f, 0.3f, 0.4f},
    };
    draw_list.glyphs(std::span<const zgui::GlyphQuad>(&glyph, 1), 7, {1.0f, 1.0f, 1.0f, 1.0f});
    EXPECT_EQ(draw_list.commands().size(), 1u);
    EXPECT_TRUE(draw_list.commands()[0].kind == zgui::DrawCommand::Kind::image);
    EXPECT_EQ(draw_list.commands()[0].texture_id, 7u);

    zgui::Ui ui;
    zgui::InputSnapshot input;
    ui.begin_frame({0.0f, 0.0f, 320.0f, 200.0f}, input);
    zgui::PaneSplitState split;
    std::string query;
    std::string body = "wrapped text";
    std::optional<std::size_t> selected;
    ui.app_shell([&] {
        ui.toolbar([&] {
            ui.button("Refresh");
        });
        ui.split_view(split, [&] {
            ui.left_pane("Left", [&] {
                ui.label("Rows");
            });
            ui.main_pane([&] {
                ui.combo_box("Filter", {"Alpha", "Beta"}, query, selected);
                ui.multiline_text(body, 3);
            });
            ui.right_pane("Right", [&] {
                ui.label("Inspector");
            });
        });
        ui.status_bar("Ready");
    });
    EXPECT_EQ(ui.draw_list().commands().size(), 0u);
    ui.end_frame();
    EXPECT_TRUE(!ui.draw_list().commands().empty());

    zgui::Ui themed_ui;
    const auto light = zgui::light_theme();
    themed_ui.set_theme(light);
    themed_ui.begin_frame({0.0f, 0.0f, 120.0f, 80.0f}, {});
    themed_ui.app_shell([&] {
        themed_ui.label("Light");
    });
    themed_ui.end_frame();
    EXPECT_TRUE(!themed_ui.draw_list().commands().empty());
    EXPECT_TRUE(same_color(themed_ui.draw_list().commands().front().color, light.window_bg));

    zgui::Ui layout_ui;
    layout_ui.begin_frame({0.0f, 0.0f, 360.0f, 240.0f}, {});
    layout_ui.app_shell([&] {
        layout_ui.grid(
            {{60.0f, 60.0f, 0.0f}, {60.0f, 60.0f, 1.0f}},
            {{24.0f, 24.0f, 0.0f}, {24.0f, 24.0f, 0.0f}},
            [&] {
                layout_ui.label("A");
                layout_ui.label("B");
                layout_ui.label("C");
                layout_ui.label("D");
            });
        layout_ui.form_grid(2u, [&] {
            layout_ui.label("Name");
            layout_ui.text_input(body);
            layout_ui.label("Notes");
            layout_ui.multiline_text(body, 2);
        });
    });
    layout_ui.end_frame();
    const auto* a = find_text_command(layout_ui.draw_list(), "A");
    const auto* b = find_text_command(layout_ui.draw_list(), "B");
    const auto* c = find_text_command(layout_ui.draw_list(), "C");
    const auto* name = find_text_command(layout_ui.draw_list(), "Name");
    EXPECT_TRUE(a != nullptr);
    EXPECT_TRUE(b != nullptr);
    EXPECT_TRUE(c != nullptr);
    EXPECT_TRUE(name != nullptr);
    if (a != nullptr && b != nullptr && c != nullptr) {
        EXPECT_TRUE(b->bounds.x > a->bounds.x);
        EXPECT_TRUE(c->bounds.y > a->bounds.y);
    }

    zgui::Ui scroll_ui;
    zgui::ScrollState scroll;
    auto draw_scroll_frame = [&scroll_ui, &scroll](zgui::InputSnapshot snapshot) {
        scroll_ui.begin_frame({0.0f, 0.0f, 240.0f, 140.0f}, snapshot);
        scroll_ui.app_shell([&] {
            scroll_ui.scroll_area(scroll, 260.0f, [&] {
                scroll_ui.label("Top");
                scroll_ui.label("Middle");
                scroll_ui.label("Bottom");
            });
        });
        scroll_ui.end_frame();
    };
    draw_scroll_frame({});
    const auto* top_before = find_text_command(scroll_ui.draw_list(), "Top");
    EXPECT_TRUE(top_before != nullptr);
    EXPECT_EQ(count_commands(scroll_ui.draw_list(), zgui::DrawCommand::Kind::clip_push), 1u);
    EXPECT_EQ(count_commands(scroll_ui.draw_list(), zgui::DrawCommand::Kind::clip_pop), 1u);
    const float top_y = top_before != nullptr ? top_before->bounds.y : 0.0f;

    zgui::InputSnapshot scrolled;
    scrolled.mouse_position = {30.0f, 30.0f};
    scrolled.scroll_delta = {0.0f, -1.0f};
    draw_scroll_frame(scrolled);
    const auto* top_after = find_text_command(scroll_ui.draw_list(), "Top");
    EXPECT_TRUE(top_after != nullptr);
    if (top_after != nullptr) {
        EXPECT_TRUE(scroll.offset_y > 0.0f);
        EXPECT_TRUE(top_after->bounds.y < top_y);
    }

    zgui::Ui disabled_ui;
    bool disabled_clicked = false;
    auto draw_disabled_frame = [&disabled_ui, &disabled_clicked](zgui::InputSnapshot snapshot) {
        disabled_ui.begin_frame({0.0f, 0.0f, 160.0f, 100.0f}, snapshot);
        disabled_ui.app_shell([&] {
            disabled_clicked = disabled_ui.button("Disabled", false);
        });
        disabled_ui.end_frame();
    };
    draw_disabled_frame({});
    zgui::InputSnapshot disabled_click;
    disabled_click.mouse_position = {30.0f, 30.0f};
    disabled_click.mouse_released[0] = true;
    draw_disabled_frame(disabled_click);
    EXPECT_TRUE(!disabled_clicked);
    const auto* disabled_text = find_text_command(disabled_ui.draw_list(), "Disabled");
    EXPECT_TRUE(disabled_text != nullptr);

    zgui::Ui narrow_text_ui;
    narrow_text_ui.begin_frame({0.0f, 0.0f, 96.0f, 80.0f}, {});
    narrow_text_ui.app_shell([&] {
        narrow_text_ui.label("This label is too long for the row");
    });
    narrow_text_ui.end_frame();
    const auto* clipped_label = find_text_command_containing(narrow_text_ui.draw_list(), "...");
    EXPECT_TRUE(clipped_label != nullptr);
    if (clipped_label != nullptr) {
        EXPECT_TRUE(clipped_label->text != "This label is too long for the row");
        EXPECT_TRUE(clipped_label->bounds.width > 0.0f);
    }

    zgui::Ui multiline_ui;
    std::string wrapped_body = "Alpha Beta Gamma";
    multiline_ui.begin_frame({0.0f, 0.0f, 120.0f, 120.0f}, {});
    multiline_ui.app_shell([&] {
        multiline_ui.multiline_text(wrapped_body, 3);
    });
    multiline_ui.end_frame();
    const auto* alpha_line = find_text_command(multiline_ui.draw_list(), "Alpha");
    const auto* beta_line = find_text_command(multiline_ui.draw_list(), "Beta");
    EXPECT_TRUE(alpha_line != nullptr);
    EXPECT_TRUE(beta_line != nullptr);
    if (alpha_line != nullptr && beta_line != nullptr) {
        EXPECT_TRUE(beta_line->bounds.y > alpha_line->bounds.y);
        EXPECT_EQ(alpha_line->bounds.width, beta_line->bounds.width);
    }

    zgui::InMemoryTable table({"ID", "Name"});
    table.set_column_editable(1u, true);
    table.add_row({"1", "Alpha"});
    table.add_row({"2", "Beta"});
    table.add_row({"3", "Gamma"});
    table.add_row({"4", "Delta"});
    table.add_row({"5", "Epsilon"});
    table.add_row({"6", "Zeta"});
    table.add_row({"7", "Eta"});
    table.add_row({"8", "Theta"});
    table.add_row({"9", "Iota"});
    table.add_row({"10", "Kappa"});
    zgui::TableState table_state;
    zgui::Ui table_ui;
    bool table_changed = false;
    auto draw_table_frame = [&] (zgui::InputSnapshot snapshot) {
        table_ui.begin_frame({0.0f, 0.0f, 900.0f, 180.0f}, snapshot);
        table_ui.app_shell([&] {
            table_changed = table_ui.data_table(table, table_state);
        });
        table_ui.end_frame();
    };
    draw_table_frame({});
    zgui::InputSnapshot table_click;
    table_click.mouse_position = {20.0f, 122.0f};
    table_click.mouse_released[0] = true;
    draw_table_frame(table_click);
    EXPECT_TRUE(table_changed);
    EXPECT_EQ(table_state.selected_row, 1u);
    const auto* selected_summary = find_text_command_containing(table_ui.draw_list(), "Selected: 1");
    EXPECT_TRUE(selected_summary != nullptr);
    EXPECT_TRUE(find_text_command(table_ui.draw_list(), "ID^ | Name^") != nullptr);
    EXPECT_TRUE(find_text_command(table_ui.draw_list(), "> #2 2 | Beta") != nullptr);
    EXPECT_TRUE(find_text_command(table_ui.draw_list(), "  #4 4 | Delta") != nullptr);

    zgui::InputSnapshot table_scroll;
    table_scroll.mouse_position = {20.0f, 122.0f};
    table_scroll.scroll_delta = {0.0f, -1.0f};
    draw_table_frame(table_scroll);
    EXPECT_TRUE(table_state.scroll_offset > 0.0f);

    table_state.quick_filter = "kappa";
    table_state.scroll_offset = 0.0f;
    draw_table_frame({});
    const auto* filtered_summary = find_text_command_containing(table_ui.draw_list(), "Matched: 1");
    EXPECT_TRUE(filtered_summary != nullptr);

    zgui::IdStack table_ids;
    table_ids.push("app_shell");
    const auto table_id = table_ids.make("data_table");
    table_state.quick_filter.clear();
    table_ui.input().focus(table_id);
    zgui::InputSnapshot table_edit_start;
    table_edit_start.keys_pressed = {zgui::Key::enter};
    draw_table_frame(table_edit_start);
    EXPECT_TRUE(table_state.editing.has_value());
    EXPECT_EQ(table_state.editing->row, 1u);
    EXPECT_EQ(table_state.editing->column, 1u);
    EXPECT_TRUE(find_text_command(table_ui.draw_list(), "> #2 2 | Beta_") != nullptr);

    zgui::InputSnapshot table_edit_text;
    table_edit_text.text_input_utf8 = "X";
    draw_table_frame(table_edit_text);
    EXPECT_EQ(table_state.edit_value, "BetaX");
    EXPECT_TRUE(table_state.sync.dirty);

    zgui::InputSnapshot table_edit_commit;
    table_edit_commit.keys_pressed = {zgui::Key::enter};
    draw_table_frame(table_edit_commit);
    EXPECT_EQ(table.cell_text(1u, 1u), "BetaX");
    EXPECT_TRUE(!table_state.editing.has_value());

    zgui::FormState action_form;
    action_form.fields = {{"name", "Name", zgui::FieldKind::text, true}};
    action_form.values = {"Ada"};
    action_form.clean_values = {"Ada"};
    zgui::mark_form_edited(action_form, std::chrono::steady_clock::now());
    bool form_saved = false;
    action_form.commit = [&](const zgui::FormState&) {
        form_saved = true;
        return zgui::CommitResult {.ok = true, .message = "stored"};
    };
    zgui::Ui form_ui;
    zgui::FormActions form_actions;
    auto draw_form_frame = [&] (zgui::InputSnapshot snapshot) {
        form_ui.begin_frame({0.0f, 0.0f, 420.0f, 180.0f}, snapshot);
        form_ui.app_shell([&] {
            form_actions = form_ui.form(action_form, true);
        });
        form_ui.end_frame();
    };
    draw_form_frame({});
    const auto* dirty_summary = find_text_command(form_ui.draw_list(), "Fields: 1 *");
    EXPECT_TRUE(dirty_summary != nullptr);

    zgui::InputSnapshot save_click;
    save_click.mouse_position = {30.0f, 102.0f};
    save_click.mouse_released[0] = true;
    draw_form_frame(save_click);
    EXPECT_TRUE(form_saved);
    EXPECT_TRUE(form_actions.saved);
    EXPECT_TRUE(!action_form.dirty);
    draw_form_frame({});
    const auto* saved_summary = find_text_command(form_ui.draw_list(), "Fields: 1: stored");
    EXPECT_TRUE(saved_summary != nullptr);

    zgui::Ui dialog_ui;
    zgui::DialogState dialog_state {.open = true};
    bool dialog_recorded = false;
    auto draw_dialog_frame = [&] (zgui::InputSnapshot snapshot) {
        dialog_ui.begin_frame({0.0f, 0.0f, 320.0f, 200.0f}, snapshot);
        dialog_ui.app_shell([&] {
            dialog_recorded = dialog_ui.dialog("Confirm", dialog_state, [&] {
                dialog_ui.label("Dialog body");
            });
        });
        dialog_ui.end_frame();
    };
    draw_dialog_frame({});
    EXPECT_TRUE(dialog_recorded);
    EXPECT_TRUE(find_text_command(dialog_ui.draw_list(), "Confirm") != nullptr);
    EXPECT_TRUE(find_text_command(dialog_ui.draw_list(), "Dialog body") != nullptr);

    zgui::InputSnapshot dialog_escape;
    dialog_escape.keys_pressed = {zgui::Key::escape};
    draw_dialog_frame(dialog_escape);
    EXPECT_TRUE(!dialog_state.open);
    EXPECT_TRUE(dialog_state.close_requested);

    zgui::IdStack ids;
    ids.push("app_shell");
    const auto keyboard_button_id = ids.make("Keyboard");
    const auto keyboard_checkbox_id = ids.make("Keyboard Toggle");
    const auto keyboard_radio_id = ids.make("Keyboard Radio");

    zgui::Ui keyboard_ui;
    bool keyboard_button_clicked = false;
    bool keyboard_toggle = false;
    bool keyboard_radio_clicked = false;
    auto draw_keyboard_frame = [&] (zgui::InputSnapshot snapshot) {
        keyboard_ui.begin_frame({0.0f, 0.0f, 260.0f, 180.0f}, snapshot);
        keyboard_ui.app_shell([&] {
            keyboard_button_clicked = keyboard_ui.button("Keyboard");
            keyboard_ui.checkbox("Keyboard Toggle", keyboard_toggle);
            keyboard_radio_clicked = keyboard_ui.radio("Keyboard Radio", false);
        });
        keyboard_ui.end_frame();
    };

    keyboard_ui.input().focus(keyboard_button_id);
    zgui::InputSnapshot enter_key;
    enter_key.keys_pressed = {zgui::Key::enter};
    draw_keyboard_frame(enter_key);
    EXPECT_TRUE(keyboard_button_clicked);

    keyboard_ui.input().focus(keyboard_checkbox_id);
    zgui::InputSnapshot space_key;
    space_key.keys_pressed = {zgui::Key::space};
    draw_keyboard_frame(space_key);
    EXPECT_TRUE(keyboard_toggle);

    keyboard_ui.input().focus(keyboard_radio_id);
    draw_keyboard_frame(space_key);
    EXPECT_TRUE(keyboard_radio_clicked);

    zgui::Ui combo_ui;
    zgui::ComboBoxState combo_state;
    const std::vector<std::string> combo_options {"Alpha", "Alpine", "Beta"};
    bool combo_changed = false;
    zgui::IdStack combo_ids;
    combo_ids.push("app_shell");
    const auto combo_id = combo_ids.make("Status");
    auto draw_combo_frame = [&] (zgui::InputSnapshot snapshot) {
        combo_ui.begin_frame({0.0f, 0.0f, 260.0f, 120.0f}, snapshot);
        combo_ui.app_shell([&] {
            combo_changed = combo_ui.combo_box("Status", combo_options, combo_state);
        });
        combo_ui.end_frame();
    };

    combo_ui.input().focus(combo_id);
    zgui::InputSnapshot combo_type;
    combo_type.text_input_utf8 = "Al";
    draw_combo_frame(combo_type);
    EXPECT_TRUE(combo_state.open);
    EXPECT_TRUE(combo_state.highlighted.has_value());
    EXPECT_EQ(*combo_state.highlighted, 0u);

    zgui::InputSnapshot combo_down;
    combo_down.keys_pressed = {zgui::Key::down};
    draw_combo_frame(combo_down);
    EXPECT_EQ(*combo_state.highlighted, 1u);

    zgui::InputSnapshot combo_enter;
    combo_enter.keys_pressed = {zgui::Key::enter};
    draw_combo_frame(combo_enter);
    EXPECT_TRUE(combo_changed);
    EXPECT_TRUE(combo_state.selected.has_value());
    EXPECT_EQ(*combo_state.selected, 1u);
    EXPECT_EQ(combo_state.query, "Alpine");
    EXPECT_TRUE(!combo_state.open);

    zgui::Ui text_ui;
    std::string editable = "abcd";
    zgui::TextInputState text_state {.cursor = 2u, .selection_anchor = 2u};
    zgui::IdStack text_ids;
    text_ids.push("app_shell");
    const auto text_id = text_ids.make("field");
    auto draw_text_frame = [&] (zgui::InputSnapshot snapshot) {
        text_ui.begin_frame({0.0f, 0.0f, 260.0f, 120.0f}, snapshot);
        text_ui.app_shell([&] {
            text_ui.text_input("field", editable, text_state);
        });
        text_ui.end_frame();
    };

    text_ui.input().focus(text_id);
    zgui::InputSnapshot insert_text;
    insert_text.text_input_utf8 = "Z";
    draw_text_frame(insert_text);
    EXPECT_EQ(editable, "abZcd");
    EXPECT_EQ(text_state.cursor, 3u);

    zgui::InputSnapshot select_left;
    select_left.keys_pressed = {zgui::Key::left};
    select_left.shift_down = true;
    draw_text_frame(select_left);
    EXPECT_EQ(text_state.cursor, 2u);
    EXPECT_EQ(text_state.selection_anchor, 3u);

    zgui::InputSnapshot replace_selection;
    replace_selection.text_input_utf8 = "Y";
    draw_text_frame(replace_selection);
    EXPECT_EQ(editable, "abYcd");
    EXPECT_EQ(text_state.cursor, 3u);
    EXPECT_EQ(text_state.selection_anchor, 3u);

    zgui::InputSnapshot erase_previous;
    erase_previous.keys_pressed = {zgui::Key::backspace};
    draw_text_frame(erase_previous);
    EXPECT_EQ(editable, "abcd");
    EXPECT_EQ(text_state.cursor, 2u);

    zgui::Ui tree_ui;
    zgui::TreeState tree_state;
    std::vector<std::string> tree_nodes {"Zero", "One", "Two", "Three", "Four", "Five"};
    bool tree_changed = false;
    auto draw_tree_frame = [&] (zgui::InputSnapshot snapshot) {
        tree_ui.begin_frame({0.0f, 0.0f, 240.0f, 180.0f}, snapshot);
        tree_ui.app_shell([&] {
            tree_changed = tree_ui.tree(tree_nodes, tree_state, 3);
        });
        tree_ui.end_frame();
    };
    draw_tree_frame({});
    EXPECT_EQ(tree_state.visible.first, 0u);
    EXPECT_EQ(tree_state.visible.second, 4u);
    EXPECT_TRUE(find_text_command(tree_ui.draw_list(), "  Four") == nullptr);

    zgui::InputSnapshot tree_scroll;
    tree_scroll.mouse_position = {24.0f, 40.0f};
    tree_scroll.scroll_delta = {0.0f, -1.0f};
    draw_tree_frame(tree_scroll);
    EXPECT_TRUE(tree_state.scroll.offset_y > 0.0f);
    EXPECT_TRUE(tree_state.visible.first > 0u);

    zgui::InputSnapshot tree_click;
    tree_click.mouse_position = {24.0f, 54.0f};
    tree_click.mouse_released[0] = true;
    draw_tree_frame(tree_click);
    EXPECT_TRUE(tree_changed);
    EXPECT_TRUE(tree_state.selected < tree_nodes.size());
}
