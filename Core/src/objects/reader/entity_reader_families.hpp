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
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/model/entities/mleader.hpp"
#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entities/table_content.hpp"
#include "dwg/core/objects/reader/entity_reader.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects::families {

class DimAssocRefError : public io::BitStreamError {
public:
    using io::BitStreamError::BitStreamError;
};

std::unique_ptr<Entity> ReadText(io::BitReader& br, DwgVersion version, std::uint64_t handle);
std::unique_ptr<Entity> ReadShape(io::BitReader& br, DwgVersion version, std::uint64_t handle);
std::unique_ptr<Entity> ReadMText(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadAttDef(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadAttrib(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadTolerance(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadHatch(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadMLeader(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadMLine(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadWipeout(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadMesh(io::BitReader& br, DwgVersion version, std::uint64_t handle);

struct CellStyleShape {
    std::int16_t data_flags = 0;
    std::int32_t borders = 0;

    std::int16_t margin_override_flags = 0;
    std::vector<double> margins;
    bool has_content_format = false;
    std::int64_t content_alignment = 0;
    double content_text_height = 0.0;
};

struct CellShape {
    bool has_data_link = false;
    std::int32_t attr_count = 0;
    bool has_content_format = false;
    std::int64_t content_format_property_override_flags = 0;
    CellStyleShape cell_style;
    bool has_geom_data = false;
};

std::unique_ptr<Entity> ReadTable(io::BitReader& br, DwgVersion version, std::uint64_t handle,
                                  std::int64_t handle_stream_start, const CommonEntityData& common,
                                  std::int64_t frame_end_bits);

std::unique_ptr<Entity> ReadTableContent(io::BitReader& br, DwgVersion version,
                                         std::uint64_t handle, std::int64_t string_area_start,
                                         std::int64_t obj_start, std::int64_t data_end_bits,
                                         std::int64_t body_end_bits);

std::unique_ptr<Entity> ReadTableGeometry(io::BitReader& br, DwgVersion version,
                                          std::uint64_t handle, std::int64_t handle_stream_start);

std::unique_ptr<Entity> ReadScale(io::BitReader& br, DwgVersion version, std::uint64_t handle,
                                  std::int64_t string_area_start, std::int64_t data_end);

std::unique_ptr<Entity> ReadVisualStyle(io::BitReader& br, DwgVersion version,
                                        std::uint64_t handle, std::int64_t string_area_anchor,
                                        std::int64_t data_end, std::int64_t frame_end_bits);

std::unique_ptr<Entity> ReadSortentsTable(io::BitReader& br, DwgVersion version,
                                          std::uint64_t handle, std::int64_t handle_stream_start,
                                          std::int64_t frame_end_bits);

inline EntityHandle ReadEntityOwnerHandle(std::span<const std::uint8_t> data,
                                          std::int64_t handle_stream_start, DwgVersion version,
                                          const CommonEntityData& common, EntityHandle own,
                                          bool* present_out = nullptr) {
    if (present_out != nullptr) *present_out = false;
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    if (handle_stream_start < 0 || handle_stream_start >= total_bits) return EntityHandle{};

    if (common.ent_mode != 0) return EntityHandle{};
    (void)version;
    try {
        io::BitReader hb(data);
        hb.SeekBits(handle_stream_start);
        const io::HandleReference ref = hb.ReadHandle();
        if (present_out != nullptr) *present_out = !ref.IsNone();
        return ref.Resolve(own);
    } catch (const io::BitStreamError&) {
        return EntityHandle{};
    }
}

inline EntityHandle ReadEntityXdicHandle(std::span<const std::uint8_t> data,
                                         std::int64_t handle_stream_start, DwgVersion version,
                                         const CommonEntityData& common, EntityHandle own) {
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    if (handle_stream_start < 0 || handle_stream_start >= total_bits) return EntityHandle{};
    try {
        io::BitReader hb(data);
        hb.SeekBits(handle_stream_start);
        if (common.ent_mode == 0) (void)hb.ReadHandle();
        const std::uint32_t reactors = common.num_reactors < 10000u ? common.num_reactors : 10000u;
        for (std::uint32_t i = 0; i < reactors; ++i) (void)hb.ReadHandle();
        if (IsR2004Plus(version) && common.is_xdic_missing) return EntityHandle{};
        return hb.ReadHandle().Resolve(own);
    } catch (const io::BitStreamError&) {
        return EntityHandle{};
    }
}

struct EntityCommonStyleHandles {
    EntityHandle material = 0;
    EntityHandle plotstyle = 0;
    EntityHandle visual_style = 0;
};

inline EntityHandle ReadEntityLayerHandle(std::span<const std::uint8_t> data,
                                          std::int64_t handle_stream_start, DwgVersion version,
                                          const CommonEntityData& common, EntityHandle own,
                                          std::int64_t* next_pos_out = nullptr,
                                          EntityHandle* ltype_out = nullptr,
                                          EntityCommonStyleHandles* style_out = nullptr) {
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    if (handle_stream_start < 0 || handle_stream_start >= total_bits) return EntityHandle{};
    io::BitReader hb(data);
    hb.SeekBits(handle_stream_start);
    if (common.ent_mode == 0) (void)hb.ReadHandle();
    const std::uint32_t reactors = common.num_reactors < 10000u ? common.num_reactors : 10000u;
    for (std::uint32_t i = 0; i < reactors; ++i) (void)hb.ReadHandle();
    if (!IsR2004Plus(version) || !common.is_xdic_missing) (void)hb.ReadHandle();
    if (!IsR2004Plus(version) && !common.no_links) {
        (void)hb.ReadHandle();
        (void)hb.ReadHandle();
    }
    const EntityHandle layer = hb.ReadHandle().Resolve(own);

    if (ltype_out != nullptr && common.ltype_flags == 3)
        *ltype_out = hb.ReadHandle().Resolve(own);

    if (IsR2007Plus(version)) {
        if (common.material_flags == 3) {
            const EntityHandle material = hb.ReadHandle().Resolve(own);
            if (style_out != nullptr) style_out->material = material;
        }
        if (common.shadow_flags == 3) (void)hb.ReadHandle();
    }
    if (common.plotstyle_flags == 3) {
        const EntityHandle plotstyle = hb.ReadHandle().Resolve(own);
        if (style_out != nullptr) style_out->plotstyle = plotstyle;
    }
    if (IsR2010Plus(version)) {
        if (common.has_full_visual_style) {
            const EntityHandle visual_style = hb.ReadHandle().Resolve(own);
            if (style_out != nullptr) style_out->visual_style = visual_style;
        }
        if (common.has_face_visual_style) (void)hb.ReadHandle();
        if (common.has_edge_visual_style) (void)hb.ReadHandle();
    }
    if (next_pos_out != nullptr) *next_pos_out = hb.BitPosition();
    return layer;
}

inline EntityCommonStyleHandles ReadEntityCommonStyleHandles(
    std::span<const std::uint8_t> data, std::int64_t handle_stream_start, DwgVersion version,
    const CommonEntityData& common, EntityHandle own) {
    EntityCommonStyleHandles out;
    const bool has_material = IsR2007Plus(version) && common.material_flags == 3;
    const bool has_plotstyle = common.plotstyle_flags == 3;
    const bool has_vs_full = IsR2010Plus(version) && common.has_full_visual_style;
    if (!has_material && !has_plotstyle && !has_vs_full) return out;
    (void)ReadEntityLayerHandle(data, handle_stream_start, version, common, own, nullptr, nullptr,
                                &out);
    return out;
}

inline EntityHandle ReadViewportVisualStyleHandle(std::span<const std::uint8_t> data,
                                                   std::int64_t handle_stream_start,
                                                   DwgVersion version,
                                                   const CommonEntityData& common,
                                                   EntityHandle own,
                                                   std::int32_t num_frozen_layers) {
    if (!IsR2007Plus(version)) return EntityHandle{};
    std::int64_t after_common = 0;
    EntityHandle ltype = 0;
    (void)ReadEntityLayerHandle(data, handle_stream_start, version, common, own, &after_common,
                                &ltype);
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    if (after_common <= 0 || after_common >= total_bits) return EntityHandle{};
    io::BitReader hb(data);
    hb.SeekBits(after_common);
    const std::int32_t frozen =
        num_frozen_layers < 0 ? 0
        : num_frozen_layers > 0x10000 ? 0x10000
                                      : num_frozen_layers;
    for (std::int32_t i = 0; i < frozen; ++i) (void)hb.ReadHandle();
    (void)hb.ReadHandle();
    if (version == DwgVersion::kAc1015) (void)hb.ReadHandle();
    (void)hb.ReadHandle();
    (void)hb.ReadHandle();
    (void)hb.ReadHandle();
    return hb.ReadHandle().Resolve(own);
}

inline EntityHandle ReadTextStyleHandle(std::span<const std::uint8_t> data,
                                        std::int64_t handle_stream_start, DwgVersion version,
                                        const CommonEntityData& common, EntityHandle own,
                                        bool skip_appid_tail = false) {
    std::int64_t after_common = 0;
    EntityHandle ltype = 0;
    (void)ReadEntityLayerHandle(data, handle_stream_start, version, common, own, &after_common,
                                &ltype);
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    if (after_common <= 0 || after_common >= total_bits) return EntityHandle{};
    io::BitReader hb(data);
    hb.SeekBits(after_common);
    const EntityHandle style = hb.ReadHandle().Resolve(own);
    if (skip_appid_tail) (void)hb.ReadHandle();
    return style;
}

struct MLeaderStyleHandles {
    EntityHandle content_style = 0;
    EntityHandle mleader_style = 0;
    EntityHandle text_style = 0;
    EntityHandle line_ltype = 0;
    EntityHandle arrow_handle = 0;

    std::vector<EntityHandle> node_line_ltypes;

    std::vector<EntityHandle> node_line_arrows;
};

inline MLeaderStyleHandles ReadMLeaderStyleHandles(std::span<const std::uint8_t> data,
                                                   std::int64_t handle_stream_start,
                                                   DwgVersion version,
                                                   const CommonEntityData& common,
                                                   EntityHandle own, bool r2010_plus,
                                                   std::uint64_t node_line_count,
                                                   bool has_text_content,
                                                   bool has_block_content,
                                                   bool pre_r2010_tails = false,
                                                   std::uint64_t arrowhead_count = 0,
                                                   std::uint64_t block_label_count = 0) {
    MLeaderStyleHandles out;
    std::int64_t after_common = 0;
    EntityHandle ltype = 0;
    (void)ReadEntityLayerHandle(data, handle_stream_start, version, common, own, &after_common,
                                &ltype);
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    if (after_common <= 0 || after_common >= total_bits) return out;
    io::BitReader hb(data);
    hb.SeekBits(after_common);
    if (r2010_plus) {
        out.node_line_ltypes.reserve(
            static_cast<std::size_t>(node_line_count < 0xF000 ? node_line_count : 0xF000));
        out.node_line_arrows.reserve(
            static_cast<std::size_t>(node_line_count < 0xF000 ? node_line_count : 0xF000));
        for (std::uint64_t i = 0; i < node_line_count && i < 0xF000; ++i) {
            out.node_line_ltypes.push_back(hb.ReadHandle().Resolve(own));
            out.node_line_arrows.push_back(hb.ReadHandle().Resolve(own));
        }
    }
    if (has_text_content || has_block_content) out.content_style = hb.ReadHandle().Resolve(own);
    out.mleader_style = hb.ReadHandle().Resolve(own);
    out.line_ltype = hb.ReadHandle().Resolve(own);
    out.arrow_handle = hb.ReadHandle().Resolve(own);
    out.text_style = hb.ReadHandle().Resolve(own);
    (void)hb.ReadHandle();
    if (pre_r2010_tails) {
        for (std::uint64_t i = 0; i < arrowhead_count && i < 0xF000; ++i) (void)hb.ReadHandle();
        for (std::uint64_t i = 0; i < block_label_count && i < 0xF000; ++i) (void)hb.ReadHandle();
    }
    return out;
}

inline void ApplyMLeaderStyleHandles(MLeader& ml, const MLeaderStyleHandles& handles) {
    if (handles.mleader_style != 0) ml.SetMLeaderStyleHandle(handles.mleader_style);
    if (handles.content_style != 0) ml.SetContentStyleHandle(handles.content_style);
    if (handles.text_style != 0) ml.SetStyleHandle(handles.text_style);
    if (handles.line_ltype != 0) ml.SetLineLtypeHandle(handles.line_ltype);
    if (handles.arrow_handle != 0) ml.SetArrowHandle(handles.arrow_handle);
    std::size_t line_idx = 0;
    for (auto& node : ml.MutableLeaders()) {
        for (auto& line : node.lines) {
            if (line_idx < handles.node_line_ltypes.size())
                line.ltype_handle = handles.node_line_ltypes[line_idx];
            if (line_idx < handles.node_line_arrows.size())
                line.arrow_handle = handles.node_line_arrows[line_idx];
            ++line_idx;
        }
    }
}

inline EntityHandle ReadMLineStyleHandle(std::span<const std::uint8_t> data,
                                         std::int64_t handle_stream_start, DwgVersion version,
                                         const CommonEntityData& common, EntityHandle own) {
    std::int64_t after_layer = 0;
    EntityHandle ltype = 0;
    (void)ReadEntityLayerHandle(data, handle_stream_start, version, common, own, &after_layer,
                                &ltype);
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    if (after_layer <= 0 || after_layer >= total_bits) return EntityHandle{};
    io::BitReader hb(data);
    hb.SeekBits(after_layer);
    return hb.ReadHandle().Resolve(own);
}

inline EntityHandle ReadInsertBlockHandle(std::span<const std::uint8_t> data,
                                          std::int64_t handle_stream_start, DwgVersion version,
                                          const CommonEntityData& common, EntityHandle own) {
    return ReadMLineStyleHandle(data, handle_stream_start, version, common, own);
}

inline EntityHandle ReadToleranceDimStyleHandle(std::span<const std::uint8_t> data,
                                                std::int64_t handle_stream_start,
                                                DwgVersion version,
                                                const CommonEntityData& common,
                                                EntityHandle own) {
    return ReadMLineStyleHandle(data, handle_stream_start, version, common, own);
}

inline EntityHandle ReadLeaderDimStyleHandle(std::span<const std::uint8_t> data,
                                             std::int64_t axis_start_bit,
                                             std::int64_t frame_end_bit) {
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    if (axis_start_bit < 0 || axis_start_bit >= total_bits) return EntityHandle{};

    std::int64_t meaningful = axis_start_bit;
    {
        std::int64_t pos = axis_start_bit;
        const std::int64_t end_bit = frame_end_bit < total_bits ? frame_end_bit : total_bits;
        while (pos + 8 <= end_bit) {
            io::BitReader rb(data);
            rb.SeekBits(pos);
            const std::uint8_t rc = rb.ReadRC();
            const std::int64_t ref_end = pos + 8 + static_cast<std::int64_t>(rc & 0x0F) * 8;
            if (ref_end > end_bit) break;
            if (rc != 0) meaningful = ref_end;
            pos = ref_end;
        }
    }
    io::BitReader hb(data);
    hb.SeekBits(axis_start_bit);
    std::uint64_t last = 0;
    bool ok = false;
    for (int i = 0; i < 3 && hb.BitPosition() + 8 <= frame_end_bit; ++i) {
        const std::int64_t p = hb.BitPosition();
        const std::uint8_t rc = hb.ReadRC();
        const std::int64_t bits = 8 + static_cast<std::int64_t>(rc & 0x0F) * 8;
        if (p + bits > frame_end_bit) break;
        std::uint64_t val = 0;
        for (int k = 0; k < (rc & 0x0F); ++k) val = (val << 8) | hb.ReadRC();
        if ((rc >> 4) != 5) break;
        last = val;
        ok = (hb.BitPosition() == meaningful);
    }
    if (!ok || last == 0) return EntityHandle{};
    return last;
}

inline std::int64_t LeaderAxisStartBit(std::span<const std::uint8_t> data,
                                       std::int64_t handle_stream_start, DwgVersion version,
                                       const CommonEntityData& common, EntityHandle own) {
    std::int64_t after_common = 0;
    EntityHandle ltype = 0;
    (void)ReadEntityLayerHandle(data, handle_stream_start, version, common, own, &after_common,
                                &ltype);
    return after_common;
}

struct DimensionStyleHandles {
    EntityHandle style = 0;
    EntityHandle dim_block = 0;
};

inline DimensionStyleHandles ReadDimensionStyleHandles(std::span<const std::uint8_t> data,
                                                       std::int64_t handle_stream_start,
                                                       DwgVersion version,
                                                       const CommonEntityData& common,
                                                       EntityHandle own) {
    DimensionStyleHandles out;
    std::int64_t after_common = 0;
    EntityHandle ltype = 0;
    (void)ReadEntityLayerHandle(data, handle_stream_start, version, common, own, &after_common,
                                &ltype);
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    if (after_common <= 0 || after_common >= total_bits) return out;
    io::BitReader hb(data);
    hb.SeekBits(after_common);
    out.style = hb.ReadHandle().Resolve(own);
    out.dim_block = hb.ReadHandle().Resolve(own);
    return out;
}

std::unique_ptr<Entity> ReadSymbolTableControl(io::BitReader& br, DwgVersion version,
                                               std::uint64_t handle, std::int16_t type_code,
                                               std::int64_t handle_stream_start,
                                               std::int64_t frame_end_bits);

std::unique_ptr<Entity> ReadLayerRecord(io::BitReader& br, DwgVersion version,
                                        std::uint64_t handle, std::int64_t handle_stream_start,
                                        std::int64_t frame_end_bits);

std::unique_ptr<Entity> ReadBlockHeader(io::BitReader& br, DwgVersion version,
                                        std::uint64_t handle, std::int64_t data_anchor_bits,
                                        std::int64_t frame_end_bits,
                                        std::int64_t string_stream_start);

std::unique_ptr<Entity> ReadLtypeRecord(io::BitReader& br, DwgVersion version,
                                        std::uint64_t handle, std::int64_t data_anchor_bits,
                                        std::int64_t string_stream_start);

std::unique_ptr<Entity> ReadStyleRecord(io::BitReader& br, DwgVersion version,
                                        std::uint64_t handle, std::int64_t data_anchor_bits,
                                        std::int64_t string_stream_start);

std::unique_ptr<Entity> ReadDimStyleRecord(io::BitReader& br, DwgVersion version,
                                           std::uint64_t handle, std::int64_t data_anchor_bits,
                                           std::int64_t string_stream_start);

std::unique_ptr<Entity> ReadLayoutRecord(io::BitReader& br, DwgVersion version,
                                         std::uint64_t handle, std::int64_t data_anchor_bits,
                                         std::int64_t frame_end_bits,
                                         std::int64_t string_stream_start);

std::unique_ptr<Entity> ReadVportRecord(io::BitReader& br, DwgVersion version,
                                        std::uint64_t handle, std::int64_t data_anchor_bits,
                                        std::int64_t frame_end_bits,
                                        std::int64_t string_stream_start);

std::unique_ptr<Entity> ReadAppidRecord(io::BitReader& br, DwgVersion version,
                                        std::uint64_t handle, std::int64_t data_anchor_bits,
                                        std::int64_t string_stream_start);

std::unique_ptr<Entity> ReadMLineStyleRecord(io::BitReader& br, DwgVersion version,
                                             std::uint64_t handle,
                                             std::int64_t data_anchor_bits,
                                             std::int64_t frame_end_bits,
                                             std::int64_t string_stream_start);

bool ReadObjectHead(io::BitReader& br, DwgVersion version, std::uint64_t& own_handle,
                    std::int32_t& reactors, bool& xdic_missing);

std::unique_ptr<Entity> ReadDimAssoc(io::BitReader& br, DwgVersion version, std::uint64_t handle,
                                     std::int64_t string_area_start, std::int64_t data_end,
                                     std::int64_t footer_start, std::int64_t frame_end_bits);

std::unique_ptr<Entity> ReadDictionaryVar(io::BitReader& br, DwgVersion version,
                                          std::uint64_t handle,
                                          std::int64_t string_area_start,
                                          std::int64_t handle_stream_start);

std::unique_ptr<Entity> ReadDictionary(io::BitReader& br, DwgVersion version,
                                       std::uint64_t handle, std::int64_t string_area_start,
                                       std::int64_t handle_stream_start,
                                       std::int64_t frame_end_bits);

std::unique_ptr<Entity> ReadPlaceholder(io::BitReader& br, DwgVersion version,
                                        std::uint64_t handle,
                                        std::int64_t handle_stream_start);

std::unique_ptr<Entity> ReadXrecord(io::BitReader& br, DwgVersion version,
                                    std::uint64_t handle, std::int64_t handle_stream_start,
                                    std::int64_t frame_end_bits);

std::unique_ptr<Entity> ReadDictionaryWdflt(io::BitReader& br, DwgVersion version,
                                            std::uint64_t handle,
                                            std::int64_t string_area_start,
                                            std::int64_t handle_stream_start,
                                            std::int64_t frame_end_bits);

std::unique_ptr<Entity> ReadTableStyle(io::BitReader& br, DwgVersion version,
                                       std::uint64_t handle, std::int64_t string_area_start,
                                       std::int64_t handle_stream_start);

std::unique_ptr<Entity> ReadMLeaderStyle(io::BitReader& br, DwgVersion version,
                                         std::uint64_t handle, std::int64_t string_area_start,
                                         std::int64_t handle_stream_start,
                                         std::int64_t frame_end_bits);

std::unique_ptr<Entity> ReadMaterial(io::BitReader& br, DwgVersion version,
                                     std::uint64_t handle, std::int64_t string_area_start,
                                     std::int64_t handle_stream_start);

std::unique_ptr<Entity> ReadCellStyleMap(io::BitReader& br, DwgVersion version,
                                         std::uint64_t handle, std::int64_t string_area_start,
                                         std::int64_t handle_stream_start,
                                         std::int64_t frame_end_bits);

std::unique_ptr<Entity> ReadSectionViewStyle(io::BitReader& br, DwgVersion version,
                                             std::uint64_t handle,
                                             std::int64_t string_area_start,
                                             std::int64_t handle_stream_start);

std::unique_ptr<Entity> ReadDetailViewStyle(io::BitReader& br, DwgVersion version,
                                            std::uint64_t handle,
                                            std::int64_t string_area_start,
                                            std::int64_t handle_stream_start);

inline void ConsumeTrailingNoStringsBit(io::BitReader& br, DwgVersion version,
                                        std::int64_t handle_stream_start) {
    if (!IsR2007Plus(version) || br.BitPosition() != handle_stream_start - 1) return;
    if (br.ReadB())
        throw io::BitStreamError("对象侧记录帧式不符（尾位 has_strings=1 却无串区）");
}

inline std::vector<std::uint64_t> ReadItemHandles(const io::BitReader& br, DwgVersion ,
                                                  std::uint64_t owner, std::int32_t reactors,
                                                  bool xdic_missing, std::int32_t num_items,
                                                  std::int64_t handle_stream_start,
                                                  std::int64_t frame_end_bits) {
    io::BitReader hb(br.Data());
    hb.SeekBits(handle_stream_start);
    (void)hb.ReadHandle();
    for (std::int32_t i = 0; i < reactors; ++i) (void)hb.ReadHandle();
    if (!xdic_missing) (void)hb.ReadHandle();
    std::vector<std::uint64_t> handles;
    handles.reserve(static_cast<std::size_t>(num_items));
    for (std::int32_t i = 0; i < num_items; ++i)
        handles.push_back(hb.ReadHandle().Resolve(owner));
    if (hb.BitPosition() > frame_end_bits)
        throw io::BitStreamError("条目句柄越过帧界");
    return handles;
}

std::unique_ptr<Entity> ReadDimension(io::BitReader& br, DwgVersion version,
                                      std::uint64_t handle, std::int16_t type_code,
                                      const std::vector<EedEntry>& eed_entries);

std::unique_ptr<Entity> ReadLwPolyline(io::BitReader& br, DwgVersion version,
                                       std::uint64_t handle);
std::unique_ptr<Entity> ReadPolyline2d(io::BitReader& br, DwgVersion version,
                                       std::uint64_t handle);
std::unique_ptr<Entity> ReadVertex2d(io::BitReader& br, DwgVersion version, std::uint64_t handle);
std::unique_ptr<Entity> ReadPolyline3d(io::BitReader& br, DwgVersion version,
                                       std::uint64_t handle);
std::unique_ptr<Entity> ReadVertex3d(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadInsert(io::BitReader& br, DwgVersion version, std::uint64_t handle,
                                   bool is_minsert);

std::unique_ptr<Entity> ReadEllipse(io::BitReader& br, DwgVersion version, std::uint64_t handle);
std::unique_ptr<Entity> ReadSpline(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadSolid(io::BitReader& br, DwgVersion version, std::uint64_t handle);
std::unique_ptr<Entity> ReadTrace(io::BitReader& br, DwgVersion version, std::uint64_t handle);
std::unique_ptr<Entity> ReadFace3d(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadRegion(io::BitReader& br, DwgVersion version, std::uint64_t handle,
                                   std::int64_t handle_stream_start);

std::unique_ptr<Entity> ReadSolid3d(io::BitReader& br, DwgVersion version, std::uint64_t handle,
                                    std::int64_t handle_stream_start);

std::unique_ptr<Entity> ReadBody(io::BitReader& br, DwgVersion version, std::uint64_t handle,
                                 std::int64_t handle_stream_start);

std::unique_ptr<Entity> ReadRay(io::BitReader& br, DwgVersion version, std::uint64_t handle);
std::unique_ptr<Entity> ReadXLine(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadLeader(io::BitReader& br, DwgVersion version, std::uint64_t handle);
std::unique_ptr<Entity> ReadViewport(io::BitReader& br, DwgVersion version, std::uint64_t handle);

std::unique_ptr<Entity> ReadBlock(io::BitReader& br, DwgVersion version, std::uint64_t handle);
std::unique_ptr<Entity> ReadEndBlk(io::BitReader& br, DwgVersion version, std::uint64_t handle);
std::unique_ptr<Entity> ReadSeqEnd(io::BitReader& br, DwgVersion version, std::uint64_t handle);

struct EncColor {

    std::int16_t index = 256;

    std::uint8_t flags = 0;

    bool has_true_color = false;

    std::uint32_t true_color = 0;
};

EncColor ReadEncColorEx(io::BitReader& br);

std::int16_t ReadEncColor(io::BitReader& br);

bool SkipEed(io::BitReader& br);

bool SkipEed(io::BitReader& br, std::vector<EedEntry>* capture);

std::int64_t SkipContentFormatThin(io::BitReader& br, CellStyleShape* shape = nullptr);

void ReadCellContentThin(io::BitReader& br, TableCell& cell, bool primary);

TableCell ReadCellThin(io::BitReader& br);

bool LocateStringArea(std::span<const std::uint8_t> data, std::size_t obj_start_byte,
                      std::uint32_t bitsize, io::BitReader* probe);

namespace dwg::core::format {
class ClassTable;
}

bool IsKnownNonEntityObject(std::int16_t type_code) noexcept;

std::string_view RenderSettingsKindByName(const format::ClassTable* classes,
                                          std::int16_t type_code) noexcept;

bool IsArcAlignedTextClass(const format::ClassTable* classes,
                           std::int16_t type_code) noexcept;

const char* OpaqueKindByName(const format::ClassTable* classes,
                             std::int16_t type_code) noexcept;

std::string_view NonEntityObjectName(std::int16_t type_code) noexcept;

}
