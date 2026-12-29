#include "dwg/core/objects/reader/entity_reader.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/model/aci_palette.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/version.hpp"

#include "entity_reader_families.hpp"

namespace dwg::core::objects {

namespace {

std::int64_t SymbolTableHandleStreamStartBit(std::span<const std::uint8_t> data,
                                             const ObjectFrame& frame, const bool is_r2010_plus,
                                             const std::uint32_t bitsize_in,
                                             std::size_t* obj_start_out = nullptr,
                                             std::uint32_t* bitsize_out = nullptr) {
    std::size_t obj_start = frame.BodyStart();
    std::uint32_t bitsize = bitsize_in;
    if (is_r2010_plus) {
        io::BitReader hb(data, frame.BodyStart());
        const std::uint64_t handlestream = hb.ReadUMC();
        obj_start = hb.BytePosition();
        const std::uint64_t declared_bits =
            static_cast<std::uint64_t>(frame.BodyEnd() > obj_start ? frame.BodyEnd() - obj_start
                                                                   : 0) * 8;
        const std::uint64_t bits =
            handlestream <= declared_bits ? declared_bits - handlestream : 0;
        bitsize = static_cast<std::uint32_t>(bits < declared_bits ? bits : declared_bits);
    }
    if (obj_start_out != nullptr) *obj_start_out = obj_start;
    if (bitsize_out != nullptr) *bitsize_out = bitsize;
    return static_cast<std::int64_t>(obj_start) * 8 + static_cast<std::int64_t>(bitsize);
}

DecodeOutcome TakeTableObject(std::unique_ptr<Entity> e, std::uint64_t handle) {
    DecodeOutcome out;
    if (!e) {
        out.reject_reason = "符号表对象解不动（h=0x" + std::to_string(handle) + "）";
        return out;
    }
    e->ClearModelEdited();
    out.entity = std::move(e);
    return out;
}

std::int32_t ReadCmcColor(io::BitReader& br, std::uint32_t& true_color, bool& landed) {
    (void)br.ReadBS();
    true_color = static_cast<std::uint32_t>(br.ReadBL());
    const std::uint8_t flag = br.ReadRC();
    if (flag < 4) {
        if ((flag & 1) != 0) (void)br.ReadTV();
        if ((flag & 2) != 0) (void)br.ReadTV();
    }
    landed = false;
    const std::uint32_t payload = true_color & 0xFFFFFF;
    const std::uint32_t method = (true_color >> 24) & 0xFF;
    if (method == aci_palette::kCmcTrueColor && payload != 0 && payload != 0xFFFFFF) {
        const int aci = aci_palette::FromPackedRgb(payload);
        if (aci > 0 && aci < aci_palette::kCount) {
            landed = true;
            return aci;
        }
        return 0;
    }
    if (method == aci_palette::kCmcByAci && payload >= 1 && payload <= 255) {
        landed = true;
        return static_cast<std::int32_t>(payload);
    }
    return 0;
}

std::unique_ptr<Entity> WalkSymbolTableControl(io::BitReader& br, const DwgVersion version,
                                               const std::uint64_t handle,
                                               const std::int16_t type_code, const std::int64_t hs,
                                               const std::int64_t frame_end_bits) {
    const auto kind = SymbolTableKindOfControl(type_code);
    if (!kind) return nullptr;
    auto obj = std::make_unique<SymbolTableControlObject>(handle, *kind, type_code);

    const bool has_xdic_bit = IsR2004Plus(version);
    (void)br.ReadHandle();
    if (!families::SkipEed(br)) return nullptr;
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) return nullptr;
    bool xdic_missing = false;
    if (has_xdic_bit) xdic_missing = br.ReadB();
    if (version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032) (void)br.ReadB();
    const std::int64_t num_entries = br.ReadBL();
    if (num_entries < 0 || num_entries > 1'000'000) return nullptr;
    std::int32_t more = -1;
    if (type_code == 0x44) more = br.ReadRC();
    const bool has_strings = IsR2007Plus(version) ? br.ReadB() : false;

    obj->SetDeclaredEntries(num_entries);
    obj->SetNumMoreHandles(more);
    obj->SetHasStrings(has_strings);
    obj->SetClosed(br.BitPosition() == hs);

