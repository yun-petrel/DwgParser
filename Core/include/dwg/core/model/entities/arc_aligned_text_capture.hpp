#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/format/class_table.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {

struct ArcAlignedChar {
    int code = 0;
    double offset_x = 0.0;
    double offset_y = 0.0;
    double tangent_x = 0.0;
    double tangent_y = 0.0;
    double height = 0.0;
};

struct ArcAlignedTextCapture {
    std::uint64_t handle = 0;
    int total_bytes = 0;
    int first_record_offset = 0;
    std::vector<ArcAlignedChar> chars;
    std::string text;
    std::string font_name;
    double center_x = 0.0;
    double center_y = 0.0;
    double text_height = 0.0;
    bool captured = false;
    std::string fail_reason;
};

struct ArcAlignedTextReadout {
    std::string text;
    double cx = 0.0;
    double cy = 0.0;
    double radius = 0.0;
    double height = 0.0;
    double start_rad = 0.0;
    int count = 0;
};

[[nodiscard]] ArcAlignedTextReadout ReadArcAlignedTextLayout(
    const ArcAlignedTextCapture& cap);

struct ArcAlignedCharPlacement {
    std::string ch;
    double x = 0.0;
    double y = 0.0;
    double rotation = 0.0;
};
[[nodiscard]] std::vector<ArcAlignedCharPlacement> LayoutArcAlignedText(
    const std::string& text, double cx, double cy, double radius,
    double start_rad, double height, bool clockwise = false);

[[nodiscard]] ArcAlignedTextCapture TryDecodeArcAlignedText(
    std::span<const std::uint8_t> data, std::int64_t carry_start_bit,
    std::int64_t handle_stream_start_bit, DwgVersion version,
    const format::ClassTable* classes, std::int16_t type_code);

}
