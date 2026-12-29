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
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/core/document.hpp"
#include "dwg/core/edit/edit_session.hpp"
#include "dwg/core/model/geometry.hpp"

namespace dwg::core::edit {

class Entity;
class EditSession;

[[nodiscard]] std::string FormatHandle(EntityHandle handle);

class Group {
public:
    explicit Group(std::string name) noexcept : name_(std::move(name)) {}

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }
    void Rename(std::string name) noexcept { name_ = std::move(name); }

    [[nodiscard]] std::size_t Size() const noexcept { return handles_.size(); }
    [[nodiscard]] std::span<const EntityHandle> Handles() const noexcept { return handles_; }
    [[nodiscard]] std::vector<EntityHandle>& MutableHandles() noexcept { return handles_; }

    [[nodiscard]] bool Contains(EntityHandle handle) const noexcept;

    bool Erase(EntityHandle handle);

private:
    std::string name_;
    std::vector<EntityHandle> handles_;
};

class GroupTable {
public:

    bool Add(std::string name);

    bool Remove(std::string_view name);

    bool Rename(std::string_view from, std::string to);

    [[nodiscard]] const Group* Find(std::string_view name) const noexcept;
    [[nodiscard]] Group* Find(std::string_view name) noexcept;
    [[nodiscard]] std::size_t Size() const noexcept { return groups_.size(); }

    bool AddMember(std::string_view group, EntityHandle handle);

    bool RemoveMember(std::string_view group, EntityHandle handle);

    std::size_t PruneMissing(const Document& doc);

    [[nodiscard]] const std::string* GroupOf(EntityHandle handle) const noexcept;
    [[nodiscard]] std::span<const EntityHandle> Members(std::string_view group) const noexcept;

    [[nodiscard]] Box3 Bounds(const Document& doc, std::string_view group) const;

    [[nodiscard]] EditStatus Translate(Document& doc, EditSession& session,
                                       std::string_view group, const Vec3& delta);

private:
    void Reindex() noexcept;

    std::vector<Group> groups_;
    std::map<EntityHandle, std::size_t> group_of_;
};

}
