#include "json_value.hpp"
#include "ops_json.hpp"

#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace dwg_cli {
namespace {

bool HasKey(const JsonValue& j, const char* key) { return j.Find(key) != nullptr; }

bool TryDoubles(const JsonValue& j, const char* key, std::vector<double>* out) {
    const auto* a = j.Find(key);
    if (a == nullptr || a->kind != JsonValue::Kind::kArray) return false;
    for (const auto& v : a->array) {
        if (v.kind != JsonValue::Kind::kNumber) return false;
        out->push_back(v.number);
    }
    return true;
}

bool TryOptionalDoubles(const JsonValue& j, const char* key, std::vector<double>* out) {
    const auto* a = j.Find(key);
    if (a == nullptr || a->kind == JsonValue::Kind::kNull) return true;
    if (a->kind != JsonValue::Kind::kArray) return false;
    for (const auto& v : a->array) {
        if (v.kind != JsonValue::Kind::kNumber) return false;
        out->push_back(v.number);
    }
    return true;
}

bool ClosedFlag(const JsonValue& j, bool default_value) {
    const auto* cl = j.Find("closed");
    if (cl == nullptr || cl->kind != JsonValue::Kind::kBool) return default_value;
    return cl->boolean;
}

bool IsAddAttrOpName(const std::string& name) {
    static const char* const kAdds[] = {
        "addLine", "addCircle", "addArc", "addEllipse", "addPoint", "addMText",
        "addText", "addSolid", "addLeader", "addPolyline", "addTolerance",
        "addDimension", "addBlockReference", "addSpline", "addHatchSolid",
        "addHatchPattern", "addHatchPatternRings"};
    for (const char* a : kAdds) {
        if (name == a) return true;
    }
    return false;
}

bool IsAttribChainBlockRef(const JsonValue& j, const std::string& name) {
    if (name != "addBlockReference") return false;
    const auto* a = j.Find("attributes");
    if (a == nullptr || a->kind == JsonValue::Kind::kNull) return false;
    return a->kind != JsonValue::Kind::kArray || !a->array.empty();
}

bool RejectsUnsupportedKey(const JsonValue& j, const std::string& op_name, std::string* err) {
    for (const char* k : {"linetype", "lineWeight", "ltypeScale", "lineweight"}) {
        if (!HasKey(j, k)) continue;
        const std::string key(k);
        if (key == "linetype" &&
            (op_name == "setLinetype" || op_name == "setLayerLinetype" ||
             op_name == "addLayer")) {
            continue;
        }
        if (key == "lineweight" && op_name == "setLineWeight") {
            continue;
        }
        if ((key == "linetype" || key == "lineweight") &&
            IsAddAttrOpName(op_name) && !IsAttribChainBlockRef(j, op_name)) {
            continue;
        }
        if ((key == "linetype" || key == "lineweight") &&
            IsAttribChainBlockRef(j, op_name)) {
            *err = "addBlockReference 带 attributes 时键 \"" + key +
                   "\" 暂不接入（属性链不在本阶段射程；请去掉 attributes 或两键）";
            return true;
        }
        if (key == "lineWeight") {
            *err = "键 \"lineWeight\" 暂未接入（规范键为小写 \"lineweight\"；add 族顶层现支持 "
                   "layer/color/linetype/lineweight；线型族请走 setLinetype/setLayerLinetype）";
            return true;
        }
        if (key == "ltypeScale") {
            *err = "键 \"ltypeScale\" 暂未接入（本面现支持 layer/color/linetype/lineweight）";
            return true;
        }
        *err = "键 \"" + key + "\" 暂未接入（本面现支持 layer/color；"
               "线型族请走 setLinetype/setLayerLinetype 或另行点票）";
        return true;
    }
    return false;
}

bool ValidNewLayerName(const std::string& name) {
    if (name.empty()) return false;
    const auto is_ws = [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
    };
    if (is_ws(static_cast<unsigned char>(name.front())) ||
        is_ws(static_cast<unsigned char>(name.back())))
        return false;
    static const char* kForbidden = "<>/\\\":;?*|,=`";
    const std::string forbidden(kForbidden);
    std::size_t i = 0;
    std::size_t cps = 0;
    while (i < name.size()) {
        const auto b = static_cast<unsigned char>(name[i]);
        if (b < 0x20 || b == 0x7F) return false;
        if (b < 0x80) {
            if (forbidden.find(static_cast<char>(b)) != std::string::npos) return false;
            ++i;
            ++cps;
        } else {
            std::uint32_t cp = 0;
            std::size_t len = 0;
            if ((b & 0xE0) == 0xC0 && i + 1 < name.size()) {
                const auto b1 = static_cast<unsigned char>(name[i + 1]);
                if ((b1 & 0xC0) != 0x80) return false;
                cp = (static_cast<std::uint32_t>(b & 0x1F) << 6) | (b1 & 0x3F);
                if (cp < 0x80) return false;
                len = 2;
            } else if ((b & 0xF0) == 0xE0 && i + 2 < name.size()) {
                const auto b1 = static_cast<unsigned char>(name[i + 1]);
                const auto b2 = static_cast<unsigned char>(name[i + 2]);
                if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80) return false;
                cp = (static_cast<std::uint32_t>(b & 0x0F) << 12) |
                     (static_cast<std::uint32_t>(b1 & 0x3F) << 6) | (b2 & 0x3F);
                if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
                len = 3;
            } else if ((b & 0xF8) == 0xF0 && i + 3 < name.size()) {
                const auto b1 = static_cast<unsigned char>(name[i + 1]);
                const auto b2 = static_cast<unsigned char>(name[i + 2]);
                const auto b3 = static_cast<unsigned char>(name[i + 3]);
                if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80 || (b3 & 0xC0) != 0x80)
                    return false;
                cp = (static_cast<std::uint32_t>(b & 0x07) << 18) |
                     (static_cast<std::uint32_t>(b1 & 0x3F) << 12) |
                     (static_cast<std::uint32_t>(b2 & 0x3F) << 6) | (b3 & 0x3F);
                if (cp < 0x10000 || cp > 0x10FFFF) return false;
                len = 4;
            } else {
                return false;
            }
            i += len;
            ++cps;
        }
        if (cps > 255) return false;
    }
    return true;
}

