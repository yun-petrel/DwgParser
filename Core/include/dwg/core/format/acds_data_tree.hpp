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
#include <span>
#include <string>
#include <vector>

namespace dwg::core::format {

class AcDsDataTree {
public:

    enum class SegmentKind {
        kUnknown, kSegidx, kDatidx, kData, kSchidx, kSchdat, kSearch, kBlob01, kPrvsav, kFreesp,
    };

    struct Segment {
        std::string name;
        SegmentKind kind = SegmentKind::kUnknown;
        std::uint32_t offset = 0;
        std::uint32_t seg_size = 0;
        std::uint32_t data_algn_offset = 0;
        std::uint32_t obj_data_algn_offset = 0;
    };

    static bool TryParse(std::span<const std::uint8_t> bytes, AcDsDataTree& out);

    [[nodiscard]] bool TryGetAcisBlob(std::uint64_t obj_handle,
                                      std::vector<std::uint8_t>& blob) const;

    [[nodiscard]] std::size_t CountAcisPayloads() const noexcept;

    [[nodiscard]] std::uint32_t FileHeaderSize() const noexcept { return file_header_size_; }
    [[nodiscard]] std::uint32_t HeaderVersion() const noexcept { return header_version_; }
    [[nodiscard]] std::uint32_t DsVersion() const noexcept { return ds_version_; }
    [[nodiscard]] std::uint32_t SegidxOffset() const noexcept { return segidx_offset_; }
    [[nodiscard]] std::uint32_t NumSegidx() const noexcept { return num_segidx_; }
    [[nodiscard]] std::uint32_t FileSize() const noexcept { return file_size_; }
    [[nodiscard]] const std::vector<Segment>& Segments() const noexcept { return segments_; }

private:
    bool TryAdjacentSab(std::size_t win_from, std::size_t win_to,
                        std::vector<std::uint8_t>& blob) const;
    bool TryAdjacentSat(std::size_t win_from, std::size_t win_to,
                        std::vector<std::uint8_t>& blob) const;
    bool TryGetByOffsetRoute(std::uint64_t obj_handle, std::vector<std::uint8_t>& blob) const;

    std::vector<std::uint8_t> data_;
    std::vector<Segment> segments_;
    std::uint32_t file_header_size_ = 0;
    std::uint32_t header_version_ = 0;
    std::uint32_t ds_version_ = 0;
    std::uint32_t segidx_offset_ = 0;
    std::uint32_t num_segidx_ = 0;
    std::uint32_t schidx_segidx_ = 0;
    std::uint32_t datidx_segidx_ = 0;
    std::uint32_t search_segidx_ = 0;
    std::uint32_t prvsav_segidx_ = 0;
    std::uint32_t file_size_ = 0;
};

}
