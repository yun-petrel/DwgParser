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

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace dwg::core::io {

inline std::filesystem::path Utf8Path(const std::string& path) {
    std::filesystem::path u8;
    try {
        const std::u8string s(reinterpret_cast<const char8_t*>(path.data()), path.size());
        u8 = std::filesystem::path(s);
    } catch (...) {
        return std::filesystem::path(path);
    }
    std::error_code ec;
    if (std::filesystem::exists(u8, ec)) return u8;
    const std::filesystem::path raw(path);
    if (std::filesystem::exists(raw, ec)) return raw;
    return u8;
}

inline std::filesystem::path AtomicTempPath(const std::filesystem::path& target) {
    static std::atomic<std::uint64_t> seq{0};
    static const std::uint64_t salt = [] {
        const auto ticks = std::chrono::high_resolution_clock::now().time_since_epoch();
        return static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(ticks).count());
    }();
    std::filesystem::path tmp = target;
    tmp += "." + std::to_string(salt) + "-" +
           std::to_string(seq.fetch_add(1, std::memory_order_relaxed)) + ".tmp";
    return tmp;
}

enum class WriteFailure {
    kNone,
    kOpenTemp,
    kWriteTemp,
    kCloseTemp,
    kRename,
};

inline bool WriteWhole(const std::string& path, std::span<const std::uint8_t> bytes,
                       WriteFailure* failure = nullptr) {
    if (failure != nullptr) *failure = WriteFailure::kNone;
    const auto target = Utf8Path(path);
    const auto tmp = AtomicTempPath(target);
    std::error_code ec;
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            if (failure != nullptr) *failure = WriteFailure::kOpenTemp;
            return false;
        }
        if (!bytes.empty()) {
            out.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
        }
        out.flush();
        if (!out) {
            out.close();
            std::filesystem::remove(tmp, ec);
            if (failure != nullptr) *failure = WriteFailure::kWriteTemp;
            return false;
        }
        out.close();
        if (!out) {
            std::filesystem::remove(tmp, ec);
            if (failure != nullptr) *failure = WriteFailure::kCloseTemp;
            return false;
        }
    }
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        if (failure != nullptr) *failure = WriteFailure::kRename;
        return false;
    }
    return true;
}

inline bool WriteWhole(const std::string& path, const std::vector<std::uint8_t>& bytes,
                       WriteFailure* failure = nullptr) {
    return WriteWhole(path, std::span<const std::uint8_t>(bytes), failure);
}

inline bool WriteText(const std::string& path, std::string_view text,
                      WriteFailure* failure = nullptr) {
    return WriteWhole(
        path,
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(text.data()),
                                      text.size()),
        failure);
}

}
