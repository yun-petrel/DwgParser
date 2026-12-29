#include "entity_frame_reencoder_block.hpp"

#include <string>

#include "entity_frame_reencoder_ops.hpp"
#include "edit_ops_strings.hpp"
#include "reader/entity_type_codes.hpp"
#include "tv_codepage.hpp"

namespace dwg::core::objects {
namespace {

using entity_type_codes_internal::kTypeBlock;
using entity_type_codes_internal::kTypeEndBlk;

}

bool IsBlockMarkerType(std::int16_t type_code) noexcept {
    return type_code == kTypeBlock || type_code == kTypeEndBlk;
}

bool TryParseBlockMarkerFrame(io::BitReader& br, io::BitReader* strings,
                              DwgVersion source, bool is_begin, BlockMarkerFrame* out) {
    if (out == nullptr) return false;
    *out = BlockMarkerFrame{};
    if (!is_begin) return true;
    if (IsR2007Plus(source)) {
        if (strings == nullptr) return false;
        io::BitReader probe(*strings);
        const std::int16_t units = probe.ReadBS();
        if (units < 0) return false;
        if (units > 0) {
            probe.SeekBits(probe.BitPosition() + static_cast<std::int64_t>(units - 1) * 16);
            out->trailing_nul = probe.ReadRS() == 0;
        }
        out->name = strings->ReadTV();
        return true;
    }
    out->name = br.ReadTV();
    out->trailing_nul = br.LastTvTrailingNul();
    return true;
}

void WriteBlockMarkerFrame(io::BitWriter& bw, DwgVersion target, bool is_begin,
                           const BlockMarkerFrame& frame, bool* wrote_string_region) {
    if (wrote_string_region != nullptr) *wrote_string_region = false;
    if (IsR2007Plus(target)) {
        if (!is_begin) {
            bw.WriteB(false);
            return;
        }
        const std::int64_t cs = bw.BitPosition();
        WriteTuCentral(bw, frame.name, frame.trailing_nul);
        WriteStringFooter(bw, static_cast<std::uint32_t>(bw.BitPosition() - cs));
        bw.WriteB(true);
        if (wrote_string_region != nullptr) *wrote_string_region = true;
        return;
    }
    if (is_begin) WriteTvCodepage(bw, frame.name, frame.trailing_nul);
}

bool TryEmitBlockMarkerFrame(io::BitReader& gr, io::BitReader* strings,
                             DwgVersion source, DwgVersion target,
                             std::int16_t type_code, std::uint64_t own_handle,
                             const GeometryEditMap* edits, Diagnostics& diags,
                             io::BitWriter& bw, bool* edited,
                             bool* wrote_string_region) {
    if (!IsBlockMarkerType(type_code)) return false;
    BlockMarkerFrame g;
    const bool is_begin = type_code == kTypeBlock;
    if (!TryParseBlockMarkerFrame(gr, strings, source, is_begin, &g)) return false;
    if (source != target && is_begin) g.trailing_nul = !IsR2007Plus(target);
    std::string why;
    const auto st = ApplyEditUnviewed(edits, own_handle, type_code, &why);
    if (st == GeometryEditStatus::kRejected) {
        diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                   std::to_string(type_code) + "）：" + why);
        return false;
    }
    WriteBlockMarkerFrame(bw, target, is_begin, g, wrote_string_region);
    if (edited != nullptr) *edited = st == GeometryEditStatus::kApplied;
    return true;
}

}
