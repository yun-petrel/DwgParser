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
#include <optional>
#include <string>
#include <vector>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core::io {
class BitReader;
}

namespace dwg::core {

class ModelerGeometryEntity : public Entity {
public:
    ModelerGeometryEntity(EntityHandle handle, EntityType type) noexcept
        : Entity(handle, type) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    void Accept(MutableEntityVisitor& visitor) override { visitor.Visit(*this); }

    [[nodiscard]] bool GeometryCaptured() const noexcept { return geometry_captured_; }

    [[nodiscard]] bool AcisEmpty() const noexcept { return acis_empty_; }

    [[nodiscard]] bool AcisUnknownBit() const noexcept { return acis_unknown_bit_; }

    [[nodiscard]] int AcisVersion() const noexcept { return acis_version_; }

    [[nodiscard]] std::int64_t AcisPayloadStartBit() const noexcept { return payload_start_bit_; }

    [[nodiscard]] std::int64_t AcisPayloadEndBit() const noexcept { return payload_end_bit_; }

    [[nodiscard]] std::int64_t AcisResidualBitLen() const noexcept { return residual_bit_len_; }

    [[nodiscard]] bool SatObfuscated() const noexcept { return sat_obfuscated_; }

    [[nodiscard]] const std::vector<std::int64_t>& SatBlockSizes() const noexcept {
        return sat_block_sizes_;
    }

    [[nodiscard]] const std::vector<std::vector<std::uint8_t>>& SatBlockBytes() const noexcept {
        return sat_block_bytes_;
    }

    [[nodiscard]] const std::string& SatText() const noexcept { return sat_text_; }

    [[nodiscard]] const std::vector<std::uint8_t>& SabBytes() const noexcept { return sab_bytes_; }

    [[nodiscard]] bool WireframeDataPresent() const noexcept { return wireframe_data_present_; }

    [[nodiscard]] bool PointPresent() const noexcept { return point_present_; }
    [[nodiscard]] double PointX() const noexcept { return point_x_; }
    [[nodiscard]] double PointY() const noexcept { return point_y_; }
    [[nodiscard]] double PointZ() const noexcept { return point_z_; }

    [[nodiscard]] std::int64_t Isolines() const noexcept { return isolines_; }

    [[nodiscard]] bool IsolinePresent() const noexcept { return isoline_present_; }

    [[nodiscard]] int TailBits() const noexcept { return tail_bits_; }

    [[nodiscard]] const std::optional<std::vector<std::uint8_t>>& AcisData() const noexcept {
        return acis_data_;
    }
    void SetAcisData(std::vector<std::uint8_t> bytes) { acis_data_ = std::move(bytes); }

    [[nodiscard]] const std::vector<Vec3>& AcisVertices() const noexcept {
        return acis_vertices_;
    }
    void SetAcisVertices(std::vector<Vec3> vertices) { acis_vertices_ = std::move(vertices); }

    [[nodiscard]] bool AcisVerticesWcs() const noexcept { return acis_vertices_wcs_; }
    void SetAcisVerticesWcs(bool v) noexcept { acis_vertices_wcs_ = v; }

    bool SetWireframePoint(double x, double y, double z);

    void ReadBody(io::BitReader& br, std::int64_t handle_stream_start_bit);

    struct FrameWalk {
        bool ok = false;
        bool empty = false;
        bool unknown_bit = false;
        int version = 0;
        std::int64_t start = -1;
        std::int64_t payload_start = -1;
        std::int64_t payload_end = -1;
        bool wireframe = false;
        bool point_present = false;
        double point[3] = {0.0, 0.0, 0.0};
        std::int64_t point_comp_start[3] = {-1, -1, -1};
        int point_comp_bits[3] = {0, 0, 0};
        std::int64_t isolines = 0;
        bool isoline_present = false;
        std::int64_t num_wires = -1;
        int tail = -1;
        bool has_tail = false;
        std::int64_t walk_end = -1;
        std::int64_t residual = -1;
        std::vector<std::int64_t> sat_block_sizes;
        std::vector<std::vector<std::uint8_t>> sat_block_bytes;
        std::string sat_text;
        std::vector<std::uint8_t> sab_bytes;
    };

    static bool WalkModelerGeometryFrame(io::BitReader& br,
                                         std::int64_t handle_stream_start_bit,
                                         FrameWalk* out,
                                         bool solid_family = false);

    [[nodiscard]] Box3 Bounds() const override;
    EditStatus Transform(const Matrix2d& m) override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;
    EditStatus Apply(const edit::EditCommand& command) override;

protected:

    void MarkSolidFamily() noexcept { solid_family_ = true; }

    void ReadModelerGeometry(io::BitReader& br, std::int64_t handle_stream_start_bit);

    void TranslateGeometry(const Vec3& delta) noexcept;

private:

    static std::vector<std::uint8_t> ReadSabToEndMarker(io::BitReader& br,
                                                        std::int64_t hs_limit_bit);

    static std::string DecodeSat(const std::vector<std::vector<std::uint8_t>>& blocks);

    bool geometry_captured_ = false;
    bool solid_family_ = false;
    bool acis_empty_ = false;
    bool acis_unknown_bit_ = false;
    int acis_version_ = 0;
    std::int64_t payload_start_bit_ = -1;
    std::int64_t payload_end_bit_ = -1;
    std::int64_t residual_bit_len_ = -1;
    bool sat_obfuscated_ = false;
    std::vector<std::int64_t> sat_block_sizes_;
    std::vector<std::vector<std::uint8_t>> sat_block_bytes_;
    std::string sat_text_;
    std::vector<std::uint8_t> sab_bytes_;
    bool wireframe_data_present_ = false;
    bool point_present_ = false;
    double point_x_ = 0.0;
    double point_y_ = 0.0;
    double point_z_ = 0.0;
    std::int64_t point_start_bit_ = -1;
    std::int64_t point_end_bit_ = -1;
    std::int64_t isolines_ = 0;
    bool isoline_present_ = false;
    int tail_bits_ = -1;

    std::optional<std::vector<std::uint8_t>> acis_data_;
    std::vector<Vec3> acis_vertices_;
    bool acis_vertices_wcs_ = false;
};

}
