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

namespace dwg::core::objects::entity_type_codes_internal {

inline constexpr std::int16_t kTypeText = 0x01;
inline constexpr std::int16_t kTypeAttrib = 0x02;
inline constexpr std::int16_t kTypeAttDef = 0x03;
inline constexpr std::int16_t kTypeBlock = 0x04;
inline constexpr std::int16_t kTypeEndBlk = 0x05;
inline constexpr std::int16_t kTypeSeqEnd = 0x06;
inline constexpr std::int16_t kTypeInsert = 0x07;
inline constexpr std::int16_t kTypeMInsert = 0x08;
inline constexpr std::int16_t kTypeVertex2d = 0x0A;
inline constexpr std::int16_t kTypeVertex3d = 0x0B;
inline constexpr std::int16_t kTypePolyline2d = 0x0F;
inline constexpr std::int16_t kTypePolyline3d = 0x10;
inline constexpr std::int16_t kTypeArc = 0x11;
inline constexpr std::int16_t kTypeCircle = 0x12;
inline constexpr std::int16_t kTypeLine = 0x13;

inline constexpr std::int16_t kTypeDimOrdinate = 0x14;
inline constexpr std::int16_t kTypeDimLinear = 0x15;
inline constexpr std::int16_t kTypeDimAligned = 0x16;
inline constexpr std::int16_t kTypeDimAng3pt = 0x17;
inline constexpr std::int16_t kTypeDimAng2ln = 0x18;
inline constexpr std::int16_t kTypeDimRadius = 0x19;
inline constexpr std::int16_t kTypeDimDiameter = 0x1A;
inline constexpr std::int16_t kTypeDimensionFirst = 0x14;
inline constexpr std::int16_t kTypeDimensionLast = 0x1A;
inline constexpr std::int16_t kTypePoint = 0x1B;
inline constexpr std::int16_t kType3dFace = 0x1C;
inline constexpr std::int16_t kTypeSolid = 0x1F;
inline constexpr std::int16_t kTypeTrace = 0x20;
inline constexpr std::int16_t kTypeShape = 0x21;
inline constexpr std::int16_t kTypeViewport = 0x22;
inline constexpr std::int16_t kTypeEllipse = 0x23;
inline constexpr std::int16_t kTypeSpline = 0x24;

inline constexpr std::int16_t kTypeRegion = 0x25;
inline constexpr std::int16_t kTypeSolid3d = 0x26;
inline constexpr std::int16_t kTypeBody = 0x27;
inline constexpr std::int16_t kTypeRay = 0x28;
inline constexpr std::int16_t kTypeXLine = 0x29;
inline constexpr std::int16_t kTypeMText = 0x2C;
inline constexpr std::int16_t kTypeLeader = 0x2D;
inline constexpr std::int16_t kTypeTolerance = 0x2E;
inline constexpr std::int16_t kTypeMLine = 0x2F;
inline constexpr std::int16_t kTypeLwPolyline = 0x4D;
inline constexpr std::int16_t kTypeHatch = 0x4E;

inline constexpr std::int16_t kTypeProxyObject = 0x1F3;

inline constexpr std::int16_t kTypeProxyEntity = 0x1F2;

inline constexpr std::int16_t kTypeTable = 530;
inline constexpr std::int16_t kTypeWipeout = 513;
inline constexpr std::int16_t kTypeMesh = 545;
inline constexpr std::int16_t kTypeMLeader = 534;

}

namespace dwg::core::objects {

using entity_type_codes_internal::kTypeText;
using entity_type_codes_internal::kTypeAttrib;
using entity_type_codes_internal::kTypeAttDef;
using entity_type_codes_internal::kTypeBlock;
using entity_type_codes_internal::kTypeEndBlk;
using entity_type_codes_internal::kTypeSeqEnd;
using entity_type_codes_internal::kTypeInsert;
using entity_type_codes_internal::kTypeMInsert;
using entity_type_codes_internal::kTypeVertex2d;
using entity_type_codes_internal::kTypeVertex3d;
using entity_type_codes_internal::kTypePolyline2d;
using entity_type_codes_internal::kTypePolyline3d;
using entity_type_codes_internal::kTypeArc;
using entity_type_codes_internal::kTypeCircle;
using entity_type_codes_internal::kTypeLine;
using entity_type_codes_internal::kTypeDimOrdinate;
using entity_type_codes_internal::kTypeDimLinear;
using entity_type_codes_internal::kTypeDimAligned;
using entity_type_codes_internal::kTypeDimAng3pt;
using entity_type_codes_internal::kTypeDimAng2ln;
using entity_type_codes_internal::kTypeDimRadius;
using entity_type_codes_internal::kTypeDimDiameter;
using entity_type_codes_internal::kTypeDimensionFirst;
using entity_type_codes_internal::kTypeDimensionLast;
using entity_type_codes_internal::kTypePoint;
using entity_type_codes_internal::kType3dFace;
using entity_type_codes_internal::kTypeSolid;
using entity_type_codes_internal::kTypeTrace;
using entity_type_codes_internal::kTypeShape;
using entity_type_codes_internal::kTypeViewport;
using entity_type_codes_internal::kTypeEllipse;
using entity_type_codes_internal::kTypeSpline;
using entity_type_codes_internal::kTypeRegion;
using entity_type_codes_internal::kTypeSolid3d;
using entity_type_codes_internal::kTypeBody;
using entity_type_codes_internal::kTypeRay;
using entity_type_codes_internal::kTypeXLine;
using entity_type_codes_internal::kTypeMText;
using entity_type_codes_internal::kTypeLeader;
using entity_type_codes_internal::kTypeTolerance;
using entity_type_codes_internal::kTypeMLine;
using entity_type_codes_internal::kTypeLwPolyline;
using entity_type_codes_internal::kTypeHatch;
using entity_type_codes_internal::kTypeProxyObject;
using entity_type_codes_internal::kTypeProxyEntity;
using entity_type_codes_internal::kTypeTable;
using entity_type_codes_internal::kTypeWipeout;
using entity_type_codes_internal::kTypeMesh;
using entity_type_codes_internal::kTypeMLeader;

}
