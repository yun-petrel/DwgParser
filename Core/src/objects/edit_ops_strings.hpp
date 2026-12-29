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
#include <string>
#include <vector>

#include "dwg/core/compat/gbk.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::objects {

inline std::size_t DecodeUtf8Cp(const std::string& s, std::size_t i, std::uint32_t* cp) {
    const auto b0 = static_cast<std::uint8_t>(s[i]);
    if (b0 < 0x80) { *cp = b0; return 1; }
    const std::size_t n = s.size();
    if ((b0 & 0xE0) == 0xC0 && i + 1 < n) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x1F) << 6) |
              (static_cast<std::uint8_t>(s[i + 1]) & 0x3F);
        return 2;
    }
    if ((b0 & 0xF0) == 0xE0 && i + 2 < n) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x0F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 6) |
              (static_cast<std::uint8_t>(s[i + 2]) & 0x3F);
        return 3;
    }
    if ((b0 & 0xF8) == 0xF0 && i + 3 < n) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x07) << 18) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 2]) & 0x3F) << 6) |
              (static_cast<std::uint8_t>(s[i + 3]) & 0x3F);
        return 4;
    }
    *cp = 0xFFFD;
    return 1;
}

inline std::vector<std::uint16_t> ToUtf16(const std::string& utf8) {
    std::vector<std::uint16_t> units;
    std::size_t i = 0;
    while (i < utf8.size()) {
        std::uint32_t cp = 0;
        i += DecodeUtf8Cp(utf8, i, &cp);
        if (cp >= 0x10000) {
            units.push_back(static_cast<std::uint16_t>(0xD800 + ((cp - 0x10000) >> 10)));
            units.push_back(static_cast<std::uint16_t>(0xDC00 + ((cp - 0x10000) & 0x3FF)));
        } else {
            units.push_back(static_cast<std::uint16_t>(cp));
        }
    }
    return units;
}

inline std::vector<std::uint8_t> EncodeCodepage(const std::string& value) {
    bool ascii = true;
    for (const char c : value) {
        if (static_cast<std::uint8_t>(c) > 0x7F) { ascii = false; break; }
    }
    if (ascii) return std::vector<std::uint8_t>(value.begin(), value.end());
    std::vector<std::uint8_t> gbk;
    bool ok = true;
    std::size_t i = 0;
    while (i < value.size()) {
        std::uint32_t cp = 0;
        i += DecodeUtf8Cp(value, i, &cp);
        if (cp < 0x80) {
            gbk.push_back(static_cast<std::uint8_t>(cp));
            continue;
        }
        const std::uint16_t code = compat::UnicodeToGbk(cp);
        if (code == 0) { ok = false; break; }
        gbk.push_back(static_cast<std::uint8_t>(code >> 8));
        gbk.push_back(static_cast<std::uint8_t>(code & 0xFF));
    }
    if (ok) {
        std::string back;
        if (compat::TryDecodeGbk(gbk, back) && back == value) return gbk;
    }
    return std::vector<std::uint8_t>(value.begin(), value.end());
}

inline void WriteTvInline(io::BitWriter& w, const std::string& value) {
    const auto bytes = EncodeCodepage(value);
    w.WriteBS(static_cast<std::int16_t>(bytes.size()));
    for (const auto b : bytes) w.WriteRC(b);
}

inline void WriteTuCentral(io::BitWriter& w, const std::string& value,
                           bool trailing_nul = false) {
    auto units = ToUtf16(value);
    if (trailing_nul) units.push_back(0);
    if (units.empty()) {
        w.WriteBS(0);
        return;
    }
    w.WriteBS(static_cast<std::int16_t>(units.size()));
    for (const auto u : units) w.WriteRS(u);
}

inline void WriteStringFooter(io::BitWriter& w, std::uint32_t data_size) {
    if (data_size < 0x8000) {
        w.WriteRS(static_cast<std::uint16_t>(data_size));
        return;
    }
    w.WriteRS(static_cast<std::uint16_t>((data_size >> 15) & 0x7FFF));
    w.WriteRS(static_cast<std::uint16_t>((data_size & 0x7FFF) | 0x8000));
}

}
