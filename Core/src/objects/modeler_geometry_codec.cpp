#include "dwg/core/objects/modeler_geometry_codec.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "dwg/core/model/entities/modeler_geometry_entity.hpp"
#include "dwg/core/objects/sat_v1_from_sab.hpp"
#include "dwg/core/objects/sat_v1_writer.hpp"
#include "dwg/core/version.hpp"
#include "entity_frame_reencoder_ops.hpp"
#include "reader/entity_type_codes.hpp"

namespace dwg::core::objects {
namespace {

void WriteModelerGeometryFrame(io::BitWriter& w, const std::span<const std::uint8_t> data,
                               const ModelerGeometryGeometry& g) {
    w.CopyBitsFrom(data, g.geom_start, g.comp0_start - g.geom_start);
    const double vals[3] = {g.px, g.py, g.pz};
    for (int c = 0; c < 3; ++c) {
        if (vals[c] == g.src_point[c]) {
            w.CopyBitsFrom(data, g.comp_start[c], g.comp_bits[c]);
            continue;
        }
        if (g.comp_bits[c] == 2 && (vals[c] == 1.0 || vals[c] == 0.0)) {
            w.WriteBB(vals[c] == 1.0 ? 1 : 2);
            continue;
        }
        w.WriteBB(0);
        w.WriteRD(vals[c]);
    }
    w.CopyBitsFrom(data, g.comp2_end, g.geom_end - g.comp2_end);
}

}

GeometryEditStatus ApplyModelerGeometryEdit(const GeometryEditMap* edits,
                                            std::uint64_t own_handle,
                                            std::int16_t type_code, io::BitReader& gr,
                                            std::int64_t hs, std::int64_t geom_end,
                                            const std::span<const std::uint8_t> data,
                                            io::BitWriter& w, Diagnostics& diags,
                                            bool* edited) {
    const std::int64_t geom_start = gr.BitPosition();
    ModelerGeometryEntity::FrameWalk wk;
    const bool walk_ok = ModelerGeometryEntity::WalkModelerGeometryFrame(
            gr, hs, &wk, type_code == kTypeSolid3d || type_code == kTypeBody);

    if (edits == nullptr || edits->find(own_handle) == edits->end()) {
        w.CopyBitsFrom(data, geom_start, geom_end - geom_start);
        *edited = false;
        return GeometryEditStatus::kNone;
    }

    if (!walk_ok || wk.empty || wk.version != 1 || !wk.point_present) {
        diags.Warn("帧重编码: ACIS 三族改值被拒（射程外：要求 SAT v1 且 wireframe 点在场）");
        return GeometryEditStatus::kRejected;
    }
    ModelerGeometryGeometry g;
    g.px = wk.point[0];
    g.py = wk.point[1];
    g.pz = wk.point[2];
    for (int c = 0; c < 3; ++c) {
        g.src_point[c] = wk.point[c];
        g.comp_start[c] = wk.point_comp_start[c];
        g.comp_bits[c] = wk.point_comp_bits[c];
    }
    g.geom_start = wk.start;
    g.comp0_start = wk.point_comp_start[0];
    g.comp2_end = wk.point_comp_start[2] + wk.point_comp_bits[2];
    g.geom_end = geom_end;
    g.hs = hs;
    GeometryEditView view;
    view.modeler_geometry = &g;
    std::string why;
    const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
    if (st == GeometryEditStatus::kRejected) {
        diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                   std::to_string(type_code) + "）：" + why);
        return st;
    }
    WriteModelerGeometryFrame(w, data, g);
    *edited = st == GeometryEditStatus::kApplied;
    return st;
}

