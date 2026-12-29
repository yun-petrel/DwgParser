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
#include <map>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::format {

struct HvHandle {
    int code = 0;
    std::uint64_t value = 0;
    bool operator==(const HvHandle&) const noexcept = default;
};

struct HvCmc {
    std::int64_t index = 0;
    std::int64_t rgb = 0;
    int flag = 0;
    std::string name;
    std::string book;
    bool operator==(const HvCmc&) const noexcept = default;
};

struct HvTime {
    std::int64_t a = 0;
    std::int64_t b = 0;
    bool operator==(const HvTime&) const noexcept = default;
};

struct Hv3Bd {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    bool operator==(const Hv3Bd&) const noexcept = default;
};
struct Hv2Rd {
    double x = 0.0;
    double y = 0.0;
    bool operator==(const Hv2Rd&) const noexcept = default;
};

using HvValue = std::variant<bool, std::int64_t, double, std::string, HvHandle, HvCmc, HvTime,
                             Hv3Bd, Hv2Rd>;

struct HvBag : std::map<std::string, HvValue> {
    using Base = std::map<std::string, HvValue>;
    using Base::Base;

    std::map<std::string, bool> tv_trailing_nul;
    std::vector<std::uint8_t> trailing_data;
    std::uint8_t pad_bits = 0;
    int pad_count = 0;

    bool operator==(const HvBag& other) const noexcept {
        return static_cast<const Base&>(*this) == static_cast<const Base&>(other);
    }
};

struct HeaderVars {

    double ltscale = 1.0;

    double celtscale = 1.0;

    bool psltscale = true;

    int pdmode = 0;

    double pdsize = 0.0;

    std::uint64_t dimstyle_handle = 0;

    bool decoded = false;
};

HeaderVars DecodeHeaderVars(std::span<const std::uint8_t> data, DwgVersion version);

HvBag DecodeHeaderVarsFull(std::span<const std::uint8_t> data, DwgVersion version);

std::vector<std::uint8_t> EncodeHeaderVarsFull(const HvBag& values, DwgVersion target);

std::vector<std::uint8_t> PatchHeaderVarsSection(std::span<const std::uint8_t> section,
                                                 DwgVersion version,
                                                 const HvBag& overrides);

}
