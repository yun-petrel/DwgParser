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

#include <array>
#include <cstdint>
#include <span>

namespace dwg::core::compression {

class CrcRandomEncoder {
public:
    static constexpr int kTableSize = 0x270;
    static constexpr int kPaddingSize = 0x80;

    explicit CrcRandomEncoder(std::uint64_t seed) noexcept;

    [[nodiscard]] std::uint64_t NextU64() noexcept;

    [[nodiscard]] std::uint64_t Encode(std::uint32_t value) noexcept;

    [[nodiscard]] std::uint64_t EncodeCrcSeed(std::uint64_t seed) noexcept {
        return Encode(static_cast<std::uint32_t>(seed));
    }

    void FillRandom(std::span<std::uint8_t> buffer) noexcept;

private:
    void UpdateIndex() noexcept;

    std::array<std::uint32_t, kTableSize> table_{};
    std::array<std::uint32_t, kPaddingSize> padding_{};
    int index_ = 0;
};

}