    if (num_entries > 65'536) return nullptr;
    io::BitReader hb(br.Data());
    hb.SeekBits(hs);
    (void)hb.ReadHandle();
    for (std::int64_t i = 0; i < num_reactors; ++i) (void)hb.ReadHandle();

    const bool has_xdic = !has_xdic_bit || !xdic_missing;
    if (has_xdic) (void)hb.ReadHandle();
    std::vector<EntityHandle> entries;
    entries.reserve(static_cast<std::size_t>(num_entries));
    for (std::int64_t i = 0; i < num_entries; ++i) {
        const auto slot = hb.ReadHandle();
        entries.push_back(slot.Resolve(handle));
    }

    int trailing = 0;
    switch (type_code) {
        case 0x44: trailing = more > 0 ? more : 0; break;
        case 0x38: trailing = 2; break;
        case 0x30: trailing = 2; break;
        default: break;
    }
    std::vector<EntityHandle> extra;
    if (trailing > 0 && trailing <= 64) {
        extra.reserve(static_cast<std::size_t>(trailing));

        for (int i = 0; i < trailing; ++i) extra.push_back(hb.ReadHandle().Resolve(0));
    }
    obj->SetEntries(std::move(entries));
    obj->SetExtraRefs(std::move(extra));
    obj->SetEntriesClosed(hb.BitPosition() <= frame_end_bits);
    return obj;
}

std::unique_ptr<Entity> WalkLayerRecord(io::BitReader& br, const DwgVersion version,
                                        const std::uint64_t handle, const std::int64_t hs,
                                        const std::int64_t frame_end_bits) {
    auto obj = std::make_unique<LayerRecordObject>(handle, kLayerRecordTypeCode);
    const bool is_r2000 = version == DwgVersion::kAc1015;

    (void)br.ReadHandle();
    if (!families::SkipEed(br)) return nullptr;
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) return nullptr;
    bool xdic_missing = false;
    if (!is_r2000) xdic_missing = br.ReadB();
    if (version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032) (void)br.ReadB();

    const std::string name = br.ReadTV();
    if (name.empty()) return nullptr;
    obj->SetName(name);

    if (IsR2007Plus(version)) {
        const std::int16_t resolved = br.ReadBS();
        obj->SetXrefRef(true);
        obj->SetXrefResolved(resolved);
        obj->SetXrefDep(resolved == 256);
    } else {
        obj->SetXrefRef(br.ReadB());
        obj->SetXrefResolved(br.ReadBS());
        obj->SetXrefDep(br.ReadB());
    }

    const std::uint16_t flag0 = static_cast<std::uint16_t>(br.ReadBS());
    obj->SetFrozen((flag0 & 1) != 0);
    obj->SetOff((flag0 & 2) != 0);
    obj->SetFrozenInNew((flag0 & 4) != 0);
    obj->SetLocked((flag0 & 8) != 0);
    obj->SetPlotFlag((flag0 & 16) != 0);
    obj->SetLineWeightRaw(static_cast<std::int32_t>((flag0 & 0x3E0) >> 5));

    if (is_r2000) {
        const std::int16_t index = br.ReadBS();
        obj->SetStopClosed(br.BitPosition() == hs);
        if (obj->StopClosed() && index >= 0 && index <= 256) obj->SetColor(index);
    } else {
        std::uint32_t true_color = 0;
        bool landed = false;
        const std::int32_t aci = ReadCmcColor(br, true_color, landed);
        obj->SetTrueColor(true_color);
        if (landed) obj->SetColor(aci);
    }
    obj->RecomputeDxf70();

