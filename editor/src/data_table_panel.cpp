// SPDX-License-Identifier: Apache-2.0
// Data Table Editor (ADR-1154): `.vtable` data tables (ADR-1153) as an editable grid. Typed
// cells are checked as you type (invalid ones are shown in red and block saving), rows and
// columns are added, moved, duplicated, sorted and removed from context menus, asset cells take
// a drop from the Assets panel, and edits have their own undo. Saving writes the CSV back with
// gameplay::write_data_table, so a running game picks it up on its next data.* call.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include "gamut/core/fs.hpp"
#include "gamut/ui/style.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <format>
#include <unordered_map>

namespace gamut::editor {

namespace tk = ui::tokens;
namespace sfs = std::filesystem;

namespace {

constexpr const char* kAssetPayload = "GAMUT_ASSET"; // matches the asset browser's drag source
constexpr std::size_t kUndoLimit = 200;
constexpr gameplay::DataType kTypes[] = {gameplay::DataType::String, gameplay::DataType::Int, gameplay::DataType::Number,
                                         gameplay::DataType::Bool, gameplay::DataType::Asset};

std::string fresh_key(const gameplay::DataTable& t, std::string_view base) {
    std::string key(base);
    for (int i = 2; t.row(key) != gameplay::DataTable::npos; ++i) key = std::format("{}_{}", base, i);
    return key;
}

std::string fresh_column(const gameplay::DataTable& t, std::string_view base) {
    std::string name(base);
    for (int i = 2; t.column(name) != gameplay::DataTable::npos; ++i) name = std::format("{}_{}", base, i);
    return name;
}

} // namespace

const gameplay::DataTable* Editor::data_table() const noexcept { return dt_table_ ? &*dt_table_ : nullptr; }

Status Editor::open_data_table(std::string_view path) {
    if (!db_) return make_error(ErrorCode::InvalidArgument, "no project is open");
    const assets::AssetRecord* rec = db_->find_path(path);
    if (!rec || rec->kind != assets::AssetKind::DataTable) return make_error(ErrorCode::NotFound, std::format("{} is not a data table in the project", path));
    if (dt_table_ && dt_dirty_ && dt_path_ != rec->path)
        return make_error(ErrorCode::InvalidArgument, std::format("{} has unsaved changes; save or revert it first", dt_path_));
    dt_path_ = rec->path;
    dt_table_.reset();
    dt_error_.clear();
    dt_undo_.clear();
    dt_redo_.clear();
    dt_dirty_ = false;
    show_data_table_ = true;
    show_panel(Panel::DataTableEditor);
    auto text = fs::read_text(db_->source_path(*rec));
    if (!text) {
        dt_error_ = text.error().message;
        return make_error(text.error().code, std::format("{}: {}", rec->path, dt_error_));
    }
    auto t = gameplay::parse_data_table(*text, rec->path);
    if (!t) {
        dt_error_ = t.error().message;
        return make_error(ErrorCode::InvalidArgument, dt_error_);
    }
    dt_table_ = std::move(*t);
    return {};
}

Result<Uuid> Editor::create_data_table(std::string_view relative_path) {
    if (!db_) return make_error(ErrorCode::InvalidArgument, "no project is open");
    std::string rel(relative_path);
    if (rel.empty()) {
        rel = "data/Table.vtable";
        for (int i = 2; sfs::exists(db_->assets_dir() / rel); ++i) rel = std::format("data/Table_{}.vtable", i);
    } else if (!rel.ends_with(gameplay::kDataTableExtension)) {
        rel += gameplay::kDataTableExtension;
    }
    auto clean = fs::sanitize_relative(rel);
    if (!clean) return std::move(clean).error();
    const sfs::path file = db_->assets_dir() / *clean;
    if (sfs::exists(file)) return make_error(ErrorCode::AlreadyExists, *clean + " already exists");
    std::error_code ec;
    sfs::create_directories(file.parent_path(), ec);
    gameplay::DataTable t;
    t.columns = {{"id", gameplay::DataType::String}, {"name", gameplay::DataType::String}, {"value", gameplay::DataType::Number}};
    t.rows = {gameplay::DataRow{{"first", "First", "1"}}};
    GAMUT_TRY_STATUS(fs::write_text_atomic(file, gameplay::write_data_table(t)));
    (void)db_->refresh();
    const assets::AssetRecord* rec = db_->find_path(*clean);
    if (!rec) return make_error(ErrorCode::IoError, "data table was written but not registered: " + *clean);
    notify("Created data table " + *clean);
    if (!dt_dirty_) GAMUT_TRY_STATUS(open_data_table(rec->path));
    return rec->uuid;
}

Status Editor::save_data_table() {
    if (!db_ || !dt_table_) return make_error(ErrorCode::InvalidArgument, "no data table is open");
    if (const auto problems = dt_table_->problems(); !problems.empty())
        return make_error(ErrorCode::InvalidArgument,
                          std::format("{} not saved: {}{}", dt_path_, problems.front(),
                                      problems.size() > 1 ? std::format(" (and {} more)", problems.size() - 1) : std::string{}));
    const assets::AssetRecord* rec = db_->find_path(dt_path_);
    if (!rec) return make_error(ErrorCode::NotFound, dt_path_ + " is no longer in the project");
    GAMUT_TRY_STATUS(fs::write_text_atomic(db_->source_path(*rec), gameplay::write_data_table(*dt_table_)));
    dt_dirty_ = false;
    notify("Saved " + dt_path_);
    return {};
}

void Editor::revert_data_table() {
    if (dt_path_.empty()) return;
    dt_dirty_ = false;
    const std::string path = dt_path_;
    (void)open_data_table(path);
}

void Editor::dt_checkpoint() {
    if (!dt_table_) return;
    dt_undo_.push_back(*dt_table_);
    if (dt_undo_.size() > kUndoLimit) dt_undo_.erase(dt_undo_.begin());
    dt_redo_.clear();
    dt_dirty_ = true;
}

bool Editor::undo_data_table() {
    if (!dt_table_ || dt_undo_.empty()) return false;
    dt_redo_.push_back(std::move(*dt_table_));
    dt_table_ = std::move(dt_undo_.back());
    dt_undo_.pop_back();
    dt_table_->reindex();
    dt_dirty_ = true;
    return true;
}

bool Editor::redo_data_table() {
    if (!dt_table_ || dt_redo_.empty()) return false;
    dt_undo_.push_back(std::move(*dt_table_));
    dt_table_ = std::move(dt_redo_.back());
    dt_redo_.pop_back();
    dt_table_->reindex();
    dt_dirty_ = true;
    return true;
}

Status Editor::set_data_table_cell(std::size_t row, std::size_t column, std::string text) {
    if (!dt_table_) return make_error(ErrorCode::InvalidArgument, "no data table is open");
    if (row >= dt_table_->rows.size() || column >= dt_table_->columns.size()) return make_error(ErrorCode::InvalidArgument, "no such cell");
    if (dt_table_->rows[row].cells[column] == text) return {};
    dt_checkpoint();
    dt_table_->rows[row].cells[column] = std::move(text);
    if (column == 0) dt_table_->reindex();
    return gameplay::check_data_cell(dt_table_->columns[column].type, dt_table_->rows[row].cells[column]);
}

std::size_t Editor::add_data_table_row(std::size_t at) {
    if (!dt_table_) return gameplay::DataTable::npos;
    dt_checkpoint();
    gameplay::DataRow r;
    r.cells.assign(dt_table_->columns.size(), std::string{});
    r.cells[0] = fresh_key(*dt_table_, "row");
    at = std::min(at, dt_table_->rows.size());
    dt_table_->rows.insert(dt_table_->rows.begin() + static_cast<std::ptrdiff_t>(at), std::move(r));
    dt_table_->reindex();
    return at;
}

Status Editor::duplicate_data_table_row(std::size_t row) {
    if (!dt_table_ || row >= dt_table_->rows.size()) return make_error(ErrorCode::InvalidArgument, "no such row");
    dt_checkpoint();
    gameplay::DataRow copy = dt_table_->rows[row];
    copy.cells[0] = fresh_key(*dt_table_, copy.cells[0].empty() ? "row" : copy.cells[0]);
    dt_table_->rows.insert(dt_table_->rows.begin() + static_cast<std::ptrdiff_t>(row + 1), std::move(copy));
    dt_table_->reindex();
    return {};
}

Status Editor::remove_data_table_row(std::size_t row) {
    if (!dt_table_ || row >= dt_table_->rows.size()) return make_error(ErrorCode::InvalidArgument, "no such row");
    dt_checkpoint();
    dt_table_->rows.erase(dt_table_->rows.begin() + static_cast<std::ptrdiff_t>(row));
    dt_table_->reindex();
    return {};
}

Status Editor::move_data_table_row(std::size_t row, int delta) {
    if (!dt_table_ || row >= dt_table_->rows.size()) return make_error(ErrorCode::InvalidArgument, "no such row");
    const auto to = static_cast<std::ptrdiff_t>(row) + delta;
    if (to < 0 || to >= static_cast<std::ptrdiff_t>(dt_table_->rows.size())) return make_error(ErrorCode::InvalidArgument, "the row cannot move further");
    dt_checkpoint();
    auto& rows = dt_table_->rows;
    gameplay::DataRow moving = std::move(rows[row]);
    rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(row));
    rows.insert(rows.begin() + to, std::move(moving));
    dt_table_->reindex();
    return {};
}

