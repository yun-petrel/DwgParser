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
#include <set>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/named_object_reencoder.hpp"
#include "dwg/core/objects/object_head_writer.hpp"

namespace dwg::core::objects::named_object_detail {

constexpr std::int64_t kMaxControlEntries = 1000000;
constexpr std::int64_t kMaxDictionaryItems = 1000000;

constexpr std::int16_t kTypeDictionary = 0x2A;
constexpr std::int16_t kTypeXrecord = 0x4F;
constexpr std::int16_t kTypeSortentsTable = 517;
constexpr std::int16_t kTypeDimAssoc = 518;
constexpr std::int16_t kTypePlaceholder = 0x50;
constexpr std::int16_t kTypeDictionaryWdflt = 500;
constexpr std::int16_t kTypeDictionaryVar = 503;
constexpr std::int16_t kTypeTableStyle = 504;
constexpr std::int16_t kTypeScale = 506;
constexpr std::int16_t kTypeMLeaderStyle = 507;
constexpr std::int16_t kTypeMaterial = 508;
constexpr std::int16_t kTypeVisualStyle = 509;
constexpr std::int16_t kTypeField = 568;
constexpr std::int16_t kTypeFieldList = 527;
constexpr std::int16_t kTypeImageDef = 543;
constexpr std::int16_t kTypeProxyObject = 499;
constexpr std::int16_t kTypeRapidRt = 534;
constexpr std::int16_t kTypeRasterVariables = 542;

constexpr std::int16_t kTypeBlockHeader = 0x31;
constexpr std::int16_t kTypeLayerRecord = 0x33;
constexpr std::int16_t kTypeLtypeRecord = 0x39;
constexpr std::int16_t kTypeVportRecord = 0x41;
constexpr std::int16_t kTypeAppidRecord = 0x43;
constexpr std::int16_t kTypeStyleRecord = 0x35;
constexpr std::int16_t kTypeDimStyleRecord = 0x45;
constexpr std::int16_t kTypeLayout = 0x52;
constexpr std::int16_t kTypeSectionViewStyle = 510;
constexpr std::int16_t kTypeDetailViewStyle = 511;
constexpr std::int16_t kTypeCellStyleMap = 512;

struct FrameEnvelope {
    std::size_t ms_start = 0;
    std::size_t ms_consumed = 0;
    std::uint32_t ms_size = 0;
    std::int16_t raw_type_code = 0;
    std::int16_t canonical_type_code = 0;
    std::int64_t body_bit = 0;
    std::int64_t hs = 0;
    std::int64_t frame_end = 0;
};

bool TryReadEnvelope(std::span<const std::uint8_t> data, std::size_t ms_start,
                     DwgVersion source, const format::ClassTable* classes, FrameEnvelope* out,
                     std::string* why);

std::vector<std::uint8_t> AssembleFrame(io::BitWriter& body, std::int64_t hs_local,
                                        DwgVersion target);

void BeginBody(io::BitWriter& body, std::int16_t raw_type, DwgVersion target);

NamedObjectFrame IdentityFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                               std::int16_t raw, std::int16_t canon, std::uint64_t own);

NamedObjectFrame Refuse(std::int16_t raw, std::int16_t canon, const ObjectHead& head,
                        std::string why);

struct HandleStreamHead {
    io::HandleReference owner;
    std::vector<io::HandleReference> reactors;
    io::HandleReference xdic;
    bool has_xdic_slot = false;
};

bool ReadHandleStreamHead(io::BitReader& hb, DwgVersion source, const ObjectHead& head,
                          HandleStreamHead* out);

void WriteHandleStreamHead(io::BitWriter& body, const HandleStreamHead& head,
                           const ObjectHead& object_head, const format::TargetShape& dst);

bool TryLocateStringAreaStart(std::span<const std::uint8_t> data, std::int64_t hs,
                              std::int64_t body_start_bit, std::int64_t* out_start,
                              std::string* why);

NamedObjectFrame ReencodeVisualStyleViaStringRegion(std::span<const std::uint8_t> data,
                                                    const FrameEnvelope& env, DwgVersion source,
                                                    const format::TargetShape& dst);

NamedObjectFrame ReencodeVisualStyleR2010Pair(std::span<const std::uint8_t> data,
                                             const FrameEnvelope& env, DwgVersion source,
                                             const format::TargetShape& dst);

void WriteVisualStyleR2013bBlock(io::BitWriter& body, const std::string& description);

inline constexpr char kVisualStyleStrokes[] = "strokes_ogs.tif";

NamedObjectFrame ReencodeCellStyleMapCrossR2007(std::span<const std::uint8_t> data,
                                                const FrameEnvelope& env, DwgVersion source,
                                                const format::TargetShape& dst,
                                                const ObjectHead& head);

NamedObjectFrame ReencodeTableStyleCrossR2007(std::span<const std::uint8_t> data,
                                              const FrameEnvelope& env, DwgVersion source,
                                              const format::TargetShape& dst,
                                              const ObjectHead& head);