    {
        const bool is_r2013_plus =
            version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032;
        const int tail = IsR2007Plus(version) ? (is_r2013_plus ? 5 : 4) : 3;
        const bool has_xdic = is_r2000 || !xdic_missing;
        try {
            io::BitReader hb(br.Data());
            hb.SeekBits(hs);
            (void)hb.ReadHandle();
            const std::int64_t reactors = num_reactors < 100'000 ? num_reactors : 100'000;
            for (std::int64_t i = 0; i < reactors; ++i) (void)hb.ReadHandle();
            if (has_xdic) (void)hb.ReadHandle();
            EntityHandle slots[5] = {0, 0, 0, 0, 0};
            bool ok = true;
            for (int i = 0; i < tail; ++i) {
                const auto ref = hb.ReadHandle();
                if (ref.code != 5 || hb.BitPosition() > frame_end_bits) {
                    ok = false;
                    break;
                }
                slots[i] = ref.Resolve(handle);
            }
            if (ok && frame_end_bits - hb.BitPosition() < 8) {
                obj->SetPlotStyleHandle(slots[1]);
                obj->SetLtypeHandle(slots[is_r2013_plus ? 3 : tail - 1]);
                if (IsR2007Plus(version)) obj->SetMaterialHandle(slots[2]);
                if (is_r2013_plus) obj->SetVisualStyleHandle(slots[4]);
            }
        } catch (const io::BitStreamError&) {

        }
    }
    return obj;
}

std::optional<std::vector<std::uint64_t>> ReadOwnedVector(std::span<const std::uint8_t> data,
                                                          const std::int64_t hs,
                                                          const std::int64_t end,
                                                          const std::int64_t num_owned) {

    if (num_owned < 0 || num_owned > (1 << 20)) return std::nullopt;
    if (hs <= 0 || end <= hs) return std::nullopt;
    std::vector<std::uint64_t> vec;
    if (num_owned == 0) return vec;
    io::BitReader hb(data);
    int prev_code = -1;
    std::int64_t hp = hs;
    while (hp + 8 <= end) {
        hb.SeekBits(hp);
        const int cc = hb.ReadRC();
        const int n = cc & 0xF, code = cc >> 4;
        const int bits = 8 + n * 8;
        if (hp + bits > end) break;
        if (code == 0 && n == 0) break;
        if (code == 3 && prev_code == 5) {
            std::int64_t q = hp + bits;
            for (std::int64_t i = 0; i < num_owned; ++i) {
                if (q + 8 > end) return std::nullopt;
                hb.SeekBits(q);
                const int c2 = hb.ReadRC();
                const int n2 = c2 & 0xF, code2 = c2 >> 4;
                const int b2 = 8 + n2 * 8;
                if (q + b2 > end) return std::nullopt;
                if (code2 != 3) return std::nullopt;
                std::uint64_t v = 0;
                for (int k = 0; k < n2; ++k) v = (v << 8) | static_cast<std::uint64_t>(hb.ReadRC());
                vec.push_back(v);
                q += b2;
            }
            if (static_cast<std::int64_t>(vec.size()) != num_owned) return std::nullopt;
            return vec;
        }
        prev_code = code;
        hp += bits;
    }
    return std::nullopt;
}

std::unique_ptr<Entity> WalkBlockHeader(io::BitReader& br, const DwgVersion version,
                                        const std::uint64_t handle,
                                        const std::int64_t data_anchor_bits,
                                        const std::int64_t frame_end_bits,
                                        const std::int64_t string_stream_start) {
    auto obj = std::make_unique<BlockHeaderObject>(handle, kBlockHeaderTypeCode);
    const bool is_r2000 = version == DwgVersion::kAc1015;
    const bool r2004_plus = IsR2004Plus(version);

    (void)br.ReadHandle();
    if (!families::SkipEed(br)) return nullptr;
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) return nullptr;
    if (r2004_plus) (void)br.ReadB();
    if (version >= DwgVersion::kAc1027) (void)br.ReadB();

    const std::string name = br.ReadTV();
    if (name.empty()) return nullptr;
    obj->SetName(name);

    if (IsR2007Plus(version)) {
        obj->SetXrefResolved(br.ReadBS());
    } else {
        obj->SetXrefRef(br.ReadB());
        obj->SetXrefResolved(br.ReadBS());
        obj->SetXrefDep(br.ReadB());
    }

    obj->SetAnonymous(br.ReadB());
    obj->SetHasAttrs(br.ReadB());
    obj->SetBlkIsXref(br.ReadB());
    obj->SetXrefOverlaid(br.ReadB());
    obj->SetXrefLoaded(br.ReadB());

    std::int64_t num_owned = -1;
    if (r2004_plus) {
        num_owned = br.ReadBL();
        if (num_owned < 0 || num_owned > (1 << 20)) return nullptr;
        obj->SetNumOwned(num_owned);
    }
    obj->SetBasePoint(Vec3{br.ReadBD(), br.ReadBD(), br.ReadBD()});

