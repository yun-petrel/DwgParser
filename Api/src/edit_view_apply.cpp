#include "dwg/api/write_export.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/format/r2000_stream_rebuild.hpp"
#include "dwg/core/format/r2000_writer.hpp"
#include "dwg/core/format/r2004_writer.hpp"
#include "dwg/core/format/r2007_writer.hpp"
#include "dwg/core/format/section_transform.hpp"
#include "dwg/core/objects/polyline2d_frame_ops.hpp"
#include "dwg/core/objects/circle_geometry_codec.hpp"
#include "dwg/core/objects/dimension_geometry_codec.hpp"
#include "dwg/core/objects/ellipse_geometry_codec.hpp"
#include "dwg/core/objects/insert_geometry_codec.hpp"
#include "dwg/core/objects/line_geometry_codec.hpp"
#include "dwg/core/objects/lw_polyline_geometry_codec.hpp"
#include "dwg/core/objects/mleader_geometry_codec.hpp"
#include "dwg/core/objects/mtext_geometry_codec.hpp"
#include "dwg/core/objects/object_stream_edit.hpp"
#include "dwg/core/objects/point_geometry_codec.hpp"
#include "dwg/core/objects/polyline2d_geometry_codec.hpp"
#include "dwg/core/objects/polyline3d_geometry_codec.hpp"
#include "dwg/core/objects/table_geometry_codec.hpp"
#include "dwg/core/objects/text_geometry_codec.hpp"
#include "dwg/core/objects/viewport_geometry_codec.hpp"
#include "dwg/core/objects/wipeout_geometry_codec.hpp"
#include "dwg/core/version.hpp"
#include "write_export_internal.hpp"