bool AssembleOne(const JsonValue& j, std::size_t i, dwg::api::EditOp* op, std::string* err) {
    const auto fail = [&](const std::string& msg) {
        *err = "#" + std::to_string(i) + " " + msg;
        return false;
    };
    std::string name;
    if (!TryStr(j, "op", &name) || name.empty()) return fail("缺 op 名。");
    std::string handle_str;
    if (TryStr(j, "handle", &handle_str)) {
        std::uint64_t handle = 0;
        if (!ParseHexHandle(handle_str, &handle)) {
            return fail("的句柄不是十六进制串：「" + handle_str + "」。");
        }
        op->target = handle;
    }

    if (RejectsUnsupportedKey(j, name, err)) {
        *err = "#" + std::to_string(i) + " " + *err;
        return false;
    }

    using K = dwg::api::EditOp::Kind;
    if (name == "delete") {
        if (!TryStr(j, "handle", &handle_str) || handle_str.empty()) {
            return fail("delete 缺 handle（待删那枚的十六进制句柄串）。");
        }
        op->kind = K::kDelete;
        return true;
    }
    do {
    if (name == "addLine") {
        if (!HasNum(j, "x1") || !HasNum(j, "y1") || !HasNum(j, "x2") || !HasNum(j, "y2")) {
            return fail("addLine 缺 x1/y1/x2/y2（四个数值）。");
        }
        op->kind = K::kAddLine;
        op->x1 = Num(j, "x1"); op->y1 = Num(j, "y1");
        op->x2 = Num(j, "x2"); op->y2 = Num(j, "y2");
        break;
    }
    if (name == "addCircle") {
        if (!HasNum(j, "cx") || !HasNum(j, "cy") || !HasNum(j, "r")) {
            return fail("addCircle 缺 cx/cy/r。");
        }
        op->kind = K::kAddCircle;
        op->x1 = Num(j, "cx"); op->y1 = Num(j, "cy"); op->radius = Num(j, "r");
        break;
    }
    if (name == "addArc") {
        if (!HasNum(j, "cx") || !HasNum(j, "cy") || !HasNum(j, "r") || !HasNum(j, "a0") ||
            !HasNum(j, "a1")) {
            return fail("addArc 缺 cx/cy/r/a0/a1（角度是**弧度**）。");
        }
        op->kind = K::kAddArc;
        op->x1 = Num(j, "cx"); op->y1 = Num(j, "cy"); op->radius = Num(j, "r");
        op->start_angle = Num(j, "a0"); op->end_angle = Num(j, "a1");
        break;
    }
    if (name == "addEllipse") {
        if (!HasNum(j, "cx") || !HasNum(j, "cy") || !HasNum(j, "ax") || !HasNum(j, "ay") ||
            !HasNum(j, "ratio") || !HasNum(j, "a0") || !HasNum(j, "a1")) {
            return fail("addEllipse 缺 cx/cy/ax/ay/ratio/a0/a1（ax/ay 是长轴向量，角度是**弧度**）。");
        }
        op->kind = K::kAddEllipse;
        op->x1 = Num(j, "cx"); op->y1 = Num(j, "cy");
        op->x2 = Num(j, "ax"); op->y2 = Num(j, "ay");
        op->axis_ratio = Num(j, "ratio");
        op->start_angle = Num(j, "a0"); op->end_angle = Num(j, "a1");
        const auto* mir = j.Find("mirrored");
        op->mirrored = mir != nullptr && mir->kind == JsonValue::Kind::kBool && mir->boolean;
        break;
    }
    if (name == "addPoint") {
        if (!HasNum(j, "x") || !HasNum(j, "y")) return fail("addPoint 缺 x 或 y。");
        op->kind = K::kAddPoint;
        op->x1 = Num(j, "x"); op->y1 = Num(j, "y");
        op->z1 = HasNum(j, "elevation") ? Num(j, "elevation") : 0.0;
        break;
    }
    if (name == "addMText") {
        std::string value;
        if (!TryStr(j, "value", &value)) return fail("addMText 缺 value。");
        if (!HasNum(j, "x") || !HasNum(j, "y") || !HasNum(j, "height")) {
            return fail("addMText 缺 x/y/height。");
        }
        op->kind = K::kAddMText;
        op->x1 = Num(j, "x"); op->y1 = Num(j, "y");
        op->text = value;
        op->height = Num(j, "height");
        op->rotation = HasNum(j, "rotation") ? Num(j, "rotation") : 0.0;
        std::int16_t att = 1;
        if (HasNum(j, "attachment") && !CheckedNarrow(Num(j, "attachment"), &att))
            return fail("addMText 的 attachment 须为 int16 域整数。");
        op->attachment = att;
        if (HasNum(j, "rectWidth")) {
            op->has_rect_width = true;
            op->rect_width = Num(j, "rectWidth");
        }
        break;
    }
    if (name == "addText") {
        std::string value;
        if (!TryStr(j, "value", &value)) return fail("addText 缺 value。");
        if (!HasNum(j, "x") || !HasNum(j, "y") || !HasNum(j, "height")) {
            return fail("addText 缺 x/y/height。");
        }
        const bool has_ax = HasNum(j, "alignX");
        const bool has_ay = HasNum(j, "alignY");
        if (has_ax != has_ay) return fail("addText 的 alignX/alignY 须同给同缺（对齐点整对落位）。");
        op->kind = K::kAddText;
        op->x1 = Num(j, "x"); op->y1 = Num(j, "y");
        op->text = value;
        op->height = Num(j, "height");
        if (!CheckedNarrow(HasNum(j, "horizMode") ? Num(j, "horizMode") : 0.0, &op->halign))
            return fail("addText 的 horizMode 须为 int16 域整数。");
        if (!CheckedNarrow(HasNum(j, "vertMode") ? Num(j, "vertMode") : 0.0, &op->valign))
            return fail("addText 的 vertMode 须为 int16 域整数。");
        if (has_ax) {
            op->has_align = true;
            op->align_x = Num(j, "alignX");
            op->align_y = Num(j, "alignY");
        }
        op->width_factor = HasNum(j, "widthFactor") ? Num(j, "widthFactor") : 1.0;
        op->oblique = Num(j, "obliqueAngle");
        op->elevation = Num(j, "elevation");
        op->rotation = Num(j, "rotation");
        break;
    }
    if (name == "addSolid") {
        if (!HasNum(j, "x1") || !HasNum(j, "y1") || !HasNum(j, "x2") || !HasNum(j, "y2") ||
            !HasNum(j, "x3") || !HasNum(j, "y3") || !HasNum(j, "x4") || !HasNum(j, "y4")) {
            return fail("addSolid 缺 x1/y1..x4/y4（八个数值，角点按调用方给序直写）。");
        }
        op->kind = K::kAddSolid;
        op->x1 = Num(j, "x1"); op->y1 = Num(j, "y1");
        op->x2 = Num(j, "x2"); op->y2 = Num(j, "y2");
        op->x3 = Num(j, "x3"); op->y3 = Num(j, "y3");
        op->x4 = Num(j, "x4"); op->y4 = Num(j, "y4");
        break;
    }
    if (name == "addLeader") {
        const auto* xs = j.Find("xs");
        const auto* ys = j.Find("ys");
        if (xs == nullptr || ys == nullptr || xs->kind != JsonValue::Kind::kArray ||
            ys->kind != JsonValue::Kind::kArray || xs->array.size() < 2 ||
            xs->array.size() != ys->array.size()) {
            return fail("addLeader 缺 xs/ys（等长数值数组，至少 2 枚折点）。");
        }
        op->kind = K::kAddLeader;
        for (const auto& v : xs->array) {
            if (v.kind != JsonValue::Kind::kNumber) return fail("addLeader 的 xs 须为数值数组。");
            op->poly_xs.push_back(v.number);
        }
        for (const auto& v : ys->array) {
            if (v.kind != JsonValue::Kind::kNumber) return fail("addLeader 的 ys 须为数值数组。");
            op->poly_ys.push_back(v.number);
        }
        const auto* ah = j.Find("arrowheadOn");
        if (ah != nullptr && ah->kind == JsonValue::Kind::kBool) op->arrowhead_on = ah->boolean;
        break;
    }
    if (name == "addPolyline") {
        const auto* xs = j.Find("xs");
        const auto* ys = j.Find("ys");
        if (xs == nullptr || ys == nullptr || xs->kind != JsonValue::Kind::kArray ||
            ys->kind != JsonValue::Kind::kArray || xs->array.size() < 2 ||
            xs->array.size() != ys->array.size()) {
            return fail("addPolyline 缺 xs/ys（等长数值数组，至少 2 枚折点）。");
        }
        op->kind = K::kAddPolyline;
        for (const auto& v : xs->array) {
            if (v.kind != JsonValue::Kind::kNumber) return fail("addPolyline 的 xs 须为数值数组。");
            op->poly_xs.push_back(v.number);
        }
        for (const auto& v : ys->array) {
            if (v.kind != JsonValue::Kind::kNumber) return fail("addPolyline 的 ys 须为数值数组。");
            op->poly_ys.push_back(v.number);
        }
        const auto* cl = j.Find("closed");
        if (cl != nullptr && cl->kind == JsonValue::Kind::kBool) op->closed = cl->boolean;
        if (HasNum(j, "constantWidth")) op->constant_width = Num(j, "constantWidth");
        const auto read_doubles = [&](const char* key, std::vector<double>* out) {
            const auto* a = j.Find(key);
            if (a == nullptr || a->kind != JsonValue::Kind::kArray) return true;
            for (const auto& v : a->array) {
                if (v.kind != JsonValue::Kind::kNumber) return false;
                out->push_back(v.number);
            }
            return true;
        };
        if (!read_doubles("bulges", &op->bulges) ||
            !read_doubles("startWidths", &op->start_widths) ||
            !read_doubles("endWidths", &op->end_widths)) {
            return fail("addPolyline 的 bulges/startWidths/endWidths 须为数值数组。");
        }
        break;
    }
    if (name == "addTolerance") {
        if (!HasNum(j, "ix") || !HasNum(j, "iy")) return fail("addTolerance 缺 ix/iy（框左中插入点）。");
        if (!TryStr(j, "text", &op->text) || op->text.empty()) {
            return fail("addTolerance 缺 text（框内内容串，%%v 与 {\\F…;…} 原样落盘）。");
        }
        op->kind = K::kAddTolerance;
        op->x1 = Num(j, "ix"); op->y1 = Num(j, "iy");
        op->x2 = HasNum(j, "dx") ? Num(j, "dx") : 0.0;
        op->y2 = HasNum(j, "dy") ? Num(j, "dy") : 0.0;
        break;
    }
    if (name == "addDimension") {

        std::string dk;
        if (!TryStr(j, "kind", &dk) || dk.empty()) {
            return fail("addDimension 缺 kind（linear/aligned/angular/radius/diameter）。");
        }
        if (!HasNum(j, "x1") || !HasNum(j, "y1") || !HasNum(j, "x2") || !HasNum(j, "y2")) {
            return fail("addDimension 缺 x1/y1/x2/y2。");
        }
        op->kind = K::kAddDimension;
        op->dim_kind = dk;
        op->x1 = Num(j, "x1");
        op->y1 = Num(j, "y1");
        op->x2 = Num(j, "x2");
        op->y2 = Num(j, "y2");
        op->def_x = Num(j, "defX");
        op->def_y = Num(j, "defY");
        std::string ut;
        if (TryStr(j, "text", &ut)) op->text = ut;
        op->measurement = Num(j, "measurement");
        op->text_x = Num(j, "textX");
        op->text_y = Num(j, "textY");
        op->x3 = HasNum(j, "x3") ? Num(j, "x3") : 0.0;
        op->y3 = HasNum(j, "y3") ? Num(j, "y3") : 0.0;
        op->x4 = HasNum(j, "x4") ? Num(j, "x4") : 0.0;
        op->y4 = HasNum(j, "y4") ? Num(j, "y4") : 0.0;
        const auto* dr = j.Find("dimRotation");
        if (dr != nullptr && dr->kind != JsonValue::Kind::kNull) {
            if (dr->kind != JsonValue::Kind::kNumber || !std::isfinite(dr->number)) {
                return fail("addDimension 的 dimRotation 须为有限数（弧度，DXF 50）；"
                            "缺省或 null = 按几何自动。");
            }
            op->dim_rotation = dr->number;
        }
        const auto* dtr = j.Find("dimTextRotation");
        if (dtr != nullptr && dtr->kind != JsonValue::Kind::kNull) {
            if (dtr->kind != JsonValue::Kind::kNumber || !std::isfinite(dtr->number)) {
                return fail("addDimension 的 dimTextRotation 须为有限数（弧度，DXF 53）；"
                            "缺省或 null = 默认 0。");
            }
            op->dim_text_rotation = dtr->number;
        }
        const auto* so = j.Find("styleOverrides");
        if (so != nullptr && so->kind == JsonValue::Kind::kArray) {
            for (const auto& pair : so->array) {
                if (pair.kind != JsonValue::Kind::kArray || pair.array.size() != 2 ||
                    pair.array[0].kind != JsonValue::Kind::kNumber ||
                    pair.array[1].kind != JsonValue::Kind::kNumber) {
                    return fail("addDimension 的 styleOverrides 不合：须为 [[组码,值],…]"
                                "（组码 = 0..32767 的整数，值须为有限数），"
                                "整键缺省或 null = 不发替代。");
                }
                std::int16_t group_code = 0;
                if (!CheckedNarrow(pair.array[0].number, &group_code) || group_code < 0) {
                    return fail("addDimension 的 styleOverrides 组码越界"
                                "（须为 0..32767 的整数）。");
                }
                op->style_overrides.emplace_back(group_code, pair.array[1].number);
            }
        }

        const auto* bc = j.Find("blockContent");
        if (bc != nullptr && bc->kind == JsonValue::Kind::kArray) {
            for (const auto& el : bc->array) {
                if (el.kind != JsonValue::Kind::kObject) {
                    return fail("addDimension 的 blockContent 不合：须为对象数组"
                                "（{type:\"line\"|\"solid\"|\"text\",…}），"
                                "整键缺省或 null = 不带块。");
                }
                std::string ty;
                if (!TryStr(el, "type", &ty)) {
                    return fail("blockContent 条目缺 type（line/solid/text）。");
                }
                dwg::api::DimBlockItem item;
                if (ty == "line") {
                    item.type = dwg::api::DimBlockItem::Type::kLine;
                    if (!HasNum(el, "x1") || !HasNum(el, "y1") || !HasNum(el, "x2") ||
                        !HasNum(el, "y2")) {
                        return fail("blockContent line 条目缺 x1/y1/x2/y2。");
                    }
                    item.x1 = Num(el, "x1");
                    item.y1 = Num(el, "y1");
                    item.x2 = Num(el, "x2");
                    item.y2 = Num(el, "y2");
                } else if (ty == "solid") {
                    item.type = dwg::api::DimBlockItem::Type::kSolid;
                    if (!HasNum(el, "x1") || !HasNum(el, "y1") || !HasNum(el, "x2") ||
                        !HasNum(el, "y2") || !HasNum(el, "x3") || !HasNum(el, "y3")) {
                        return fail("blockContent solid 条目缺 x1/y1/x2/y2/x3/y3"
                                    "（两底角 + 尖）。");
                    }
                    item.x1 = Num(el, "x1");
                    item.y1 = Num(el, "y1");
                    item.x2 = Num(el, "x2");
                    item.y2 = Num(el, "y2");
                    item.x3 = Num(el, "x3");
                    item.y3 = Num(el, "y3");
                } else if (ty == "text") {
                    item.type = dwg::api::DimBlockItem::Type::kText;
                    std::string tx;
                    if (!HasNum(el, "x") || !HasNum(el, "y") || !TryStr(el, "text", &tx) ||
                        tx.empty() || !HasNum(el, "height")) {
                        return fail("blockContent text 条目缺 x/y/text/height"
                                    "（rotation 缺省 0）。");
                    }
                    item.x1 = Num(el, "x");
                    item.y1 = Num(el, "y");
                    item.text = tx;
                    item.height = Num(el, "height");
                    item.rotation = Num(el, "rotation");
                } else {
                    return fail("blockContent 的 type=「" + ty +
                                "」不合法（line/solid/text）。");
                }
                op->dim_block_items.push_back(std::move(item));
            }
        }
        break;
    }
    if (name == "addBlockReference") {

        std::uint64_t bh = 0;
        std::string bname;
        const auto* blk = j.Find("block");
        if (blk != nullptr && blk->kind == JsonValue::Kind::kNumber) {
            if (!CheckedNarrow(blk->number, &bh))
                return fail("addBlockReference 的 block 句柄越界（uint64 域）。");
        } else if (blk != nullptr && blk->kind == JsonValue::Kind::kString) {
            if (!ParseHexHandle(blk->string, &bh)) bname = blk->string;
        }
        if (bh == 0 && bname.empty()) {
            std::string bn;
            if (TryStr(j, "blockName", &bn) && !bn.empty()) bname = bn;
        }
        if (bh == 0 && bname.empty()) {
            return fail("addBlockReference 缺 block（块头句柄，或块名）。");
        }
        if (!HasNum(j, "x") || !HasNum(j, "y")) {
            return fail("addBlockReference 缺 x/y（插入点）。");
        }
        op->kind = K::kAddBlockReference;
        op->block_header_handle = bh;
        op->block_name = bname;
        op->x1 = Num(j, "x");
        op->y1 = Num(j, "y");
        op->scale = HasNum(j, "scale") ? Num(j, "scale") : 1.0;
        op->rotation = HasNum(j, "rotation") ? Num(j, "rotation") : 0.0;
        std::string lay;
        if (TryStr(j, "layer", &lay)) op->layer_name = lay;
        const auto* attrs = j.Find("attributes");
        if (attrs != nullptr && attrs->kind != JsonValue::Kind::kNull) {

            const std::string attr_err = ParseBlockAttribs(j, op);
            if (!attr_err.empty()) return fail("addBlockReference " + attr_err);
        }
        break;
    }
    if (name == "addBlockDefinition") {

        std::string def_name;
        if (!TryStr(j, "name", &def_name) || def_name.empty()) {
            return fail("addBlockDefinition 缺 name（具名块名）。");
        }
        const auto* members = j.Find("members");
        if (members == nullptr || members->kind != JsonValue::Kind::kArray ||
            members->array.empty()) {
            return fail("addBlockDefinition 缺 members（成员实体数组，至少 1 枚）。");
        }
        op->kind = K::kAddBlockDefinition;
        op->block_name = def_name;
        op->base_x = HasNum(j, "baseX") ? Num(j, "baseX") : 0.0;
        op->base_y = HasNum(j, "baseY") ? Num(j, "baseY") : 0.0;
        std::string lay;
        if (TryStr(j, "layer", &lay)) op->layer_name = lay;
        int k = 0;
        for (const auto& m : members->array) {
            const auto mfail = [&](const std::string& msg) {
                return fail("addBlockDefinition members[" + std::to_string(k) + "] " + msg);
            };
            std::string type;
            if (m.kind != JsonValue::Kind::kObject || !TryStr(m, "type", &type) ||
                type.empty()) {
                return mfail("不是对象或缺 type。");
            }
            for (char& c : type) {
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            }
            dwg::api::BlockDefItem item;
            if (type == "line") {
                if (!HasNum(m, "x1") || !HasNum(m, "y1") || !HasNum(m, "x2") ||
                    !HasNum(m, "y2")) {
                    return mfail("（line）缺 x1/y1/x2/y2。");
                }
                item.kind = dwg::api::BlockDefItem::Kind::kLine;
                item.x1 = Num(m, "x1"); item.y1 = Num(m, "y1");
                item.x2 = Num(m, "x2"); item.y2 = Num(m, "y2");
            } else if (type == "circle") {
                if (!HasNum(m, "x") || !HasNum(m, "y") || !HasNum(m, "r")) {
                    return mfail("（circle）缺 x/y/r。");
                }
                item.kind = dwg::api::BlockDefItem::Kind::kCircle;
                item.x1 = Num(m, "x"); item.y1 = Num(m, "y"); item.radius = Num(m, "r");
            } else if (type == "arc") {
                if (!HasNum(m, "x") || !HasNum(m, "y") || !HasNum(m, "r") ||
                    !HasNum(m, "start") || !HasNum(m, "end")) {
                    return mfail("（arc）缺 x/y/r/start/end（角为弧度）。");
                }
                item.kind = dwg::api::BlockDefItem::Kind::kArc;
                item.x1 = Num(m, "x"); item.y1 = Num(m, "y"); item.radius = Num(m, "r");
                item.start_angle = Num(m, "start"); item.end_angle = Num(m, "end");
            } else if (type == "text" || type == "mtext") {
                std::string val;
                if (!HasNum(m, "x") || !HasNum(m, "y") || !HasNum(m, "height") ||
                    !TryStr(m, "value", &val)) {
                    return mfail("（" + type + "）缺 x/y/height/value。");
                }
                item.kind = type == "text" ? dwg::api::BlockDefItem::Kind::kText
                                           : dwg::api::BlockDefItem::Kind::kMText;
                item.x1 = Num(m, "x"); item.y1 = Num(m, "y");
                item.text = val;
                item.height = Num(m, "height");
                item.rotation = HasNum(m, "rotation") ? Num(m, "rotation") : 0.0;
            } else {
                return mfail("的 type '" + type +
                             "' 不在射程内（line/circle/arc/text/mtext）。");
            }
            op->block_items.push_back(std::move(item));
            ++k;
        }
        break;
    }

    const auto read_pattern_lines = [&](const char* opname,
                                        std::vector<dwg::api::HatchPatternLine>* out) {
        const auto* lines = j.Find("lines");
        if (lines == nullptr || lines->kind != JsonValue::Kind::kArray ||
            lines->array.empty()) {
            return fail(std::string(opname) + " 的 lines 须为非空数组（1..1000 条定义线）。");
        }
        for (const auto& le : lines->array) {
            if (le.kind != JsonValue::Kind::kObject || !HasNum(le, "angle")) {
                return fail(std::string(opname) + " lines[n] 须为对象且带 angle。");
            }
            dwg::api::HatchPatternLine ln;
            ln.angle = Num(le, "angle");
            ln.base_x = HasNum(le, "baseX") ? Num(le, "baseX") : 0.0;
            ln.base_y = HasNum(le, "baseY") ? Num(le, "baseY") : 0.0;
            ln.off_x = HasNum(le, "offX") ? Num(le, "offX") : 0.0;
            ln.off_y = HasNum(le, "offY") ? Num(le, "offY") : 0.0;
            if (!TryOptionalDoubles(le, "dashes", &ln.dashes)) {
                return fail(std::string(opname) + " lines[n].dashes 须为数值数组。");
            }
            out->push_back(std::move(ln));
        }
        return true;
    };
    if (name == "addSpline") {

        const auto* kn = j.Find("knots");
        if (!HasNum(j, "degree") || kn == nullptr || kn->kind != JsonValue::Kind::kArray ||
            !TryDoubles(j, "xs", &op->poly_xs) || !TryDoubles(j, "ys", &op->poly_ys)) {
            return fail("addSpline 缺 degree/knots/xs/ys（knots 长度须 = 控制点数 + degree + 1）。");
        }
        if (!TryOptionalDoubles(j, "zs", &op->ctrl_z) ||
            !TryOptionalDoubles(j, "weights", &op->weights)) {
            return fail("addSpline 的 zs/weights 须为数值数组（或整键缺省）。");
        }
        for (const auto& v : kn->array) {
            if (v.kind != JsonValue::Kind::kNumber) {
                return fail("addSpline 的 knots 须为数值数组。");
            }
            op->knots.push_back(v.number);
        }
        op->kind = K::kAddSpline;
        if (!CheckedNarrow(Num(j, "degree"), &op->spline_degree))
            return fail("addSpline 的 degree 须为 int 域整数。");
        op->closed = ClosedFlag(j, false);
        op->knot_tol = HasNum(j, "knotTol") ? Num(j, "knotTol") : 0.0;
        op->ctrl_tol = HasNum(j, "ctrlTol") ? Num(j, "ctrlTol") : 0.0;
        break;
    }
    if (name == "addHatchSolid") {

        if (!TryDoubles(j, "xs", &op->poly_xs) || !TryDoubles(j, "ys", &op->poly_ys)) {
            return fail("addHatchSolid 缺 xs 或 ys（两个等长数值数组，折点数 ≥ 2）。");
        }
        if (!TryOptionalDoubles(j, "bulges", &op->bulges)) {
            return fail("addHatchSolid 的 bulges 须为数值数组（或整键缺省）。");
        }
        op->kind = K::kAddHatchSolid;
        op->closed = ClosedFlag(j, true);
        op->pixel_size = HasNum(j, "pixelSize") ? Num(j, "pixelSize") : 0.0;
        op->elevation = HasNum(j, "elevation") ? Num(j, "elevation") : 0.0;
        if (HasNum(j, "seedX") || HasNum(j, "seedY")) {
            op->has_seed = true;
            op->seed_x = HasNum(j, "seedX") ? Num(j, "seedX") : 0.0;
            op->seed_y = HasNum(j, "seedY") ? Num(j, "seedY") : 0.0;
        }
        break;
    }
    if (name == "addHatchPattern") {

        if (!TryDoubles(j, "xs", &op->poly_xs) || !TryDoubles(j, "ys", &op->poly_ys)) {
            return fail("addHatchPattern 缺 xs/ys（等长折点 ≥ 2）。");
        }
        std::string pname;
        if (!TryStr(j, "patternName", &pname) || pname.empty() ||
            !HasNum(j, "patternScale")) {
            return fail("addHatchPattern 缺 patternName/patternScale（名须非空）。");
        }
        if (!read_pattern_lines("addHatchPattern", &op->pattern_lines)) return false;
        if (!TryOptionalDoubles(j, "bulges", &op->bulges)) {
            return fail("addHatchPattern 的 bulges 须为数值数组（或整键缺省）。");
        }
        op->kind = K::kAddHatchPattern;
        op->pattern_name = pname;
        op->pattern_angle = HasNum(j, "patternAngle") ? Num(j, "patternAngle") : 0.0;
        op->pattern_scale = Num(j, "patternScale");
        op->closed = ClosedFlag(j, true);
        op->pixel_size = HasNum(j, "pixelSize") ? Num(j, "pixelSize") : 0.0;
        op->elevation = HasNum(j, "elevation") ? Num(j, "elevation") : 0.0;
        if (HasNum(j, "seedX") || HasNum(j, "seedY")) {
            op->has_seed = true;
            op->seed_x = HasNum(j, "seedX") ? Num(j, "seedX") : 0.0;
            op->seed_y = HasNum(j, "seedY") ? Num(j, "seedY") : 0.0;
        }
        break;
    }
    if (name == "addHatchPatternRings") {

        const auto* rings = j.Find("rings");
        std::string rpname;
        if (rings == nullptr || rings->kind != JsonValue::Kind::kArray ||
            rings->array.size() < 2 || !TryStr(j, "patternName", &rpname) || rpname.empty() ||
            !HasNum(j, "patternScale")) {
            return fail("addHatchPatternRings 缺 rings（≥2 环，每环 xs/ys）或 patternName/patternScale。");
        }
        for (const auto& re : rings->array) {
            if (re.kind != JsonValue::Kind::kObject) {
                return fail("addHatchPatternRings rings[n] 须为对象。");
            }
            dwg::api::HatchRing r;
            if (!TryDoubles(re, "xs", &r.xs) || !TryDoubles(re, "ys", &r.ys)) {
                return fail("addHatchPatternRings rings[n] 缺 xs 或 ys（两个等长数值数组，折点数 ≥ 2）。");
            }
            if (!TryOptionalDoubles(re, "bulges", &r.bulges)) {
                return fail("addHatchPatternRings rings[n].bulges 须为数值数组（或整键缺省）。");
            }
            r.closed = ClosedFlag(re, true);
            op->rings.push_back(std::move(r));
        }
        if (!read_pattern_lines("addHatchPatternRings", &op->pattern_lines)) return false;
        op->kind = K::kAddHatchPatternRings;
        op->pattern_name = rpname;
        op->pattern_angle = HasNum(j, "patternAngle") ? Num(j, "patternAngle") : 0.0;
        op->pattern_scale = Num(j, "patternScale");
        op->pixel_size = HasNum(j, "pixelSize") ? Num(j, "pixelSize") : 0.0;
        op->elevation = HasNum(j, "elevation") ? Num(j, "elevation") : 0.0;
        if (HasNum(j, "seedX") || HasNum(j, "seedY")) {
            op->has_seed = true;
            op->seed_x = HasNum(j, "seedX") ? Num(j, "seedX") : 0.0;
            op->seed_y = HasNum(j, "seedY") ? Num(j, "seedY") : 0.0;
        }
        break;
    }

    const auto try_int_exact = [&](const JsonValue& obj, const char* key, int* out) -> bool {
        const auto* v = obj.Find(key);
        if (v == nullptr || v->kind != JsonValue::Kind::kNumber) return false;
        if (!std::isfinite(v->number) || std::floor(v->number) != v->number) return false;
        return CheckedNarrow(v->number, out);
    };
    const auto read_layer_selector = [&](const char* opname, bool* has_layer,
                                         std::string* layer_out) -> bool {
        const bool has_h = HasKey(j, "handle");
        std::string lname;
        const bool has_l = TryStr(j, "layer", &lname);
        if (has_h && has_l) {
            *err = "#" + std::to_string(i) + " " + opname +
                   " 的 handle 与 layer 须二选一（不得同给）。";
            return false;
        }
        if (has_l && lname.empty()) {
            *err = "#" + std::to_string(i) + " " + opname + " 的 layer 须为非空图层名。";
            return false;
        }
        if (!has_h && !has_l) {
            *err = "#" + std::to_string(i) + " " + opname +
                   " 缺 handle 或 layer（二选一：LAYER 记录句柄或图层名）。";
            return false;
        }
        if (has_h && handle_str.empty()) {
            *err = "#" + std::to_string(i) + " " + opname +
                   " 缺 handle（LAYER 记录的十六进制句柄串）。";
            return false;
        }
        if (has_l) *layer_out = lname;
        *has_layer = has_l;
        return true;
    };
    if (name == "setColor") {
        if (handle_str.empty()) {
            return fail("setColor 缺 handle（待改实体的十六进制句柄串）。");
        }
        int c = 0;
        if (!try_int_exact(j, "color", &c) || c < 0 || c > 256) {
            return fail("setColor 的 color 须为 0..256 的整数"
                        "（0=ByBlock，256=ByLayer，1..255=ACI）。");
        }
        op->kind = K::kSetColor;
        op->attr_color = static_cast<std::int16_t>(c);
        return true;
    }
    if (name == "setLinetype") {
        if (handle_str.empty()) {
            return fail("setLinetype 缺 handle（待改实体的十六进制句柄串）。");
        }
        std::string lt;
        if (!TryStr(j, "linetype", &lt) || lt.empty()) {
            return fail("setLinetype 缺 linetype（线型名，非空；ByLayer/ByBlock/Continuous/…）。");
        }
        op->kind = K::kSetLinetype;
        op->linetype_name = lt;
        return true;
    }
    if (name == "setLineWeight") {
        if (handle_str.empty()) {
            return fail("setLineWeight 缺 handle（待改实体的十六进制句柄串）。");
        }
        int lw = -1;
        if (!try_int_exact(j, "lineweight", &lw) ||
            !((lw >= 0 && lw <= 23) || lw == 29 || lw == 30 || lw == 31)) {
            return fail("setLineWeight 的 lineweight 须为 0..23（0.00..2.11mm）"
                        "或 29=ByLayer / 30=ByBlock / 31=Default 的整数。");
        }
        op->kind = K::kSetLineWeight;
        op->line_weight_raw = static_cast<std::int16_t>(lw);
        return true;
    }
    if (name == "setDimStyle" || name == "setTextStyle" || name == "setTableStyle") {
        if (handle_str.empty()) {
            return fail(name + " 缺 handle（待改实体的十六进制句柄串）。");
        }
        std::string st;
        if (!TryStr(j, "style", &st) || st.empty()) {
            return fail(name + " 缺 style（样式名，非空）。");
        }
        op->kind = name == "setDimStyle"   ? K::kSetDimStyle
                   : name == "setTextStyle" ? K::kSetTextStyle
                                            : K::kSetTableStyle;
        op->style_name = st;
        return true;
    }
    if (name == "setLayerFlags") {
        bool has_layer = false;
        std::string lname;
        if (!read_layer_selector("setLayerFlags", &has_layer, &lname)) return false;
        bool has_on = false, on = true, has_fr = false, fr = false, has_lk = false, lk = false;
        bool any = false;
        const auto read_bool = [&](const char* key, bool* has, bool* val) -> bool {
            const auto* v = j.Find(key);
            if (v == nullptr) return true;
            if (v->kind != JsonValue::Kind::kBool) return false;
            *has = true;
            *val = v->boolean;
            any = true;
            return true;
        };
        if (!read_bool("on", &has_on, &on) || !read_bool("frozen", &has_fr, &fr) ||
            !read_bool("locked", &has_lk, &lk)) {
            return fail("setLayerFlags 的 on/frozen/locked 须为布尔值。");
        }
        if (!any) {
            return fail("setLayerFlags 至少给 on/frozen/locked 之一"
                        "（子集生效，未给位保持盘上原值）。");
        }
        op->kind = K::kSetLayerFlags;
        op->has_on = has_on;
        op->on = on;
        op->has_frozen = has_fr;
        op->frozen = fr;
        op->has_locked = has_lk;
        op->locked = lk;
        if (has_layer) op->layer_name = lname;
        return true;
    }
    if (name == "setLayerColor") {
        bool has_layer = false;
        std::string lname;
        if (!read_layer_selector("setLayerColor", &has_layer, &lname)) return false;
        int c = 0;
        if (!try_int_exact(j, "color", &c) || c < 1 || c > 255) {
            return fail("setLayerColor 的 color 须为 1..255 的整数（ACI）。");
        }
        op->kind = K::kSetLayerColor;
        op->attr_color = static_cast<std::int16_t>(c);
        if (has_layer) op->layer_name = lname;
        return true;
    }
    if (name == "setLayerLinetype") {
        bool has_layer = false;
        std::string lname;
        if (!read_layer_selector("setLayerLinetype", &has_layer, &lname)) return false;
        std::string lt;
        if (!TryStr(j, "linetype", &lt) || lt.empty()) {
            return fail("setLayerLinetype 缺 linetype（线型名，非空；不允许 ByLayer/ByBlock）。");
        }
        op->kind = K::kSetLayerLinetype;
        op->linetype_name = lt;
        if (has_layer) op->layer_name = lname;
        return true;
    }
    if (name == "addLayer") {
        std::string lname;
        if (!TryStr(j, "name", &lname) || lname.empty()) {
            return fail("addLayer 缺 name（新图层名，非空）。");
        }
        if (!ValidNewLayerName(lname)) {
            return fail("addLayer 的 name 非法（首尾空白/控制或非法字符/非 UTF-8/>255 码点）。");
        }
        int c = 7;
        if (HasKey(j, "color") && (!try_int_exact(j, "color", &c) || c < 1 || c > 255)) {
            return fail("addLayer 的 color 须为 1..255 的整数（缺省 7）。");
        }
        std::string lt = "Continuous";
        if (HasKey(j, "linetype") && (!TryStr(j, "linetype", &lt) || lt.empty())) {
            return fail("addLayer 的 linetype 须为非空线型名（缺省 Continuous）。");
        }
        op->kind = K::kAddLayer;
        op->layer_name = lname;
        op->attr_color = static_cast<std::int16_t>(c);
        op->linetype_name = lt;
        return true;
    }
    if (name == "deleteLayer") {
        const bool has_h = HasKey(j, "handle");
        const bool has_l = HasKey(j, "layer");
        if (has_h == has_l) {
            return fail("deleteLayer 须且只须给 layer 或 handle 之一。");
        }
        op->kind = K::kDeleteLayer;
        if (has_l) {
            std::string lname;
            if (!TryStr(j, "layer", &lname) || lname.empty()) {
                return fail("deleteLayer 的 layer 须为非空图层名。");
            }
            op->layer_name = lname;
        }
        return true;
    }
    if (name == "deleteBlock") {
        const bool has_h = HasKey(j, "handle");
        const bool has_n = HasKey(j, "name");
        if (has_h == has_n) {
            return fail("deleteBlock 须且只须给 name 或 handle 之一。");
        }
        op->kind = K::kDeleteBlock;
        if (has_n) {
            std::string bname;
            if (!TryStr(j, "name", &bname) || bname.empty()) {
                return fail("deleteBlock 的 name 须为非空块名。");
            }
            op->block_name = bname;
        }
        return true;
    }
    if (name == "setLayer") {

        if (!TryStr(j, "handle", &handle_str) || handle_str.empty()) {
            return fail("setLayer 缺 handle（待改指那枚的十六进制句柄串）。");
        }
        std::string layer;
        if (!TryStr(j, "layer", &layer) || layer.empty()) {
            return fail("setLayer 缺 layer（目标图层名）。");
        }
        op->kind = K::kSetLayer;
        op->layer_name = layer;
        return true;
    }
    if (name == "setLayerFlags") {

        if (!TryStr(j, "handle", &handle_str) || handle_str.empty()) {
            return fail("setLayerFlags 缺 handle（LAYER 记录的十六进制句柄串）。");
        }
        const auto* lk = j.Find("locked");
        op->kind = K::kSetLayerFlags;
        op->locked = lk != nullptr && lk->kind == JsonValue::Kind::kBool && lk->boolean;
        return true;
    }
    if (name == "setText") {

        std::string value;
        if (!TryStr(j, "value", &value)) {
            return fail("setText 缺 value（新正文，字符串）。");
        }
        if (handle_str.empty()) {
            return fail("setText 缺 handle（待改那枚的十六进制句柄串）。");
        }
        op->kind = K::kSetText;
        op->text = value;
        op->has_text = true;
        return true;
    }
    if (name == "setAttrib") {

        std::string text;
        std::string tag;
        const bool has_text = TryStr(j, "text", &text);
        const bool has_tag = TryStr(j, "tag", &tag);
        if (!has_text && !has_tag) {
            return fail("setAttrib 缺 text/tag（至少给一枚：text=新文本值，tag=新标记）。");
        }
        if (handle_str.empty()) {
            return fail("setAttrib 缺 handle（待改 ATTRIB 的十六进制句柄串）。");
        }
        op->kind = K::kSetAttrib;
        op->text = text;
        op->has_text = has_text;
        op->tag = tag;
        op->has_tag = has_tag;
        return true;
    }
    if (name == "transformEntity") {

        if (handle_str.empty()) {
            return fail("transformEntity 缺 handle（待变换那枚的十六进制句柄串）。");
        }
        std::vector<double> m;
        if (!TryDoubles(j, "m", &m) || m.size() != 4) {
            return fail("transformEntity 缺 m（四元数组 [m11,m12,m21,m22]）。");
        }
        std::vector<double> t;
        if (!TryOptionalDoubles(j, "t", &t)) {
            return fail("transformEntity 的 t 须为数值数组 [ox,oy]。");
        }
        if (!t.empty() && t.size() != 2) {
            return fail("transformEntity 的 t 须为二元数组 [ox,oy]（缺省 = 纯线性）。");
        }
        op->kind = K::kTransformEntity;
        op->has_transform = true;
        op->m11 = m[0];
        op->m12 = m[1];
        op->m21 = m[2];
        op->m22 = m[3];
        op->ox = t.empty() ? 0.0 : t[0];
        op->oy = t.empty() ? 0.0 : t[1];
        return true;
    }
    if (name == "setGeometry") {

        if (handle_str.empty()) {
            return fail("setGeometry 缺 handle（待改几何那枚的十六进制句柄串）。");
        }
        std::string kind;
        if (!TryStr(j, "kind", &kind) || kind.empty()) {
            return fail("setGeometry 缺 kind（line / circle / arc）。");
        }
        std::vector<double> values;
        if (!TryDoubles(j, "values", &values) || values.empty()) {
            return fail("setGeometry 缺 values（数值数组：line=[x1,y1,x2,y2] / "
                        "circle=[cx,cy,r] / arc=[cx,cy,r,a0,a1]，a0/a1 是弧度）。");
        }
        const std::size_t want = kind == "line" ? 4 : kind == "circle" ? 3
                                 : kind == "arc"       ? 5
                                                       : 0;
        if (want == 0) {
            return fail("setGeometry 的 kind=「" + kind + "」不合法（line / circle / arc）。");
        }
        if (values.size() != want) {
            return fail("setGeometry 的 kind=" + kind + " 须 " + std::to_string(want) +
                        " 元 values，实到 " + std::to_string(values.size()) + "。");
        }
        op->kind = K::kSetGeometry;
        op->x1 = values[0];
        op->y1 = values[1];
        if (kind == "line") {
            op->x2 = values[2];
            op->y2 = values[3];
        } else {
            op->radius = values[2];
            if (kind == "arc") {
                op->start_angle = values[3];
                op->end_angle = values[4];
            }
        }
        return true;
    }

    if (AssembleTableOp(name, j, handle_str, i, op, err)) return true;
    if (!err->empty()) return false;
    if (name == "fitView") {

        if (HasNum(j, "margin")) op->margin = Num(j, "margin");
        if (!std::isfinite(op->margin) || op->margin <= 0.0) {
            return fail("fitView 的 margin 须为有限正数（缺省 1.0 = 恰好装下，实到 " +
                        std::to_string(op->margin) + "）。");
        }
        op->kind = K::kFitView;
        return true;
    }
    if (name == "addLayout") {

        std::string lname;
        if (!TryStr(j, "name", &lname) || lname.empty()) {
            return fail("addLayout 缺 name（新布局名，非空）。");
        }
        op->layout_name = lname;
        op->kind = K::kAddLayout;
        return true;
    }
    if (name == "renameLayer") {
        bool has_layer = false;
        std::string lname;
        if (!read_layer_selector("renameLayer", &has_layer, &lname)) return false;
        std::string newn;
        if (!TryStr(j, "name", &newn) || newn.empty()) {
            return fail("renameLayer 缺 name（新图层名，非空）。");
        }
        op->kind = K::kRenameLayer;
        op->rename_new_name = newn;
        if (has_layer) op->layer_name = lname;
        return true;
    }
    if (name == "renameTextStyle" || name == "renameDimStyle" ||
        name == "renameTableStyle" || name == "renameBlock" ||
        name == "renameLinetype") {
        const bool has_h = HasKey(j, "handle");
        std::string oldn;
        const bool has_n = TryStr(j, "name", &oldn);
        if (has_h && has_n) {
            return fail(name + " 的 handle 与 name（旧名）须二选一（不得同给）。");
        }
        if (!has_h && !has_n) {
            return fail(name + " 缺 handle 或 name（旧名）（二选一）。");
        }
        if (has_n && oldn.empty()) {
            return fail(name + " 的 name（旧名）须为非空串。");
        }
        if (has_h && handle_str.empty()) {
            return fail(name + " 缺 handle（记录句柄的十六进制串）。");
        }
        std::string newn;
        if (!TryStr(j, "newName", &newn) || newn.empty()) {
            return fail(name + " 缺 newName（新名，非空）。");
        }
        op->kind = name == "renameTextStyle"   ? K::kRenameTextStyle
                   : name == "renameDimStyle"  ? K::kRenameDimStyle
                   : name == "renameTableStyle" ? K::kRenameTableStyle
                   : name == "renameBlock"     ? K::kRenameBlock
                                               : K::kRenameLinetype;
        if (has_n) op->rename_old_name = oldn;
        op->rename_new_name = newn;
        return true;
    }
    if (name == "renameLayout") {

        std::string oldn;
        if (!TryStr(j, "name", &oldn) || oldn.empty()) {
            return fail("renameLayout 缺 name（现布局显示名）。");
        }
        std::string newn;
        if (!TryStr(j, "newName", &newn) || newn.empty()) {
            return fail("renameLayout 缺 newName（新布局名，非空）。");
        }
        op->layout_name = oldn;
        op->new_layout_name = newn;
        op->kind = K::kRenameLayout;
        return true;
    }
    if (name == "deleteLayout") {

        std::string lname;
        if (!TryStr(j, "name", &lname) || lname.empty()) {
            return fail("deleteLayout 缺 name（待删布局显示名）。");
        }
        op->layout_name = lname;
        op->kind = K::kDeleteLayout;
        return true;
    }

        return fail("未知算子「" + name + "」（本面合法：delete/addLine/addCircle/addArc/"
                    "addEllipse/addPoint/addMText/addText/addSolid/addLeader/addPolyline/"
                    "addTolerance/addDimension/addSpline/addHatchSolid/addHatchPattern/"
                    "addHatchPatternRings/setText/setAttrib/transformEntity/setGeometry/"
                    "setLayer/setLayerFlags/setTableCell/"
                    "transplantTable/addTableClone/setTableRowCount/removeTableRowsAt/"
                    "addTableEmptyRows/addTableEmptyColumns/"
                    "fitView/addLayout/renameLayout/deleteLayout/"
                    "setColor/setLinetype/setLineWeight/setDimStyle/setTextStyle/"
                    "setTableStyle/setLayerColor/setLayerLinetype/addLayer/"
                    "deleteLayer/deleteBlock/"
                    "renameLayer/renameTextStyle/renameDimStyle/renameTableStyle/"
                    "renameBlock/renameLinetype）。");
    } while (false);

    TryStr(j, "layer", &op->layer_name);
    if (HasNum(j, "color") && !CheckedNarrow(Num(j, "color"), &op->color))
        return fail("color 须为 int16 域整数（ACI）。");

    if (IsAddAttrOpName(name) && !IsAttribChainBlockRef(j, name)) {
        if (HasKey(j, "linetype")) {
            std::string lt;
            if (!TryStr(j, "linetype", &lt) || lt.empty()) {
                return fail("linetype 须为非空线型名字符串（ByLayer/ByBlock/Continuous/"
                            "已加载线型名）。");
            }
            op->linetype_name = lt;
        }
        if (HasKey(j, "lineweight")) {
            int lw = -1;
            const auto* v = j.Find("lineweight");
            const bool is_int = v != nullptr && v->kind == JsonValue::Kind::kNumber &&
                                std::isfinite(v->number) &&
                                std::floor(v->number) == v->number &&
                                CheckedNarrow(v->number, &lw);
            if (!is_int || !((lw >= 0 && lw <= 23) || lw == 29 || lw == 30 || lw == 31)) {
                return fail("lineweight 须为 0..23（0.00..2.11mm）或 29=ByLayer / "
                            "30=ByBlock / 31=Default 的整数（规范键为小写 lineweight）。");
            }
            op->line_weight_raw = static_cast<std::int16_t>(lw);
        }
    }
    return true;
}

}