    obj->SetXrefPathName(br.ReadTV());
    std::int64_t num_inserts = 0;
    while (true) {
        if (br.BitPosition() + 8 > data_anchor_bits) return nullptr;
        if (br.ReadRC() == 0) break;
        if (++num_inserts > 0xF000) return nullptr;
    }
    obj->SetNumInserts(num_inserts);
    obj->SetDescription(br.ReadTV());
    const std::int64_t preview_size = br.ReadBL();
    if (preview_size < 0 || preview_size > 0xA00000) return nullptr;
    if (br.BitPosition() + preview_size * 8 > data_anchor_bits) return nullptr;
    for (std::int64_t i = 0; i < preview_size; ++i) (void)br.ReadRC();
    obj->SetPreviewSize(preview_size);

    if (IsR2007Plus(version)) {
        obj->SetInsertUnits(br.ReadBS());
        obj->SetExplodable(br.ReadB());
        obj->SetBlockScaling(br.ReadRC());
    }

    const std::int64_t delta = data_anchor_bits - br.BitPosition();
    obj->SetClosed(is_r2000 ? (delta >= 0 && delta <= 8)
                            : (string_stream_start >= 0
                                   ? br.BitPosition() == string_stream_start
                                   : delta == 0));

    if (num_owned >= 0) {
        if (auto owned = ReadOwnedVector(br.Data(), data_anchor_bits, frame_end_bits, num_owned))
            obj->SetOwnedHandles(std::move(*owned));
    }
    return obj;
}

std::unique_ptr<Entity> WalkLtypeRecord(io::BitReader& br, const DwgVersion version,
                                        const std::uint64_t handle,
                                        const std::int64_t data_anchor_bits,
                                        const std::int64_t string_stream_start) {
    auto obj = std::make_unique<LtypeRecordObject>(handle, kLtypeRecordTypeCode);

    (void)br.ReadHandle();
    if (!families::SkipEed(br)) return nullptr;
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) return nullptr;
    if (IsR2004Plus(version)) (void)br.ReadB();
    if (version >= DwgVersion::kAc1027) (void)br.ReadB();

    const std::string name = br.ReadTV();
    if (name.empty()) return nullptr;
    obj->SetName(name);
    if (IsR2007Plus(version)) {
        obj->SetXrefResolved(br.ReadBS());
    } else {
        obj->SetXrefRef(br.ReadB());
        obj->SetXrefResolved(br.ReadBS());
        obj->SetXrefDep(br.ReadB());
    }
    obj->SetDescription(br.ReadTV());

    obj->SetPatternLen(br.ReadBD());
    obj->SetAlignment(br.ReadRC());
    const int num_dashes = br.ReadRC();
    obj->SetNumDashes(num_dashes);
    bool has_text = false;
    for (int i = 0; i < num_dashes && i < 256; ++i) {
        LtypeDash dash;
        dash.length = br.ReadBD();
        dash.complex_shapecode = br.ReadBS();
        dash.x_offset = br.ReadRD();
        dash.y_offset = br.ReadRD();
        dash.scale = br.ReadBD();
        dash.rotation = br.ReadBD();
        dash.shape_flag = br.ReadBS();
        if ((dash.shape_flag & 2) != 0) has_text = true;
        obj->AddDash(dash);
    }
    obj->SetHasText(has_text);

    bool closed = false;
    if (IsR2007Plus(version)) {
        closed = !has_text && string_stream_start >= 0 &&
                 br.BitPosition() == string_stream_start;
    } else {
        const std::int64_t sa_start = br.BitPosition();
        bool all_zero = true;
        if (sa_start + 2048 <= data_anchor_bits) {
            for (int i = 0; i < 256; ++i)
                if (br.ReadRC() != 0) { all_zero = false; break; }
        }
        closed = !has_text && all_zero && (sa_start + 2048 == data_anchor_bits);
    }
    obj->SetClosed(closed);
    return obj;
}

