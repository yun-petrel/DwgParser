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
#include <string>
#include <vector>

namespace dwg::core::format {

class Section {
public:
    Section() = default;
    Section(std::string name, std::int64_t data_offset, std::uint32_t compressed_size,
            std::uint32_t decompressed_size, bool is_compressed)
        : name_(std::move(name)),
          data_offset_(data_offset),
          compressed_size_(compressed_size),
          decompressed_size_(decompressed_size),
          is_compressed_(is_compressed) {}

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }

    [[nodiscard]] std::int64_t DataOffset() const noexcept { return data_offset_; }
    [[nodiscard]] std::uint32_t CompressedSize() const noexcept { return compressed_size_; }
    [[nodiscard]] std::uint32_t DecompressedSize() const noexcept { return decompressed_size_; }
    [[nodiscard]] bool IsCompressed() const noexcept { return is_compressed_; }

    [[nodiscard]] const std::vector<std::uint8_t>& Data() const noexcept { return data_; }
    [[nodiscard]] std::vector<std::uint8_t>& MutableData() noexcept { return data_; }
    void SetData(std::vector<std::uint8_t> data) { data_ = std::move(data); }

private:
    std::string name_;
    std::int64_t data_offset_ = 0;
    std::uint32_t compressed_size_ = 0;
    std::uint32_t decompressed_size_ = 0;
    bool is_compressed_ = false;
    std::vector<std::uint8_t> data_;
};

}
