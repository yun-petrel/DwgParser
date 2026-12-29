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
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

#include "dwg/api/edit_ops_apply.hpp"
#include "json_value.hpp"

namespace dwg_cli {

template <typename T>
[[nodiscard]] inline bool CheckedNarrow(double v, T* out) {
    static_assert(std::is_integral_v<T>);
    if (!std::isfinite(v)) return false;
    if constexpr (std::is_signed_v<T>) {
        if (v < static_cast<double>(std::numeric_limits<T>::min()) ||
            v > static_cast<double>(std::numeric_limits<T>::max())) {
            return false;
        }
    } else {
        if (v < 0.0 || v >= 18446744073709551616.0) return false;
        if constexpr (sizeof(T) < 8) {
            if (v > static_cast<double>(std::numeric_limits<T>::max())) return false;
        }
    }
    *out = static_cast<T>(v);
    return true;
}

inline bool HasNum(const JsonValue& j, const char* key) {
    const auto* v = j.Find(key);
    return v != nullptr && v->kind == JsonValue::Kind::kNumber;
}
inline double Num(const JsonValue& j, const char* key) {
    const auto* v = j.Find(key);
    return v != nullptr && v->kind == JsonValue::Kind::kNumber ? v->number : 0.0;
}
inline bool TryStr(const JsonValue& j, const char* key, std::string* out) {
    const auto* v = j.Find(key);
    if (v == nullptr || v->kind != JsonValue::Kind::kString) return false;
    *out = v->string;
    return true;
}
inline bool TryInt(const JsonValue& j, const char* key, int* out) {
    const auto* v = j.Find(key);
    if (v == nullptr || v->kind != JsonValue::Kind::kNumber) return false;
    return CheckedNarrow(v->number, out);
}
inline bool ParseHexHandle(const std::string& s, std::uint64_t* out) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        const auto v = std::stoull(s, &used, 16);
        if (used != s.size()) return false;
        *out = v;
        return true;
    } catch (...) {
        return false;
    }
}

[[nodiscard]] bool AssembleTableOp(const std::string& name, const JsonValue& j,
                                   const std::string& handle_str, std::size_t i,
                                   dwg::api::EditOp* op, std::string* err);

[[nodiscard]] std::string ParseBlockAttribs(const JsonValue& j, dwg::api::EditOp* op);

[[nodiscard]] bool TryAssembleOpsJson(const std::string& json_text,
                                      std::vector<dwg::api::EditOp>* ops,
                                      std::string* err);

}