std::unique_ptr<Entity> WalkStyleRecord(io::BitReader& br, const DwgVersion version,
                                        const std::uint64_t handle,
                                        const std::int64_t data_anchor_bits,
                                        const std::int64_t string_stream_start) {
    auto obj = std::make_unique<StyleRecordObject>(handle, kStyleRecordTypeCode);

    (void)br.ReadHandle();
    if (!families::SkipEed(br)) return nullptr;
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) return nullptr;
    if (IsR2004Plus(version)) (void)br.ReadB();
    if (version >= DwgVersion::kAc1027) (void)br.ReadB();

    obj->SetName(br.ReadTV());

    if (IsR2007Plus(version)) {
        obj->SetXrefResolved(br.ReadBS());
        obj->SetXrefRef(true);
        obj->SetXrefDep(obj->XrefResolved() == 256);
    } else {
        obj->SetXrefRef(br.ReadB());
        obj->SetXrefResolved(br.ReadBS());
        obj->SetXrefDep(br.ReadB());
    }

    obj->SetIsShape(br.ReadB());
    obj->SetIsVertical(br.ReadB());
    obj->SetFixedHeight(br.ReadBD());
    const double width_factor = br.ReadBD();
    obj->SetWidthFactor(width_factor > 0 ? width_factor : 1.0);
    obj->SetObliqueAngle(br.ReadBD());
    obj->SetGeneration(br.ReadRC());
    obj->SetLastHeight(br.ReadBD());
    obj->SetFontFile(br.ReadTV());
    obj->SetBigfontFile(br.ReadTV());

    obj->SetClosed(IsR2007Plus(version)
                       ? (string_stream_start >= 0 && br.BitPosition() == string_stream_start)
                       : br.BitPosition() == data_anchor_bits);
    return obj;
}

std::unique_ptr<Entity> WalkAppidRecord(io::BitReader& br, const DwgVersion version,
                                        const std::uint64_t handle,
                                        const std::int64_t data_anchor_bits,
                                        const std::int64_t string_stream_start) {
    auto obj = std::make_unique<AppidRecordObject>(handle, kAppidRecordTypeCode);

    (void)br.ReadHandle();
    if (!families::SkipEed(br)) return nullptr;
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) return nullptr;
    if (IsR2004Plus(version)) (void)br.ReadB();
    if (version >= DwgVersion::kAc1027) (void)br.ReadB();

    obj->SetName(br.ReadTV());

    if (IsR2007Plus(version)) {
        obj->SetXrefResolved(br.ReadBS());
        obj->SetXrefRef(true);
        obj->SetXrefDep(obj->XrefResolved() == 256);
    } else {
        obj->SetXrefRef(br.ReadB());
        obj->SetXrefResolved(br.ReadBS());
        obj->SetXrefDep(br.ReadB());
    }

    obj->SetFlag(br.ReadRC());

    obj->SetClosed(IsR2007Plus(version)
                       ? (string_stream_start >= 0 && br.BitPosition() == string_stream_start)
                       : br.BitPosition() == data_anchor_bits);
    return obj;
}

std::uint32_t ReadDimStyleCmc(io::BitReader& br, const DwgVersion version, std::int32_t& aci) {
    if (IsR2004Plus(version)) {
        std::uint32_t true_color = 0;
        bool landed = false;
        aci = ReadCmcColor(br, true_color, landed);
        return true_color;
    }
    const std::int16_t idx = static_cast<std::int16_t>(br.ReadBS());
    aci = idx;
    return static_cast<std::uint32_t>(static_cast<std::uint16_t>(idx));
}

