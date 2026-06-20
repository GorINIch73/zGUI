#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace zgui {

enum class FieldKind {
    text,
    integer,
    decimal,
    boolean,
    date,
};

enum class SortDirection {
    none,
    ascending,
    descending,
};

struct FieldSpec {
    std::string name;
    std::string label;
    FieldKind kind = FieldKind::text;
    bool required = false;
};

struct ValidationIssue {
    std::string field;
    std::string message;
};

struct CommitResult {
    bool ok = true;
    std::string message;
};

struct AutoRefreshPolicy {
    bool enabled = false;
    std::chrono::milliseconds interval {5000};
};

struct AutoSavePolicy {
    bool enabled = false;
    std::chrono::milliseconds debounce {1000};
};

struct DataSyncState {
    bool dirty = false;
    bool refresh_pending = false;
    bool save_pending = false;
    bool saving = false;
    bool last_save_failed = false;
    std::chrono::steady_clock::time_point last_refresh {};
    std::chrono::steady_clock::time_point last_edit {};
    std::string message;
};

struct TableColumnSpec {
    std::string name;
    std::string label;
    FieldKind kind = FieldKind::text;
    float width = 140.0f;
    bool sortable = true;
    bool editable = false;
};

struct TableCell {
    std::size_t row = static_cast<std::size_t>(-1);
    std::size_t column = static_cast<std::size_t>(-1);
};

struct TableState {
    std::size_t selected_row = static_cast<std::size_t>(-1);
    std::size_t sort_column = static_cast<std::size_t>(-1);
    SortDirection sort_direction = SortDirection::none;
    float scroll_offset = 0.0f;
    std::string quick_filter;
    std::optional<TableCell> editing;
    std::string edit_value;
    DataSyncState sync;
};

struct ComboBoxState {
    std::string query;
    std::optional<std::size_t> selected;
    std::optional<std::size_t> highlighted;
    bool open = false;
};

class TableAdapter {
public:
    virtual ~TableAdapter() = default;
    [[nodiscard]] virtual std::size_t row_count() const = 0;
    [[nodiscard]] virtual std::size_t column_count() const = 0;
    [[nodiscard]] virtual std::string column_name(std::size_t column) const = 0;
    [[nodiscard]] virtual std::string cell_text(std::size_t row, std::size_t column) const = 0;
    [[nodiscard]] virtual TableColumnSpec column_spec(std::size_t column) const;
    virtual bool set_cell_text(std::size_t row, std::size_t column, std::string value);
};

class InMemoryTable final : public TableAdapter {
public:
    explicit InMemoryTable(std::vector<std::string> columns = {});
    void add_row(std::vector<std::string> cells);
    void set_column_editable(std::size_t column, bool editable);

    [[nodiscard]] std::size_t row_count() const override;
    [[nodiscard]] std::size_t column_count() const override;
    [[nodiscard]] std::string column_name(std::size_t column) const override;
    [[nodiscard]] std::string cell_text(std::size_t row, std::size_t column) const override;
    [[nodiscard]] TableColumnSpec column_spec(std::size_t column) const override;
    bool set_cell_text(std::size_t row, std::size_t column, std::string value) override;

private:
    std::vector<std::string> columns_;
    std::vector<bool> editable_columns_;
    std::vector<std::vector<std::string>> rows_;
};

struct FormState {
    std::vector<FieldSpec> fields;
    std::vector<std::string> values;
    std::vector<std::string> clean_values;
    bool dirty = false;
    bool saving = false;
    DataSyncState sync;
    std::vector<ValidationIssue> issues;
    std::function<CommitResult(const FormState&)> commit;
};

[[nodiscard]] std::vector<ValidationIssue> validate_required_fields(const FormState& form);
[[nodiscard]] SortDirection next_sort_direction(SortDirection current) noexcept;
[[nodiscard]] std::vector<std::size_t> table_row_order(const TableAdapter& adapter, const TableState& state);
[[nodiscard]] std::vector<std::size_t> visible_table_rows(const TableAdapter& adapter, const TableState& state, float viewport_height, float row_height);
[[nodiscard]] bool begin_table_cell_edit(const TableAdapter& adapter, TableState& state, std::size_t row, std::size_t column);
void update_table_cell_edit(TableState& state, std::string value, std::chrono::steady_clock::time_point now);
[[nodiscard]] CommitResult commit_table_cell_edit(TableAdapter& adapter, TableState& state);
void cancel_table_cell_edit(TableState& state);
[[nodiscard]] bool auto_refresh_due(const DataSyncState& state, AutoRefreshPolicy policy, std::chrono::steady_clock::time_point now);
[[nodiscard]] bool auto_save_due(const DataSyncState& state, AutoSavePolicy policy, std::chrono::steady_clock::time_point now);
[[nodiscard]] std::optional<std::size_t> first_combo_match(const std::vector<std::string>& options, std::string_view query);
[[nodiscard]] std::vector<std::size_t> combo_matches(const std::vector<std::string>& options, std::string_view query);
void mark_edited(DataSyncState& state, std::chrono::steady_clock::time_point now);
void mark_refreshed(DataSyncState& state, std::chrono::steady_clock::time_point now);
void mark_save_started(DataSyncState& state);
void mark_save_finished(DataSyncState& state, CommitResult result);
void mark_form_edited(FormState& form, std::chrono::steady_clock::time_point now);
[[nodiscard]] CommitResult commit_form(FormState& form);
void cancel_form(FormState& form);

} // namespace zgui
