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

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dwg::core::io {

class ByteReader {
public:
    explicit ByteReader(std::span<const std::uint8_t> data, std::size_t start = 0) noexcept
        : data_(data), position_(start > data.size() ? data.size() : start) {}

    [[nodiscard]] std::span<const std::uint8_t> Data() const noexcept { return data_; }
    [[nodiscard]] std::size_t Length() const noexcept { return data_.size(); }
    [[nodiscard]] std::size_t Position() const noexcept { return position_; }
    [[nodiscard]] std::size_t Remaining() const noexcept { return data_.size() - position_; }
    [[nodiscard]] bool EndOfStream() const noexcept { return position_ >= data_.size(); }

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    void ClearError() noexcept { ok_ = true; }

    void Seek(std::size_t offset) noexcept {
        position_ = offset > data_.size() ? data_.size() : offset;
    }
    void Skip(std::ptrdiff_t count) noexcept;

    std::uint8_t ReadByte() noexcept;
    std::uint16_t ReadUInt16() noexcept;
    std::uint32_t ReadUInt32() noexcept;
    std::uint64_t ReadUInt64() noexcept;
    std::int16_t ReadInt16() noexcept;
    std::int32_t ReadInt32() noexcept;
    std::int64_t ReadInt64() noexcept;
    double ReadDouble() noexcept;
    float ReadSingle() noexcept;

    std::size_t ReadBytes(std::span<std::uint8_t> out) noexcept;

    [[nodiscard]] std::span<const std::uint8_t> Slice(std::size_t count) noexcept;

    [[nodiscard]] std::string ReadCString() noexcept;

    [[nodiscard]] std::string ReadLengthPrefixedString() noexcept;

    [[nodiscard]] std::string ReadUnicodeString() noexcept;

    [[nodiscard]] std::uint32_t PeekUInt32(std::size_t offset) const noexcept;
    [[nodiscard]] std::uint16_t PeekUInt16(std::size_t offset) const noexcept;

private:
    [[nodiscard]] bool Ensure(std::size_t count) noexcept;

    std::span<const std::uint8_t> data_;
    std::size_t position_ = 0;
    bool ok_ = true;
};

}