std::unique_ptr<Entity> WalkDimStyleRecord(io::BitReader& br, const DwgVersion version,
                                           const std::uint64_t handle,
                                           const std::int64_t data_anchor_bits,
                                           const std::int64_t string_stream_start) {
    auto obj = std::make_unique<DimStyleRecordObject>(handle, kDimStyleRecordTypeCode);
    DimStyleData& d = obj->Data();
    const bool r2010_plus = IsR2010Plus(version);

    (void)br.ReadHandle();
    if (!families::SkipEed(br)) return nullptr;
    if (r2010_plus && (data_anchor_bits <= br.BitPosition() || data_anchor_bits <= 0))
        return obj;

    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > (r2010_plus ? 1024 : 100'000)) return obj;
    if (IsR2004Plus(version)) (void)br.ReadB();
    if (version >= DwgVersion::kAc1027) (void)br.ReadB();

    if (!r2010_plus) d.name = br.ReadTV();

    if (IsR2007Plus(version)) {
        d.xref_resolved = br.ReadBS();
        d.xref_ref = true;
        d.xref_dep = d.xref_resolved == 256;
    } else {
        d.xref_ref = br.ReadB();
        d.xref_resolved = br.ReadBS();
        d.xref_dep = br.ReadB();
    }

    if (!r2010_plus) {
        d.dimpost = br.ReadTV();
        d.dimapost = br.ReadTV();
    }

    d.dimscale = br.ReadBD();
    d.dimasz = br.ReadBD();
    d.dimexo = br.ReadBD();
    d.dimdli = br.ReadBD();
    d.dimexe = br.ReadBD();
    d.dimrnd = br.ReadBD();
    d.dimdle = br.ReadBD();
    d.dimtp = br.ReadBD();
    d.dimtm = br.ReadBD();

    if (IsR2007Plus(version)) {
        d.dimfxl = br.ReadBD();
        d.dimjogang = br.ReadBD();
        d.dimtfill = br.ReadBS();
        std::int32_t fill_aci = 0;
        (void)ReadDimStyleCmc(br, version, fill_aci);
        d.dimtfillclr = fill_aci;
    }

    d.dimtol = br.ReadB();
    d.dimlim = br.ReadB();
    d.dimtih = br.ReadB();
    d.dimtoh = br.ReadB();
    d.dimse1 = br.ReadB();
    d.dimse2 = br.ReadB();
    d.dimtad = br.ReadBS();
    d.dimzin = br.ReadBS();
    d.dimazin = br.ReadBS();

    if (IsR2007Plus(version)) d.dimarcsym = br.ReadBS();

    d.dimtxt = br.ReadBD();
    d.dimcen = br.ReadBD();
    d.dimtsz = br.ReadBD();
    d.dimaltf = br.ReadBD();
    d.dimlfac = br.ReadBD();
    d.dimtvp = br.ReadBD();
    d.dimtfac = br.ReadBD();
    d.dimgap = br.ReadBD();
    d.dimaltrnd = br.ReadBD();
    d.dimalt = br.ReadB();
    d.dimaltd = br.ReadBS();

    if (!std::isfinite(d.dimaltf) || d.dimaltf <= 0 || d.dimaltd < 0 || d.dimaltd > 8) {
        obj->SetClosed(false);
        return obj;
    }

    const std::int64_t frame_end = r2010_plus ? data_anchor_bits : data_anchor_bits - 40;
    d.dimtofl = br.ReadB();
    d.dimsah = br.ReadB();
    d.dimtix = br.ReadB();
    d.dimsoxd = br.ReadB();
    std::int32_t clrd_aci = 0, clre_aci = 0, clrt_aci = 0;
    (void)ReadDimStyleCmc(br, version, clrd_aci);
    (void)ReadDimStyleCmc(br, version, clre_aci);
    (void)ReadDimStyleCmc(br, version, clrt_aci);
    d.dimclrd = clrd_aci;
    d.dimclre = clre_aci;
    d.dimclrt = clrt_aci;
    d.dimadec = br.ReadBS();
    d.dimdec = br.ReadBS();
    d.dimtdec = br.ReadBS();
    d.dimaltu = br.ReadBS();
    d.dimalttd = br.ReadBS();
    d.dimaunit = br.ReadBS();
    d.dimfrac = br.ReadBS();
    d.dimlunit = br.ReadBS();
    d.dimdsep = br.ReadBS();
    d.dimtmove = br.ReadBS();
    const int sep_ok[] = {0, 44, 46, 32, 59, 47, 45, 37, 43, 42, 61, 126, 95, 35, 36, 64, 96, 33, 38, 40, 41, 58};
    const bool tail_ok =
        br.BitPosition() <= frame_end && d.dimadec >= -1 && d.dimadec <= 8 &&
        d.dimdec >= 0 && d.dimdec <= 8 && d.dimtdec >= 0 && d.dimtdec <= 8 &&
        d.dimaltu >= 0 && d.dimaltu <= 8 && d.dimalttd >= 0 && d.dimalttd <= 8 &&
        d.dimaunit >= 0 && d.dimaunit <= 7 && d.dimfrac >= 0 && d.dimfrac <= 4 &&
        d.dimlunit >= 0 && d.dimlunit <= 7 && d.dimtmove >= 0 && d.dimtmove <= 2 &&
        std::find(std::begin(sep_ok), std::end(sep_ok), d.dimdsep) != std::end(sep_ok);
    if (!tail_ok) {
        obj->SetClosed(false);
        return obj;
    }

    d.dimjust = br.ReadBS();
    d.dimsd1 = br.ReadB();
    d.dimsd2 = br.ReadB();
    d.dimtolj = br.ReadBS();
    d.dimtzin = br.ReadBS();
    d.dimaltz = br.ReadBS();
    d.dimalttz = br.ReadBS();
    d.dimupt = br.ReadB();
    d.dimatfit = br.ReadBS();
    if (IsR2007Plus(version)) d.dimfxlon = br.ReadB();
    if (r2010_plus) {
        d.dimtxtdirection = br.ReadB();
        d.dimaltmzf = br.ReadBD();
        d.dimmzf = br.ReadBD();
    }
    d.dimlwd = br.ReadBS();
    d.dimlwe = br.ReadBS();
    d.flag0 = br.ReadB();
    const std::int64_t stop = br.BitPosition();

    if (r2010_plus) {

        if (string_stream_start >= 0 && stop == string_stream_start) {
            io::BitReader* saved = br.DetachStringStream();
            br.SetStringMode(io::StringMode::kTu);
            const std::string tu_name = br.ReadTV();
            const std::string tu_post = br.ReadTV();
            const std::string tu_apost = br.ReadTV();
            const std::string tu_mzs4 = br.ReadTV();
            const std::string tu_mzs5 = br.ReadTV();
            const std::int32_t ss_size = br.ReadRS();
            const bool has_strings = br.ReadB();
            if (saved != nullptr) br.AttachStringStream(saved);
            if (has_strings && br.BitPosition() == data_anchor_bits && ss_size > 0 &&
                stop + ss_size + 17 == data_anchor_bits && !tu_name.empty() &&
                tu_name.size() <= 255) {
                d.name = tu_name;
                d.dimpost = tu_post;
                d.dimapost = tu_apost;
                d.dimaltmzs = tu_mzs4;
                d.dimmzs = tu_mzs5;
                obj->SetClosed(true);
            }
        }
    } else if (IsR2007Plus(version)) {
        obj->SetClosed(string_stream_start >= 0 && stop == string_stream_start);
    } else {
        obj->SetClosed(stop == data_anchor_bits);
    }
    return obj;
}

}