Status Editor::add_data_table_column(std::string name, gameplay::DataType type, std::size_t at) {
    if (!dt_table_) return make_error(ErrorCode::InvalidArgument, "no data table is open");
    if (name.empty()) name = fresh_column(*dt_table_, "column");
    if (!gameplay::is_data_column_name(name))
        return make_error(ErrorCode::InvalidArgument, std::format("'{}' is not a column name: use letters, digits and _, not starting with a digit", name));
    if (dt_table_->column(name) != gameplay::DataTable::npos) return make_error(ErrorCode::AlreadyExists, std::format("column '{}' already exists", name));
    at = std::clamp<std::size_t>(at, 1, dt_table_->columns.size());
    dt_checkpoint();
    dt_table_->columns.insert(dt_table_->columns.begin() + static_cast<std::ptrdiff_t>(at), gameplay::DataColumn{std::move(name), type});
    for (auto& r : dt_table_->rows) r.cells.insert(r.cells.begin() + static_cast<std::ptrdiff_t>(at), std::string{});
    return {};
}

Status Editor::remove_data_table_column(std::size_t column) {
    if (!dt_table_ || column >= dt_table_->columns.size()) return make_error(ErrorCode::InvalidArgument, "no such column");
    if (column == 0) return make_error(ErrorCode::InvalidArgument, "the key column cannot be removed");
    dt_checkpoint();
    dt_table_->columns.erase(dt_table_->columns.begin() + static_cast<std::ptrdiff_t>(column));
    for (auto& r : dt_table_->rows) r.cells.erase(r.cells.begin() + static_cast<std::ptrdiff_t>(column));
    return {};
}

