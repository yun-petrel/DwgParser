#include "dwg/core/objects/reader/entity_reader.hpp"

#include <cmath>

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/table_content.hpp"

namespace dwg::core::objects::families {

void SkipCellStyle(io::BitReader& br, CellStyleShape* shape = nullptr);
void SkipCustomDataItem(io::BitReader& br, bool r2007_plus);
TableCell ReadCellR2010(io::BitReader& br, CellShape* shape = nullptr);
TableCell ReadCellThin(io::BitReader& br);
bool SkipEed(io::BitReader& br);

namespace {

constexpr std::int32_t kMaxAxis = 5000;
constexpr std::int32_t kMaxCells = 10000;
constexpr std::int32_t kMaxTotalCells = 200000;

constexpr std::int32_t kThinMaxCount = 64;
constexpr std::int32_t kThinMaxCdItems = 200;
constexpr double kMaxReasonable = 1e12;

bool R2013Plus(DwgVersion v) noexcept {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(DwgVersion::kAc1027);
}

bool ReadCompanionHead(io::BitReader& br, DwgVersion version) {
    (void)br.ReadHandle();
    if (!SkipEed(br)) return false;
    const std::int32_t reactors = br.ReadBL();
    if (reactors < 0 || reactors > 100000) return false;
    if (IsR2004Plus(version)) (void)br.ReadB();
    if (R2013Plus(version)) (void)br.ReadB();
    return true;
}

double ReadSaneBD(io::BitReader& br) {
    const double d = br.ReadBD();
    if (std::isnan(d) || std::isinf(d) || std::abs(d) > kMaxReasonable)
        throw io::BitStreamError("532 BD 非法（NaN/∞/超量级）");
    return d;
}

}

std::unique_ptr<Entity> ReadTableContentPreR2007(io::BitReader& br, DwgVersion version,
                                                 std::uint64_t handle, std::int64_t obj_start,
                                                 std::int64_t data_end_bits,
                                                 std::int64_t body_end_bits);

std::unique_ptr<Entity> ReadTableContent(io::BitReader& br, DwgVersion version,
                                         std::uint64_t handle, std::int64_t string_area_start,
                                         std::int64_t obj_start, std::int64_t data_end_bits,
                                         std::int64_t body_end_bits) {

    if (!IsR2007Plus(version))
        return ReadTableContentPreR2007(br, version, handle, obj_start, data_end_bits,
                                        body_end_bits);
    auto content = std::make_unique<TableContent>(handle);
    if (!ReadCompanionHead(br, version)) return nullptr;

    content->SetTableName(br.ReadTV());
    content->SetDescription(br.ReadTV());

    const std::int32_t num_cols = br.ReadBL();
    if (num_cols < 0 || num_cols > kMaxAxis) throw io::BitStreamError("531 列数越界");
    for (std::int32_t i = 0; i < num_cols; ++i) {
        TableContentAxis col;
        col.name = br.ReadTV();
        (void)br.ReadBL();
        const std::int32_t nd = br.ReadBL();
        if (nd < 0 || nd > kMaxCells) throw io::BitStreamError("531 列自定义数据越界");
        for (std::int32_t j = 0; j < nd; ++j) SkipCustomDataItem(br, true);
        SkipCellStyle(br);
        col.style_id = br.ReadBL();
        col.size = br.ReadBD();
        content->MutableColumns().push_back(std::move(col));
    }

    const std::int32_t num_rows = br.ReadBL();
    if (num_rows < 0 || num_rows > kMaxAxis) throw io::BitStreamError("531 行数越界");
    std::int32_t total = 0;
    for (std::int32_t i = 0; i < num_rows; ++i) {
        TableContentAxis row;
        const std::int32_t ncells = br.ReadBL();
        if (ncells < 0 || ncells > kMaxCells || total + ncells > kMaxTotalCells)
            throw io::BitStreamError("531 格数越界");
        total += ncells;
        for (std::int32_t j = 0; j < ncells; ++j) row.cells.push_back(ReadCellR2010(br));
        (void)br.ReadBL();
        const std::int32_t nd = br.ReadBL();
        if (nd < 0 || nd > kMaxCells) throw io::BitStreamError("531 行自定义数据越界");
        for (std::int32_t j = 0; j < nd; ++j) SkipCustomDataItem(br, true);
        SkipCellStyle(br);
        row.style_id = br.ReadBL();
        row.size = br.ReadBD();
        content->MutableRows().push_back(std::move(row));
    }

    const std::int32_t num_field_refs = br.ReadBL();
    if (num_field_refs < 0 || num_field_refs > kMaxCells)
        throw io::BitStreamError("531 字段引用越界");
    SkipCellStyle(br);
    const std::int32_t num_merged = br.ReadBL();
    if (num_merged < 0 || num_merged > 100000) throw io::BitStreamError("531 合并格越界");
    for (std::int32_t i = 0; i < num_merged; ++i) {
        TableContent::MergedRect r;
        r.top = br.ReadBL();
        r.left = br.ReadBL();
        r.bottom = br.ReadBL();
        r.right = br.ReadBL();
        content->MutableMergedCells().push_back(r);
    }

    content->SetClosed(string_area_start >= 0 && br.BitPosition() == string_area_start);
    if (!content->Closed()) return nullptr;

    return content;
}

std::unique_ptr<Entity> ReadTableGeometry(io::BitReader& br, DwgVersion version,
                                          std::uint64_t handle, std::int64_t handle_stream_start) {
    auto geom = std::make_unique<TableGeometry>(handle);

    if (!ReadCompanionHead(br, version)) return nullptr;

    const std::int32_t num_rows = br.ReadBL();
    if (num_rows < 0 || num_rows > kMaxAxis) throw io::BitStreamError("532 行数越界");
    const std::int32_t num_cols = br.ReadBL();
    if (num_cols < 0 || num_cols > kMaxAxis) throw io::BitStreamError("532 列数越界");
    const std::int32_t num_cells = br.ReadBL();
    if (num_cells < 0 || num_cells > kMaxCells) throw io::BitStreamError("532 格数越界");
    geom->SetShape(num_rows, num_cols);
    for (std::int32_t i = 0; i < num_cells; ++i) {
        TableGeometryCell cell;
        cell.geom_data_flag = br.ReadBL();
        cell.width_with_gap = ReadSaneBD(br);
        cell.height_with_gap = ReadSaneBD(br);

        const std::int32_t num_geom = br.ReadBL();
        if (num_geom < 0 || num_geom > kMaxCells) throw io::BitStreamError("532 几何块越界");
        for (std::int32_t g = 0; g < num_geom; ++g) {
            TableGeometryBlock b;
            b.top_left_x = br.ReadBD();
            b.top_left_y = br.ReadBD();
            b.top_left_z = br.ReadBD();
            b.center_x = br.ReadBD();
            b.center_y = br.ReadBD();
            b.center_z = br.ReadBD();
            b.content_width = ReadSaneBD(br);
            b.content_height = ReadSaneBD(br);
            b.width = ReadSaneBD(br);
            b.height = ReadSaneBD(br);
            b.unknown = br.ReadBL();
            cell.blocks.push_back(std::move(b));
        }
        geom->MutableCells().push_back(std::move(cell));
    }
    if (IsR2007Plus(version)) geom->SetHasStrings(br.ReadB());

    geom->SetClosed(handle_stream_start >= 0 && br.BitPosition() == handle_stream_start);
    if (!geom->Closed()) return nullptr;

    return geom;
}

std::unique_ptr<Entity> ReadTableContentPreR2007(io::BitReader& br, DwgVersion version,
                                                 std::uint64_t handle, std::int64_t obj_start,
                                                 std::int64_t data_end_bits,
                                                 std::int64_t body_end_bits) {
    auto content = std::make_unique<TableContent>(handle);
    const std::int64_t rl = data_end_bits - obj_start * 8;
    if (rl < 76 || data_end_bits > body_end_bits) return nullptr;
    const std::int64_t data_end = data_end_bits;

    (void)br.ReadHandle();
    if (!SkipEed(br)) return nullptr;
    const std::int32_t reactors = br.ReadBL();
    if (reactors < 0 || reactors > 4096) return nullptr;
    if (IsR2004Plus(version)) (void)br.ReadB();

    content->SetTableName(br.ReadTV());
    content->SetDescription(br.ReadTV());

    const std::int32_t num_cols = br.ReadBL();
    if (num_cols < 0 || num_cols > kThinMaxCount) return nullptr;
    for (std::int32_t i = 0; i < num_cols; ++i) {
        TableContentAxis col;
        col.name = br.ReadTV();
        (void)br.ReadBL();
        const std::int32_t nd = br.ReadBL();
        if (nd < 0 || nd > kThinMaxCdItems) return nullptr;
        for (std::int32_t j = 0; j < nd; ++j) SkipCustomDataItem(br, false);
        SkipCellStyle(br);
        col.style_id = br.ReadBL();
        col.size = br.ReadBD();
        content->MutableColumns().push_back(std::move(col));
    }

    const std::int32_t num_rows = br.ReadBL();
    if (num_rows < 0 || num_rows > kThinMaxCount) return nullptr;
    for (std::int32_t i = 0; i < num_rows; ++i) {
        TableContentAxis row;
        const std::int32_t ncells = br.ReadBL();
        if (ncells < 0 || ncells > kThinMaxCount) return nullptr;
        for (std::int32_t j = 0; j < ncells; ++j) row.cells.push_back(ReadCellThin(br));
        (void)br.ReadBL();
        const std::int32_t nd = br.ReadBL();
        if (nd < 0 || nd > kThinMaxCdItems) return nullptr;
        for (std::int32_t j = 0; j < nd; ++j) SkipCustomDataItem(br, false);
        SkipCellStyle(br);
        row.style_id = br.ReadBL();
        row.size = br.ReadBD();
        content->MutableRows().push_back(std::move(row));
    }

    const std::int32_t num_field_refs = br.ReadBL();
    if (num_field_refs < 0 || num_field_refs > kThinMaxCount) return nullptr;
    SkipCellStyle(br);
    const std::int32_t num_merged = br.ReadBL();
    if (num_merged < 0 || num_merged > kThinMaxCount) return nullptr;
    const std::int64_t merged_block_start = br.BitPosition();
    for (std::int32_t i = 0; i < num_merged; ++i) {
        TableContent::MergedRect r;
        r.top = br.ReadBL();
        r.left = br.ReadBL();
        r.bottom = br.ReadBL();
        r.right = br.ReadBL();
        content->MutableMergedCells().push_back(r);
    }
    if (num_merged > 0)
        content->SetMergedBlockAnchors(merged_block_start, br.BitPosition());

    const std::int64_t tail = data_end - br.BitPosition();
    content->SetClosed(tail >= 0 && tail <= 64);
    if (!content->Closed()) return nullptr;

    return content;
}

}
