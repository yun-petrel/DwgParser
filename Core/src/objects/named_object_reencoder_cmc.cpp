#include "named_object_reencoder_internal.hpp"

#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/aci_palette.hpp"

namespace dwg::core::objects {
namespace named_object_detail {

CmcSlot ReadCmcSlot(io::BitReader& br, bool bare) {
    CmcSlot c;
    c.start_bit = br.BitPosition();
    c.index = br.ReadBS();
    if (!bare) {
        c.rgb = static_cast<std::uint32_t>(br.ReadBL());
        c.flag = br.ReadRC();
        if (c.flag < 4) {
            if ((c.flag & 1) != 0) {
                (void)br.ReadTV();
                c.has_name_strings = true;
            }
            if ((c.flag & 2) != 0) {
                (void)br.ReadTV();
                c.has_name_strings = true;
            }
        }
    }
    c.end_bit = br.BitPosition();
    return c;
}

std::uint32_t CmcRgbForBareIndex(std::int32_t index) noexcept {
    if (index == 256) return 0xC0000000u;
    if (index == 0) return 0xC1000000u;
    if (index >= 1 && index <= 255) return 0xC3000000u | static_cast<std::uint32_t>(index);
    if (index == 257) return 0xC8000000u;
    return 0xC1000000u;
}

std::int32_t BareIndexForCmc(const CmcSlot& c) noexcept {
    const std::uint32_t method = (c.rgb >> 24) & 0xFFu;
    const std::uint32_t payload = c.rgb & 0xFFFFFFu;
    if (method == 0xC0) return 256;
    if (method == 0xC1) return 0;
    if (method == 0xC3 && payload >= 1 && payload <= 255)
        return static_cast<std::int32_t>(payload);
    if (method == 0xC8) return 257;
    if (method == 0xC2) {
        const int aci = aci_palette::FromPackedRgb(payload);
        if (aci > 0 && aci < aci_palette::kCount) return aci;
        return 256;
    }
    if (c.index >= 0 && c.index <= 257) return c.index;
    return 256;
}

bool EmitFamilyData(io::BitWriter& body, std::span<const std::uint8_t> data,
                    std::int64_t data_start, std::int64_t data_end,
                    const std::vector<CmcSlot>& cmcs, bool src_bare, bool dst_bare,
                    std::string* why) {
    if (src_bare == dst_bare) {
        body.CopyBitsFrom(data, data_start, data_end - data_start);
        return true;
    }
    if (dst_bare) {
        for (const auto& c : cmcs) {
            if (c.has_name_strings) {
                *why = "AC1018 色名/色簿串在 AC1015 无槽位（不静默丢）";
                return false;
            }
        }
    }
    std::int64_t cursor = data_start;
    for (const auto& c : cmcs) {
        if (c.start_bit > cursor) body.CopyBitsFrom(data, cursor, c.start_bit - cursor);
        if (dst_bare) {
            body.WriteBS(static_cast<std::int16_t>(BareIndexForCmc(c)));
        } else {

            const std::int16_t idx = (c.index == 256) ? 0 : static_cast<std::int16_t>(c.index);
            body.WriteBS(idx);
            body.WriteBL(CmcRgbForBareIndex(c.index));
            body.WriteRC(0);
        }
        cursor = c.end_bit;
    }
    if (data_end > cursor) body.CopyBitsFrom(data, cursor, data_end - cursor);
    return true;
}

bool ReadHandleStreamTail(std::span<const std::uint8_t> data, std::int64_t hs,
                          DwgVersion source, const ObjectHead& head, int trailing_count,
                          HandleStreamHead* out_head,
                          std::vector<io::HandleReference>* out_trailing,
                          std::int64_t* src_end, std::string* why) {
    try {
        io::BitReader hb(data);
        hb.SeekBits(hs);
        ReadHandleStreamHead(hb, source, head, out_head);
        out_trailing->clear();
        out_trailing->reserve(static_cast<std::size_t>(trailing_count));
        for (int i = 0; i < trailing_count; ++i) out_trailing->push_back(hb.ReadHandle());
        *src_end = hb.BitPosition();
    } catch (const io::BitStreamError& ex) {
        *why = std::string("句柄流解不动（") + ex.what() + "）";
        return false;
    }
    return true;
}

}
}