NamedObjectFrame ReencodeTableStyleDowngrade(std::span<const std::uint8_t> data,
                                             const FrameEnvelope& env, DwgVersion source,
                                             const format::TargetShape& dst,
                                             const ObjectHead& head);

NamedObjectFrame CarryR2010Frame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                                 DwgVersion source, const format::TargetShape& dst);

void CopyTailPadding(io::BitWriter& body, std::span<const std::uint8_t> data,
                     std::int64_t from_bit, const FrameEnvelope& env, bool same_version);

struct CmcSlot {
    std::int64_t start_bit = 0;
    std::int64_t end_bit = 0;
    std::int32_t index = 0;
    std::uint32_t rgb = 0;
    std::uint8_t flag = 0;
    bool has_name_strings = false;
};

CmcSlot ReadCmcSlot(io::BitReader& br, bool bare);

std::uint32_t CmcRgbForBareIndex(std::int32_t index) noexcept;

std::int32_t BareIndexForCmc(const CmcSlot& c) noexcept;

bool EmitFamilyData(io::BitWriter& body, std::span<const std::uint8_t> data,
                    std::int64_t data_start, std::int64_t data_end,
                    const std::vector<CmcSlot>& cmcs, bool src_bare, bool dst_bare,
                    std::string* why);

bool ReadHandleStreamTail(std::span<const std::uint8_t> data, std::int64_t hs,
                          DwgVersion source, const ObjectHead& head, int trailing_count,
                          HandleStreamHead* out_head,
                          std::vector<io::HandleReference>* out_trailing,
                          std::int64_t* src_end, std::string* why);

bool ReadHandleStreamRest(io::BitReader& hb, std::int64_t crc_bit,
                          std::vector<io::HandleReference>* out, std::int64_t* end_bit);

bool WalkBlockMemberChain(std::span<const std::uint8_t> objects,
                          const std::vector<std::pair<std::uint64_t, std::uint32_t>>& handle_map,
                          std::uint64_t header_handle, std::string_view header_name,
                          std::uint64_t first, std::uint64_t last,
                          std::vector<std::uint64_t>* members, std::string* why);

bool TvInlineFits(const std::string& s);
bool TuCentralFits(const std::string& s);

NamedObjectFrame ReencodeControlFrame(std::span<const std::uint8_t> data,
                                      const FrameEnvelope& env, DwgVersion source,
                                      const format::TargetShape& dst);
NamedObjectFrame ReencodeScaleFrame(std::span<const std::uint8_t> data,
                                    const FrameEnvelope& env, DwgVersion source,
                                    const format::TargetShape& dst);
NamedObjectFrame ReencodeMLeaderStyleFrame(std::span<const std::uint8_t> data,
                                           const FrameEnvelope& env, DwgVersion source,
                                           const format::TargetShape& dst);
NamedObjectFrame ReencodeMaterialFrame(std::span<const std::uint8_t> data,
                                       const FrameEnvelope& env, DwgVersion source,
                                       const format::TargetShape& dst);
NamedObjectFrame ReencodeVisualStyleFrame(std::span<const std::uint8_t> data,
                                          const FrameEnvelope& env, DwgVersion source,
                                          const format::TargetShape& dst);
NamedObjectFrame ReencodeFieldFrame(std::span<const std::uint8_t> data,
                                    const FrameEnvelope& env, DwgVersion source,
                                    const format::TargetShape& dst);

NamedObjectFrame ReencodeFieldListFrame(std::span<const std::uint8_t> data,
                                        const FrameEnvelope& env, DwgVersion source,
                                        const format::TargetShape& dst);

NamedObjectFrame ReencodeProxyObjectFrame(std::span<const std::uint8_t> data,
                                        const FrameEnvelope& env, DwgVersion source,
                                        const format::TargetShape& dst);

NamedObjectFrame ReencodeR2000ObjectRecordFrame(std::span<const std::uint8_t> data,
                                                 const FrameEnvelope& env, DwgVersion source,
                                                 const format::TargetShape& dst,
                                                 std::int16_t canonical_type);

NamedObjectFrame ReencodeImageDefFrame(std::span<const std::uint8_t> data,
                                      const FrameEnvelope& env, DwgVersion source,
                                      const format::TargetShape& dst);

NamedObjectFrame ReencodeImageDefCrossR2007(std::span<const std::uint8_t> data,
                                            const FrameEnvelope& env, DwgVersion source,
                                            const format::TargetShape& dst,
                                            const ObjectHead& head);

NamedObjectFrame ReencodeImageDefToPre2007(std::span<const std::uint8_t> data,
                                           const FrameEnvelope& env, DwgVersion source,
                                           const format::TargetShape& dst,
                                           const ObjectHead& head);

NamedObjectFrame ReencodeRenderSettingsCrossR2007(std::span<const std::uint8_t> data,
                                                  const FrameEnvelope& env, DwgVersion source,
                                                  const format::TargetShape& dst, bool mentalray);

