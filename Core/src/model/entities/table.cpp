#include "dwg/core/model/entities/table.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {

Box3 Table::Bounds() const {

    Box3 box;
    box.Add(Vec3{position_.x, position_.y, elevation_});
    const double cos_r = std::cos(rotation_);
    const double sin_r = std::sin(rotation_);
    double w = 0.0;
    for (const double cw : col_widths_) w += cw;
    double h = 0.0;
    for (const double rh : row_heights_) h += rh;

    const double dir_len = std::sqrt(horiz_dir_.x * horiz_dir_.x + horiz_dir_.y * horiz_dir_.y);
    double ax = cos_r, ay = sin_r;
    if (dir_len > 1e-9) {
        ax = horiz_dir_.x / dir_len;
        ay = horiz_dir_.y / dir_len;
    }

    const Vec3 corner_w{position_.x + w * ax, position_.y + w * ay, elevation_};
    const Vec3 corner_h{position_.x + h * (-ay), position_.y + h * ax, elevation_};
    const Vec3 corner_wh{position_.x + w * ax - h * ay, position_.y + w * ay + h * ax,
                         elevation_};
    box.Add(corner_w);
    box.Add(corner_h);
    box.Add(corner_wh);
    return box;
}

bool Table::HitTest(const Vec3& point, double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;

    if (std::abs(point.z - elevation_) > tolerance) return false;
    const double dir_len =
        std::sqrt(horiz_dir_.x * horiz_dir_.x + horiz_dir_.y * horiz_dir_.y);
    double ax = std::cos(rotation_), ay = std::sin(rotation_);
    if (dir_len > 1e-9) {
        ax = horiz_dir_.x / dir_len;
        ay = horiz_dir_.y / dir_len;
    }
    double w = 0.0, h = 0.0;
    for (const double cw : col_widths_) w += cw;
    for (const double rh : row_heights_) h += rh;
    const double dx = point.x - position_.x;
    const double dy = point.y - position_.y;
    const double u = dx * ax + dy * ay;
    const double v = -dx * ay + dy * ax;
    const double u_lo = (w < 0.0 ? w : 0.0) - tolerance;
    const double u_hi = (w < 0.0 ? 0.0 : w) + tolerance;
    const double v_lo = (h < 0.0 ? h : 0.0) - tolerance;
    const double v_hi = (h < 0.0 ? 0.0 : h) + tolerance;
    return u >= u_lo && u <= u_hi && v >= v_lo && v <= v_hi;
}

std::vector<Grip> Table::Grips() const {
    return {Grip{0, Vec3{position_.x, position_.y, elevation_}, "insertion"}};
}

EditStatus Table::MoveGrip(std::uint32_t index, const Vec3& to) {
    if (index != 0) return EditStatus::Fail("Table 只有 0 号把子（insertion）");
    SetPosition(Vec2{to.x, to.y});
    SetElevation(to.z);
    return EditStatus::Success();
}

EditStatus Table::Translate(const Vec3& delta) {
    SetPosition(Vec2{position_.x + delta.x, position_.y + delta.y});
    SetElevation(elevation_ + delta.z);
    return EditStatus::Success();
}

std::string Table::Describe() const {
    std::ostringstream os;
    os << "Table h=0x" << std::hex << std::uppercase << HandleId() << std::dec << " "
       << static_cast<int>(rows_) << "x" << static_cast<int>(columns_);
    if (!name_.empty()) os << " \"" << name_ << '"';
    return os.str();
}

std::vector<edit::PropertyRow> Table::CustomProperties() const {
    return {edit::TextRow("表格", "tableName", name_, false),
            edit::TextRow("表格", "description", description_, false),
            edit::NumberRow("表格", "columns", std::to_string(columns_), true),
            edit::NumberRow("表格", "rows", std::to_string(rows_), true),
            edit::AngleRow("表格", "rotation", rotation_),
            edit::NumberRow("表格", "elevation", edit::FormatNumber(elevation_)),

            edit::NumberRow("几何图形", "position.x", edit::FormatNumber(position_.x), false),
            edit::NumberRow("几何图形", "position.y", edit::FormatNumber(position_.y), false),
            edit::NumberRow("几何图形", "position.z", edit::FormatNumber(elevation_), false)};
}

