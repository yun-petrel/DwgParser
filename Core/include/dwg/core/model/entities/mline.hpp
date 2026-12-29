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

#include <cstdint>
#include <vector>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

struct MLineLine {
    std::vector<double> segment_params;
    std::vector<double> area_fill_params;
};

struct MLineVertex {
    Vec3 position{};
    Vec3 direction{};
    Vec3 miter{};
    std::vector<MLineLine> lines;
};

class MLine final : public Entity {
public:

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kPointRun;
    }

    explicit MLine(EntityHandle handle = 0) noexcept
        : Entity(handle, EntityType::kMLine) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] double Scale() const noexcept { return scale_; }
    void SetScale(double v) {
        scale_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t Justification() const noexcept { return justification_; }
    void SetJustification(std::int16_t v) {
        justification_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t Flags() const noexcept { return flags_; }
    void SetFlags(std::int16_t v) {
        flags_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t LineCount() const noexcept { return line_count_; }
    void SetLineCount(std::int16_t v) noexcept { line_count_ = v; }

    [[nodiscard]] std::size_t VertexCount() const noexcept { return vertices_.size(); }

    [[nodiscard]] Vec2 BasePoint() const noexcept { return base_point_; }
    void SetBasePoint(const Vec2& p) {
        base_point_ = p;
        MarkModelEdited();
    }

    [[nodiscard]] double Elevation() const noexcept { return elevation_; }
    void SetElevation(double v) {
        elevation_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 Extrusion() const noexcept { return extrusion_; }
    void SetExtrusion(const Vec3& v) {
        extrusion_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] const std::vector<MLineVertex>& Vertices() const noexcept { return vertices_; }
    std::vector<MLineVertex>& MutableVertices() { return vertices_; }

    [[nodiscard]] std::vector<Vec2> Centerline() const;

    [[nodiscard]] std::uint64_t MLineStyleHandle() const noexcept { return mline_style_handle_; }
    void SetMLineStyleHandle(std::uint64_t h) noexcept { mline_style_handle_ = h; }

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    [[nodiscard]] std::vector<Grip> Grips() const override;
    EditStatus MoveGrip(std::uint32_t index, const Vec3& to) override;
    EditStatus Translate(const Vec3& delta) override;
    EditStatus Transform(const Matrix2d& m) override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;
    EditStatus Apply(const edit::EditCommand& command) override;
    [[nodiscard]] std::string Describe() const override;

private:
    double scale_ = 1.0;
    std::int16_t justification_ = 1;
    std::int16_t flags_ = 0;
    std::int16_t line_count_ = 0;
    Vec2 base_point_{};
    double elevation_ = 0.0;
    Vec3 extrusion_{0.0, 0.0, 1.0};
    std::vector<MLineVertex> vertices_;
    std::uint64_t mline_style_handle_ = 0;
};

}
