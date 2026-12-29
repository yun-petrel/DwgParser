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
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace dwg::core::format {

inline constexpr std::size_t kR2000SecondHeaderHandleCount = 14;

struct R2000SecondHeaderSection {
    int number = 0;
    std::string name;
    std::uint32_t address = 0;
    std::uint32_t size = 0;

    bool real = true;
};

struct R2000SecondHeader {
    std::uint32_t size_field = 0;
    std::uint32_t self_address = 0;
    std::array<std::uint8_t, 11> signature{};
    std::uint8_t maint_rel_version = 0;
    std::uint8_t zero_one_or_three = 0;
    std::uint16_t dwg_version_rs = 0;
    std::uint16_t codepage = 0;
    std::vector<R2000SecondHeaderSection> sections;
    std::array<std::uint64_t, kR2000SecondHeaderHandleCount> handles{};
    std::uint16_t crc = 0;
    std::size_t total_bytes = 0;
};

inline constexpr std::array<std::uint8_t, 16> kR2000SecondHeaderBegin = {
    0xD4, 0x7B, 0x21, 0xCE, 0x28, 0x93, 0x9F, 0xBF,
    0x53, 0x24, 0x40, 0x09, 0x12, 0x3C, 0xAA, 0x01,
};

inline constexpr std::array<std::uint8_t, 16> kR2000SecondHeaderEnd = {
    0x2B, 0x84, 0xDE, 0x31, 0xD7, 0x6C, 0x60, 0x40,
    0xAC, 0xDB, 0xBF, 0xF6, 0xED, 0xC3, 0x55, 0xFE,
};

[[nodiscard]] std::optional<std::size_t> FindR2000SecondHeader(
    std::span<const std::uint8_t> source);

[[nodiscard]] std::optional<R2000SecondHeader> TryParseR2000SecondHeader(
    std::span<const std::uint8_t> source, std::size_t begin_offset, std::string* why);

[[nodiscard]] std::vector<std::uint8_t> BuildR2000SecondHeader(
    const std::vector<R2000SecondHeaderSection>& sections, std::uint32_t self_address,
    const std::array<std::uint64_t, kR2000SecondHeaderHandleCount>& handles);

}
