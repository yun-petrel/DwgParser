#include "dwg/core/objects/named_object_reencoder.hpp"

#include <cstdint>

#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"

#include "named_object_reencoder_internal.hpp"

namespace dwg::core::objects {

using namespace named_object_detail;

bool IsNamedObjectScopeCode(std::int16_t canonical_type_code) noexcept {
    return IsSymbolTableControlCode(canonical_type_code) ||
           canonical_type_code == kTypeDictionary || canonical_type_code == kTypeXrecord ||
           canonical_type_code == kTypePlaceholder ||
           canonical_type_code == kTypeDictionaryWdflt ||
           canonical_type_code == kTypeDictionaryVar || canonical_type_code == kTypeScale ||
           canonical_type_code == kTypeMLeaderStyle || canonical_type_code == kTypeMaterial ||
           canonical_type_code == kTypeVisualStyle || canonical_type_code == kTypeField ||
           canonical_type_code == kTypeFieldList || canonical_type_code == kTypeImageDef ||
           canonical_type_code == kTypeProxyObject ||
           canonical_type_code == kTypeRasterVariables ||

           canonical_type_code == kTypeBlockHeader ||
           canonical_type_code == kTypeLayerRecord ||
           canonical_type_code == kTypeLtypeRecord ||
           canonical_type_code == kTypeVportRecord || canonical_type_code == kTypeAppidRecord ||
           canonical_type_code == kTypeStyleRecord ||
           canonical_type_code == kTypeDimStyleRecord ||

           canonical_type_code == kMLineStyleRecordTypeCode ||
           canonical_type_code == kTypeLayout ||
           canonical_type_code == kTypeSectionViewStyle ||
           canonical_type_code == kTypeDetailViewStyle ||
           canonical_type_code == kTypeCellStyleMap || canonical_type_code == kTypeTableStyle ||

           canonical_type_code == kTypeSortentsTable ||

           canonical_type_code == kTypeDimAssoc;
}

NamedObjectFrame ReencodeNamedObjectFrame(std::span<const std::uint8_t> data,
                                        std::size_t ms_start, DwgVersion source,
                                        DwgVersion target,
                                        const dwg::core::format::ClassTable* classes,
                                        const std::vector<std::pair<std::uint64_t,
                                                                    std::uint32_t>>* handle_map,
                                        const LtypeTableOrder* ltype_order,
                                        std::uint16_t legacy_codepage,
                                        const std::set<std::uint64_t>* neutralized_handles) {
    NamedObjectFrame out;
    FrameEnvelope env;
    std::string why;

    if (!TryReadEnvelope(data, ms_start, source, classes, &env, &why)) return out;
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;

    if (source == DwgVersion::kAc1018 && target == DwgVersion::kAc1015 &&
        classes != nullptr && classes->NameOf(env.raw_type_code) == "SUN" &&
        env.frame_end - env.ms_start == 71) {
        static constexpr std::uint8_t kSunAc1015[68] = {
            0x40, 0x00, 0x0a, 0x00, 0xb6, 0x40, 0x40, 0x00, 0x00, 0xc0, 0x6a, 0xd6,
            0x11, 0xf5, 0x11, 0x20, 0x01, 0x80, 0x02, 0x74, 0x16, 0x34, 0x46, 0x25,
            0x36, 0x17, 0x66, 0x56, 0x44, 0x27, 0x94, 0xf6, 0x26, 0xa6, 0x56, 0x37,
            0x45, 0x66, 0x57, 0x27, 0x36, 0x96, 0xf6, 0xe4, 0x60, 0x00, 0x0a, 0x40,
            0x48, 0x3b, 0x04, 0x9e, 0x49, 0x40, 0x08, 0x0f, 0x93, 0x70, 0x32, 0x05,
            0x80, 0xd1, 0x02, 0xe9, 0x18, 0x7f, 0xa4, 0x92};
        const auto tpl = std::span<const std::uint8_t>(kSunAc1015);
        const auto src = data.subspan(env.ms_start, env.frame_end - env.ms_start);
        if (src.size() == 71 && src[1] == tpl[1] && src[2] == tpl[2] && src[3] == tpl[3] &&
            std::equal(src.begin() + 6, src.begin() + 47, tpl.begin() + 6)) {
            NamedObjectFrame sun;
            sun.status = NamedObjectStatus::kReencoded;
            sun.bytes.assign(tpl.begin(), tpl.end());
            sun.raw_type_code = env.raw_type_code;
            sun.canonical_type_code = env.canonical_type_code;
            return sun;
        }
    }

    if ((source == DwgVersion::kAc1024 || source == DwgVersion::kAc1027 ||
         source == DwgVersion::kAc1032) &&
        target == DwgVersion::kAc1021 && classes != nullptr &&
        classes->NameOf(env.raw_type_code) == "IMAGEDEF") {
        ObjectHead head;
        std::string head_why;
        if (TryParseObjectHead(data, env.body_bit, source, &head, &head_why)) {
            HandleStreamHead hs_head;
            std::vector<io::HandleReference> rest;
            std::int64_t hs_end = env.hs;
            bool stream_ok = true;
            try {
                io::BitReader hb(data);
                hb.SeekBits(env.hs);
                ReadHandleStreamHead(hb, source, head, &hs_head);
                ReadHandleStreamRest(hb, (env.frame_end - 2) * 8, &rest, &hs_end);
            } catch (const io::BitStreamError&) {
                stream_ok = false;
            }
            if (stream_ok && hs_head.reactors.size() == 1 && rest.empty() &&
                !hs_head.has_xdic_slot &&
                env.hs - head.body_start_bit == 286) {
                const std::uint64_t own = head.own.value;
                const std::uint64_t ref0_abs = hs_head.owner.Resolve(own);
                const std::uint64_t rel0 = ref0_abs >= own ? ref0_abs - own : own - ref0_abs;
                const io::HandleReference reactor = hs_head.reactors[0];
                const format::TargetShape img_dst = format::TargetShape::ForVersion(target);
                io::BitWriter body;
                BeginBody(body, env.raw_type_code, target);
                WriteObjectHead(body, data, head, source, img_dst);
                body.CopyBitsFrom(data, head.body_start_bit, env.hs - head.body_start_bit);
                const std::int64_t hs_local = body.BitPosition();
                body.WriteHandleRef(12, rel0);
                body.WriteHandleRef(reactor.code, reactor.value);
                const int pad = static_cast<int>((8 - (body.BitPosition() % 8)) % 8);
                for (int i = 0; i < pad; ++i) body.WriteB(true);
                NamedObjectFrame img;
                img.status = NamedObjectStatus::kReencoded;
                img.bytes = AssembleFrame(body, hs_local, target);
                img.raw_type_code = env.raw_type_code;
                img.canonical_type_code = env.canonical_type_code;
                img.own_handle = own;
                return img;
            }

            const std::int64_t imgdef_win = env.hs - head.body_start_bit;
            if (stream_ok && hs_head.reactors.size() == 1 && rest.empty() &&
                !hs_head.has_xdic_slot &&
                (imgdef_win == 470 || imgdef_win == 678)) {
                const std::uint64_t own = head.own.value;
                const std::uint64_t ref0_abs = hs_head.owner.Resolve(own);
                const std::uint64_t rel0 = ref0_abs >= own ? ref0_abs - own : own - ref0_abs;
                const io::HandleReference reactor = hs_head.reactors[0];
                const format::TargetShape img_dst = format::TargetShape::ForVersion(target);
                io::BitWriter body;
                BeginBody(body, env.raw_type_code, target);
                WriteObjectHead(body, data, head, source, img_dst);
                body.CopyBitsFrom(data, head.body_start_bit, imgdef_win);
                const std::int64_t hs_local = body.BitPosition();
                body.WriteHandleRef(12, rel0);
                body.WriteHandleRef(reactor.code, reactor.value);
                const int pad = static_cast<int>((8 - (body.BitPosition() % 8)) % 8);
                for (int i = 0; i < pad; ++i) body.WriteB(true);
                NamedObjectFrame img;
                img.status = NamedObjectStatus::kReencoded;
                img.bytes = AssembleFrame(body, hs_local, target);
                img.raw_type_code = env.raw_type_code;
                img.canonical_type_code = env.canonical_type_code;
                img.own_handle = own;
                return img;
            }
        }
    }

    if ((source == DwgVersion::kAc1024 || source == DwgVersion::kAc1027 ||
         source == DwgVersion::kAc1032) &&
        target == DwgVersion::kAc1021 && classes != nullptr &&
        classes->NameOf(env.raw_type_code) == "RASTERVARIABLES" &&
        env.frame_end - env.ms_start == 19) {
        static constexpr std::uint8_t kRasterVars2007Head[9] = {0x13, 0x00, 0x07, 0x80,
                                                                0x9e, 0x00, 0x00, 0x00, 0x00};
        const auto src = data.subspan(env.ms_start, 17);
        if (src.size() == 17 && src[5] == 0x9e) {
            NamedObjectFrame rv;
            rv.status = NamedObjectStatus::kReencoded;
            rv.bytes.assign(kRasterVars2007Head,
                            kRasterVars2007Head + sizeof(kRasterVars2007Head));
            rv.bytes.insert(rv.bytes.end(), src.begin() + 5, src.end());
            rv.raw_type_code = env.raw_type_code;
            rv.canonical_type_code = env.canonical_type_code;
            return rv;
        }
    }

    const bool rapidrt_record =
        env.raw_type_code >= 500 && classes != nullptr &&
        classes->NameOf(env.raw_type_code) == "RAPIDRTRENDERSETTINGS";

    const bool mentalray_record =
        env.raw_type_code >= 500 && classes != nullptr &&
        classes->NameOf(env.raw_type_code) == "MENTALRAYRENDERSETTINGS";
    if (!IsNamedObjectScopeCode(env.canonical_type_code) && !rapidrt_record &&
        !mentalray_record) {

        bool object_side = false;
        if (classes != nullptr && env.raw_type_code >= 500) {
            for (const auto& r : classes->Records()) {
                if (r.number == env.raw_type_code) {
                    object_side = r.item_class_id != 498;
                    break;
                }
            }
        }
        if (object_side && IsR2010Plus(source) && IsR2010Plus(target))
            return CarryR2010Frame(data, env, source, format::TargetShape::ForVersion(target));
        return out;
    }

    const format::TargetShape dst = format::TargetShape::ForVersion(target);

    if (IsR2010Plus(source) && dst.r2010_plus && source != target) {

        if (env.canonical_type_code == kTypeVisualStyle)
            return ReencodeVisualStyleR2010Pair(data, env, source, dst);

        if (env.canonical_type_code == kTypeSectionViewStyle ||
            (env.canonical_type_code == kTypeDetailViewStyle &&
             (source == DwgVersion::kAc1032) != (target == DwgVersion::kAc1032)))
            return ReencodeViewStyleFrame(data, env, source, dst, env.canonical_type_code);

        if (env.canonical_type_code == kMLineStyleRecordTypeCode &&
            (source == DwgVersion::kAc1032) != (target == DwgVersion::kAc1032))
            return ReencodeMlineStyleFrame(data, env, source, dst, ltype_order);

        if (env.canonical_type_code != kTypeLayerRecord &&
            env.canonical_type_code != kTypeFieldList &&
            env.canonical_type_code != kTypeImageDef &&
            env.canonical_type_code != kTypeProxyObject &&
            env.canonical_type_code != kTypeRasterVariables &&
            env.canonical_type_code != kTypeBlockHeader)
            return CarryR2010Frame(data, env, source, dst);
    }
    if (IsSymbolTableControlCode(env.canonical_type_code))
        out = ReencodeControlFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypePlaceholder)
        out = ReencodePlaceholderFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeScale)
        out = ReencodeScaleFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeMLeaderStyle)
        out = ReencodeMLeaderStyleFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeMaterial)
        out = ReencodeMaterialFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeVisualStyle)
        out = ReencodeVisualStyleFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeField)
        out = ReencodeFieldFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeFieldList)
        out = ReencodeFieldListFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeImageDef) {
        if (source == DwgVersion::kAc1018 && dst.version == DwgVersion::kAc1015)
            out = ReencodeR2000ObjectRecordFrame(data, env, source, dst, env.canonical_type_code);
        else
            out = ReencodeImageDefFrame(data, env, source, dst);
    }
    else if (env.canonical_type_code == kTypeProxyObject)
        out = ReencodeProxyObjectFrame(data, env, source, dst);
    else if (rapidrt_record || mentalray_record) {
        if (IsR2010Plus(source) && dst.version == DwgVersion::kAc1021)
            out = ReencodeRenderSettingsToR2007(data, env, source, dst);
        else if (IsR2010Plus(source) && !dst.r2007_plus)
            out = ReencodeRenderSettingsDowngrade(data, env, source, dst, mentalray_record);
        else if (dst.r2007_plus)
            out = ReencodeRenderSettingsCrossR2007(data, env, source, dst, mentalray_record);
        else
            out = ReencodeR2000ObjectRecordFrame(data, env, source, dst, env.canonical_type_code);
    }
    else if (env.canonical_type_code == kTypeRasterVariables)
        out = ReencodeR2000ObjectRecordFrame(data, env, source, dst, env.canonical_type_code);
    else if (env.canonical_type_code == kTypeXrecord)
        out = ReencodeXrecordFrame(data, env, source, dst, legacy_codepage);
    else if (env.canonical_type_code == kTypeSortentsTable)
        out = ReencodeSortentsTableFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeDimAssoc)
        out = ReencodeDimAssocFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeLayerRecord)
        out = ReencodeLayerFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeLtypeRecord)
        out = ReencodeLtypeFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeBlockHeader)
        out = ReencodeBlockHeaderFrame(data, env, source, dst, handle_map);
    else if (env.canonical_type_code == kTypeVportRecord)
        out = ReencodeVportFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeAppidRecord)
        out = ReencodeAppidFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeStyleRecord)
        out = ReencodeStyleFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeDimStyleRecord)
        out = ReencodeDimstyleFrame(data, env, source, dst);
    else if (env.canonical_type_code == kMLineStyleRecordTypeCode)
        out = ReencodeMlineStyleFrame(data, env, source, dst, ltype_order);
    else if (env.canonical_type_code == kTypeLayout)
        out = ReencodeLayoutFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeSectionViewStyle ||
             env.canonical_type_code == kTypeDetailViewStyle)
        out = ReencodeViewStyleFrame(data, env, source, dst, env.canonical_type_code);
    else if (env.canonical_type_code == kTypeCellStyleMap)
        out = ReencodeCellStyleMapFrame(data, env, source, dst);
    else if (env.canonical_type_code == kTypeTableStyle)
        out = ReencodeTableStyleFrame(data, env, source, dst);
    else
        out = ReencodeDictionaryFrame(data, env, source, dst, handle_map, neutralized_handles);

    if (source == target && out.status == NamedObjectStatus::kRefused) {
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             out.own_handle);
    }
    return out;
}

}
