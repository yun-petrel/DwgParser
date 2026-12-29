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
#include <span>
#include <string>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

class ObjectFrame {
public:
    ObjectFrame() = default;

    [[nodiscard]] std::uint64_t Handle() const noexcept { return handle_; }
    void SetHandle(std::uint64_t h) noexcept { handle_ = h; }

    [[nodiscard]] std::int16_t TypeCode() const noexcept { return type_code_; }
    void SetTypeCode(std::int16_t t) noexcept { type_code_ = t; }

    [[nodiscard]] std::uint32_t BodyStart() const noexcept { return body_start_; }
    void SetBodyStart(std::uint32_t v) noexcept { body_start_ = v; }
    [[nodiscard]] std::uint32_t BodyEnd() const noexcept { return body_end_; }
    void SetBodyEnd(std::uint32_t v) noexcept { body_end_ = v; }

    [[nodiscard]] std::uint32_t MsStart() const noexcept { return ms_start_; }
    void SetMsStart(std::uint32_t v) noexcept { ms_start_ = v; }

    [[nodiscard]] std::int64_t TypeEndBit() const noexcept { return type_end_bit_; }
    void SetTypeEndBit(std::int64_t v) noexcept { type_end_bit_ = v; }

    [[nodiscard]] std::int64_t DataEndBit() const noexcept { return data_end_bit_; }
    void SetDataEndBit(std::int64_t v) noexcept { data_end_bit_ = v; }

    [[nodiscard]] std::uint32_t FrameSize() const noexcept { return body_end_ - body_start_ + 2; }

private:
    std::uint64_t handle_ = 0;
    std::int16_t type_code_ = 0;
    std::uint32_t ms_start_ = 0;
    std::uint32_t body_start_ = 0;
    std::uint32_t body_end_ = 0;
    std::int64_t type_end_bit_ = 0;
    std::int64_t data_end_bit_ = 0;
};

struct FrameProbe {
    std::optional<ObjectFrame> frame;

    std::string reject_reason;
};

}
