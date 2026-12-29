#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "dwg/api/edit_ops_apply.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {
class Document;
}

namespace dwg::api::edit_ops_detail {

struct TableRowShrinkRecord {
    std::uint64_t table_handle = 0;
    int orig_rows = 0;
    int target_rows = 0;
    int cols = 0;
    std::vector<std::string> kept_cell_texts;
    std::vector<double> kept_row_heights;
    std::uint64_t content_handle = 0;
    std::uint64_t geometry_handle = 0;
    std::vector<std::uint8_t> content_frame;
    std::vector<std::uint8_t> geometry_frame;
};

[[nodiscard]] std::string PlanTableRowShrinks(
    const dwg::core::Document& doc, const std::vector<std::uint8_t>& objects,
    const std::vector<dwg::core::objects::ObjectFrame>& frames,
    dwg::core::DwgVersion version, const std::vector<EditOp>& ops,
    const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles,
    const std::set<std::uint64_t>& already_frame_knives,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* shrink_frames,
    std::vector<TableRowShrinkRecord>* records);

[[nodiscard]] std::string VerifyTableRowShrinkProduct(
    const dwg::core::Document& product_doc, const std::vector<std::uint8_t>& product_bytes,
    dwg::core::DwgVersion version, const std::vector<TableRowShrinkRecord>& records);

struct TableRowRemoveRecord {
    std::uint64_t table_handle = 0;
    int orig_rows = 0;
    int at = 0;
    int count = 0;
    int target_rows = 0;
    int cols = 0;
    std::vector<std::string> kept_cell_texts;
    std::vector<double> kept_row_heights;
    std::uint64_t content_handle = 0;
    std::uint64_t geometry_handle = 0;
    std::vector<std::uint8_t> content_frame;
    std::vector<std::uint8_t> geometry_frame;
};

[[nodiscard]] std::string PlanTableRowRemoves(
    const dwg::core::Document& doc, const std::vector<std::uint8_t>& objects,
    const std::vector<dwg::core::objects::ObjectFrame>& frames,
    dwg::core::DwgVersion version, const std::vector<EditOp>& ops,
    const std::set<std::uint64_t>& value_edit_handles,
    const std::set<std::uint64_t>& pending_delete,
    const std::set<std::uint64_t>& layer_edit_handles,
    const std::set<std::uint64_t>& already_frame_knives,
    std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* remove_frames,
    std::vector<TableRowRemoveRecord>* records);

[[nodiscard]] std::string VerifyTableRowRemoveProduct(
    const dwg::core::Document& product_doc, const std::vector<std::uint8_t>& product_bytes,
    dwg::core::DwgVersion version, const std::vector<TableRowRemoveRecord>& records);

}
