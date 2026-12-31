#include "json_dimension_entities.hpp"

#include <cstddef>
#include <string>

#include "commands.hpp"
#include "dwg/api/dimension_plan.hpp"

namespace dwg_cli {
namespace {

void AppendPoint2(std::ostringstream& os, const dwg::api::Point& p) {
    os << '[' << JsonNumber(p.x) << ", " << JsonNumber(p.y) << ']';
}

}

void WriteDimensionStyleKeys(std::ostringstream& os, const dwg::api::EntityInfo& e) {
    os << ", \"leaderLength\": " << JsonNumber(e.leader_length)
       << ", \"ordinateAxisFlag\": " << e.ordinate_axis_flag
       << ", \"dimLspaceStyle\": " << e.dim_lspace_style
       << ", \"dimLspaceFactor\": " << JsonNumber(e.dim_lspace_factor)
       << ", \"dimTextFlags\": " << static_cast<int>(e.dim_text_flags)
       << ", \"dimTextFlagBits\": [" << (e.dim_text_flags & 1) << ", "
       << ((e.dim_text_flags >> 1) & 1) << ", " << ((e.dim_text_flags >> 2) & 1) << ", "
       << ((e.dim_text_flags >> 3) & 1) << ']'
       << ", \"dimLineRotation\": " << JsonNumber(e.dim_line_rotation)

       << ", \"dimTextRotation\": " << JsonNumber(e.dim_text_rotation)
       << ", \"dimCloneInsPt\": ";
    AppendPoint2(os, e.dim_clone_ins_pt);
    os << ", \"dimInsScale\": [" << JsonNumber(e.dim_ins_scale.x) << ", "
       << JsonNumber(e.dim_ins_scale.y) << ", " << JsonNumber(e.dim_ins_scale.z) << ']';
}

void WriteDimensionDisplayTextKey(std::ostringstream& os, const dwg::api::EntityInfo& e) {

    const std::string rendered = dwg::api::DimensionTextRendered(e);
    if (!rendered.empty())
        os << ", \"textRendered\": \"" << JsonEscape(rendered) << '"';

    if (e.dim_subtype != 4 && e.dim_subtype != 5) return;

    os << ", \"displayText\": \"" << JsonEscape(e.text) << '"';
}

void WriteDimensionPointsArray(std::ostringstream& os, const dwg::api::EntityInfo& e) {
    const auto& ps = e.dim_points;

    static constexpr std::size_t kAng2lnOrder[5] = {1, 2, 3, 4, 0};
    const bool reorder = e.dim_subtype == 5 && ps.size() >= 5;
    os << '[';
    for (std::size_t i = 0; i < ps.size(); ++i) {
        const std::size_t k = reorder ? kAng2lnOrder[i] : i;
        AppendPoint2(os, ps[k]);
        if (i + 1 < ps.size()) os << ", ";
    }
    os << ']';
}

}
