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

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/model/entities/arc_aligned_text_capture.hpp"
#include "dwg/core/model/entities/mleader_context_capture.hpp"
#include "dwg/core/model/entity.hpp"
#include "dwg/core/objects/field_capture.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

struct EedEntry {
    EntityHandle app_handle = 0;
    std::vector<std::uint8_t> data;
};

struct CommonEntityData {
    bool has_preview = false;
    std::uint32_t preview_size = 0;
    std::uint8_t ent_mode = 0;
    std::uint32_t num_reactors = 0;
    std::uint16_t color_index = 256;

    std::uint32_t true_color = 0;

    bool has_true_color = false;
    double linetype_scale = 1.0;
    std::uint8_t ltype_flags = 0;
    std::uint8_t plotstyle_flags = 0;
    std::int16_t invisible = 0;
    std::uint8_t line_weight = 0;

    bool no_links = false;

    bool is_xdic_missing = false;

    std::uint8_t material_flags = 0;
    std::uint8_t shadow_flags = 0;

    bool has_full_visual_style = false;
    bool has_face_visual_style = false;
    bool has_edge_visual_style = false;

    std::vector<EedEntry> eed_entries;

    std::uint32_t bitsize = 0;
};

struct DecodeOutcome {
    std::unique_ptr<Entity> entity;
    std::string reject_reason;

    bool non_entity_object = false;

    std::string non_entity_name;

    std::optional<ArcAlignedTextCapture> arc_aligned_capture;

    std::optional<FieldCapture> field_capture;

    std::optional<MLeaderObjectContextDataCapture> mleader_context_capture;

    std::int64_t eed_start_bit = -1;
    std::int64_t eed_end_bit = -1;
};

class EntityReader {
public:
    explicit EntityReader(DwgVersion version) noexcept : version_(version) {}
    virtual ~EntityReader() = default;

    EntityReader(const EntityReader&) = delete;
    EntityReader& operator=(const EntityReader&) = delete;

    [[nodiscard]] DwgVersion Version() const noexcept { return version_; }

    void AttachClassTable(const format::ClassTable* table) noexcept { class_table_ = table; }

    void SetLegacyCodepage(std::uint16_t cp) noexcept { legacy_codepage_ = cp; }

    [[nodiscard]] const format::ClassTable* ClassTableOrNull() const noexcept {
        return class_table_;
    }

    [[nodiscard]] std::int16_t CanonicalType(std::int16_t type_code) const noexcept;

    [[nodiscard]] virtual DecodeOutcome Decode(std::span<const std::uint8_t> data,
                                               const ObjectFrame& frame,
                                               Diagnostics& diags) const;

    [[nodiscard]] static std::unique_ptr<EntityReader> ForVersion(DwgVersion version);

protected:

    [[nodiscard]] virtual bool ReadCommonEntityData(io::BitReader& br, CommonEntityData& out,
                                                    std::uint32_t bitsize_hint) const = 0;

    DwgVersion version_;
    std::uint16_t legacy_codepage_ = 0;

private:
    const format::ClassTable* class_table_ = nullptr;

    [[nodiscard]] DecodeOutcome DispatchByType(std::int16_t type_code, io::BitReader& br,
                                               std::uint64_t handle,
                                               std::int64_t handle_stream_start,
                                               const CommonEntityData& common,
                                               const ObjectFrame& frame,
                                               Diagnostics& diags) const;

    [[nodiscard]] DecodeOutcome DispatchCompanion(std::int16_t type_code, io::BitReader& br,
                                                  std::uint64_t handle,
                                                  const ObjectFrame& frame,
                                                  std::span<const std::uint8_t> data,
                                                  std::uint32_t bitsize,
                                                  Diagnostics& diags) const;

    [[nodiscard]] DecodeOutcome DispatchSymbolTable(std::int16_t type_code, io::BitReader& br,
                                                    std::uint64_t handle,
                                                    const ObjectFrame& frame,
                                                    std::span<const std::uint8_t> data,
                                                    std::uint32_t bitsize,
                                                    Diagnostics& diags) const;
};

}
