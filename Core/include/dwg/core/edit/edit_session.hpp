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
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/document.hpp"
#include "dwg/core/edit/edit_types.hpp"
#include "dwg/core/model/entity.hpp"

namespace dwg::core::edit {

enum class EditKind : std::uint8_t {
    kAdd,
    kRemove,
    kApply,
    kApplyMany,
};

struct EditRecordMember {
    EntityHandle handle = 0;
    EntityType type = EntityType::kUnknown;
    EditCommand command;
    EditCommand inverse;
};

struct EditRecord {
    EditKind kind = EditKind::kAdd;
    EntityHandle handle = 0;
    EntityType type = EntityType::kUnknown;
    std::string description;
    std::unique_ptr<Entity> entity;

    EditCommand command;
    EditCommand inverse;
    bool has_inverse = false;

    std::vector<EditRecordMember> members;
};

class EditSession {
public:
    explicit EditSession(Document& doc) noexcept : doc_(doc) {}

    EntityHandle Add(std::unique_ptr<Entity> entity, std::string description = {});

    bool Remove(EntityHandle handle, std::string description = {});

    [[nodiscard]] EditStatus Apply(EntityHandle handle, const EditCommand& command,
                                   std::string description = {});

    [[nodiscard]] EditStatus ApplyToGroup(std::span<const EntityHandle> handles,
                                          const EditCommand& command,
                                          std::string description = {});

    bool Undo();
    bool Redo();

    [[nodiscard]] bool CanUndo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool CanRedo() const noexcept { return !redo_.empty(); }

    [[nodiscard]] const std::vector<EditRecord>& Records() const noexcept { return undo_; }

private:
    Document& doc_;
    std::vector<EditRecord> undo_;
    std::vector<EditRecord> redo_;
};

}
