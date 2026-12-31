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
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/header_vars.hpp"
#include "dwg/core/format/section.hpp"
#include "dwg/core/model/entities/arc_aligned_text_capture.hpp"
#include "dwg/core/objects/field_capture.hpp"
#include "dwg/core/model/entities/mleader_context_capture.hpp"
#include "dwg/core/model/entity.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core {

class Document {
public:
    Document() = default;
    ~Document() = default;

    Document(const Document&) = delete;
    Document& operator=(const Document&) = delete;
    Document(Document&&) noexcept = default;
    Document& operator=(Document&&) noexcept = default;

    [[nodiscard]] static Document LoadFromBytes(std::string name, std::vector<std::uint8_t> bytes);

    [[nodiscard]] static Document Load(const std::string& path);

    [[nodiscard]] static Document Load(const std::filesystem::path& path);

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }
    [[nodiscard]] std::size_t FileSize() const noexcept { return bytes_.size(); }
    [[nodiscard]] DwgVersion Version() const noexcept { return version_; }
    [[nodiscard]] std::string_view VersionName() const noexcept { return GetVersionName(version_); }
    [[nodiscard]] bool IsSupportedVersion() const noexcept {
        return core::IsSupportedVersion(version_);
    }

    [[nodiscard]] std::span<const std::uint8_t> RawBytes() const noexcept { return bytes_; }

    [[nodiscard]] const Diagnostics& DiagnosticList() const noexcept { return diagnostics_; }
    [[nodiscard]] Diagnostics& MutableDiagnostics() noexcept { return diagnostics_; }

    [[nodiscard]] const std::vector<format::Section>& Sections() const noexcept { return sections_; }

    [[nodiscard]] const format::HeaderVars& HeaderVars() const noexcept { return header_vars_; }
    void SetHeaderVars(format::HeaderVars v) noexcept { header_vars_ = v; }

    [[nodiscard]] const format::HvBag& HeaderVarBag() const noexcept { return header_var_bag_; }
    void SetHeaderVarBag(format::HvBag bag) { header_var_bag_ = std::move(bag); }

    [[nodiscard]] const format::ClassTable& ClassTable() const noexcept { return classes_; }

    [[nodiscard]] const std::vector<std::unique_ptr<Entity>>& Entities() const noexcept {
        return entities_;
    }
    [[nodiscard]] std::size_t EntityCount() const noexcept { return entities_.size(); }

    [[nodiscard]] const std::vector<std::unique_ptr<Entity>>& StructuralMarkers() const noexcept {
        return markers_;
    }

    [[nodiscard]] const std::vector<std::unique_ptr<Entity>>& CompanionObjects() const noexcept {
        return companions_;
    }

    [[nodiscard]] const std::vector<std::unique_ptr<Entity>>& TableObjects() const noexcept {
        return tables_;
    }

    [[nodiscard]] const std::vector<ArcAlignedTextCapture>& ArcAlignedCaptures()
        const noexcept {
        return arc_aligned_captures_;
    }
    void AddArcAlignedCapture(ArcAlignedTextCapture cap) {
        arc_aligned_captures_.push_back(std::move(cap));
    }

    [[nodiscard]] const std::vector<FieldCapture>& FieldCaptures() const noexcept {
        return field_captures_;
    }
    void AddFieldCapture(FieldCapture cap) { field_captures_.push_back(std::move(cap)); }

    [[nodiscard]] const std::vector<MLeaderObjectContextDataCapture>& MLeaderContextCaptures()
        const noexcept {
        return mleader_context_captures_;
    }
    void AddMLeaderContextCapture(MLeaderObjectContextDataCapture cap) {
        mleader_context_captures_.push_back(std::move(cap));
    }

    [[nodiscard]] Entity* FindEntity(EntityHandle handle) noexcept;
    [[nodiscard]] const Entity* FindEntity(EntityHandle handle) const noexcept;

    EntityHandle AllocateHandle() noexcept {

        for (const auto& e : entities_)
            if (e && e->HandleId() > handle_high_water_) handle_high_water_ = e->HandleId();
        for (const auto& m : markers_)
            if (m && m->HandleId() > handle_high_water_) handle_high_water_ = m->HandleId();
        for (const auto& c : companions_)
            if (c && c->HandleId() > handle_high_water_) handle_high_water_ = c->HandleId();
        for (const auto& t : tables_)
            if (t && t->HandleId() > handle_high_water_) handle_high_water_ = t->HandleId();
        return ++handle_high_water_;
    }

    EntityHandle AddEntity(std::unique_ptr<Entity> entity) {
        if (!entity) return 0;
        if (entity->HandleId() == 0) entity->SetHandle(AllocateHandle());
        const EntityHandle handle = entity->HandleId();
        ObserveHandle(handle);
        entities_.push_back(std::move(entity));
        return handle;
    }

    void AddStructuralMarker(std::unique_ptr<Entity> marker) {
        if (!marker) return;
        ObserveHandle(marker->HandleId());
        markers_.push_back(std::move(marker));
    }
    void AddCompanionObject(std::unique_ptr<Entity> companion) {
        if (!companion) return;
        ObserveHandle(companion->HandleId());
        companions_.push_back(std::move(companion));
    }
    void AddTableObject(std::unique_ptr<Entity> table_object) {
        if (!table_object) return;
        ObserveHandle(table_object->HandleId());
        tables_.push_back(std::move(table_object));
    }

    std::unique_ptr<Entity> TakeTableObject(EntityHandle handle) {
        for (auto it = tables_.begin(); it != tables_.end(); ++it) {
            if (!*it || (*it)->HandleId() != handle) continue;
            auto taken = std::move(*it);
            tables_.erase(it);
            return taken;
        }
        return nullptr;
    }

    std::unique_ptr<Entity> TakeEntity(EntityHandle handle) {
        for (auto it = entities_.begin(); it != entities_.end(); ++it) {

            if (!*it || (*it)->HandleId() != handle) continue;
            auto taken = std::move(*it);
            entities_.erase(it);
            return taken;
        }
        return nullptr;
    }

    [[nodiscard]] Box3 ComputeExtents() const;

    enum class FrameOutcome : std::uint8_t {
        kDecoded,

        kNonEntityObject,
        kRejected,
        kDropped,
    };

    struct FrameInfo {
        std::uint64_t handle = 0;
        std::int16_t type_code = 0;
        std::uint32_t body_start = 0;
        std::uint32_t size_bytes = 0;

        bool from_rescan = false;

        FrameOutcome outcome = FrameOutcome::kRejected;

        std::string reason;

        std::int64_t eed_start_bit = -1;
        std::int64_t eed_end_bit = -1;
    };

    [[nodiscard]] const std::vector<FrameInfo>& Frames() const noexcept { return frames_; }

    [[nodiscard]] int ObjectsSeen() const noexcept { return objects_seen_; }
    [[nodiscard]] int ObjectsDecoded() const noexcept { return objects_decoded_; }
    [[nodiscard]] int ObjectErrors() const noexcept { return object_errors_; }

    [[nodiscard]] std::string_view Signature() const noexcept { return signature_; }
    [[nodiscard]] std::uint16_t Codepage() const noexcept { return codepage_; }
    [[nodiscard]] std::optional<std::uint32_t> PreviewAddress() const noexcept {
        return preview_address_;
    }

    [[nodiscard]] std::uint32_t SystemAreaAddress() const noexcept { return system_area_address_; }

    void SetLoaded(std::string signature, std::uint16_t codepage,
                   std::optional<std::uint32_t> preview_address,
                   std::uint32_t system_area_address = 0) {
        signature_ = std::move(signature);
        codepage_ = codepage;
        preview_address_ = preview_address;
        system_area_address_ = system_area_address;
    }
    void SetSections(std::vector<format::Section> sections) { sections_ = std::move(sections); }
    void SetClassTable(format::ClassTable classes) { classes_ = std::move(classes); }
    void SetEntities(std::vector<std::unique_ptr<Entity>> entities) {
        entities_ = std::move(entities);
    }
    void SetStructuralMarkers(std::vector<std::unique_ptr<Entity>> markers) {
        markers_ = std::move(markers);
    }
    void SetCompanionObjects(std::vector<std::unique_ptr<Entity>> companions) {
        companions_ = std::move(companions);
    }
    void SetTableObjects(std::vector<std::unique_ptr<Entity>> tables) {
        tables_ = std::move(tables);
    }

    void ObserveHandle(EntityHandle handle) noexcept {
        if (handle > handle_high_water_) handle_high_water_ = handle;
    }

    void SetWalkCounts(int seen, int errors) noexcept {
        objects_seen_ = seen;
        objects_decoded_ = 0;
        object_errors_ = errors;
    }

    void SyncDecodedFromFrames() noexcept;
    void AddFrame(FrameInfo info) { frames_.push_back(info); }
    void ClearFrames() noexcept { frames_.clear(); }

    void SetObjectData(std::vector<std::uint8_t> data) { object_data_ = std::move(data); }
    [[nodiscard]] const std::vector<std::uint8_t>& ObjectData() const noexcept {
        return object_data_;
    }