Status Editor::set_data_table_column(std::size_t column, std::string name, gameplay::DataType type) {
    if (!dt_table_ || column >= dt_table_->columns.size()) return make_error(ErrorCode::InvalidArgument, "no such column");
    if (!gameplay::is_data_column_name(name))
        return make_error(ErrorCode::InvalidArgument, std::format("'{}' is not a column name: use letters, digits and _, not starting with a digit", name));
    if (const std::size_t other = dt_table_->column(name); other != gameplay::DataTable::npos && other != column)
        return make_error(ErrorCode::AlreadyExists, std::format("column '{}' already exists", name));
    if (column == 0 && type != gameplay::DataType::String) return make_error(ErrorCode::InvalidArgument, "the key column is always text");
    auto& c = dt_table_->columns[column];
    if (c.name == name && c.type == type) return {};
    dt_checkpoint();
    c.name = std::move(name);
    c.type = type;
    return {};
}

Status Editor::sort_data_table(std::size_t column, bool descending) {
    if (!dt_table_ || column >= dt_table_->columns.size()) return make_error(ErrorCode::InvalidArgument, "no such column");
    dt_checkpoint();
    const gameplay::DataType type = dt_table_->columns[column].type;
    std::stable_sort(dt_table_->rows.begin(), dt_table_->rows.end(), [&](const gameplay::DataRow& a, const gameplay::DataRow& b) {
        const gameplay::DataValue va = gameplay::data_value(type, a.cells[column]), vb = gameplay::data_value(type, b.cells[column]);
        return descending ? vb < va : va < vb;
    });
    dt_table_->reindex();
    return {};
}

