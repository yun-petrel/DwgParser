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
#include <span>

#include "dwg/core/io/bit_reader.hpp"
#include "reader/entity_type_codes.hpp"

namespace dwg::core::objects {
namespace {

using entity_type_codes_internal::kTypeText;
using entity_type_codes_internal::kTypeAttrib;
using entity_type_codes_internal::kTypeAttDef;
using entity_type_codes_internal::kTypeInsert;
using entity_type_codes_internal::kTypeMInsert;
using entity_type_codes_internal::kTypeVertex2d;
using entity_type_codes_internal::kTypePolyline2d;
using entity_type_codes_internal::kTypeArc;
using entity_type_codes_internal::kTypeCircle;
using entity_type_codes_internal::kTypeLine;
using entity_type_codes_internal::kTypeDimensionFirst;
using entity_type_codes_internal::kTypeDimensionLast;
using entity_type_codes_internal::kTypePoint;
constexpr std::int16_t kTypeFace3d = entity_type_codes_internal::kType3dFace;
using entity_type_codes_internal::kTypeSolid;
using entity_type_codes_internal::kTypeTrace;
using entity_type_codes_internal::kTypeViewport;
using entity_type_codes_internal::kTypeEllipse;
using entity_type_codes_internal::kTypeSpline;
using entity_type_codes_internal::kTypeMText;
using entity_type_codes_internal::kTypeLeader;
using entity_type_codes_internal::kTypeTolerance;
using entity_type_codes_internal::kTypeMLine;
using entity_type_codes_internal::kTypeLwPolyline;
using entity_type_codes_internal::kTypeHatch;
using entity_type_codes_internal::kTypeWipeout;
using entity_type_codes_internal::kTypeMLeader;
using entity_type_codes_internal::kTypeTable;
using entity_type_codes_internal::kTypeBlock;
using entity_type_codes_internal::kTypeEndBlk;
using entity_type_codes_internal::kTypeRegion;
using entity_type_codes_internal::kTypeSolid3d;
using entity_type_codes_internal::kTypeBody;

using entity_type_codes_internal::kTypeShape;

constexpr std::int16_t kTypeTableContent = 531;
constexpr std::int16_t kTypeTableGeometry = 532;

bool InReencodeScope(std::int16_t type_code) {
    switch (type_code) {
        case kTypeText:
        case kTypeAttrib:
        case kTypeAttDef:
        case kTypeInsert:
        case kTypeMInsert:
        case kTypeVertex2d:
        case kTypePolyline2d:
        case kTypeVertex3d:
        case kTypePolyline3d:
        case kTypeArc:
        case kTypeCircle:
        case kTypeLine:
        case kTypeFace3d:
        case kTypePoint:
        case kTypeSolid:
        case kTypeTrace:
        case kTypeViewport:
        case kTypeEllipse:
        case kTypeSpline:
        case kTypeMText:
        case kTypeLeader:
        case kTypeTolerance:
        case kTypeMLine:
        case kTypeLwPolyline:
        case kTypeHatch:
        case kTypeWipeout:
        case kTypeMLeader:
        case kTypeTable:
        case kTypeTableContent:
        case kTypeTableGeometry:
        case kTypeRegion:
        case kTypeSolid3d:
        case kTypeBody:

        case kTypeBlock:
        case kTypeEndBlk:

        case kTypeSeqEnd:

        case kTypeShape:
            return true;
        default:

            return type_code >= kTypeDimensionFirst && type_code <= kTypeDimensionLast;
    }
}

bool WritesStringRegion(std::int16_t type_code) {
    return type_code == kTypeText || type_code == kTypeAttrib || type_code == kTypeAttDef ||
           type_code == kTypeMText || type_code == kTypeViewport || type_code == kTypeBlock ||
           type_code == kTypeEndBlk || type_code == kTypeHatch ||

           type_code == kTypeTolerance ||
           (type_code >= kTypeDimensionFirst && type_code <= kTypeDimensionLast);
}

struct StringFooterInfo {
    std::int64_t stream_start = -1;
    std::uint32_t data_size = 0;
};

bool TryLocateStringFooter(std::span<const std::uint8_t> data, std::int64_t hs,
                           StringFooterInfo* out) {

    if (hs < 34 || hs > static_cast<std::int64_t>(data.size()) * 8) return false;
    try {
        io::BitReader br(data);
        br.SeekBits(hs - 1);
        if (!br.ReadB()) return false;
        br.SeekBits(hs - 17);
        const std::uint32_t low = br.ReadRS();
        int bits = 17;
        if ((low & 0x8000) != 0) {
            br.SeekBits(hs - 33);
            const std::uint32_t high = br.ReadRS();
            out->data_size = (low & 0x7FFFu) | (high << 15);
            bits = 33;
        } else {
            out->data_size = low;
        }
        out->stream_start = hs - bits - static_cast<std::int64_t>(out->data_size);
        return true;
    } catch (const io::BitStreamError&) {
        return false;
    }
}

}
}
