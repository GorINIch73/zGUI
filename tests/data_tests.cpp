#include "test_harness.hpp"

#include <zgui/data.hpp>

#include <chrono>

void run_data_tests() {
    zgui::InMemoryTable table({"A", "B"});
    table.add_row({"1", "2"});
    table.add_row({"3", "Alpha"});
    table.add_row({"2", "Beta"});
    table.set_column_editable(1u, true);
    EXPECT_EQ(table.row_count(), 3u);
    EXPECT_EQ(table.column_count(), 2u);
    EXPECT_EQ(table.cell_text(0, 1), "2");
    EXPECT_EQ(table.column_spec(0).label, "A");

    zgui::TableState table_state;
    table_state.quick_filter = "alp";
    auto order = zgui::table_row_order(table, table_state);
    EXPECT_EQ(order.size(), 1u);
    EXPECT_EQ(order[0], 1u);

    table_state.quick_filter.clear();
    table_state.sort_column = 0u;
    table_state.sort_direction = zgui::SortDirection::descending;
    order = zgui::table_row_order(table, table_state);
    EXPECT_EQ(order[0], 1u);
    EXPECT_EQ(order[1], 2u);
    EXPECT_EQ(order[2], 0u);
    EXPECT_TRUE(zgui::next_sort_direction(zgui::SortDirection::none) == zgui::SortDirection::ascending);
    EXPECT_TRUE(zgui::next_sort_direction(zgui::SortDirection::ascending) == zgui::SortDirection::descending);
    EXPECT_TRUE(zgui::next_sort_direction(zgui::SortDirection::descending) == zgui::SortDirection::none);

    table_state.scroll_offset = 20.0f;
    const auto visible_rows = zgui::visible_table_rows(table, table_state, 20.0f, 20.0f);
    EXPECT_EQ(visible_rows.size(), 2u);
    EXPECT_EQ(visible_rows[0], 2u);

    EXPECT_TRUE(zgui::begin_table_cell_edit(table, table_state, 0u, 1u));
    EXPECT_EQ(table_state.edit_value, "2");
    zgui::update_table_cell_edit(table_state, "two", std::chrono::steady_clock::now());
    EXPECT_TRUE(table_state.sync.dirty);
    const auto cell_saved = zgui::commit_table_cell_edit(table, table_state);
    EXPECT_TRUE(cell_saved.ok);
    EXPECT_EQ(table.cell_text(0u, 1u), "two");
    EXPECT_TRUE(!table_state.editing.has_value());
    EXPECT_TRUE(!table_state.sync.dirty);

    EXPECT_TRUE(!zgui::begin_table_cell_edit(table, table_state, 0u, 0u));
    EXPECT_TRUE(zgui::begin_table_cell_edit(table, table_state, 1u, 1u));
    zgui::cancel_table_cell_edit(table_state);
    EXPECT_TRUE(!table_state.editing.has_value());

    zgui::FormState form;
    form.fields = {{"name", "Name", zgui::FieldKind::text, true}};
    form.values = {" "};
    const auto issues = zgui::validate_required_fields(form);
    EXPECT_EQ(issues.size(), 1u);
    const auto failed_commit = zgui::commit_form(form);
    EXPECT_TRUE(!failed_commit.ok);
    EXPECT_TRUE(form.sync.last_save_failed);

    form.values = {"Ada"};
    bool commit_called = false;
    form.commit = [&](const zgui::FormState& committed) {
        commit_called = true;
        EXPECT_EQ(committed.values[0], "Ada");
        return zgui::CommitResult {.ok = true, .message = "stored"};
    };
    zgui::mark_form_edited(form, std::chrono::steady_clock::now());
    EXPECT_TRUE(form.dirty);
    EXPECT_TRUE(form.sync.dirty);
    const auto saved = zgui::commit_form(form);
    EXPECT_TRUE(saved.ok);
    EXPECT_TRUE(commit_called);
    EXPECT_TRUE(!form.dirty);
    EXPECT_TRUE(!form.sync.dirty);
    EXPECT_EQ(form.clean_values[0], "Ada");
    EXPECT_EQ(form.sync.message, "stored");

    form.values[0] = "Grace";
    zgui::mark_form_edited(form, std::chrono::steady_clock::now());
    zgui::cancel_form(form);
    EXPECT_EQ(form.values[0], "Ada");
    EXPECT_TRUE(!form.dirty);
    EXPECT_TRUE(!form.sync.dirty);

    zgui::DataSyncState sync;
    const auto now = std::chrono::steady_clock::now();
    EXPECT_TRUE(zgui::auto_refresh_due(sync, {.enabled = true, .interval = std::chrono::milliseconds(1000)}, now));
    sync.dirty = true;
    sync.last_edit = now - std::chrono::milliseconds(1500);
    EXPECT_TRUE(zgui::auto_save_due(sync, {.enabled = true, .debounce = std::chrono::milliseconds(1000)}, now));
    zgui::mark_save_started(sync);
    EXPECT_TRUE(sync.saving);
    zgui::mark_save_finished(sync, {.ok = true, .message = "saved"});
    EXPECT_TRUE(!sync.dirty);
    EXPECT_TRUE(!sync.saving);
    EXPECT_EQ(sync.message, "saved");

    const std::vector<std::string> options {"Ready", "Saving", "Archived"};
    const auto match = zgui::first_combo_match(options, "sav");
    EXPECT_TRUE(match.has_value());
    EXPECT_EQ(*match, 1u);
    const auto combo_rows = zgui::combo_matches(options, "");
    EXPECT_EQ(combo_rows.size(), 3u);
    EXPECT_EQ(combo_rows[0], 0u);
    EXPECT_EQ(combo_rows[1], 1u);
    EXPECT_EQ(combo_rows[2], 2u);
}