void Editor::draw_data_table_editor() {
    if (!show_data_table_) return;
    ImGui::SetNextWindowSize(ImVec2(820, 460), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title(Panel::DataTableEditor), &show_data_table_)) {
        ImGui::End();
        return;
    }
    if (!db_) {
        ImGui::TextColored(tk::kTextMuted, "Open a project to edit its data tables.");
        ImGui::End();
        return;
    }
    if (dt_path_.empty()) {
        ImGui::TextWrapped("Data tables hold rows of typed values that scripts read by key with data.get. "
                           "Double-click a .vtable in Assets, or create one.");
        if (ImGui::Button("New Data Table"))
            if (auto id = create_data_table(); !id) notify(id.error().message, true);
        ImGui::End();
        return;
    }

    // Toolbar.
    ImGui::TextUnformatted(dt_path_.c_str());
    if (dt_dirty_) {
        ImGui::SameLine();
        ImGui::TextColored(tk::kWarning, "(unsaved)");
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!dt_table_ || !dt_dirty_);
    if (ImGui::SmallButton("Save"))
        if (auto st = save_data_table(); !st) notify(st.error().message, true);
    ImGui::EndDisabled();
    kit::tooltip("Write the table (Ctrl+S while this window is focused); refused while a cell is invalid");
    ImGui::SameLine();
    ImGui::BeginDisabled(!dt_dirty_);
    if (ImGui::SmallButton("Revert")) revert_data_table();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(dt_undo_.empty());
    if (ImGui::SmallButton("Undo")) (void)undo_data_table();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(dt_redo_.empty());
    if (ImGui::SmallButton("Redo")) (void)redo_data_table();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::SmallButton("Edit as Text"))
        if (auto st = edit_in_studio(dt_path_); !st) notify(st.error().message, true);
    kit::tooltip("Open the CSV in the Script Editor");

    if (!dt_table_) {
        ImGui::Separator();
        ImGui::TextColored(tk::kDanger, "This table does not load:");
        ImGui::TextWrapped("%s", dt_error_.c_str());
        if (ImGui::Button("Reload")) revert_data_table();
        ImGui::End();
        return;
    }
    gameplay::DataTable& t = *dt_table_;

    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput) {
        const bool ctrl = ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper;
        if (ctrl && ImGui::IsKeyPressed(ImGuiKey_S) && dt_dirty_)
            if (auto st = save_data_table(); !st) notify(st.error().message, true);
        if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z)) (void)(ImGui::GetIO().KeyShift ? redo_data_table() : undo_data_table());
        if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Y)) (void)redo_data_table();
    }

    if (ImGui::SmallButton("+ Row")) dt_select_row_ = add_data_table_row();
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Column")) ImGui::OpenPopup("##dt_new_column");
    if (ImGui::BeginPopup("##dt_new_column")) {
        ImGui::SetNextItemWidth(160);
        const bool enter = ImGui::InputTextWithHint("##name", "name", &dt_new_column_, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(100);
        if (ImGui::BeginCombo("##type", gameplay::to_string(kTypes[dt_new_type_]))) {
            for (int i = 0; i < 5; ++i)
                if (ImGui::Selectable(gameplay::to_string(kTypes[i]), i == dt_new_type_)) dt_new_type_ = i;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Add") || enter) {
            if (auto st = add_data_table_column(dt_new_column_, kTypes[dt_new_type_], t.columns.size()); !st) notify(st.error().message, true);
            else {
                dt_new_column_.clear();
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(200);
    ImGui::InputTextWithHint("##dt_filter", "Filter rows", &dt_filter_);
    const std::vector<std::string> problems = t.problems();
    ImGui::SameLine();
    if (problems.empty()) ImGui::TextColored(tk::kTextMuted, "%zu rows, %zu columns", t.rows.size(), t.columns.size());
    else {
        ImGui::TextColored(tk::kDanger, "%zu problem%s", problems.size(), problems.size() == 1 ? "" : "s");
        if (ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            for (std::size_t i = 0; i < std::min<std::size_t>(problems.size(), 12); ++i) ImGui::TextUnformatted(problems[i].c_str());
            if (problems.size() > 12) ImGui::TextDisabled("and %zu more", problems.size() - 12);
            ImGui::EndTooltip();
        }
    }

    // Rows that pass the filter (any cell contains it, case-insensitive).
    std::vector<std::size_t> visible;
    visible.reserve(t.rows.size());
    std::string needle = dt_filter_;
    std::transform(needle.begin(), needle.end(), needle.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (std::size_t r = 0; r < t.rows.size(); ++r) {
        if (needle.empty()) {
            visible.push_back(r);
            continue;
        }
        for (const std::string& cell : t.rows[r].cells) {
            std::string low = cell;
            std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (low.find(needle) != std::string::npos) {
                visible.push_back(r);
                break;
            }
        }
    }
    std::unordered_map<std::string, int> key_counts;
    for (const auto& r : t.rows) ++key_counts[r.key()];

    // Deferred structural edits (they invalidate the loop's indices).
    enum class Op { None, InsertAbove, InsertBelow, Duplicate, Remove, Up, Down, SortAsc, SortDesc, RemoveColumn, InsertColumn };
    Op op = Op::None;
    std::size_t op_index = 0;

    const int ncols = static_cast<int>(t.columns.size()) + 1;
    const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                                  ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit;
    if (ncols <= 64 && ImGui::BeginTable("##dt_grid", ncols, flags)) {
        ImGui::TableSetupScrollFreeze(2, 1);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 36);
        for (const auto& c : t.columns) ImGui::TableSetupColumn(c.name.c_str(), ImGuiTableColumnFlags_WidthFixed, c.type == gameplay::DataType::Bool ? 70.0f : 140.0f);
        // Header: name and type, context menu to rename, retype, sort, insert and remove.
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
        ImGui::TableSetColumnIndex(0);
        ImGui::TextDisabled("#");
        for (std::size_t c = 0; c < t.columns.size(); ++c) {
            ImGui::TableSetColumnIndex(static_cast<int>(c) + 1);
            ImGui::PushID(static_cast<int>(c));
            const auto& col = t.columns[c];
            const std::string label = c == 0 ? col.name + " (key)" : std::format("{}: {}", col.name, gameplay::to_string(col.type));
            ImGui::Selectable(label.c_str(), false);
            if (ImGui::BeginPopupContextItem("##col")) {
                if (ImGui::IsWindowAppearing()) {
                    dt_rename_ = col.name;
                    dt_retype_ = static_cast<int>(col.type);
                }
                ImGui::SetNextItemWidth(160);
                ImGui::InputText("Name", &dt_rename_);
                if (c != 0) {
                    ImGui::SetNextItemWidth(160);
                    if (ImGui::BeginCombo("Type", gameplay::to_string(kTypes[dt_retype_]))) {
                        for (int i = 0; i < 5; ++i)
                            if (ImGui::Selectable(gameplay::to_string(kTypes[i]), i == dt_retype_)) dt_retype_ = i;
                        ImGui::EndCombo();
                    }
                }
                if (ImGui::Button("Apply")) {
                    if (auto st = set_data_table_column(c, dt_rename_, kTypes[dt_retype_]); !st) notify(st.error().message, true);
                    else ImGui::CloseCurrentPopup();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Sort Ascending")) op = Op::SortAsc, op_index = c;
                if (ImGui::MenuItem("Sort Descending")) op = Op::SortDesc, op_index = c;
                if (ImGui::MenuItem("Insert Column After")) op = Op::InsertColumn, op_index = c + 1;
                if (ImGui::MenuItem("Remove Column", nullptr, false, c != 0)) op = Op::RemoveColumn, op_index = c;
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }

        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(visible.size()));
        while (clip.Step()) {
            for (int vi = clip.DisplayStart; vi < clip.DisplayEnd; ++vi) {
                const std::size_t r = visible[static_cast<std::size_t>(vi)];
                ImGui::TableNextRow();
                ImGui::PushID(static_cast<int>(r));
                ImGui::TableSetColumnIndex(0);
                const bool row_selected = dt_select_row_ == r;
                if (ImGui::Selectable(std::to_string(r + 1).c_str(), row_selected)) dt_select_row_ = r;
                if (ImGui::BeginPopupContextItem("##row")) {
                    if (ImGui::MenuItem("Insert Row Above")) op = Op::InsertAbove, op_index = r;
                    if (ImGui::MenuItem("Insert Row Below")) op = Op::InsertBelow, op_index = r;
                    if (ImGui::MenuItem("Duplicate Row")) op = Op::Duplicate, op_index = r;
                    if (ImGui::MenuItem("Move Up", nullptr, false, r > 0)) op = Op::Up, op_index = r;
                    if (ImGui::MenuItem("Move Down", nullptr, false, r + 1 < t.rows.size())) op = Op::Down, op_index = r;
                    ImGui::Separator();
                    if (ImGui::MenuItem("Delete Row")) op = Op::Remove, op_index = r;
                    ImGui::EndPopup();
                }
                for (std::size_t c = 0; c < t.columns.size(); ++c) {
                    ImGui::TableSetColumnIndex(static_cast<int>(c) + 1);
                    ImGui::PushID(static_cast<int>(c));
                    std::string& cell = t.rows[r].cells[c];
                    const gameplay::DataType type = t.columns[c].type;
                    bool bad = !gameplay::check_data_cell(type, cell);
                    if (c == 0) bad = cell.empty() || key_counts[cell] > 1;
                    else if (type == gameplay::DataType::Asset && !cell.empty() && !bad && !db_->find_path(cell)) bad = true;
                    if (bad) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, ImGui::GetColorU32(ui::with_alpha(tk::kDanger, 0.25f)));
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (type == gameplay::DataType::Bool && !bad) {
                        bool v = std::get<bool>(gameplay::data_value(type, cell));
                        if (ImGui::Checkbox("##v", &v)) (void)set_data_table_cell(r, c, v ? "true" : "false");
                    } else {
                        // Edit a copy so one typing session is one undo step.
                        std::string edit = cell;
                        bool typed = false;
                        {
                            const kit::MonoFont mono; // cells are data: keys, numbers and paths line up
                            typed = ImGui::InputText("##v", &edit);
                        }
                        if (typed) {
                            if (!dt_editing_) {
                                dt_checkpoint();
                                dt_editing_ = true;
                            }
                            cell = std::move(edit);
                            if (c == 0) t.reindex();
                        }
                        if (ImGui::IsItemDeactivated()) dt_editing_ = false;
                        if (type == gameplay::DataType::Asset && ImGui::BeginDragDropTarget()) {
                            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                                Uuid id;
                                std::memcpy(&id, p->Data, sizeof(Uuid));
                                if (const auto* rec = db_->find(id)) (void)set_data_table_cell(r, c, rec->path);
                            }
                            ImGui::EndDragDropTarget();
                        }
                        if (bad && ImGui::IsItemHovered()) {
                            if (c == 0) ImGui::SetTooltip(cell.empty() ? "The key is empty" : "This key is used by another row");
                            else if (auto st = gameplay::check_data_cell(type, cell); !st) ImGui::SetTooltip("%s", st.error().message.c_str());
                            else ImGui::SetTooltip("No asset at %s", cell.c_str());
                        }
                    }
                    ImGui::PopID();
                }
                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    } else if (ncols > 64) {
        ImGui::TextColored(tk::kWarning, "This table has more than 63 columns; edit it as text.");
    }

    switch (op) {
    case Op::None: break;
    case Op::InsertAbove: dt_select_row_ = add_data_table_row(op_index); break;
    case Op::InsertBelow: dt_select_row_ = add_data_table_row(op_index + 1); break;
    case Op::Duplicate: (void)duplicate_data_table_row(op_index); break;
    case Op::Remove: (void)remove_data_table_row(op_index); break;
    case Op::Up: (void)move_data_table_row(op_index, -1); break;
    case Op::Down: (void)move_data_table_row(op_index, 1); break;
    case Op::SortAsc: (void)sort_data_table(op_index, false); break;
    case Op::SortDesc: (void)sort_data_table(op_index, true); break;
    case Op::RemoveColumn: (void)remove_data_table_column(op_index); break;
    case Op::InsertColumn:
        if (auto st = add_data_table_column({}, gameplay::DataType::String, op_index); !st) notify(st.error().message, true);
        break;
    }
    ImGui::End();
}

} // namespace gamut::editor