namespace dwg::api {
bool IsTextValuedEditField(const std::string& field) noexcept {
    StringFieldKind kind = StringFieldKind::kText;
    if (StringKindOf(field, &kind)) return true;
    int row = -1;
    int col = -1;
    return TryParseCellTextField(field, &row, &col);
}

bool IsVertexValuedEditField(const std::string& field) noexcept {
    if (field == "remove_vertex" || field == "set_closed") return true;
    const std::string_view prefix("insert_vertex.");
    if (field.size() > prefix.size() &&
        field.compare(0, prefix.size(), prefix.data(), prefix.size()) == 0) {

        return field.find_first_not_of("0123456789", prefix.size()) == std::string::npos;
    }
    return false;
}

bool ParseVertexEditField(const std::string& field, const std::string& value,
                          VertexEditOp* out_op, std::string* error) {
    const auto fail = [error](std::string message) {
        if (error != nullptr) *error = std::move(message);
        return false;
    };
    if (out_op == nullptr) return fail("顶点编辑输出为空");
    *out_op = VertexEditOp{};

    const auto parse_index = [](const std::string& digits, long long* out) {
        if (digits.empty()) return false;
        long long acc = 0;
        for (const char c : digits) {
            if (c < '0' || c > '9') return false;
            acc = acc * 10 + (c - '0');
            if (acc > 1000000) return false;
        }
        *out = acc;
        return true;
    };
    if (field == "remove_vertex") {
        long long index = 0;
        if (!parse_index(value, &index)) {
            return fail("remove_vertex 的值须为非负整数序号（≤1000000，形如 'remove_vertex=2'）");
        }
        out_op->kind = VertexEditOp::Kind::kRemove;
        out_op->index = static_cast<int>(index);
        return true;
    }
    if (field == "set_closed") {
        if (value != "0" && value != "1") {
            return fail("set_closed 的值须为 0 或 1（0=打开，1=闭合，形如 'set_closed=1'）");
        }
        out_op->kind = VertexEditOp::Kind::kSetClosed;
        out_op->closed = value == "1";
        return true;
    }
    const std::string_view prefix("insert_vertex.");
    if (field.size() > prefix.size() &&
        field.compare(0, prefix.size(), prefix.data(), prefix.size()) == 0) {
        long long index = 0;
        if (!parse_index(field.substr(prefix.size()), &index)) {
            return fail("insert_vertex 的序号须为非负整数（≤1000000，形如 'insert_vertex.2=x,y'）");
        }
        const auto comma = value.find(',');
        if (comma == std::string::npos) {
            return fail("insert_vertex 的值须为 'x,y'、'x,y,bulge' 或 "
                        "'x,y,bulge,startWidth,endWidth'（形如 'insert_vertex.2=10.5,20.25'）");
        }
        std::vector<std::string> parts;
        std::size_t begin = 0;
        while (true) {
            const auto next = value.find(',', begin);
            parts.push_back(value.substr(begin, next == std::string::npos ? std::string::npos
                                                                         : next - begin));
            if (next == std::string::npos) break;
            begin = next + 1;
        }
        if (parts.size() != 2 && parts.size() != 3 && parts.size() != 5) {
            return fail("insert_vertex 须给 2、3 或 5 枚逗号分隔值（x,y[,bulge[,startWidth,endWidth]]）");
        }
        double parsed_values[5] = {0.0, 0.0, 0.0, 0.0, 0.0};
        for (std::size_t k = 0; k < parts.size(); ++k) {
            if (parts[k].empty()) {
                return fail("insert_vertex 第 " + std::to_string(k + 1) + " 枚值不得为空");
            }
            std::size_t parsed = 0;
            try {
                parsed_values[k] = std::stod(parts[k], &parsed);
            } catch (...) {
                return fail("insert_vertex 的值须为有限数");
            }
            if (parsed != parts[k].size() || !std::isfinite(parsed_values[k])) {
                return fail("insert_vertex 第 " + std::to_string(k + 1) + " 枚值须为有限数");
            }
        }
        if (parts.size() == 5 &&
            (parsed_values[3] < 0.0 || parsed_values[4] < 0.0)) {
            return fail("insert_vertex 的起宽/终宽须为非负数");
        }
        out_op->kind = VertexEditOp::Kind::kInsert;
        out_op->index = static_cast<int>(index);
        out_op->x = parsed_values[0];
        out_op->y = parsed_values[1];
        if (parts.size() >= 3) out_op->bulge = parsed_values[2];
        if (parts.size() == 5) {
            out_op->start_width = parsed_values[3];
            out_op->end_width = parsed_values[4];
        }
        return true;
    }
    return fail("未知顶点编辑字段 '" + field +
                "'（支持 'remove_vertex'、'insert_vertex.<i>' 与 'set_closed'）");
}

bool TryParseIndexedField(std::string_view name, EditField* out_field, int* out_index) {
    struct IndexedBase {
        const char* prefix;
        EditField field;
    };
    static constexpr IndexedBase kBases[] = {
        {"column_width", EditField::kColumnWidth},
        {"row_height", EditField::kRowHeight},
    };
    for (const auto& base : kBases) {
        const std::string_view prefix(base.prefix);
        if (name.size() <= prefix.size() || name.substr(0, prefix.size()) != prefix ||
            name[prefix.size()] != '.') {
            continue;
        }
        int value = 0;
        for (std::size_t i = prefix.size() + 1; i < name.size(); ++i) {
            const char c = name[i];
            if (c < '0' || c > '9') return false;
            value = value * 10 + (c - '0');
            if (value > 1000000) return false;
        }
        *out_field = base.field;
        *out_index = value;
        return true;
    }
    return false;
}

struct PendingScalar {
    EditField field = EditField::kStartX;
    int index = -1;
    double value = 0.0;
};

std::optional<dwg::core::objects::GeometryEditMap> BuildGeometryEditMap(
    const std::vector<EntityGeometryEdit>& edits, dwg::core::DwgVersion version,
    std::string* error) {
    const auto fail = [error](std::string message) {
        if (error != nullptr) *error = std::move(message);
        return std::nullopt;
    };
    dwg::core::objects::GeometryEditMap edit_map;
    std::set<std::uint64_t> requested;
    for (const auto& e : edits) {
        if (e.scalars.empty() && e.strings.empty() && e.vertex_ops.empty() && !e.has_transform) {
            return fail("改值写出：句柄 0x" + Hex64(e.handle) + " 的编辑没有字段");
        }
        if (!requested.insert(e.handle).second) {
            return fail("改值写出：句柄 0x" + Hex64(e.handle) + " 重复编辑");
        }

        for (const auto& op : e.vertex_ops) {
            if (op.index < 0) {
                return fail("改值写出：句柄 0x" + Hex64(e.handle) + " 的顶点序号须非负（得 " +
                            std::to_string(op.index) + "）");
            }
            if (op.kind == VertexEditOp::Kind::kInsert &&
                (!std::isfinite(op.x) || !std::isfinite(op.y) || !std::isfinite(op.bulge))) {
                return fail("改值写出：句柄 0x" + Hex64(e.handle) +
                            " 的插入顶点坐标/凸度须为有限数");
            }
        }
        std::vector<PendingScalar> fields;
        for (const auto& [name, value] : e.scalars) {
            EditField field = EditField::kStartX;
            int index = -1;
            if (!TryParseIndexedField(name, &field, &index)) {
                const auto it = std::find_if(std::begin(kFieldTable), std::end(kFieldTable),
                                             [&](const FieldSpec& s) { return name == s.name; });
                if (it == std::end(kFieldTable)) {

                    if (name == "column_width" || name == "row_height") {
                        return fail("改值写出：字段 '" + name + "' 须带索引（形如 '" + name +
                                    ".0'，序号从 0 起）");
                    }
                    return fail("改值写出：未知字段 '" + name + "'（句柄 0x" +
                                Hex64(e.handle) +
                                "）；支持的字段见 write_export.hpp 的 "
                                "EntityGeometryEdit 注释");
                }
                field = it->field;
            }
            fields.push_back({field, index, value});
        }

        std::vector<PendingString> str_fields;
        for (const auto& [name, value] : e.strings) {
            PendingString ps;
            ps.value = value;
            if (StringKindOf(name, &ps.kind)) {

            } else if (TryParseCellTextField(name, &ps.row, &ps.col)) {
                ps.kind = StringFieldKind::kCellText;
            } else {
                return fail("改值写出：未知文本字段 '" + name + "'（句柄 0x" +
                            Hex64(e.handle) +
                            "）；文本类编辑现支持 'text'（正文）、'tag'/'prompt'（属性）、"
                            "'user_text'（标注）、'style_sheet'/'ambient_name'/'ambient_book'"
                            "（视口，后两字段仅 AC1021+）、'mleaderContentText'（多重引线正文）、"
                            "'cell_text.<行>.<列>'（表格）");
            }
            str_fields.push_back(std::move(ps));
        }

        edit_map.emplace(
            e.handle,
            [fields = std::move(fields), strs = std::move(str_fields), vops = e.vertex_ops,
             has_t = e.has_transform, tm11 = e.transform_m11, tm12 = e.transform_m12,
             tm21 = e.transform_m21, tm22 = e.transform_m22, tox = e.transform_ox,
             toy = e.transform_oy, allow_resize = true, version](
                std::int16_t type_code, const dwg::core::objects::GeometryEditView& view,
                std::string* why) -> dwg::core::objects::GeometryEditStatus {
                for (const auto& f : fields) {
                    if (!ApplyScalar(view, f.field, f.value, allow_resize, f.index, type_code,
                                     version)) {
                        if (why != nullptr) *why = "字段与实体族不匹配（或该族暂不支持改值）";
                        return dwg::core::objects::GeometryEditStatus::kRejected;
                    }
                }
                for (const auto& s : strs) {
                    if (!ApplyString(view, type_code, s, version)) {
                        if (why != nullptr) *why = "文本字段与实体族不匹配（或该族暂不支持改值）";
                        return dwg::core::objects::GeometryEditStatus::kRejected;
                    }
                }
                if (!vops.empty()) {
                    if (view.lw_polyline != nullptr) {
                        if (!ApplyVertexOps(*view.lw_polyline, vops, why)) {
                            return dwg::core::objects::GeometryEditStatus::kRejected;
                        }
                    } else if (view.polyline2d != nullptr) {

                        for (const auto& op : vops) {
                            if (op.kind != VertexEditOp::Kind::kSetClosed) {
                                if (why != nullptr) {
                                    *why =
                                        "POLYLINE_2D 仅支持 set_closed（插删顶点仍只接 "
                                        "AC1015 手术通道）";
                                }
                                return dwg::core::objects::GeometryEditStatus::kRejected;
                            }
                        }
                        dwg::core::objects::SetPolyline2dClosed(view.polyline2d,
                                                                vops.back().closed);
                    } else if (view.polyline3d != nullptr) {

                        for (const auto& op : vops) {
                            if (op.kind != VertexEditOp::Kind::kSetClosed) {
                                if (why != nullptr) {
                                    *why =
                                        "POLYLINE_3D 仅支持 set_closed（插删顶点需对象流级手术，"
                                        "暂未接）";
                                }
                                return dwg::core::objects::GeometryEditStatus::kRejected;
                            }
                        }
                        dwg::core::objects::SetPolyline3dClosed(view.polyline3d,
                                                                vops.back().closed);
                    } else {
                        if (why != nullptr) {
                            *why = "顶点增删仅支持 LWPOLYLINE（该帧不是 LwPolyline）";
                        }
                        return dwg::core::objects::GeometryEditStatus::kRejected;
                    }
                }
                if (has_t) {
                    if (!ApplyTransformToView(view, tm11, tm12, tm21, tm22, tox, toy, why)) {
                        return dwg::core::objects::GeometryEditStatus::kRejected;
                    }
                }
                return dwg::core::objects::GeometryEditStatus::kApplied;
            });
    }
    return edit_map;
}

}