namespace {

bool ParseTableCellTextKey(const std::string& key, int* out_row, int* out_col) {
    static constexpr char kPrefix[] = "cell_text.";
    constexpr std::size_t kPrefixLen = sizeof(kPrefix) - 1;
    if (key.rfind(kPrefix, 0) != 0) return false;
    const std::string rest = key.substr(kPrefixLen);
    const std::size_t dot = rest.find('.');
    if (dot == std::string::npos) return false;
    const std::string r = rest.substr(0, dot);
    const std::string c = rest.substr(dot + 1);
    if (r.empty() || c.empty()) return false;
    const auto parse_small = [](const std::string& digits, int* out) {
        int acc = 0;
        for (const char ch : digits) {
            if (ch < '0' || ch > '9') return false;
            acc = acc * 10 + (ch - '0');
            if (acc > 1000000) return false;
        }
        *out = acc;
        return true;
    };
    int row = 0;
    int col = 0;
    if (!parse_small(r, &row) || !parse_small(c, &col)) return false;
    *out_row = row;
    *out_col = col;
    return true;
}

bool ParseTableIndexedKey(const std::string& key, const char* prefix, int* out_index) {
    if (out_index == nullptr) return false;
    const std::string p(prefix);
    if (key.size() <= p.size() || key.compare(0, p.size(), p) != 0 ||
        key[p.size()] != '.') {
        return false;
    }
    int acc = 0;
    const std::size_t start = p.size() + 1;
    if (start >= key.size()) return false;
    for (std::size_t i = start; i < key.size(); ++i) {
        const char ch = key[i];
        if (ch < '0' || ch > '9') return false;
        acc = acc * 10 + (ch - '0');
        if (acc > 1000000) return false;
    }
    *out_index = acc;
    return true;
}

}

EditStatus Table::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind == K::kSetText) {
        if (command.key == "tableName") { SetTableName(command.text); return EditStatus::Success(); }
        if (command.key == "description") { SetDescription(command.text); return EditStatus::Success(); }

        if (command.key.rfind("cell_text.", 0) == 0) {
            int row = 0;
            int col = 0;
            if (!ParseTableCellTextKey(command.key, &row, &col))
                return EditStatus::Fail("TABLE 单元格键非法: " + command.key);
            const int rows = static_cast<int>(Rows());
            const int cols = static_cast<int>(Columns());
            if (row < 0 || col < 0 || row >= rows || col >= cols)
                return EditStatus::Fail("TABLE 单元格越界: " + command.key);
            const std::size_t idx = static_cast<std::size_t>(row) *
                                        static_cast<std::size_t>(cols) +
                                    static_cast<std::size_t>(col);
            if (idx >= cells_.size())
                return EditStatus::Fail("TABLE 单元格索引超出实存 cells: " + command.key);
            TableCell& cell = cells_[idx];
            cell.text = command.text;
            if (!cell.formatted_value.empty()) cell.formatted_value = command.text;
            MarkModelEdited();
            return EditStatus::Success();
        }
        return EditStatus::Fail("TABLE 不认识文本键: " + command.key);
    }
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "position.x" || command.key == "position.y") {
        Vec2 p = position_;
        if (command.key == "position.x") p.x = command.scalar;
        else p.y = command.scalar;
        SetPosition(p);
        return EditStatus::Success();
    }
    if (command.key == "position.z") { SetElevation(command.scalar); return EditStatus::Success(); }
    if (command.key == "rotation") { SetRotation(command.scalar); return EditStatus::Success(); }
    if (command.key == "elevation") { SetElevation(command.scalar); return EditStatus::Success(); }

    int index = -1;
    if (ParseTableIndexedKey(command.key, "row_height", &index)) {
        if (!std::isfinite(command.scalar) || command.scalar <= 0.0)
            return EditStatus::Fail("TABLE 行高须为正有限值: " + command.key);
        if (index < 0 || static_cast<std::size_t>(index) >= row_heights_.size())
            return EditStatus::Fail("TABLE 行高越界: " + command.key);
        row_heights_[static_cast<std::size_t>(index)] = command.scalar;
        MarkModelEdited();
        return EditStatus::Success();
    }
    if (ParseTableIndexedKey(command.key, "column_width", &index)) {
        if (!std::isfinite(command.scalar) || command.scalar <= 0.0)
            return EditStatus::Fail("TABLE 列宽须为正有限值: " + command.key);
        if (index < 0 || static_cast<std::size_t>(index) >= col_widths_.size())
            return EditStatus::Fail("TABLE 列宽越界: " + command.key);
        col_widths_[static_cast<std::size_t>(index)] = command.scalar;
        MarkModelEdited();
        return EditStatus::Success();
    }

    if (command.key == "rows" || command.key == "columns")
        return EditStatus::Fail(
            "TABLE 行列数是结构改动，须走增删行/列接口（Apply 只做单值属性）");
    return EditStatus::Fail("TABLE 不认识数值键: " + command.key);
}

EditStatus Table::Transform(const Matrix2d& m) {

    SetPosition(m.Apply(position_));
    SetRotation(rotation_ + m.RotationAngle());
    const double scale = m.AverageScale();
    if (scale > 0.0) {
        for (auto& w : MutableColWidths()) w *= scale;
        for (auto& h : MutableRowHeights()) h *= scale;
    }

    SetHorizDirection(m.ApplyVector(horiz_dir_));
    return EditStatus::Success();
}

}
