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
#include <optional>
#include <span>
#include <string>

#include "dwg/core/objects/field_capture.hpp"
#include "dwg/core/objects/reader/entity_reader.hpp"

namespace dwg::core::objects {

inline constexpr std::int16_t kTypeTableContent = 531;
inline constexpr std::int16_t kTypeTableGeometry = 532;
inline constexpr std::int16_t kTypeScale = 506;
inline constexpr std::int16_t kTypeVisualStyle = 509;
inline constexpr std::int16_t kTypeSortentsTable = 517;

inline constexpr std::int16_t kTypeDictionaryVar = 503;
inline constexpr std::int16_t kTypeDictionary = 0x2A;
inline constexpr std::int16_t kTypePlaceholder = 0x50;

inline constexpr std::int16_t kTypeXrecord = 0x4F;
inline constexpr std::int16_t kTypeDictionaryWdflt = 500;

inline constexpr std::int16_t kTypeDimAssoc = 518;

inline constexpr std::int16_t kTypeTableStyle = 504;

inline constexpr std::int16_t kTypeMLeaderStyle = 507;
inline constexpr std::int16_t kTypeMaterial = 508;
inline constexpr std::int16_t kTypeCellStyleMap = 512;

inline constexpr std::int16_t kTypeSectionViewStyle = 510;
inline constexpr std::int16_t kTypeDetailViewStyle = 511;

inline constexpr std::int16_t kTypeAssocNetwork = 520;
inline constexpr std::int16_t kTypeAssocAction = 521;
inline constexpr std::int16_t kTypeAssocArrayActionBody = 522;
inline constexpr std::int16_t kTypeAssocVertexActionParam = 523;
inline constexpr std::int16_t kTypeAssocDependency = 524;
inline constexpr std::int16_t kTypeFieldList = 527;
inline constexpr std::int16_t kTypeField = 568;
inline constexpr std::int16_t kTypeAssocGeomDependency = 529;
inline constexpr std::int16_t kTypeAssocPersSubentManager = 540;
inline constexpr std::int16_t kTypeRasterVariables = 542;
inline constexpr std::int16_t kTypeImageDef = 543;
inline constexpr std::int16_t kTypeSun = 552;

inline constexpr std::int16_t kTypeMLeaderObjectContextData = 567;

inline std::int64_t HandleStreamStartBit(std::span<const std::uint8_t> data,
                                         const ObjectFrame& frame,
                                         const bool is_r2010_plus, const std::uint32_t bitsize,
                                         std::size_t* obj_start_out = nullptr,
                                         std::uint32_t* bitsize_out = nullptr) {
    std::size_t obj_start = frame.BodyStart();
    std::uint32_t bitsize_local = bitsize;
    if (is_r2010_plus) {
        io::BitReader hb(data, frame.BodyStart());
        const std::uint64_t handlestream = hb.ReadUMC();
        obj_start = hb.BytePosition();
        const std::uint64_t declared_bits =
            static_cast<std::uint64_t>(frame.BodyEnd() > obj_start
                                           ? frame.BodyEnd() - obj_start
                                           : 0) *
            8;
        bitsize_local = static_cast<std::uint32_t>(
            handlestream <= declared_bits ? declared_bits - handlestream : 0);
    }
    if (obj_start_out != nullptr) *obj_start_out = obj_start;
    if (bitsize_out != nullptr) *bitsize_out = bitsize_local;
    return static_cast<std::int64_t>(obj_start) * 8 + bitsize_local;
}

inline std::int64_t CentralFooterStart(std::span<const std::uint8_t> data, std::int64_t hs) {
    if (hs < 33) return -1;
    io::BitReader fr(data, 0);
    fr.SeekBits(hs - 1);
    if (!fr.ReadB()) return 0;
    fr.SeekBits(hs - 17);
    const std::uint32_t data_size = fr.ReadRS();
    int bits = 17;
    if ((data_size & 0x8000) != 0) {
        fr.SeekBits(hs - 33);
        (void)fr.ReadRS();
        bits = 33;
    }
    return hs - bits;
}

std::optional<FieldCapture> TryDecodeField(std::span<const std::uint8_t> data,
                                           std::uint64_t handle, std::int64_t carry_start_bit,
                                           std::size_t obj_start_byte, std::uint32_t bitsize,
                                           std::int64_t handle_stream_start,
                                           std::int64_t body_end_bits, DwgVersion version);

inline DecodeOutcome TakeFamily(std::unique_ptr<Entity> e, std::int16_t type_code,
                                std::uint64_t handle, Diagnostics& diags) {
    DecodeOutcome out;
    if (!e) {
        out.reject_reason = "实体帧解不动（type_code=" + std::to_string(type_code) + "）";
        diags.Info("h=0x" + std::to_string(handle) + " " + out.reject_reason);
        return out;
    }
    e->ClearModelEdited();
    out.entity = std::move(e);
    return out;
}

}
