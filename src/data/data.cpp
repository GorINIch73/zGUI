#include <zgui/data.hpp>
#include <zgui/layout.hpp>
#include <zgui/validation.hpp>

#include <algorithm>
#include <cctype>
#include <numeric>

namespace zgui {
namespace {

[[nodiscard]] bool contains_case_insensitive(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    const auto lower = [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    };
    return std::search(
               haystack.begin(),
               haystack.end(),
               needle.begin(),
               needle.end(),
               [&](char lhs, char rhs) {
                   return lower(static_cast<unsigned char>(lhs)) == lower(static_cast<unsigned char>(rhs));
               })
        != haystack.end();
}

} // namespace

TableColumnSpec TableAdapter::column_spec(std::size_t column) const {
    return TableColumnSpec {
        .name = column_name(column),
        .label = column_name(column),
    };
}

InMemoryTable::InMemoryTable(std::vector<std::string> columns)
    : columns_(std::move(columns))
    , editable_columns_(columns_.size(), false) {}

void InMemoryTable::add_row(std::vector<std::string> cells) {
    rows_.push_back(std::move(cells));
}

void InMemoryTable::set_column_editable(std::size_t column, bool editable) {
    if (column < editable_columns_.size()) {
        editable_columns_[column] = editable;
    }
}

std::size_t InMemoryTable::row_count() const {
    return rows_.size();
}

std::size_t InMemoryTable::column_count() const {
    return columns_.size();
}

std::string InMemoryTable::column_name(std::size_t column) const {
    return column < columns_.size() ? columns_[column] : std::string {};
}

std::string InMemoryTable::cell_text(std::size_t row, std::size_t column) const {
    if (row >= rows_.size() || column >= rows_[row].size()) {
        return {};
    }
    return rows_[row][column];
}

TableColumnSpec InMemoryTable::column_spec(std::size_t column) const {
    return TableColumnSpec {
        .name = column_name(column),
        .label = column_name(column),
        .editable = column < editable_columns_.size() ? editable_columns_[column] : false,
    };
}

bool TableAdapter::set_cell_text(std::size_t, std::size_t, std::string) {
    return false;
}

bool InMemoryTable::set_cell_text(std::size_t row, std::size_t column, std::string value) {
    if (row >= rows_.size() || column >= columns_.size() || !column_spec(column).editable) {
        return false;
    }
    if (column >= rows_[row].size()) {
        rows_[row].resize(column + 1u);
    }
    rows_[row][column] = std::move(value);
    return true;
}

SortDirection next_sort_direction(SortDirection current) noexcept {
    if (current == SortDirection::none) {
        return SortDirection::ascending;
    }
    if (current == SortDirection::ascending) {
        return SortDirection::descending;
    }
    return SortDirection::none;
}

std::vector<std::size_t> table_row_order(const TableAdapter& adapter, const TableState& state) {
    std::vector<std::size_t> rows(adapter.row_count());
    std::iota(rows.begin(), rows.end(), 0u);

    if (!state.quick_filter.empty()) {
        rows.erase(
            std::remove_if(rows.begin(), rows.end(), [&](std::size_t row) {
                for (std::size_t column = 0; column < adapter.column_count(); ++column) {
                    if (contains_case_insensitive(adapter.cell_text(row, column), state.quick_filter)) {
                        return false;
                    }
                }
                return true;
            }),
            rows.end());
    }

    if (state.sort_direction != SortDirection::none && state.sort_column < adapter.column_count()) {
        std::stable_sort(rows.begin(), rows.end(), [&](std::size_t lhs, std::size_t rhs) {
            const auto left = adapter.cell_text(lhs, state.sort_column);
            const auto right = adapter.cell_text(rhs, state.sort_column);
            if (state.sort_direction == SortDirection::ascending) {
                return left < right;
            }
            return left > right;
        });
    }

    return rows;
}

std::vector<std::size_t> visible_table_rows(const TableAdapter& adapter, const TableState& state, float viewport_height, float row_height) {
    const auto ordered = table_row_order(adapter, state);
    const auto [begin, end] = visible_range(state.scroll_offset, row_height, viewport_height, ordered.size());
    return {ordered.begin() + static_cast<std::ptrdiff_t>(begin), ordered.begin() + static_cast<std::ptrdiff_t>(end)};
}

bool begin_table_cell_edit(const TableAdapter& adapter, TableState& state, std::size_t row, std::size_t column) {
    if (row >= adapter.row_count() || column >= adapter.column_count() || !adapter.column_spec(column).editable) {
        return false;
    }
    state.editing = TableCell {.row = row, .column = column};
    state.edit_value = adapter.cell_text(row, column);
    return true;
}

void update_table_cell_edit(TableState& state, std::string value, std::chrono::steady_clock::time_point now) {
    if (!state.editing.has_value()) {
        return;
    }
    state.edit_value = std::move(value);
    mark_edited(state.sync, now);
}

CommitResult commit_table_cell_edit(TableAdapter& adapter, TableState& state) {
    if (!state.editing.has_value()) {
        return {.ok = false, .message = "no active cell edit"};
    }
    mark_save_started(state.sync);
    const auto cell = *state.editing;
    const bool ok = adapter.set_cell_text(cell.row, cell.column, state.edit_value);
    CommitResult result {
        .ok = ok,
        .message = ok ? "cell saved" : "cell is not editable",
    };
    mark_save_finished(state.sync, result);
    if (ok) {
        state.editing.reset();
        state.edit_value.clear();
    }
    return result;
}

void cancel_table_cell_edit(TableState& state) {
    state.editing.reset();
    state.edit_value.clear();
}

std::vector<ValidationIssue> validate_required_fields(const FormState& form) {
    std::vector<ValidationIssue> issues;
    const auto count = std::min(form.fields.size(), form.values.size());
    for (std::size_t index = 0; index < count; ++index) {
        if (form.fields[index].required && is_blank(form.values[index])) {
            issues.push_back({form.fields[index].name, form.fields[index].label + " is required"});
        }
    }
    return issues;
}

bool auto_refresh_due(const DataSyncState& state, AutoRefreshPolicy policy, std::chrono::steady_clock::time_point now) {
    if (!policy.enabled || state.refresh_pending || policy.interval.count() <= 0) {
        return false;
    }
    if (state.last_refresh == std::chrono::steady_clock::time_point {}) {
        return true;
    }
    return now - state.last_refresh >= policy.interval;
}

bool auto_save_due(const DataSyncState& state, AutoSavePolicy policy, std::chrono::steady_clock::time_point now) {
    if (!policy.enabled || !state.dirty || state.save_pending || state.saving || policy.debounce.count() < 0) {
        return false;
    }
    if (state.last_edit == std::chrono::steady_clock::time_point {}) {
        return true;
    }
    return now - state.last_edit >= policy.debounce;
}

std::optional<std::size_t> first_combo_match(const std::vector<std::string>& options, std::string_view query) {
    const auto matches = combo_matches(options, query);
    if (matches.empty()) {
        return std::nullopt;
    }
    return matches.front();
}

std::vector<std::size_t> combo_matches(const std::vector<std::string>& options, std::string_view query) {
    std::vector<std::size_t> matches;
    for (std::size_t index = 0; index < options.size(); ++index) {
        if (contains_case_insensitive(options[index], query)) {
            matches.push_back(index);
        }
    }
    return matches;
}

void mark_edited(DataSyncState& state, std::chrono::steady_clock::time_point now) {
    state.dirty = true;
    state.last_edit = now;
    state.last_save_failed = false;
}

void mark_refreshed(DataSyncState& state, std::chrono::steady_clock::time_point now) {
    state.refresh_pending = false;
    state.last_refresh = now;
}

void mark_save_started(DataSyncState& state) {
    state.save_pending = true;
    state.saving = true;
}

void mark_save_finished(DataSyncState& state, CommitResult result) {
    state.save_pending = false;
    state.saving = false;
    state.last_save_failed = !result.ok;
    state.message = std::move(result.message);
    if (result.ok) {
        state.dirty = false;
    }
}

void mark_form_edited(FormState& form, std::chrono::steady_clock::time_point now) {
    form.dirty = true;
    mark_edited(form.sync, now);
}

CommitResult commit_form(FormState& form) {
    form.issues = validate_required_fields(form);
    if (!form.issues.empty()) {
        form.sync.last_save_failed = true;
        form.sync.message = form.issues.front().message;
        return {.ok = false, .message = form.sync.message};
    }

    form.saving = true;
    mark_save_started(form.sync);
    CommitResult result = form.commit ? form.commit(form) : CommitResult {.ok = true, .message = "saved"};
    mark_save_finished(form.sync, result);
    form.saving = form.sync.saving;
    if (result.ok) {
        form.clean_values = form.values;
        form.dirty = false;
    }
    return result;
}

void cancel_form(FormState& form) {
    if (!form.clean_values.empty()) {
        form.values = form.clean_values;
    }
    form.dirty = false;
    form.saving = false;
    form.sync.dirty = false;
    form.sync.save_pending = false;
    form.sync.saving = false;
    form.sync.last_save_failed = false;
    form.sync.message.clear();
    form.issues.clear();
}

bool is_blank(std::string_view text) noexcept {
    for (const unsigned char ch : text) {
        if (ch != ' ' && ch != '\t' && ch != '\n' && ch != '\r') {
            return false;
        }
    }
    return true;
}

} // namespace zgui
