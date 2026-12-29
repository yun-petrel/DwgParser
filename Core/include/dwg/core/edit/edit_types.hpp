// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/model/geometry.hpp"
#include "dwg/core/model/matrix2d.hpp"

namespace dwg::core::edit {

enum class PropertyValueKind : std::uint8_t {

    kText,

    kNumber,

    kBool,

    kEnum,
};

struct PropertyChoice {

    std::string value;

    std::string label;
};

struct PropertyRow {
    std::string group;
    std::string name;
    std::string value;
    bool read_only = false;

    PropertyValueKind kind = PropertyValueKind::kText;

    bool degrees = false;

    std::vector<PropertyChoice> choices;
};

[[nodiscard]] inline PropertyRow NumberRow(std::string group, std::string name,
                                           std::string value, bool read_only = false) {
    return PropertyRow{std::move(group), std::move(name), std::move(value), read_only,
                       PropertyValueKind::kNumber};
}

[[nodiscard]] inline PropertyRow TextRow(std::string group, std::string name,
                                         std::string value, bool read_only = false) {
    return PropertyRow{std::move(group), std::move(name), std::move(value), read_only,
                       PropertyValueKind::kText};
}

[[nodiscard]] inline PropertyRow BoolRow(std::string group, std::string name,
                                         std::string value, bool read_only = false) {
    return PropertyRow{std::move(group), std::move(name), std::move(value), read_only,
                       PropertyValueKind::kBool};
}

[[nodiscard]] inline PropertyRow EnumRow(std::string group, std::string name, std::string value,
                                         bool read_only = false) {
    return PropertyRow{std::move(group), std::move(name), std::move(value), read_only,
                       PropertyValueKind::kEnum};
}

[[nodiscard]] inline PropertyRow EnumRowWith(std::string group, std::string name,
                                            std::string value,
                                            std::vector<PropertyChoice> choices,
                                            bool read_only = false) {
    PropertyRow row{std::move(group), std::move(name), std::move(value), read_only,
                    PropertyValueKind::kEnum};
    row.choices = std::move(choices);
    return row;
}

[[nodiscard]] inline std::string FormatNumber(double value) {
    char buf[64];
    const auto res = std::to_chars(buf, buf + sizeof buf, value);
    if (res.ec != std::errc{}) return std::string("nan");
    return std::string(buf, res.ptr);
}

[[nodiscard]] inline PropertyChoice Choice(int value, std::string label) {
    return PropertyChoice{FormatNumber(static_cast<double>(value)), std::move(label)};
}

[[nodiscard]] inline double RadiansToDegrees(double radians) noexcept {
    constexpr double kRadToDeg = 57.295779513082320876798154814105;
    return radians * kRadToDeg;
}

[[nodiscard]] inline double DegreesToRadians(double degrees) noexcept {
    constexpr double kDegToRad = 0.01745329251994329576923690768489;
    return degrees * kDegToRad;
}

[[nodiscard]] inline PropertyRow AngleRow(std::string group, std::string name, double radians,
                                          bool read_only = false) {
    PropertyRow row{std::move(group), std::move(name), FormatNumber(radians), read_only,
                    PropertyValueKind::kNumber};
    row.degrees = true;
    return row;
}

[[nodiscard]] inline PropertyRow DerivedRow(std::string group, std::string name, double value) {
    return PropertyRow{std::move(group), std::move(name), FormatNumber(value), true,
                       PropertyValueKind::kNumber};
}

enum class LinetypeSlot : std::uint8_t {
    kByLayer = 0,
    kByBlock = 1,
    kContinuous = 2,
    kExplicit = 3,
};

enum class EditCommandKind : std::uint8_t {
    kTranslate,
    kMoveGrip,
    kSetScalar,
    kSetText,
    kSetColorIndex,
    kTransform,

    kSetLayer,
    kSetLinetype,

    kSetLinetypeSlot,

    kSetLineWeight,

    kSetInvisible,
    kSetPolyline,

};

struct EditCommand {
    EditCommandKind kind = EditCommandKind::kTranslate;
    Vec3 vector{};
    std::uint32_t grip_index = 0;
    std::string key;
    double scalar = 0.0;
    std::string text;
    std::uint16_t color_index = 256;

    std::uint64_t layer_handle = 0;

    std::uint64_t linetype_handle = 0;

    std::uint8_t linetype_slot = 0;

    bool invisible = false;

    Matrix2d matrix{};

    std::vector<Vec2> points;
    std::vector<double> bulges;

    std::vector<double> start_widths;
    std::vector<double> end_widths;

    [[nodiscard]] static EditCommand Translate(Vec3 delta) {
        EditCommand c;
        c.kind = EditCommandKind::kTranslate;
        c.vector = delta;
        return c;
    }
    [[nodiscard]] static EditCommand MoveGrip(std::uint32_t index, Vec3 to) {
        EditCommand c;
        c.kind = EditCommandKind::kMoveGrip;
        c.grip_index = index;
        c.vector = to;
        return c;
    }
    [[nodiscard]] static EditCommand SetScalar(std::string k, double v) {
        EditCommand c;
        c.kind = EditCommandKind::kSetScalar;
        c.key = std::move(k);
        c.scalar = v;
        return c;
    }
    [[nodiscard]] static EditCommand SetText(std::string k, std::string v) {
        EditCommand c;
        c.kind = EditCommandKind::kSetText;
        c.key = std::move(k);
        c.text = std::move(v);
        return c;
    }
    [[nodiscard]] static EditCommand SetColorIndex(std::uint16_t color) {
        EditCommand c;
        c.kind = EditCommandKind::kSetColorIndex;
        c.color_index = color;
        return c;
    }

    [[nodiscard]] static EditCommand SetLayer(std::uint64_t layer) {
        EditCommand c;
        c.kind = EditCommandKind::kSetLayer;
        c.layer_handle = layer;
        return c;
    }

    [[nodiscard]] static EditCommand SetLinetype(std::uint64_t handle, std::string name = {}) {
        EditCommand c;
        c.kind = EditCommandKind::kSetLinetype;
        c.linetype_handle = handle;
        c.text = std::move(name);
        return c;
    }

    [[nodiscard]] static EditCommand SetLinetypeSlot(LinetypeSlot slot) {
        EditCommand c;
        c.kind = EditCommandKind::kSetLinetypeSlot;
        c.linetype_slot = static_cast<std::uint8_t>(slot);
        return c;
    }

    [[nodiscard]] static EditCommand SetLineWeight(int raw_code) {
        EditCommand c;
        c.kind = EditCommandKind::kSetLineWeight;
        c.scalar = static_cast<double>(raw_code);
        return c;
    }

    [[nodiscard]] static EditCommand SetInvisible(bool invisible) {
        EditCommand c;
        c.kind = EditCommandKind::kSetInvisible;
        c.invisible = invisible;
        return c;
    }

    [[nodiscard]] static EditCommand SetPolyline(std::vector<Vec2> pts,
                                                std::vector<double> bulges,
                                                std::vector<double> start_widths = {},
                                                std::vector<double> end_widths = {}) {
        EditCommand c;
        c.kind = EditCommandKind::kSetPolyline;
        c.points = std::move(pts);
        c.bulges = std::move(bulges);
        c.start_widths = std::move(start_widths);
        c.end_widths = std::move(end_widths);
        return c;
    }
    [[nodiscard]] static EditCommand Transform(const Matrix2d& m) {
        EditCommand c;
        c.kind = EditCommandKind::kTransform;
        c.matrix = m;
        return c;
    }
};

}