NamedObjectFrame ReencodeRenderSettingsToR2007(std::span<const std::uint8_t> data,
                                               const FrameEnvelope& env, DwgVersion source,
                                               const format::TargetShape& dst);

NamedObjectFrame ReencodeRenderSettingsDowngrade(std::span<const std::uint8_t> data,
                                                  const FrameEnvelope& env, DwgVersion source,
                                                  const format::TargetShape& dst, bool mentalray);
NamedObjectFrame ReencodeDictionaryFrame(
    std::span<const std::uint8_t> data, const FrameEnvelope& env, DwgVersion source,
    const format::TargetShape& dst,
    const std::vector<std::pair<std::uint64_t, std::uint32_t>>* handle_map = nullptr,

    const std::set<std::uint64_t>* neutralized_handles = nullptr);
NamedObjectFrame ReencodePlaceholderFrame(std::span<const std::uint8_t> data,
                                          const FrameEnvelope& env, DwgVersion source,
                                          const format::TargetShape& dst);

NamedObjectFrame ReencodeXrecordFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                                      DwgVersion source, const format::TargetShape& dst,
                                      std::uint16_t legacy_codepage = 0);

NamedObjectFrame ReencodeSortentsTableFrame(std::span<const std::uint8_t> data,
                                            const FrameEnvelope& env, DwgVersion source,
                                            const format::TargetShape& dst);

NamedObjectFrame ReencodeDimAssocFrame(std::span<const std::uint8_t> data,
                                       const FrameEnvelope& env, DwgVersion source,
                                       const format::TargetShape& dst);
NamedObjectFrame ReencodeLayerFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                                    DwgVersion source, const format::TargetShape& dst);
NamedObjectFrame ReencodeLtypeFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                                    DwgVersion source, const format::TargetShape& dst);
NamedObjectFrame ReencodeBlockHeaderFrame(std::span<const std::uint8_t> data,
                                          const FrameEnvelope& env, DwgVersion source,
                                          const format::TargetShape& dst,
                                          const std::vector<std::pair<std::uint64_t,
                                                                      std::uint32_t>>*
                                              handle_map = nullptr);
NamedObjectFrame ReencodeVportFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                                    DwgVersion source, const format::TargetShape& dst);

NamedObjectFrame ReencodeVportCrossR2007(std::span<const std::uint8_t> data,
                                         const FrameEnvelope& env, DwgVersion source,
                                         const format::TargetShape& dst,
                                         const ObjectHead& head);

NamedObjectFrame ReencodeMaterialCrossR2007(std::span<const std::uint8_t> data,
                                            const FrameEnvelope& env, DwgVersion source,
                                            const format::TargetShape& dst,
                                            const ObjectHead& head);

NamedObjectFrame ReencodeMLeaderStyleCrossR2007(std::span<const std::uint8_t> data,
                                                const FrameEnvelope& env, DwgVersion source,
                                                const format::TargetShape& dst,
                                                const ObjectHead& head);

NamedObjectFrame ReencodeSectionViewStyleCrossR2007(std::span<const std::uint8_t> data,
                                                    const FrameEnvelope& env,
                                                    DwgVersion source,
                                                    const format::TargetShape& dst,
                                                    const ObjectHead& head);
NamedObjectFrame ReencodeAppidFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                                    DwgVersion source, const format::TargetShape& dst);
NamedObjectFrame ReencodeStyleFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                                    DwgVersion source, const format::TargetShape& dst);
NamedObjectFrame ReencodeDimstyleFrame(std::span<const std::uint8_t> data,
                                       const FrameEnvelope& env, DwgVersion source,
                                       const format::TargetShape& dst);

NamedObjectFrame ReencodeMlineStyleFrame(std::span<const std::uint8_t> data,
                                         const FrameEnvelope& env, DwgVersion source,
                                         const format::TargetShape& dst,
                                         const LtypeTableOrder* ltype_order = nullptr);
NamedObjectFrame ReencodeLayoutFrame(std::span<const std::uint8_t> data, const FrameEnvelope& env,
                                     DwgVersion source, const format::TargetShape& dst);
NamedObjectFrame ReencodeViewStyleFrame(std::span<const std::uint8_t> data,
                                        const FrameEnvelope& env, DwgVersion source,
                                        const format::TargetShape& dst, std::int16_t code);

NamedObjectFrame ReencodeDetailViewStyleCrossR2007(std::span<const std::uint8_t> data,
                                                   const FrameEnvelope& env, DwgVersion source,
                                                   const format::TargetShape& dst,
                                                   const ObjectHead& head);
NamedObjectFrame ReencodeCellStyleMapFrame(std::span<const std::uint8_t> data,
                                           const FrameEnvelope& env, DwgVersion source,
                                           const format::TargetShape& dst);
NamedObjectFrame ReencodeTableStyleFrame(std::span<const std::uint8_t> data,
                                         const FrameEnvelope& env, DwgVersion source,
                                         const format::TargetShape& dst);

}
