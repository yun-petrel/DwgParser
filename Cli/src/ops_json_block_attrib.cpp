#include "ops_json.hpp"

#include <cmath>
#include <string>
#include <utility>

namespace dwg_cli {

std::string ParseBlockAttribs(const JsonValue& j, dwg::api::EditOp* op) {
    const auto* attrs = j.Find("attributes");
    if (attrs == nullptr || attrs->kind != JsonValue::Kind::kArray) {
        return "attributes 不是数组。";
    }
    for (std::size_t k = 0; k < attrs->array.size(); ++k) {
        const auto& a = attrs->array[k];
        dwg::api::BlockAttribItem it;
        if (a.kind != JsonValue::Kind::kObject || !TryStr(a, "tag", &it.tag) ||
            it.tag.empty()) {
            return "attributes[" + std::to_string(k) + "] 缺 tag。";
        }
        if (!HasNum(a, "x") || !HasNum(a, "y") || !HasNum(a, "height")) {
            return "attributes[" + std::to_string(k) +
                   "] 缺 x/y/height（属性文字的绝对插入点与字高）。";
        }
        TryStr(a, "value", &it.value);
        it.x = Num(a, "x");
        it.y = Num(a, "y");
        it.height = Num(a, "height");
        if (HasNum(a, "rotation")) it.rotation = Num(a, "rotation");

        if (HasNum(a, "hAlign") && !CheckedNarrow(Num(a, "hAlign"), &it.halign))
            return "attributes[" + std::to_string(k) + "] 的 hAlign 须为 int16 域整数。";
        if (HasNum(a, "vAlign") && !CheckedNarrow(Num(a, "vAlign"), &it.valign))
            return "attributes[" + std::to_string(k) + "] 的 vAlign 须为 int16 域整数。";

        if (HasNum(a, "widthFactor")) {
            const double wf = Num(a, "widthFactor");
            if (!(wf > 0.0) || !std::isfinite(wf))
                return "attributes[" + std::to_string(k) + "] 的 widthFactor 须为正有限数。";
            it.width_factor = wf;
        }
        if (HasNum(a, "flags") && !CheckedNarrow(Num(a, "flags"), &it.flags))
            return "attributes[" + std::to_string(k) + "] 的 flags 须为 int16 域整数。";
        if (HasNum(a, "lockPosition") &&
            !CheckedNarrow(Num(a, "lockPosition"), &it.lock_position))
            return "attributes[" + std::to_string(k) +
                   "] 的 lockPosition 须为 int16 域整数（0/1）。";
        const bool has_ax = HasNum(a, "alignX");
        const bool has_ay = HasNum(a, "alignY");
        if (has_ax != has_ay)
            return "attributes[" + std::to_string(k) +
                   "] 的 alignX/alignY 须同给同缺（对齐点成对）。";
        if (has_ax) {
            it.align_x = Num(a, "alignX");
            it.align_y = Num(a, "alignY");
            if (!std::isfinite(it.align_x) || !std::isfinite(it.align_y))
                return "attributes[" + std::to_string(k) + "] 的 alignX/alignY 须为有限数。";
        } else {
            it.align_x = it.x;
            it.align_y = it.y;
        }
        op->attribs.push_back(std::move(it));
    }
    return "";
}

}