private:
    std::string name_;
    std::vector<std::uint8_t> bytes_;
    DwgVersion version_ = DwgVersion::kUnknown;
    Diagnostics diagnostics_;
    std::string signature_;
    std::uint16_t codepage_ = 0;
    std::optional<std::uint32_t> preview_address_;
    std::uint32_t system_area_address_ = 0;
    std::vector<format::Section> sections_;
    format::HeaderVars header_vars_{};
    format::HvBag header_var_bag_{};
    format::ClassTable classes_;
    std::vector<std::unique_ptr<Entity>> entities_;
    EntityHandle handle_high_water_ = 0;
    std::vector<std::unique_ptr<Entity>> markers_;
    std::vector<std::unique_ptr<Entity>> companions_;
    std::vector<std::unique_ptr<Entity>> tables_;
    std::vector<ArcAlignedTextCapture> arc_aligned_captures_;
    std::vector<FieldCapture> field_captures_;
    std::vector<MLeaderObjectContextDataCapture> mleader_context_captures_;
    int objects_seen_ = 0;
    int objects_decoded_ = 0;
    int object_errors_ = 0;
    std::vector<FrameInfo> frames_;
    std::vector<std::uint8_t> object_data_;
};

[[nodiscard]] std::string_view FrameOutcomeName(Document::FrameOutcome outcome) noexcept;

}
