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

#include <cmath>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

struct MeshEdge {
    std::uint32_t from = 0;
    std::uint32_t to = 0;
};

class Mesh final : public Entity {
public:
    explicit Mesh(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kMesh) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kArea;
    }

    [[nodiscard]] std::int16_t DLevel() const noexcept { return dlevel_; }
    void SetDLevel(std::int16_t v) noexcept { dlevel_ = v; }

    [[nodiscard]] bool IsWatertight() const noexcept { return watertight_; }
    void SetWatertight(bool v) noexcept { watertight_ = v; }

    [[nodiscard]] std::uint32_t SubdivisionLevel() const noexcept { return subdivision_level_; }
    void SetSubdivisionLevel(std::uint32_t v) noexcept { subdivision_level_ = v; }

    [[nodiscard]] const std::vector<Vec3>& Vertices() const noexcept { return vertices_; }
    std::vector<Vec3>& MutableVertices() { return vertices_; }

    [[nodiscard]] const std::vector<std::uint32_t>& FaceList() const noexcept { return face_list_; }
    std::vector<std::uint32_t>& MutableFaceList() { return face_list_; }

    [[nodiscard]] const std::vector<MeshEdge>& Edges() const noexcept { return edges_; }
    std::vector<MeshEdge>& MutableEdges() { return edges_; }

    [[nodiscard]] const std::vector<double>& Creases() const noexcept { return creases_; }
    std::vector<double>& MutableCreases() { return creases_; }

    [[nodiscard]] std::uint32_t SubentOverrideCount() const noexcept {
        return subent_override_count_;
    }
    void SetSubentOverrideCount(std::uint32_t v) noexcept { subent_override_count_ = v; }

    [[nodiscard]] Box3 Bounds() const override {
        Box3 box;
        for (const Vec3& p : vertices_) box.Add(p);
        return box;
    }

    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override {

        if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;
        return Bounds().Contains(point, tolerance);
    }

    EditStatus Translate(const Vec3& delta) override {
        for (Vec3& p : vertices_) {
            p.x += delta.x;
            p.y += delta.y;
            p.z += delta.z;
        }
        MarkModelEdited();
        return EditStatus::Success();
    }

    [[nodiscard]] std::string Describe() const override {
        std::ostringstream os;
        os << TypeName() << " h=0x" << std::hex << std::uppercase << HandleId() << std::dec
           << " verts=" << vertices_.size() << " faces=" << face_list_.size()
           << " edges=" << edges_.size() << " creases=" << creases_.size();
        return os.str();
    }

private:
    std::int16_t dlevel_ = 0;
    bool watertight_ = false;
    std::uint32_t subdivision_level_ = 0;
    std::vector<Vec3> vertices_;
    std::vector<std::uint32_t> face_list_;
    std::vector<MeshEdge> edges_;
    std::vector<double> creases_;
    std::uint32_t subent_override_count_ = 0;
};

}