AcisInlineBackfillStatus TryWriteAcisInlineBackfill(
    const std::span<const std::uint8_t> data, const std::uint64_t own_handle,
    const std::int16_t type_code, const DwgVersion source_version,
    const DwgVersion target_version, io::BitReader& gr, const std::int64_t hs,
    const std::span<const std::uint8_t> payload, io::BitWriter& w, Diagnostics& diags) {

    const std::int64_t geom_start = gr.BitPosition();
    ModelerGeometryEntity::FrameWalk wk;
    if (!ModelerGeometryEntity::WalkModelerGeometryFrame(
            gr, hs, &wk, type_code == kTypeSolid3d || type_code == kTypeBody)) {
        gr.SeekBits(geom_start);
        return AcisInlineBackfillStatus::kNotApplicable;
    }
    if (!wk.empty) {
        gr.SeekBits(geom_start);
        return AcisInlineBackfillStatus::kNotApplicable;
    }
    if (payload.empty()) {
        gr.SeekBits(geom_start);
        return AcisInlineBackfillStatus::kNotApplicable;
    }

    const std::string direction = std::string(GetVersionName(source_version)) + " → " +
                                  std::string(GetVersionName(target_version)) + "：";

    static constexpr std::string_view kSabStart = "ACIS BinaryFile";
    static constexpr std::string_view kSabEnd = "End-of-ACIS-data";
    static constexpr std::string_view kAsmStart = "ASM BinaryFile";
    const bool asm_head = payload.size() >= kAsmStart.size() &&
                          std::equal(kAsmStart.begin(), kAsmStart.end(), payload.begin());
    const bool sab_head = payload.size() >= kSabStart.size() &&
                          std::equal(kSabStart.begin(), kSabStart.end(), payload.begin());
    const bool sab_end =
        std::search(payload.begin(), payload.end(), kSabEnd.begin(), kSabEnd.end()) !=
        payload.end();

    static constexpr std::uint8_t kAsmTail[] = {0x0e, 0x03, 'E', 'n', 'd', 0x0e, 0x02,
                                                'o',  'f',  0x0e, 0x03, 'A', 'S', 'M',
                                                0x0d, 0x04, 'd', 'a', 't', 'a'};
    const bool asm_tail =
        payload.size() >= sizeof(kAsmTail) &&
        std::equal(std::begin(kAsmTail), std::end(kAsmTail), payload.end() - sizeof(kAsmTail));
    if (!(sab_head || asm_head) || !(sab_end || asm_tail)) {
        diags.Error(direction + "ACIS 内嵌回填：AcDs 负载边界不闭合（需 'ACIS BinaryFile' / "
                    "'ASM BinaryFile' 头与 'End-of-ACIS-data' 文本尾或 ASM 复合尾件；h=0x" +
                    Hex64(own_handle) + "，t=" + std::to_string(type_code) + "，负载 " +
                    std::to_string(payload.size()) + " 字节）——具名拒，不产出半帧");
        return AcisInlineBackfillStatus::kRejected;
    }
    if (target_version == DwgVersion::kAc1015) {

        std::vector<std::uint8_t> normalized;
        std::span<const std::uint8_t> sat_payload = payload;
        if (asm_head) {
            normalized.assign(kSabStart.begin(), kSabStart.end());
            normalized.insert(normalized.end(),
                              payload.begin() + static_cast<std::ptrdiff_t>(kAsmStart.size()),
                              payload.end());
            sat_payload = normalized;
        }
        std::string sat_text;
        std::string sat_why;
        if (!sat_v1_from_sab::TryConvert(sat_payload, type_code, &sat_text, &sat_why)) {
            diags.Error(direction + "ACIS 内嵌回填：SAB→SAT v1 失败（h=0x" + Hex64(own_handle) +
                        "）：" + sat_why + "；具名拒，不产出半帧");
            return AcisInlineBackfillStatus::kRejected;
        }
        gr.SeekBits(geom_start);
        w.WriteB(false);

        w.WriteB(type_code == kTypeRegion);
        w.WriteBS(1);
        std::string block_why;
        if (!sat_v1::WriteBlocks(w, sat_text, &block_why)) {
            diags.Error(direction + "ACIS 内嵌回填：SAT v1 块链写入失败（h=0x" +
                        Hex64(own_handle) + "）：" + block_why + "；具名拒，不产出半帧");
            return AcisInlineBackfillStatus::kRejected;
        }
        if (type_code == kTypeRegion) {
            static constexpr char kSatV1Tail78[] =
                "111000000000000000000000000000000000000000000000000000000100000011110110100101";
            for (const char* p = kSatV1Tail78; *p != 0; ++p) w.WriteB(*p == '1');
        } else {
            w.WriteB(false);
            w.WriteB(false);
            w.WriteBits(0b11, 2);
        }
        return AcisInlineBackfillStatus::kWritten;
    }

    gr.SeekBits(geom_start);
    const std::int64_t out_start = w.BitPosition();
    w.WriteB(false);
    w.WriteB(false);
    w.WriteBS(2);
    for (const std::uint8_t b : payload) w.WriteRC(b);
    if (type_code != kTypeRegion) {

        w.WriteB(false);
        w.WriteB(false);
        if (target_version >= DwgVersion::kAc1021) w.WriteBL(0);
        return AcisInlineBackfillStatus::kWritten;
    }
    if (target_version == DwgVersion::kAc1018) {
        return AcisInlineBackfillStatus::kWritten;
    }
    w.WriteBits(0b111, 3);
    while (((w.BitPosition() - out_start) & 7) != 0) w.WriteB(false);
    static constexpr std::uint8_t kTail[9] = {0x00, 0x00, 0x00, 0x00, 0x00,
                                              0x00, 0x04, 0x0f, 0x69};
    for (const std::uint8_t b : kTail) w.WriteRC(b);
    w.WriteBits(0b0110, 4);
    return AcisInlineBackfillStatus::kWritten;
}

bool ReencodeModelerGeometryCase(const AcisPayloadMap* payloads,
                                 const std::span<const std::uint8_t> data,
                                 const std::uint64_t own_handle, const std::int16_t type_code,
                                 const DwgVersion source_version,
                                 const DwgVersion target_version, io::BitReader& gr,
                                 const std::int64_t hs, const GeometryEditMap* edits,
                                 io::BitWriter& w, Diagnostics& diags,
                                 bool* geometry_reencoded, bool* edited) {

    const std::int64_t geom_end = IsR2007Plus(source_version) ? hs - 1 : hs;
    if (payloads != nullptr) {
        const auto it = payloads->find(own_handle);
        if (it != payloads->end()) {
            const auto bf = TryWriteAcisInlineBackfill(data, own_handle, type_code, source_version,
                                                       target_version, gr, hs, it->second, w, diags);
            if (bf == AcisInlineBackfillStatus::kRejected) return false;
            if (bf == AcisInlineBackfillStatus::kWritten) {
                *geometry_reencoded = true;
                *edited = false;
                return true;
            }
        }
    }
    const auto st = ApplyModelerGeometryEdit(edits, own_handle, type_code, gr, hs, geom_end, data,
                                             w, diags, edited);
    if (st == GeometryEditStatus::kRejected) return false;
    *geometry_reencoded = true;
    return true;
}

}