std::unique_ptr<Entity> families::ReadSymbolTableControl(io::BitReader& br, DwgVersion version,
                                                         std::uint64_t handle,
                                                         std::int16_t type_code,
                                                         std::int64_t handle_stream_start,
                                                         std::int64_t frame_end_bits) {
    return WalkSymbolTableControl(br, version, handle, type_code, handle_stream_start,
                                  frame_end_bits);
}

std::unique_ptr<Entity> families::ReadLayerRecord(io::BitReader& br, DwgVersion version,
                                                  std::uint64_t handle,
                                                  std::int64_t handle_stream_start,
                                                  std::int64_t frame_end_bits) {
    return WalkLayerRecord(br, version, handle, handle_stream_start, frame_end_bits);
}

std::unique_ptr<Entity> families::ReadBlockHeader(io::BitReader& br, DwgVersion version,
                                                  std::uint64_t handle,
                                                  std::int64_t data_anchor_bits,
                                                  std::int64_t frame_end_bits,
                                                  std::int64_t string_stream_start) {
    return WalkBlockHeader(br, version, handle, data_anchor_bits, frame_end_bits,
                           string_stream_start);
}

std::unique_ptr<Entity> families::ReadLtypeRecord(io::BitReader& br, DwgVersion version,
                                                  std::uint64_t handle,
                                                  std::int64_t data_anchor_bits,
                                                  std::int64_t string_stream_start) {
    return WalkLtypeRecord(br, version, handle, data_anchor_bits, string_stream_start);
}

std::unique_ptr<Entity> families::ReadStyleRecord(io::BitReader& br, DwgVersion version,
                                                  std::uint64_t handle,
                                                  std::int64_t data_anchor_bits,
                                                  std::int64_t string_stream_start) {
    return WalkStyleRecord(br, version, handle, data_anchor_bits, string_stream_start);
}

std::unique_ptr<Entity> families::ReadDimStyleRecord(io::BitReader& br, DwgVersion version,
                                                     std::uint64_t handle,
                                                     std::int64_t data_anchor_bits,
                                                     std::int64_t string_stream_start) {
    return WalkDimStyleRecord(br, version, handle, data_anchor_bits, string_stream_start);
}

std::unique_ptr<Entity> families::ReadAppidRecord(io::BitReader& br, DwgVersion version,
                                                  std::uint64_t handle,
                                                  std::int64_t data_anchor_bits,
                                                  std::int64_t string_stream_start) {
    return WalkAppidRecord(br, version, handle, data_anchor_bits, string_stream_start);
}

