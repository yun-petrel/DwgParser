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
