#include "string_region_writer.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "edit_ops_strings.hpp"
#include "entity_frame_reencoder_ops.hpp"

#include "dwg/core/io/bit_reader.hpp"

namespace dwg::core::objects {

bool TryReadStringRegionSpan(std::span<const std::uint8_t> data, std::int64_t hs,
                              StringRegionSpan* out, std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr) *why = reason;
        return false;
    };
    if (out == nullptr) return fail("出参为空");
    *out = StringRegionSpan{};
    out->hs = hs;
    if (hs < 17 || hs > static_cast<std::int64_t>(data.size()) * 8)
        return fail("句柄流起点越界（hs<17 或越过缓冲）");
    try {
        io::BitReader fr(data);
        fr.SeekBits(hs - 1);
        if (!fr.ReadB()) return true;
        out->has_strings = true;
        fr.SeekBits(hs - 17);
        std::uint32_t data_size = fr.ReadRS();
        int size_field_bits = 17;
        if ((data_size & 0x8000) != 0) {
            if (hs < 33) return fail("尺寸字段高位扩展越出帧界");
            fr.SeekBits(hs - 33);
            data_size = (data_size & 0x7FFF) | (static_cast<std::uint32_t>(fr.ReadRS()) << 15);
            size_field_bits = 33;
        }
        out->data_size = data_size;
        out->footer_start = hs - size_field_bits;
        out->stream_start = out->footer_start - static_cast<std::int64_t>(data_size);
        if (out->stream_start < 0) return fail("串区起点为负（data_size 超过 hs 前位）");
        return true;
    } catch (const io::BitStreamError& ex) {
        return fail(ex.what());
    }
}

bool ReadTuStrings(std::span<const std::uint8_t> data, std::int64_t start,
                   std::int64_t limit, std::size_t count, std::vector<std::string>* out,
                   std::int64_t* end, std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr) *why = reason;
        return false;
    };
    if (out == nullptr) return fail("出参为空");
    out->clear();
    if (start < 0 || start > limit) return fail("串区窗起点越界");
    try {
        io::BitReader br(data);
        br.SeekBits(start);
        br.SetStringMode(io::StringMode::kTu);
        for (std::size_t i = 0; i < count; ++i) {
            out->push_back(br.ReadTV());
            if (br.BitPosition() > limit) return fail("TU 串越出串区窗");
        }
        if (end != nullptr) *end = br.BitPosition();
        return true;
    } catch (const io::BitStreamError& ex) {
        return fail(ex.what());
    }
}

bool ReadInlineTv(std::span<const std::uint8_t> data, std::int64_t at, std::string* out,
                  std::int64_t* end, std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr) *why = reason;
        return false;
    };
    if (out == nullptr) return fail("出参为空");
    if (at < 0 || at >= static_cast<std::int64_t>(data.size()) * 8) return fail("TV 起点越界");
    try {
        io::BitReader br(data);
        br.SeekBits(at);
        *out = br.ReadTV();
        if (end != nullptr) *end = br.BitPosition();
        return true;
    } catch (const io::BitStreamError& ex) {
        return fail(ex.what());
    }
}

StringRegionWrite EmitStringRegion(io::BitWriter& body, const std::vector<std::string>& strings) {
    StringRegionWrite w;
    if (strings.empty()) {
        body.WriteB(false);
        w.has_strings = false;
        w.hs_local = body.BitPosition();
        return w;
    }

    io::BitWriter strings_body;
    for (const auto& s : strings) WriteTuCentral(strings_body, s);
    const std::int64_t stream_bits = strings_body.BitPosition();
    if (stream_bits <= 0 || stream_bits > 0x7FFFFFFF) {
        w.hs_local = -1;
        return w;
    }
    const std::vector<std::uint8_t> string_bytes = strings_body.Take();
    io::BitReader strings_reader(string_bytes);
    body.CopyBits(strings_reader, stream_bits);
    w.data_size = static_cast<std::uint32_t>(stream_bits);
    w.footer_start = body.BitPosition();
    WriteStringFooter(body, w.data_size);
    body.WriteB(true);
    w.has_strings = true;
    w.hs_local = body.BitPosition();
    return w;
}

