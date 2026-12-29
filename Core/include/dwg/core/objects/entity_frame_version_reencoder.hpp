#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/handle_stream.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {
class ClassTable;
}

namespace dwg::core::objects {

enum class CrossVersionReject {
    kNone = 0,
    kOutOfScope,
    kFamilyVersionDependent,
    kHeaderShapeMismatch,
    kStringShapeMismatch,
    kClassTableEntity,
    kUnexpectedStringRegion,
    kBitUnaligned,
    kFrameTooLarge,
    kParseFailed,
};

[[nodiscard]] const char* CrossVersionRejectName(CrossVersionReject r) noexcept;

struct CrossVersionLoss {
    CommonSectionLoss common;
    HandleStreamLoss handles;
    [[nodiscard]] bool any() const noexcept {
        return common.true_color_dropped || common.material_dropped ||
               common.visual_style_dropped || handles.prev_next_dropped ||
               handles.material_dropped || handles.visual_style_dropped ||
               handles.tail_carried;
    }
};

struct VersionReencodedFrame {
    std::vector<std::uint8_t> bytes;
    bool in_scope = false;
    bool resized = false;
    std::uint64_t handle = 0;
    std::int16_t type_code = 0;
    CrossVersionReject reject = CrossVersionReject::kNone;
    std::string why;
};

std::optional<VersionReencodedFrame> ReencodeEntityFrameToVersion(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion src,
    const format::TargetShape& dst, Diagnostics& diags,
    const format::ClassTable* classes = nullptr, CrossVersionLoss* loss = nullptr,
    bool force_cross_path = false);

}
