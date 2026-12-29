#include "entity_reader_dispatch.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/version.hpp"
#include "entity_reader_families.hpp"

namespace dwg::core::objects {

DecodeOutcome EntityReader::DispatchCompanion(std::int16_t type_code, io::BitReader& br,
                                              std::uint64_t handle, const ObjectFrame& frame,
                                              std::span<const std::uint8_t> data,
                                              std::uint32_t bitsize,
                                              Diagnostics& diags) const {
    DecodeOutcome out;

    std::uint32_t bitsize_local = bitsize;
    std::size_t obj_start = frame.BodyStart();
    const std::int64_t hs_start = HandleStreamStartBit(data, frame, IsR2010Plus(version_),
                                                       bitsize, &obj_start, &bitsize_local);
    const std::int64_t frame_end_bits = static_cast<std::int64_t>(frame.BodyEnd()) * 8;

    std::uint64_t owner_handle = 0;
    try {
        io::BitReader oh(data);
        oh.SeekBits(hs_start);
        owner_handle = oh.ReadHandle().Resolve(handle);
    } catch (const io::BitStreamError&) {
        owner_handle = 0;
    }
    std::int64_t string_area_start = -1;
    if (IsR2007Plus(version_)) {
        io::BitReader probe(data, 0);
        if (families::LocateStringArea(data, obj_start, bitsize_local, &probe))
            string_area_start = probe.BitPosition();
    }

    io::BitReader string_stream{data};
    if ((type_code == kTypeTableContent || type_code == kTypeScale ||
         type_code == kTypeDictionaryVar || type_code == kTypeDictionary ||
         type_code == kTypeDictionaryWdflt || type_code == kTypeTableStyle ||
         type_code == kTypeMLeaderObjectContextData ||
         (type_code == kTypeDimAssoc && IsR2007Plus(version_))) &&
        string_area_start >= 0) {
        string_stream.SeekBits(string_area_start);
        string_stream.SetStringMode(io::StringMode::kTu);
        br.AttachStringStream(&string_stream);
    }
    switch (type_code) {
        case kTypeMLeaderObjectContextData: {

            out.non_entity_object = true;
            out.non_entity_name = "MLEADEROBJECTCONTEXTDATA";
            auto cap = TryDecodeMLeaderObjectContextData(
                data, version_, frame.TypeEndBit(), hs_start,
                static_cast<std::int64_t>(frame.BodyStart()) * 8, frame_end_bits, handle,
                legacy_codepage_);
            if (cap.captured) {
                out.mleader_context_capture = std::move(cap);
            } else {
                diags.Info("h=0x" + std::to_string(handle) + " MLCTX 捕获失败（保持具名拒收）: " +
                           cap.fail_reason);
            }
            break;
        }
        case kTypeTableContent:
            out = TakeFamily(
                families::ReadTableContent(br, version_, handle, string_area_start,
                                           static_cast<std::int64_t>(obj_start), hs_start,
                                           frame_end_bits),
                type_code, handle, diags);
            break;
        case kTypeTableGeometry:
            out = TakeFamily(families::ReadTableGeometry(br, version_, handle, hs_start),
                              type_code, handle, diags);
            break;
        case kTypeDimAssoc:
            out = TakeFamily(
                families::ReadDimAssoc(br, version_, handle, string_area_start, hs_start,
                                       CentralFooterStart(data, hs_start), frame_end_bits),
                type_code, handle, diags);
            break;
        case kTypeScale:
            out = TakeFamily(
                families::ReadScale(br, version_, handle, string_area_start, hs_start),
                type_code, handle, diags);
            break;
        case kTypeTableStyle:
            out = TakeFamily(
                families::ReadTableStyle(br, version_, handle, string_area_start, hs_start),
                type_code, handle, diags);
            break;
        case kTypeMLeaderStyle:
            out = TakeFamily(
                families::ReadMLeaderStyle(br, version_, handle, string_area_start, hs_start,
                                           frame_end_bits),
                type_code, handle, diags);
            break;
        case kTypeMaterial:
            out = TakeFamily(
                families::ReadMaterial(br, version_, handle, string_area_start, hs_start),
                type_code, handle, diags);
            break;
        case kTypeCellStyleMap:
            out = TakeFamily(
                families::ReadCellStyleMap(br, version_, handle, string_area_start, hs_start,
                                           frame_end_bits),
                type_code, handle, diags);
            break;
        case kTypeSectionViewStyle:
            out = TakeFamily(
                families::ReadSectionViewStyle(br, version_, handle, string_area_start,
                                               hs_start),
                type_code, handle, diags);
            break;
        case kTypeDetailViewStyle:
            out = TakeFamily(
                families::ReadDetailViewStyle(br, version_, handle, string_area_start,
                                              hs_start),
                type_code, handle, diags);
            break;
        case kTypeVisualStyle:
            out = TakeFamily(families::ReadVisualStyle(br, version_, handle, string_area_start,
                                                        hs_start, frame_end_bits),
                              type_code, handle, diags);
            break;
        case kTypeSortentsTable:
            out = TakeFamily(
                families::ReadSortentsTable(br, version_, handle, hs_start, frame_end_bits),
                type_code, handle, diags);
            break;
        case kTypeDictionaryVar:
            out = TakeFamily(families::ReadDictionaryVar(br, version_, handle,
                                                          string_area_start, hs_start),
                              type_code, handle, diags);
            break;
        case kTypeDictionary:
            out = TakeFamily(families::ReadDictionary(br, version_, handle, string_area_start,
                                                       hs_start, frame_end_bits),
                              type_code, handle, diags);
            break;
        case kTypePlaceholder:
            out = TakeFamily(families::ReadPlaceholder(br, version_, handle, hs_start),
                              type_code, handle, diags);
            break;
        case kTypeXrecord:
            out = TakeFamily(families::ReadXrecord(br, version_, handle, hs_start,
                                                    frame_end_bits),
                              type_code, handle, diags);
            break;
        case kTypeDictionaryWdflt:
            out = TakeFamily(families::ReadDictionaryWdflt(br, version_, handle,
                                                            string_area_start, hs_start,
                                                            frame_end_bits),
                              type_code, handle, diags);
            break;
        default:
            out.reject_reason = "未知对象侧记录（type_code=" + std::to_string(type_code) + "）";
            return out;
    }

    if (out.entity != nullptr) out.entity->SetOwnerHandle(owner_handle);
    return out;
}

}