DecodeOutcome EntityReader::DispatchSymbolTable(std::int16_t type_code, io::BitReader& br,
                                                std::uint64_t handle, const ObjectFrame& frame,
                                                std::span<const std::uint8_t> data,
                                                std::uint32_t bitsize, Diagnostics& diags) const {
    DecodeOutcome out;
    std::uint32_t bitsize_local = bitsize;
    std::size_t obj_start = frame.BodyStart();
    const std::int64_t hs = SymbolTableHandleStreamStartBit(data, frame, IsR2010Plus(version_),
                                                            bitsize, &obj_start, &bitsize_local);

    std::int64_t string_stream_start = -1;
    io::BitReader string_stream{data};
    if ((type_code == kLayerRecordTypeCode || type_code == kBlockHeaderTypeCode ||
         type_code == kLtypeRecordTypeCode || type_code == kStyleRecordTypeCode ||
         type_code == kDimStyleRecordTypeCode || type_code == kAppidRecordTypeCode ||
         type_code == kMLineStyleRecordTypeCode ||
         type_code == kVportTypeCode || type_code == kLayoutTypeCode) &&
        IsR2007Plus(version_)) {
        io::BitReader probe(data, 0);
        if (families::LocateStringArea(data, obj_start, bitsize_local, &probe)) {
            string_stream_start = probe.BitPosition();
            string_stream.SeekBits(string_stream_start);
            string_stream.SetStringMode(io::StringMode::kTu);
            br.AttachStringStream(&string_stream);
        }
    }
    try {
        if (type_code == kLayerRecordTypeCode)
            return TakeTableObject(families::ReadLayerRecord(br, version_, handle, hs,
                                     static_cast<std::int64_t>(frame.BodyEnd()) * 8), handle);
        if (type_code == kBlockHeaderTypeCode)
            return TakeTableObject(families::ReadBlockHeader(br, version_, handle, hs,
                                                             static_cast<std::int64_t>(frame.BodyEnd()) * 8,
                                                             string_stream_start),
                                   handle);
        if (type_code == kLtypeRecordTypeCode)
            return TakeTableObject(families::ReadLtypeRecord(br, version_, handle, hs,
                                                             string_stream_start),
                                   handle);
        if (type_code == kStyleRecordTypeCode)
            return TakeTableObject(families::ReadStyleRecord(br, version_, handle, hs,
                                                             string_stream_start),
                                   handle);
        if (type_code == kDimStyleRecordTypeCode)
            return TakeTableObject(families::ReadDimStyleRecord(br, version_, handle, hs,
                                                                string_stream_start),
                                   handle);
        if (type_code == kAppidRecordTypeCode)
            return TakeTableObject(families::ReadAppidRecord(br, version_, handle, hs,
                                                             string_stream_start),
                                   handle);
        if (type_code == kMLineStyleRecordTypeCode)
            return TakeTableObject(families::ReadMLineStyleRecord(br, version_, handle, hs,
                                                                     static_cast<std::int64_t>(frame.BodyEnd()) * 8,
                                                                     string_stream_start),
                                   handle);
        if (type_code == kLayoutTypeCode)
            return TakeTableObject(families::ReadLayoutRecord(br, version_, handle, hs,
                                                              static_cast<std::int64_t>(frame.BodyEnd()) * 8,
                                                              string_stream_start),
                                   handle);
        if (type_code == kVportTypeCode)
            return TakeTableObject(families::ReadVportRecord(br, version_, handle, hs,
                                                             static_cast<std::int64_t>(frame.BodyEnd()) * 8,
                                                             string_stream_start),
                                   handle);
        return TakeTableObject(
            families::ReadSymbolTableControl(br, version_, handle, type_code, hs,
                                             static_cast<std::int64_t>(frame.BodyEnd()) * 8),
            handle);
    } catch (const io::BitStreamError& ex) {
        out.reject_reason = std::string("符号表位流错误: ") + ex.what();
        if (diags.CountOf(DiagnosticSeverity::kError) < 5)
            diags.Error("h=0x" + std::to_string(handle) + " " + out.reject_reason +
                            " type=" + std::to_string(type_code),
                        frame.BodyStart());
        return out;
    }
}

}
