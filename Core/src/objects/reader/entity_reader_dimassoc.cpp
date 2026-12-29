#include "dwg/core/objects/reader/entity_reader.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/object_dimassoc.hpp"

namespace dwg::core::objects::families {

constexpr std::int64_t kMaxDimHandleRefs = 64;
constexpr int kMaxDimRefs = 6;
constexpr int kMaxDimRefsWithTail = 7;

namespace {

double ReadBdGuarded(io::BitReader& br, const char* what) {
    const double v = br.ReadBD();
    if (std::isnan(v) || std::isinf(v))
        throw io::BitStreamError(std::string("DIMASSOC ") + what + " 非法值");
    return v;
}

void ReadOneRefBody(io::BitReader& br, DimAssocRef& rf, int slot, bool phantom) {
    rf.SetBit(slot);
    rf.SetPhantom(phantom);

    const std::string name = br.ReadTV();
    if (name.empty())
        throw io::BitStreamError("DIMASSOC ref[" + std::to_string(slot) + "] 类名空串");
    rf.SetClassName(name);

    rf.SetOsnapType(br.ReadRC());
    const std::int64_t num_xrefs = br.ReadBL();
    if (num_xrefs < 0 || num_xrefs > kMaxDimHandleRefs)
        throw io::BitStreamError("DIMASSOC ref[" + std::to_string(slot) + "] num_xrefs=" +
                                 std::to_string(num_xrefs));
    rf.SetNumXrefs(num_xrefs);

    if (rf.OsnapType() != 0) {
        const std::int64_t sub = br.ReadBL();
        const std::int64_t gsm = br.ReadBL();
        const std::int64_t nx = br.ReadBL();

        if (sub < 0)
            throw io::BitStreamError("DIMASSOC ref[" + std::to_string(slot) +
                                     "] main_subent_type=" + std::to_string(sub));
        if (nx < 0 || nx > kMaxDimHandleRefs)
            throw io::BitStreamError("DIMASSOC ref[" + std::to_string(slot) + "] num_xrefpaths=" +
                                     std::to_string(nx));
        rf.SetMainSubentType(static_cast<int>(sub));
        rf.SetMainGsMarker(static_cast<int>(gsm));
        rf.SetNumXrefPaths(nx);
        for (std::int64_t i = 0; i < nx; ++i) {
            const std::string p = br.ReadTV();
            if (p.empty())
                throw io::BitStreamError("DIMASSOC ref[" + std::to_string(slot) + "] xrefpath[" +
                                         std::to_string(i) + "] 空串");
            rf.AddXrefPath(p);
        }
    }

    rf.SetOsnapDistance(ReadBdGuarded(br, "osnap_dist"));
    Vec3 pt;
    pt.x = ReadBdGuarded(br, "osnap_pt.x");
    pt.y = ReadBdGuarded(br, "osnap_pt.y");
    pt.z = ReadBdGuarded(br, "osnap_pt.z");
    rf.SetOsnapPoint(pt);

    if (rf.OsnapType() == 6 || rf.OsnapType() == 11) {
        const std::int64_t ni = br.ReadBL();
        const std::int64_t isub = br.ReadBL();
        const std::int64_t igsm = br.ReadBL();
        const std::int64_t ny = br.ReadBL();

        if (ni < 0 || ni > kMaxDimHandleRefs || isub < 0 || ny < 0 ||
            ny > kMaxDimHandleRefs)
            throw io::BitStreamError("DIMASSOC ref[" + std::to_string(slot) +
                                     "] num_intersec_paths=" + std::to_string(ny));
        rf.SetNumIntersectObj(static_cast<int>(ni));
        rf.SetIntersectSubentType(static_cast<int>(isub));
        rf.SetIntersectGsMarker(static_cast<int>(igsm));
        rf.SetNumIntersecPaths(ny);
        for (std::int64_t i = 0; i < ny; ++i) {
            const std::string p = br.ReadTV();
            if (p.empty())
                throw io::BitStreamError("DIMASSOC ref[" + std::to_string(slot) +
                                         "] intersecpath[" + std::to_string(i) + "] 空串");
            rf.AddIntersecPath(p);
        }
    }
    rf.SetHasLastPtRef(br.ReadB());
}

void ReadOneRef(io::BitReader& br, DimAssocRef& rf, int slot, bool phantom) {
    try {
        ReadOneRefBody(br, rf, slot, phantom);
    } catch (const io::BitStreamError& ex) {
        throw DimAssocRefError(std::string(ex.what()));
    }
}

}

void ReadDimAssocRefsInline(io::BitReader& br, DimAssocObject& assoc, std::int64_t associativity,
                            std::int64_t stop_bit) {
    const long assoc_mask = static_cast<long>(associativity);
    const std::int64_t refs_start = br.BitPosition();
    std::vector<DimAssocRef> refs;

    const auto read_pass = [&](bool tail_mode) {
        refs.clear();
        br.SeekBits(refs_start);
        bool has_last = false;
        for (int r = 0; r < kMaxDimRefsWithTail; ++r) {
            const bool in_mask = (assoc_mask & (1L << r)) != 0;
            if (tail_mode) {
                const bool tail = !in_mask && br.BitPosition() < stop_bit;
                if (!in_mask && !tail) continue;
            } else {

                if (!in_mask && (!has_last || !refs.empty() && refs.back().Phantom())) continue;
            }
            DimAssocRef rf;
            ReadOneRef(br, rf, r, !in_mask);
            has_last = rf.HasLastPtRef();
            refs.push_back(std::move(rf));
        }
        return br.BitPosition() == stop_bit && !refs.empty();
    };

    if (read_pass(false)) {
        for (auto& r : refs) assoc.AddRef(std::move(r));
        return;
    }
    if (br.BitPosition() > stop_bit)
        throw io::BitStreamError("DIMASSOC 不闭合(游标越过句柄流起点)");

    if (!read_pass(true))
        throw io::BitStreamError("DIMASSOC 停点不闭合（strvalue 末位未落句柄流起点）");
    for (auto& r : refs) assoc.AddRef(std::move(r));
}

void ReadDimAssocRefsCentral(io::BitReader& br, DimAssocObject& assoc, std::int64_t ss,
                             std::int64_t footer_start) {
    while (br.BitPosition() < ss) {
        if (assoc.Refs().size() >= static_cast<std::size_t>(kMaxDimRefs))
            throw io::BitStreamError("DIMASSOC 关联点逾 " + std::to_string(kMaxDimRefs) + " 枚");
        DimAssocRef rf;
        ReadOneRef(br, rf, static_cast<int>(assoc.Refs().size()), false);
        assoc.AddRef(std::move(rf));
    }
    if (br.BitPosition() != ss)
        throw io::BitStreamError(br.BitPosition() < ss ? "DIMASSOC 数值区短于串区起点"
                                                       : "DIMASSOC 数值区越过串区起点");

    if (footer_start >= 0) {
        io::BitReader* saved = br.DetachStringStream();
        bool stream_closed = false;
        if (saved != nullptr) stream_closed = saved->BitPosition() == footer_start;
        br.AttachStringStream(saved);
        if (!stream_closed)
            throw io::BitStreamError("DIMASSOC 串流未恰落页脚起点");
    }
}

std::unique_ptr<Entity> ReadDimAssoc(io::BitReader& br, DwgVersion version, std::uint64_t handle,
                                     std::int64_t string_area_start, std::int64_t data_end,
                                     std::int64_t footer_start, std::int64_t frame_end_bits) {
    (void)frame_end_bits;
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing)) return nullptr;
    if (data_end <= 0) return nullptr;

    auto assoc = std::make_unique<DimAssocObject>(handle);
    const std::int64_t associativity = br.ReadBL();
    if (associativity <= 0 || associativity > 0x3F)
        throw io::BitStreamError("DIMASSOC associativity=" + std::to_string(associativity));
    assoc->SetAssociativity(associativity);
    assoc->SetTransSpaceFlag(br.ReadB());
    assoc->SetRotatedType(br.ReadRC());

    const bool central = IsR2007Plus(version);
    if (central && string_area_start < 0)
        return nullptr;
    if (central) {
        ReadDimAssocRefsCentral(br, *assoc, string_area_start, footer_start);
        assoc->SetCentralStrings(true);
    } else {
        ReadDimAssocRefsInline(br, *assoc, associativity, data_end);
    }

    if (assoc->Refs().empty()) throw io::BitStreamError("DIMASSOC 无关联点");
    assoc->SetClosed(true);
    return assoc;
}

}