bool TryAssembleOpsJson(const std::string& json_text, std::vector<dwg::api::EditOp>* ops,
                        std::string* err) {
    std::optional<JsonValue> parsed = JsonParse(json_text, *err);
    if (!parsed) {
        *err = "不是合法 JSON: " + *err;
        return false;
    }
    const JsonValue& root = *parsed;
    if (root.kind != JsonValue::Kind::kObject) {
        *err = "缺 ops 数组。";
        return false;
    }
    for (const auto& [k, v] : root.object) {
        if (k != "contract" && k != "ops") {
            *err = "未知根键：" + k + "（dwgops/1 只认 contract/ops）。";
            return false;
        }
    }

    if (const auto* c = root.Find("contract"); c != nullptr) {
        if (c->kind != JsonValue::Kind::kString || c->string != "dwgops/1") {
            *err = std::string("contract 须为 \"dwgops/1\"，实到 ") +
                   (c->kind == JsonValue::Kind::kString ? "\"" + c->string + "\""
                                                        : std::string("非字符串值")) +
                   "。";
            return false;
        }
    }
    const auto* arr = root.Find("ops");
    if (arr == nullptr || arr->kind != JsonValue::Kind::kArray) {
        *err = "缺 ops 数组。";
        return false;
    }
    ops->clear();
    ops->reserve(arr->array.size());
    for (std::size_t i = 0; i < arr->array.size(); ++i) {
        dwg::api::EditOp op;
        if (!AssembleOne(arr->array[i], i, &op, err)) {
            ops->clear();
            return false;
        }
        ops->push_back(std::move(op));
    }
    return true;
}

}