std::vector<std::uint8_t> AssembleFrameChecked(io::BitWriter& body,
                                                const StringRegionWrite& region,
                                                DwgVersion target, std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr) *why = reason;
        return std::vector<std::uint8_t>{};
    };
    if (region.hs_local < 0) return fail("串区重发不可表达（位长越界）");
    if (region.hs_local <= 0) return fail("句柄流起点非正");

    AlignByTargetPad(body, target);
    auto body_bytes = body.Take();
    io::BitWriter out;
    out.WriteMS(static_cast<std::uint32_t>(body_bytes.size()));
    const std::size_t ms_len = out.BytePosition();
    const std::int64_t body_bits = static_cast<std::int64_t>(body_bytes.size()) * 8;
    std::size_t umc_len = 0;
    if (IsR2010Plus(target)) {
        out.WriteUMC(static_cast<std::uint64_t>(std::max<std::int64_t>(0, body_bits - region.hs_local)));
        umc_len = out.BytePosition() - ms_len;
    }
    out.WriteRawBytes(body_bytes);
    out.AlignByte();
    auto full = out.Take();
    if (!IsR2010Plus(target)) {

        std::size_t type_bits = 0;
        {
            io::BitReader tr(full, ms_len);
            tr.SeekBits(static_cast<std::int64_t>(ms_len) * 8);
            (void)tr.ReadBS();
            type_bits = static_cast<std::size_t>(tr.BitPosition()) - ms_len * 8;
        }
        PatchRlBits(full, ms_len * 8 + type_bits, static_cast<std::uint32_t>(region.hs_local));
    }
    io::BitWriter fin(std::move(full));
    fin.WriteCrc16DwgFrom(0);
    auto frame = fin.Take();

    const auto check = [&](std::string* message) -> bool {
        std::size_t ms_consumed = 0;
        std::uint32_t ms_size = 0;
        if (!TryReadMs(frame, 0, ms_consumed, ms_size) || ms_size == 0) {
            *message = "MS 重读不动";
            return false;
        }
        std::int64_t hs = 0;
        if (IsR2010Plus(target)) {
            io::BitReader ub(frame, ms_consumed);
            const std::int64_t umc = static_cast<std::int64_t>(ub.ReadUMC());
            const std::size_t obj_start = ub.BytePosition();
            const std::int64_t frame_end = static_cast<std::int64_t>(obj_start) + ms_size + 2;
            hs = (frame_end - 2) * 8 - umc;
        } else {

            io::BitReader tb(frame, ms_consumed);
            (void)tb.ReadBS();
            const std::int64_t bitsize = static_cast<std::int64_t>(tb.ReadRL());
            hs = static_cast<std::int64_t>(ms_consumed) * 8 + bitsize;
        }
        const std::int64_t expect = (static_cast<std::int64_t>(ms_consumed) +
                                     static_cast<std::int64_t>(umc_len)) * 8 +
                                    region.hs_local;
        if (hs != expect) {
            *message = "信封停点不闭合（hs != 类型码前字节数*8 + hs_local）";
            return false;
        }
        io::BitReader br(frame);
        br.SeekBits(hs - 1);
        if (br.ReadB() != region.has_strings) {
            *message = "has_strings 位位置落错（hs−1 位与重发面不符）";
            return false;
        }
        if (region.has_strings) {
            if (hs < 17) {
                *message = "尺寸字段越出帧界";
                return false;
            }
            br.SeekBits(hs - 17);
            const std::uint32_t low = br.ReadRS();
            std::uint32_t data_size = low;
            if ((low & 0x8000) != 0) {
                br.SeekBits(hs - 33);
                data_size = (low & 0x7FFF) | (static_cast<std::uint32_t>(br.ReadRS()) << 15);
            }
            if (data_size != region.data_size) {
                *message = "RS data_size 与重发面不符";
                return false;
            }
        }
        return true;
    };
    std::string message;
    if (!check(&message)) {
        if (why != nullptr) *why = message;
        return {};
    }
    return frame;
}

}
