#include "ops_json.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace dwg_cli {

bool AssembleTableOp(const std::string& name, const JsonValue& j,
                     const std::string& handle_str, std::size_t i,
                     dwg::api::EditOp* op, std::string* err) {
    const auto fail = [&](const std::string& msg) {
        *err = "#" + std::to_string(i) + " " + msg;
        return false;
    };
    std::string hs = handle_str;
    using K = dwg::api::EditOp::Kind;
    if (name == "setTableCell") {

        if (!TryStr(j, "handle", &hs) || hs.empty()) {
            return fail("setTableCell 缺 handle（TABLE 实体句柄，十六进制串）。");
        }
        if (!TryStr(j, "value", &op->text)) {
            return fail("setTableCell 缺 value。");
        }
        if (!TryInt(j, "row", &op->table_row) || !TryInt(j, "col", &op->table_col)) {
            return fail("setTableCell 缺 row/col（0 起整数）。");
        }
        if (op->table_row < 0 || op->table_col < 0) {
            return fail("setTableCell 的 row/col 不可为负（实到 " +
                        std::to_string(op->table_row) + "/" + std::to_string(op->table_col) +
                        "）。");
        }
        op->kind = K::kSetTableCell;
        return true;
    }
    if (name == "transplantTable") {

        if (!TryStr(j, "handle", &hs) || hs.empty()) {
            return fail("transplantTable 缺 handle（本图 TABLE 实体句柄，十六进制串）。");
        }
        std::string ref_path;
        if (!TryStr(j, "referencePath", &ref_path) || ref_path.empty()) {
            return fail("transplantTable 缺 referencePath（参照图路径）。");
        }
        op->reference_path = ref_path;
        std::string ref_handle;
        if (!TryStr(j, "referenceTableHandle", &ref_handle) ||
            !ParseHexHandle(ref_handle, &op->reference_table_handle)) {
            return fail("transplantTable 缺 referenceTableHandle（参照图 TABLE 实体的"
                        "十六进制句柄串）。");
        }
        if (!TryInt(j, "rows", &op->table_rows) || !TryInt(j, "cols", &op->table_cols)) {
            return fail("transplantTable 缺 rows/cols（≥1 整数）。");
        }
        if (op->table_rows < 1 || op->table_cols < 1) {
            return fail("transplantTable 的 rows/col 须 ≥1（实到 " +
                        std::to_string(op->table_rows) + "/" + std::to_string(op->table_cols) +
                        "）。");
        }
        const auto* fd = j.Find("flattenDecor");
        if (fd != nullptr && fd->kind == JsonValue::Kind::kBool) op->flatten_decor = fd->boolean;
        const auto* fc = j.Find("flattenCellText");
        if (fc != nullptr && fc->kind == JsonValue::Kind::kBool)
            op->flatten_cell_text = fc->boolean;
        const auto* td = j.Find("tolerateDanglingContent");
        if (td != nullptr && td->kind == JsonValue::Kind::kBool)
            op->tolerate_dangling_content = td->boolean;
        const auto* pm = j.Find("preserveMerges");
        if (pm != nullptr && pm->kind == JsonValue::Kind::kArray) {
            for (const auto& quad : pm->array) {
                if (quad.kind != JsonValue::Kind::kArray || quad.array.size() != 4) {
                    return fail("transplantTable 的 preserveMerges 须为四元组数组"
                                "（[top,left,bottom,right]×n）。");
                }
                std::array<int, 4> q{};
                for (std::size_t k = 0; k < 4; ++k) {
                    if (quad.array[k].kind != JsonValue::Kind::kNumber)
                        return fail("transplantTable 的 preserveMerges 四元组须为整数。");

                    if (!CheckedNarrow(quad.array[k].number, &q[k]))
                        return fail("transplantTable 的 preserveMerges 四元组须为 int 域整数。");
                }
                op->preserve_merges.push_back(q);
            }
        }
        op->kind = K::kTransplantTable;
        return true;
    }
    if (name == "addTableClone") {

        if (!TryStr(j, "handle", &hs) || hs.empty()) {
            return fail("addTableClone 缺 handle（本图 TABLE 实体句柄，十六进制串）。");
        }
        op->kind = K::kAddTableClone;
        return true;
    }
    if (name == "setTableRowCount") {

        if (!TryStr(j, "handle", &hs) || hs.empty()) {
            return fail("setTableRowCount 缺 handle（TABLE 实体句柄，十六进制串）。");
        }
        if (!TryInt(j, "rows", &op->table_rows) || op->table_rows < 1) {
            return fail("setTableRowCount 缺 rows（目标行数，≥1 整数）。");
        }
        op->kind = K::kSetTableRowCount;
        return true;
    }
    if (name == "removeTableRowsAt") {

        if (!TryStr(j, "handle", &hs) || hs.empty()) {
            return fail("removeTableRowsAt 缺 handle（TABLE 实体句柄，十六进制串）。");
        }
        if (!TryInt(j, "at", &op->table_at) || op->table_at < 0) {
            return fail("removeTableRowsAt 缺/错 at（删除起始行号，0 起整数）。");
        }
        if (!TryInt(j, "count", &op->table_count) || op->table_count < 1) {
            return fail("removeTableRowsAt 缺/错 count（删除行数，≥1 整数）。");
        }
        op->kind = K::kRemoveTableRowsAt;
        return true;
    }
    if (name == "addTableEmptyRows") {

        if (!TryStr(j, "handle", &hs) || hs.empty()) {
            return fail("addTableEmptyRows 缺 handle（TABLE 实体句柄，十六进制串）。");
        }
        if (!TryInt(j, "count", &op->table_count) || op->table_count < 1) {
            return fail("addTableEmptyRows 缺/错 count（插入行数，≥1 整数）。");
        }
        int at = -1;
        if (TryInt(j, "at", &at)) op->table_at = at;
        op->kind = K::kAddTableEmptyRows;
        return true;
    }
    if (name == "addTableEmptyColumns") {

        if (!TryStr(j, "handle", &hs) || hs.empty()) {
            return fail("addTableEmptyColumns 缺 handle（TABLE 实体句柄，十六进制串）。");
        }
        if (!TryInt(j, "count", &op->table_count) || op->table_count < 1) {
            return fail("addTableEmptyColumns 缺/错 count（插入列数，≥1 整数）。");
        }
        int at = -1;
        if (TryInt(j, "at", &at)) op->table_at = at;
        op->kind = K::kAddTableEmptyColumns;
        return true;
    }
    return false;
}

}
