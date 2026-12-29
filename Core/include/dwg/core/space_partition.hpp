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
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace dwg::core {

struct EntityOwnerRef {
    std::uint64_t handle = 0;
    std::uint64_t owner_handle = 0;
};

struct BlockHeaderRef {
    std::uint64_t handle = 0;
    std::string name;
};

struct SpacePartitionInput {
    std::vector<EntityOwnerRef> entities;
    std::vector<BlockHeaderRef> block_headers;
};

enum class SpaceClass {
    kSpace = 0,
    kBlockInternal,
    kSubentity,
    kUnclassified,
};

enum class SpacePartitionError {
    kNone = 0,
    kUnclassified,
    kSnapshotEmpty,
};

[[nodiscard]] constexpr bool IsFailure(SpacePartitionError e) noexcept {
    return e == SpacePartitionError::kUnclassified;
}

struct UnclassifiedEntity {
    std::uint64_t handle = 0;
    std::uint64_t owner_handle = 0;
};

struct SpacePartitionResult {
    std::size_t space_all = 0;
    std::size_t space_model = 0;
    std::size_t space_paper = 0;
    std::size_t block_internal = 0;
    std::size_t subentity = 0;
    std::size_t total = 0;
    std::size_t block_headers = 0;

    std::vector<UnclassifiedEntity> unclassified_handles;

    std::vector<SpaceClass> classes;
    SpacePartitionError error = SpacePartitionError::kNone;
};

[[nodiscard]] constexpr bool StartsWithNoCase(std::string_view s,
                                             std::string_view prefix) noexcept {
    if (s.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        char a = s[i];
        char b = prefix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

inline constexpr std::string_view kModelSpaceNamePrefixes[] = {"*model_space", "$model_space"};

inline constexpr std::string_view kPaperSpaceNamePrefixes[] = {"*paper_space", "$paper_space"};

[[nodiscard]] constexpr bool IsModelSpaceName(std::string_view name) noexcept {
    for (std::string_view prefix : kModelSpaceNamePrefixes)
        if (StartsWithNoCase(name, prefix)) return true;
    return false;
}

[[nodiscard]] constexpr bool IsPaperSpaceName(std::string_view name) noexcept {
    for (std::string_view prefix : kPaperSpaceNamePrefixes)
        if (StartsWithNoCase(name, prefix)) return true;
    return false;
}

[[nodiscard]] inline SpacePartitionResult PartitionSpace(const SpacePartitionInput& input) {
    SpacePartitionResult r;

    std::map<std::uint64_t, std::string> header_names;
    for (const auto& h : input.block_headers) header_names.emplace(h.handle, h.name);
    r.block_headers = header_names.size();

    std::set<std::uint64_t> entity_handles;
    for (const auto& e : input.entities) entity_handles.insert(e.handle);

    r.total = input.entities.size();
    r.classes.reserve(r.total);

    for (const auto& e : input.entities) {
        if (e.owner_handle == 0) {
            r.unclassified_handles.push_back({e.handle, e.owner_handle});
            r.classes.push_back(SpaceClass::kUnclassified);
            continue;
        }
        const auto it = header_names.find(e.owner_handle);
        if (it != header_names.end()) {
            if (IsModelSpaceName(it->second)) {
                ++r.space_all;
                ++r.space_model;
                r.classes.push_back(SpaceClass::kSpace);
            } else if (IsPaperSpaceName(it->second)) {
                ++r.space_all;
                ++r.space_paper;
                r.classes.push_back(SpaceClass::kSpace);
            } else {
                ++r.block_internal;
                r.classes.push_back(SpaceClass::kBlockInternal);
            }
            continue;
        }
        if (entity_handles.count(e.owner_handle) != 0) {
            ++r.subentity;
            r.classes.push_back(SpaceClass::kSubentity);
            continue;
        }

        r.unclassified_handles.push_back({e.handle, e.owner_handle});
        r.classes.push_back(SpaceClass::kUnclassified);
    }

    if (r.total == 0) {
        r.error = SpacePartitionError::kSnapshotEmpty;
    } else if (!r.unclassified_handles.empty()) {
        r.error = SpacePartitionError::kUnclassified;
    } else {
        r.error = SpacePartitionError::kNone;
    }
    return r;
}

enum class SpacePartitionViolation {
    kNone = 0,
    kSumMismatch,
};

[[nodiscard]] constexpr SpacePartitionViolation CheckSumInvariant(
    const SpacePartitionResult& r) noexcept {
    const std::size_t sum = r.space_all + r.block_internal + r.subentity +
                            r.unclassified_handles.size();
    return sum == r.total ? SpacePartitionViolation::kNone
                          : SpacePartitionViolation::kSumMismatch;
}

}
