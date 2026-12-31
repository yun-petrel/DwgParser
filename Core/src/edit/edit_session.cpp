#include "dwg/core/edit/edit_session.hpp"

#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

#include "dwg/core/model/entities/lw_polyline.hpp"
#include "dwg/core/model/entities/solid.hpp"
#include "dwg/core/model/entities/table.hpp"

namespace dwg::core::edit {
namespace {

std::string HexHandle(EntityHandle handle) {
    std::ostringstream os;
    os << "0x" << std::hex << std::uppercase << handle;
    return os.str();
}

std::optional<EditCommand> InverseOf(const Entity& entity, const EditCommand& command) {
    using K = EditCommandKind;
    switch (command.kind) {
        case K::kTranslate:
            return EditCommand::Translate(
                Vec3{-command.vector.x, -command.vector.y, -command.vector.z});
        case K::kSetColorIndex:
            return EditCommand::SetColorIndex(entity.Properties().ColorIndex());
        case K::kSetScalar:
        case K::kSetText:

            if (command.kind == K::kSetScalar && command.key == "linetypeScale")
                return EditCommand::SetScalar("linetypeScale",
                                              entity.Properties().LinetypeScale());

            if (command.kind == K::kSetScalar &&
                (command.key.rfind("row_height.", 0) == 0 ||
                 command.key.rfind("column_width.", 0) == 0)) {
                const auto* table = dynamic_cast<const Table*>(&entity);
                const bool is_row = command.key.rfind("row_height.", 0) == 0;
                const std::size_t prefix_len = is_row ? 11u : 13u;
                int index = 0;
                bool ok = table != nullptr && command.key.size() > prefix_len;
                for (std::size_t i = prefix_len; ok && i < command.key.size(); ++i) {
                    const char ch = command.key[i];
                    if (ch < '0' || ch > '9') ok = false;
                    else index = index * 10 + (ch - '0');
                    if (index > 1000000) ok = false;
                }
                if (ok) {
                    const auto& values = is_row ? table->RowHeights() : table->ColWidths();
                    if (index >= 0 && static_cast<std::size_t>(index) < values.size()) {
                        return EditCommand::SetScalar(
                            command.key, values[static_cast<std::size_t>(index)]);
                    }
                }
            }

            if (command.kind == K::kSetScalar && command.key.size() == 9 &&
                command.key.rfind("corner", 0) == 0 && command.key[6] >= '0' &&
                command.key[6] <= '3' && command.key[7] == '.' &&
                (command.key[8] == 'x' || command.key[8] == 'y')) {
                const auto* solid = dynamic_cast<const SolidBase*>(&entity);
                if (solid != nullptr) {
                    const std::size_t corner = static_cast<std::size_t>(command.key[6] - '0');
                    const auto& c = solid->Corners()[corner];
                    return EditCommand::SetScalar(command.key,
                                                  command.key[8] == 'x' ? c.x : c.y);
                }
            }
            for (const auto& row : entity.CustomProperties()) {
                if (row.name != command.key) continue;                if (command.kind == K::kSetText)
                    return EditCommand::SetText(command.key, row.value);
                try {
                    return EditCommand::SetScalar(command.key, std::stod(row.value));
                } catch (...) {
                    return std::nullopt;
                }
            }
            return std::nullopt;
        case K::kTransform: {

            const auto inverse = command.matrix.Inverse();
            if (!inverse) return std::nullopt;
            return EditCommand::Transform(*inverse);
        }
        case K::kMoveGrip:
            for (const auto& grip : entity.Grips())
                if (grip.index == command.grip_index)
                    return EditCommand::MoveGrip(grip.index, grip.position);
            return std::nullopt;

        case K::kSetLayer:

            if (entity.LayerHandle() == 0) return std::nullopt;
            return EditCommand::SetLayer(entity.LayerHandle());
        case K::kSetLinetype:

            {
                const std::uint8_t flags = entity.Properties().LtypeFlags();
                if (flags == 3 && entity.LtypeHandle() != 0)
                    return EditCommand::SetLinetype(entity.LtypeHandle());
                if (flags == 1) return EditCommand::SetLinetypeSlot(LinetypeSlot::kByBlock);
                if (flags == 2) return EditCommand::SetLinetypeSlot(LinetypeSlot::kContinuous);
                return EditCommand::SetLinetype(0);
            }
        case K::kSetLinetypeSlot: {
            const std::uint8_t flags = entity.Properties().LtypeFlags();
            if (flags == 3 && entity.LtypeHandle() != 0)
                return EditCommand::SetLinetype(entity.LtypeHandle());
            if (flags <= 2) return EditCommand::SetLinetypeSlot(static_cast<LinetypeSlot>(flags));
            return EditCommand::SetLinetypeSlot(LinetypeSlot::kByLayer);
        }
        case K::kSetLineWeight:
            return EditCommand::SetLineWeight(
                static_cast<int>(entity.Properties().LineWeightRaw()));
        case K::kSetInvisible:
            return EditCommand::SetInvisible(entity.Properties().Invisible());
        case K::kSetPolyline: {

            const auto* poly = dynamic_cast<const LwPolyline*>(&entity);
            if (!poly) return std::nullopt;
            return EditCommand::SetPolyline(poly->Points(), poly->Bulges(),
                                            poly->VertexStartWidths(),
                                            poly->VertexEndWidths());
        }
    }
    return std::nullopt;
}

bool ChangesModel(const Entity& entity, const EditCommand& command) {
    using K = EditCommandKind;
    switch (command.kind) {
        case K::kSetLayer:
            return entity.LayerHandle() != command.layer_handle;
        case K::kSetLinetype: {
            const bool explicit_now = entity.Properties().LtypeFlags() == 3;
            const bool explicit_next = command.linetype_handle != 0;
            if (explicit_now != explicit_next) return true;
            return explicit_now && entity.LtypeHandle() != command.linetype_handle;
        }
        case K::kSetLinetypeSlot:

            return entity.Properties().LtypeFlags() != command.linetype_slot;
        case K::kSetLineWeight:
            return entity.Properties().LineWeightRaw() !=
                   static_cast<std::int16_t>(command.scalar);
        case K::kSetInvisible:
            return entity.Properties().Invisible() != command.invisible;
        case K::kSetColorIndex:
            return entity.Properties().ColorIndex() != command.color_index;
        case K::kSetScalar:

            if (command.key == "linetypeScale")
                return entity.Properties().LinetypeScale() != command.scalar;
            return true;
        default:
            return true;
    }
}

}

EntityHandle EditSession::Add(std::unique_ptr<Entity> entity, std::string description) {
    if (!entity) return 0;
    const EntityType type = entity->Type();
    const EntityHandle handle = doc_.AddEntity(std::move(entity));
    if (handle == 0) return 0;

    EditRecord rec;
    rec.kind = EditKind::kAdd;
    rec.handle = handle;
    rec.type = type;
    rec.description = std::move(description);
    undo_.push_back(std::move(rec));
    redo_.clear();
    return handle;
}

bool EditSession::Remove(EntityHandle handle, std::string description) {
    auto taken = doc_.TakeEntity(handle);
    if (!taken) return false;

    EditRecord rec;
    rec.kind = EditKind::kRemove;
    rec.handle = handle;
    rec.type = taken->Type();
    rec.description = std::move(description);
    rec.entity = std::move(taken);
    undo_.push_back(std::move(rec));
    redo_.clear();
    return true;
}

EditStatus EditSession::Apply(EntityHandle handle, const EditCommand& command,
                              std::string description) {
    auto* entity = doc_.FindEntity(handle);
    if (!entity) return EditStatus::Fail("找不到该句柄的实体");

    if (!ChangesModel(*entity, command)) return EditStatus::Success();

    const auto inverse = InverseOf(*entity, command);
    const EditStatus status = entity->Apply(command);
    if (!status.ok) return status;

    EditRecord rec;
    rec.kind = EditKind::kApply;
    rec.handle = handle;
    rec.type = entity->Type();
    rec.description = std::move(description);
    rec.command = command;
    if (inverse) {
        rec.inverse = *inverse;
        rec.has_inverse = true;
    }
    undo_.push_back(std::move(rec));
    redo_.clear();
    return status;
}

EditStatus EditSession::ApplyToGroup(std::span<const EntityHandle> handles,
                                     const EditCommand& command, std::string description) {
    if (handles.empty()) return EditStatus::Fail("空选择：没有可编辑的实体");

    std::vector<EditRecordMember> members;
    members.reserve(handles.size());
    bool any_changes = false;
    for (std::size_t i = 0; i < handles.size(); ++i) {
        const EntityHandle handle = handles[i];
        for (std::size_t j = 0; j < members.size(); ++j)
            if (members[j].handle == handle)
                return EditStatus::Fail("选择里有重复句柄: " + HexHandle(handle));
        auto* entity = doc_.FindEntity(handle);
        if (!entity) return EditStatus::Fail("组内有句柄不存在: " + HexHandle(handle));
        if (ChangesModel(*entity, command)) any_changes = true;

        const auto inverse = InverseOf(*entity, command);
        if (!inverse)
            return EditStatus::Fail("句柄 " + HexHandle(handle) + "（" +
                                    std::string(entity->TypeName()) +
                                    "）求不出逆，整组拒改");
        EditRecordMember m;
        m.handle = handle;
        m.type = entity->Type();
        m.command = command;
        m.inverse = *inverse;
        members.push_back(std::move(m));
    }

    if (!any_changes) return EditStatus::Success();

    std::size_t applied = 0;
    for (; applied < members.size(); ++applied) {
        auto* entity = doc_.FindEntity(members[applied].handle);
        if (!entity || !entity->Apply(command).ok) break;
    }
    if (applied != members.size()) {
        for (std::size_t i = applied; i-- > 0;) {
            if (auto* e = doc_.FindEntity(members[i].handle))
                (void)e->Apply(members[i].inverse);
        }
        return EditStatus::Fail("组内第 " + std::to_string(applied + 1) +
                                " 枚施加失败，已回滚到改前");
    }

    EditRecord rec;
    rec.kind = EditKind::kApplyMany;
    rec.description = std::move(description);
    rec.command = command;
    rec.has_inverse = true;
    rec.members = std::move(members);
    undo_.push_back(std::move(rec));
    redo_.clear();
    return EditStatus::Success();
}

bool EditSession::Undo() {
    if (undo_.empty()) return false;
    EditRecord rec = std::move(undo_.back());
    undo_.pop_back();

    switch (rec.kind) {
        case EditKind::kAdd:

            rec.entity = doc_.TakeEntity(rec.handle);
            if (!rec.entity) {

                return false;
            }
            break;
        case EditKind::kRemove:

            if (!rec.entity) {
                return false;
            }
            doc_.AddEntity(std::move(rec.entity));
            break;
        case EditKind::kApply: {
            if (!rec.has_inverse) {

                undo_.clear();
                return false;
            }
            auto* entity = doc_.FindEntity(rec.handle);
            if (!entity || !entity->Apply(rec.inverse).ok) {
                return false;
            }
            break;
        }
        case EditKind::kApplyMany: {

            std::size_t undone = 0;
            for (; undone < rec.members.size(); ++undone) {
                const auto& m = rec.members[rec.members.size() - 1 - undone];
                auto* entity = doc_.FindEntity(m.handle);
                if (!entity || !entity->Apply(m.inverse).ok) break;
            }
            if (undone != rec.members.size()) {

                for (std::size_t i = 0; i < undone; ++i) {
                    const auto& m = rec.members[rec.members.size() - 1 - i];
                    if (auto* e = doc_.FindEntity(m.handle)) (void)e->Apply(m.command);
                }
                return false;
            }
            break;
        }
    }
    redo_.push_back(std::move(rec));
    return true;
}

bool EditSession::Redo() {
    if (redo_.empty()) return false;
    EditRecord rec = std::move(redo_.back());
    redo_.pop_back();

    switch (rec.kind) {
        case EditKind::kAdd:
            if (!rec.entity) { return false; }
            doc_.AddEntity(std::move(rec.entity));
            break;
        case EditKind::kRemove:
            rec.entity = doc_.TakeEntity(rec.handle);
            if (!rec.entity) { return false; }
            break;
        case EditKind::kApply: {
            auto* entity = doc_.FindEntity(rec.handle);
            if (!entity || !entity->Apply(rec.command).ok) {
                return false;
            }
            break;
        }
        case EditKind::kApplyMany: {
            std::size_t redone = 0;
            for (; redone < rec.members.size(); ++redone) {
                auto* entity = doc_.FindEntity(rec.members[redone].handle);
                if (!entity || !entity->Apply(rec.members[redone].command).ok) break;
            }
            if (redone != rec.members.size()) {

                for (std::size_t i = redone; i-- > 0;) {
                    if (auto* e = doc_.FindEntity(rec.members[i].handle))
                        (void)e->Apply(rec.members[i].inverse);
                }
                return false;
            }
            break;
        }
    }
    undo_.push_back(std::move(rec));
    return true;
}

}
