#include "dwg/core/objects/edit_ops.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {
namespace {

constexpr std::int16_t kBlockHeaderCode = 0x31;

int BlBitLength(std::uint64_t v) {
    if (v == 0 || v == 256) return 2;
    if (v >= 1 && v <= 255) return 10;
    return 34;
}

int HandleRefBits(int code, std::uint64_t value) {
    io::BitWriter w;
    w.WriteHandleRef(code, value);
    return static_cast<int>(w.BitPosition());
}

int TypeCodeBits(DwgVersion version, std::int16_t type_code) {
    io::BitWriter w;
    if (IsR2010Plus(version)) {
        w.WriteBOT(type_code);
    } else {
        w.WriteBS(type_code);
    }
    return static_cast<int>(w.BitPosition());
}

bool SkipEedLocal(io::BitReader& br) {
    int guard = 0;
    while (guard++ < 4096) {
        const std::int16_t size = br.ReadBS();
        if (size < 0) return false;
        if (size == 0) return true;
        (void)br.ReadHandle();
        for (std::int16_t i = 0; i < size && !br.EndOfStream(); ++i) (void)br.ReadRC();
    }
    return false;
}

}

std::optional<std::vector<std::uint8_t>> PatchBlockHeaderAttachOwned(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& header_frame,
    DwgVersion version, std::uint64_t new_owned_handle, std::string* why) {
    return PatchBlockHeaderAttachOwnedMulti(objects, header_frame, version,
                                            {new_owned_handle}, why);
}

std::optional<std::vector<std::uint8_t>> PatchBlockHeaderAttachOwnedMulti(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& header_frame,
    DwgVersion version, const std::vector<std::uint64_t>& new_owned_handles,
    std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    if (header_frame.TypeCode() != kBlockHeaderCode) {
        return fail(std::string("块头挂接失败：落点帧不是 BLOCK_HEADER(0x31)。"));
    }
    if (new_owned_handles.empty() ||
        std::any_of(new_owned_handles.begin(), new_owned_handles.end(),
                    [](std::uint64_t h) { return h == 0; })) {
        return fail(std::string("块头挂接失败：新 owned 句柄为空或含 0。"));
    }

    std::size_t obj_start = header_frame.BodyStart();
    std::uint32_t bitsize = 0;
    std::int64_t data_start_bit = 0;
    if (IsR2010Plus(version)) {
        io::BitReader hb(objects, header_frame.BodyStart());
        const std::uint64_t handlestream = hb.ReadUMC();
        obj_start = hb.BytePosition();
        const std::uint64_t declared_bits =
            static_cast<std::uint64_t>(header_frame.BodyEnd() > obj_start
                                           ? header_frame.BodyEnd() - obj_start
                                           : 0) * 8;
        const std::uint64_t bits =
            handlestream <= declared_bits ? declared_bits - handlestream : 0;
        bitsize = static_cast<std::uint32_t>(bits < declared_bits ? bits : declared_bits);
        data_start_bit = static_cast<std::int64_t>(obj_start) * 8 +
                         TypeCodeBits(version, header_frame.TypeCode());
    } else {
        io::BitReader rl(objects);
        rl.SeekBits(header_frame.TypeEndBit());
        bitsize = static_cast<std::uint32_t>(rl.ReadRL());
        data_start_bit = header_frame.TypeEndBit() + 32;
    }
    const std::int64_t hs = static_cast<std::int64_t>(obj_start) * 8 + bitsize;
    const std::int64_t data_end_bit = static_cast<std::int64_t>(header_frame.BodyEnd()) * 8;
    if (hs <= data_start_bit || data_end_bit < hs) {
        return fail(std::string("块头挂接失败：BLOCK_HEADER 帧锚不合（数据区/句柄流越界）。"));
    }

    io::BitReader br(objects);
    br.SeekBits(data_start_bit);
    (void)br.ReadHandle();
    if (!SkipEedLocal(br)) return fail(std::string("块头挂接失败：EED 解不开。"));
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) {
        return fail(std::string("块头挂接失败：num_reactors 越界。"));
    }
    bool xdic_missing = false;
    if (IsR2004Plus(version)) xdic_missing = br.ReadB();
    if (version >= DwgVersion::kAc1027) (void)br.ReadB();
    if (IsR2007Plus(version)) {
        (void)br.ReadBS();
    } else {
        if (br.ReadTV().empty()) return fail(std::string("块头挂接失败：块名 TV 解不开。"));
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadB();
    }
    for (int i = 0; i < 5; ++i) (void)br.ReadB();
    const std::int64_t no_bit = br.BitPosition();
    const std::int64_t num_owned = br.ReadBL();
    const int no_bits = static_cast<int>(br.BitPosition() - no_bit);
    if (num_owned < 0 || num_owned > 4096) {
        return fail(std::string("块头挂接失败：num_owned 越界。"));
    }

    const auto new_count = static_cast<std::int64_t>(new_owned_handles.size());
    if (BlBitLength(static_cast<std::uint64_t>(num_owned + new_count)) != no_bits) {
        return fail(std::string(
            "块头挂接失败：num_owned 加计后位宽变化（0/255 边界），本刀不同宽不落。"));
    }

    io::BitReader hb(objects);
    hb.SeekBits(hs);
    (void)hb.ReadHandle();
    for (std::int64_t i = 0; i < num_reactors; ++i) (void)hb.ReadHandle();
    if (!IsR2004Plus(version) || !xdic_missing) (void)hb.ReadHandle();
    std::int64_t owned_end_bit = -1;
    {
        int prev_code = -1;
        std::int64_t p = hs;
        while (p + 8 <= data_end_bit) {
            hb.SeekBits(p);
            const int cc = hb.ReadRC();
            const int n = cc & 0xF, code = cc >> 4;
            const int bits = 8 + n * 8;
            if (p + bits > data_end_bit) break;
            if (code == 0 && n == 0) break;
            if (code == 3 && prev_code == 5) {
                std::int64_t q = p + bits;
                bool shape_ok = true;
                for (std::int64_t i = 0; i < num_owned; ++i) {
                    if (q + 8 > data_end_bit) {
                        shape_ok = false;
                        break;
                    }
                    hb.SeekBits(q);
                    const int c2 = hb.ReadRC();
                    const int n2 = c2 & 0xF, code2 = c2 >> 4;
                    const int b2 = 8 + n2 * 8;
                    if (code2 != 3 || q + b2 > data_end_bit) {
                        shape_ok = false;
                        break;
                    }
                    q += b2;
                }
                if (shape_ok) owned_end_bit = q;
                break;
            }
            prev_code = code;
            p += bits;
        }
    }
    if (owned_end_bit < 0) {
        return fail(std::string("块头挂接失败：owned 向量形状不合"
                                "（(5,·)→(3,·)→N×(3,·) 谱不闭合），宁不改。"));
    }

    int new_ref_bits = 0;
    for (const std::uint64_t h : new_owned_handles) {
        new_ref_bits += HandleRefBits(3, h);
    }
    const std::int64_t main_data_bits = hs - data_start_bit;
    const std::int64_t handle_bits = (data_end_bit - hs) + new_ref_bits;
    const int type_bits = TypeCodeBits(version, header_frame.TypeCode());

    io::BitWriter content;
    content.CopyBitsFrom(objects, data_start_bit, no_bit - data_start_bit);
    content.WriteBL(static_cast<std::uint32_t>(num_owned + new_count));
    content.CopyBitsFrom(objects, no_bit + no_bits, hs - (no_bit + no_bits));
    content.CopyBitsFrom(objects, hs, owned_end_bit - hs);
    for (const std::uint64_t h : new_owned_handles) content.WriteHandleRef(3, h);
    content.CopyBitsFrom(objects, owned_end_bit, data_end_bit - owned_end_bit);
    const std::int64_t content_bits = content.BitPosition();
    const auto content_bytes = content.Take();

    io::BitWriter main;
    main.AlignByte();
    const std::size_t ms_start = main.BytePosition();
    if (!IsR2010Plus(version)) {
        const std::int64_t total_bits = type_bits + 32 + main_data_bits + handle_bits;
        const std::uint32_t size = static_cast<std::uint32_t>((total_bits + 7) / 8);
        main.WriteMS(size);
        {
            io::BitWriter tw;
            tw.WriteBS(header_frame.TypeCode());
            auto tb = tw.Take();
            main.CopyBitsFrom(tb, 0, type_bits);
        }
        main.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + main_data_bits));
        main.CopyBitsFrom(content_bytes, 0, content_bits);
        main.AlignByte();
    } else {
        const std::int64_t p = type_bits + main_data_bits;
        const std::int64_t q = p + handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        const std::uint32_t size = static_cast<std::uint32_t>((q + pad) / 8);
        const std::uint32_t hs_bits = static_cast<std::uint32_t>(handle_bits + pad);
        main.WriteMS(size);
        main.WriteUMC(hs_bits);
        {
            io::BitWriter tw;
            tw.WriteBOT(header_frame.TypeCode());
            auto tb = tw.Take();
            main.CopyBitsFrom(tb, 0, type_bits);
        }
        main.CopyBitsFrom(content_bytes, 0, content_bits);
        main.AlignByte();
    }
    main.WriteCrc16DwgFrom(ms_start);
    return main.Take();
}

std::optional<std::vector<std::uint8_t>> PatchBlockHeaderRemoveOwned(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& header_frame,
    DwgVersion version, const std::vector<std::uint64_t>& dropped_handles,
    std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    if (header_frame.TypeCode() != kBlockHeaderCode) {
        return fail(std::string("块头摘除失败：落点帧不是 BLOCK_HEADER(0x31)。"));
    }
    if (dropped_handles.empty() ||
        std::any_of(dropped_handles.begin(), dropped_handles.end(),
                    [](std::uint64_t h) { return h == 0; })) {
        return fail(std::string("块头摘除失败：摘除集为空或含 0。"));
    }

    std::size_t obj_start = header_frame.BodyStart();
    std::uint32_t bitsize = 0;
    std::int64_t data_start_bit = 0;
    if (IsR2010Plus(version)) {
        io::BitReader hb(objects, header_frame.BodyStart());
        const std::uint64_t handlestream = hb.ReadUMC();
        obj_start = hb.BytePosition();
        const std::uint64_t declared_bits =
            static_cast<std::uint64_t>(header_frame.BodyEnd() > obj_start
                                           ? header_frame.BodyEnd() - obj_start
                                           : 0) * 8;
        const std::uint64_t bits =
            handlestream <= declared_bits ? declared_bits - handlestream : 0;
        bitsize = static_cast<std::uint32_t>(bits < declared_bits ? bits : declared_bits);
        data_start_bit = static_cast<std::int64_t>(obj_start) * 8 +
                         TypeCodeBits(version, header_frame.TypeCode());
    } else {
        io::BitReader rl(objects);
        rl.SeekBits(header_frame.TypeEndBit());
        bitsize = static_cast<std::uint32_t>(rl.ReadRL());
        data_start_bit = header_frame.TypeEndBit() + 32;
    }
    const std::int64_t hs = static_cast<std::int64_t>(obj_start) * 8 + bitsize;
    const std::int64_t data_end_bit = static_cast<std::int64_t>(header_frame.BodyEnd()) * 8;
    if (hs <= data_start_bit || data_end_bit < hs) {
        return fail(std::string("块头摘除失败：BLOCK_HEADER 帧锚不合（数据区/句柄流越界）。"));
    }

    io::BitReader br(objects);
    br.SeekBits(data_start_bit);
    (void)br.ReadHandle();
    if (!SkipEedLocal(br)) return fail(std::string("块头摘除失败：EED 解不开。"));
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) {
        return fail(std::string("块头摘除失败：num_reactors 越界。"));
    }
    bool xdic_missing = false;
    if (IsR2004Plus(version)) xdic_missing = br.ReadB();
    if (version >= DwgVersion::kAc1027) (void)br.ReadB();
    if (IsR2007Plus(version)) {
        (void)br.ReadBS();
    } else {
        if (br.ReadTV().empty()) return fail(std::string("块头摘除失败：块名 TV 解不开。"));
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadB();
    }
    for (int i = 0; i < 5; ++i) (void)br.ReadB();
    const std::int64_t no_bit = br.BitPosition();
    const std::int64_t num_owned = br.ReadBL();
    const int no_bits = static_cast<int>(br.BitPosition() - no_bit);
    if (num_owned < 0 || num_owned > 4096) {
        return fail(std::string("块头摘除失败：num_owned 越界。"));
    }

    io::BitReader hb(objects);
    hb.SeekBits(hs);
    (void)hb.ReadHandle();
    for (std::int64_t i = 0; i < num_reactors; ++i) (void)hb.ReadHandle();
    if (!IsR2004Plus(version) || !xdic_missing) (void)hb.ReadHandle();
    struct OwnedRef {
        std::int64_t bit = 0;
        int bits = 0;
        std::uint64_t value = 0;
    };
    std::vector<OwnedRef> owned_refs;
    {
        int prev_code = -1;
        std::int64_t p = hs;
        bool in_owned = false;
        while (p + 8 <= data_end_bit) {
            hb.SeekBits(p);
            const int cc = hb.ReadRC();
            const int n = cc & 0xF, code = cc >> 4;
            const int bits = 8 + n * 8;
            if (p + bits > data_end_bit) break;
            if (code == 0 && n == 0) break;
            if (code == 3 && prev_code == 5) in_owned = true;
            if (in_owned && code == 3) {
                std::uint64_t v = 0;
                for (int i = 0; i < n; ++i) {
                    v = (v << 8) | static_cast<std::uint64_t>(objects[static_cast<std::size_t>(
                            (p + 8) / 8) + static_cast<std::size_t>(i)]);
                }
                owned_refs.push_back({p, bits, v});
                if (static_cast<std::int64_t>(owned_refs.size()) >= num_owned) {

                    break;
                }
            } else if (in_owned) {
                return fail(std::string("块头摘除失败：owned 向量谱不合"
                                        "（向量段混入非 (3,·) 引用），宁不改。"));
            }
            prev_code = code;
            p += bits;
        }
    }
    if (static_cast<std::int64_t>(owned_refs.size()) != num_owned || owned_refs.empty()) {
        return fail(std::string("块头摘除失败：owned 向量形状不合"
                                "（(5,·)→(3,·)→N×(3,·) 谱不闭合），宁不改。"));
    }

    for (const std::uint64_t h : dropped_handles) {
        if (std::none_of(owned_refs.begin(), owned_refs.end(),
                         [h](const OwnedRef& r) { return r.value == h; })) {
            return fail(std::string("块头摘除失败：摘除句柄 ") + std::to_string(h) +
                        " 不在 owned 向量（账不合），宁不改。");
        }
    }
    const std::int64_t kept =
        num_owned - static_cast<std::int64_t>(dropped_handles.size());

    if (BlBitLength(static_cast<std::uint64_t>(kept)) != no_bits) {
        return fail(std::string(
            "块头摘除失败：num_owned 减计后位宽变化（0/255 边界），本刀不同宽不落。"));
    }

    const std::int64_t owned_start_bit = owned_refs.front().bit;
    const std::int64_t owned_end_bit = owned_refs.back().bit + owned_refs.back().bits;
    std::int64_t dropped_bits = 0;
    for (const auto& r : owned_refs) {
        if (std::any_of(dropped_handles.begin(), dropped_handles.end(),
                        [&r](std::uint64_t h) { return h == r.value; })) {
            dropped_bits += r.bits;
        }
    }
    const std::int64_t main_data_bits = hs - data_start_bit;
    const std::int64_t handle_bits = (data_end_bit - hs) - dropped_bits;

    io::BitWriter content;
    content.CopyBitsFrom(objects, data_start_bit, no_bit - data_start_bit);
    content.WriteBL(static_cast<std::uint32_t>(kept));
    content.CopyBitsFrom(objects, no_bit + no_bits, hs - (no_bit + no_bits));
    content.CopyBitsFrom(objects, hs, owned_start_bit - hs);
    for (const auto& r : owned_refs) {
        if (std::none_of(dropped_handles.begin(), dropped_handles.end(),
                         [&r](std::uint64_t h) { return h == r.value; })) {
            content.CopyBitsFrom(objects, r.bit, r.bits);
        }
    }
    content.CopyBitsFrom(objects, owned_end_bit, data_end_bit - owned_end_bit);
    const std::int64_t content_bits = content.BitPosition();
    const auto content_bytes = content.Take();

    io::BitWriter main;
    main.AlignByte();
    const std::size_t ms_start = main.BytePosition();
    const int type_bits = TypeCodeBits(version, header_frame.TypeCode());
    if (!IsR2010Plus(version)) {
        const std::int64_t total_bits = type_bits + 32 + main_data_bits + handle_bits;
        const std::uint32_t size = static_cast<std::uint32_t>((total_bits + 7) / 8);
        main.WriteMS(size);
        {
            io::BitWriter tw;
            tw.WriteBS(header_frame.TypeCode());
            auto tb = tw.Take();
            main.CopyBitsFrom(tb, 0, type_bits);
        }
        main.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + main_data_bits));
        main.CopyBitsFrom(content_bytes, 0, content_bits);
        main.AlignByte();
    } else {
        const std::int64_t p = type_bits + main_data_bits;
        const std::int64_t q = p + handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        const std::uint32_t size = static_cast<std::uint32_t>((q + pad) / 8);
        const std::uint32_t hs_bits = static_cast<std::uint32_t>(handle_bits + pad);
        main.WriteMS(size);
        main.WriteUMC(hs_bits);
        {
            io::BitWriter tw;
            tw.WriteBOT(header_frame.TypeCode());
            auto tb = tw.Take();
            main.CopyBitsFrom(tb, 0, type_bits);
        }
        main.CopyBitsFrom(content_bytes, 0, content_bits);
        main.AlignByte();
    }
    main.WriteCrc16DwgFrom(ms_start);
    return main.Take();
}

std::optional<std::vector<std::uint8_t>> PatchBlockHeaderRetargetOwned(
    const std::vector<std::uint8_t>& objects, const ObjectFrame& header_frame,
    DwgVersion version, const std::vector<std::uint64_t>& dropped_handles,
    const std::vector<std::uint64_t>& added_handles, std::string* why) {
    const auto fail = [why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return std::nullopt;
    };
    if (header_frame.TypeCode() != kBlockHeaderCode) {
        return fail(std::string("块头重指失败：落点帧不是 BLOCK_HEADER(0x31)。"));
    }
    if (std::any_of(added_handles.begin(), added_handles.end(),
                    [](std::uint64_t h) { return h == 0; })) {
        return fail(std::string("块头重指失败：新增 owned 句柄含 0。"));
    }

    std::size_t obj_start = header_frame.BodyStart();
    std::uint32_t bitsize = 0;
    std::int64_t data_start_bit = 0;
    if (IsR2010Plus(version)) {
        io::BitReader hb(objects, header_frame.BodyStart());
        const std::uint64_t handlestream = hb.ReadUMC();
        obj_start = hb.BytePosition();
        const std::uint64_t declared_bits =
            static_cast<std::uint64_t>(header_frame.BodyEnd() > obj_start
                                           ? header_frame.BodyEnd() - obj_start
                                           : 0) * 8;
        const std::uint64_t bits =
            handlestream <= declared_bits ? declared_bits - handlestream : 0;
        bitsize = static_cast<std::uint32_t>(bits < declared_bits ? bits : declared_bits);
        data_start_bit = static_cast<std::int64_t>(obj_start) * 8 +
                         TypeCodeBits(version, header_frame.TypeCode());
    } else {
        io::BitReader rl(objects);
        rl.SeekBits(header_frame.TypeEndBit());
        bitsize = static_cast<std::uint32_t>(rl.ReadRL());
        data_start_bit = header_frame.TypeEndBit() + 32;
    }
    const std::int64_t hs = static_cast<std::int64_t>(obj_start) * 8 + bitsize;
    const std::int64_t data_end_bit = static_cast<std::int64_t>(header_frame.BodyEnd()) * 8;
    if (hs <= data_start_bit || data_end_bit < hs) {
        return fail(std::string("块头重指失败：BLOCK_HEADER 帧锚不合（数据区/句柄流越界）。"));
    }

    io::BitReader br(objects);
    br.SeekBits(data_start_bit);
    (void)br.ReadHandle();
    if (!SkipEedLocal(br)) return fail(std::string("块头重指失败：EED 解不开。"));
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) {
        return fail(std::string("块头重指失败：num_reactors 越界。"));
    }
    bool xdic_missing = false;
    if (IsR2004Plus(version)) xdic_missing = br.ReadB();
    if (version >= DwgVersion::kAc1027) (void)br.ReadB();
    if (IsR2007Plus(version)) {
        (void)br.ReadBS();
    } else {
        if (br.ReadTV().empty()) return fail(std::string("块头重指失败：块名 TV 解不开。"));
        (void)br.ReadB();
        (void)br.ReadBS();
        (void)br.ReadB();
    }
    for (int i = 0; i < 5; ++i) (void)br.ReadB();
    const std::int64_t no_bit = br.BitPosition();
    const std::int64_t num_owned = br.ReadBL();
    const int no_bits = static_cast<int>(br.BitPosition() - no_bit);
    if (num_owned < 0 || num_owned > 4096) {
        return fail(std::string("块头重指失败：num_owned 越界。"));
    }

    io::BitReader hb(objects);
    hb.SeekBits(hs);
    (void)hb.ReadHandle();
    for (std::int64_t i = 0; i < num_reactors; ++i) (void)hb.ReadHandle();
    if (!IsR2004Plus(version) || !xdic_missing) (void)hb.ReadHandle();
    struct OwnedRef {
        std::int64_t bit = 0;
        int bits = 0;
        std::uint64_t value = 0;
    };
    std::vector<OwnedRef> owned_refs;
    std::int64_t owned_start_bit = -1;
    std::int64_t owned_end_bit = -1;
    {
        int prev_code = -1;
        std::int64_t p = hs;
        while (p + 8 <= data_end_bit) {
            hb.SeekBits(p);
            const int cc = hb.ReadRC();
            const int n = cc & 0xF, code = cc >> 4;
            const int bits = 8 + n * 8;
            if (p + bits > data_end_bit) break;
            if (code == 0 && n == 0) break;
            if (code == 3 && prev_code == 5) {
                std::int64_t q = p + bits;
                bool shape_ok = true;
                for (std::int64_t i = 0; i < num_owned; ++i) {
                    if (q + 8 > data_end_bit) {
                        shape_ok = false;
                        break;
                    }
                    hb.SeekBits(q);
                    const int c2 = hb.ReadRC();
                    const int n2 = c2 & 0xF, code2 = c2 >> 4;
                    const int b2 = 8 + n2 * 8;
                    if (code2 != 3 || q + b2 > data_end_bit) {
                        shape_ok = false;
                        break;
                    }
                    std::uint64_t v = 0;
                    for (int k = 0; k < n2; ++k) v = (v << 8) | static_cast<std::uint64_t>(hb.ReadRC());
                    owned_refs.push_back({q, b2, v});
                    q += b2;
                }
                if (shape_ok && static_cast<std::int64_t>(owned_refs.size()) == num_owned) {
                    owned_start_bit = p + bits;
                    owned_end_bit = q;
                }
                break;
            }
            prev_code = code;
            p += bits;
        }
    }
    if (owned_start_bit < 0) {
        return fail(std::string("块头重指失败：owned 向量形状不合"
                                "（(5,·)→(3,·)→N×(3,·) 谱不闭合），宁不改。"));
    }

    const auto is_dropped = [&dropped_handles](std::uint64_t v) {
        return std::any_of(dropped_handles.begin(), dropped_handles.end(),
                           [v](std::uint64_t h) { return h == v; });
    };
    std::vector<OwnedRef> kept;
    for (const auto& r : owned_refs) {
        if (!is_dropped(r.value)) kept.push_back(r);
    }
    const std::int64_t final_count =
        static_cast<std::int64_t>(kept.size()) + static_cast<std::int64_t>(added_handles.size());

    const int new_no_bits = BlBitLength(static_cast<std::uint64_t>(final_count));
    const std::int64_t main_data_bits = hs - data_start_bit;
    const std::int64_t new_data_bits = main_data_bits - no_bits + new_no_bits;

    int new_ref_bits = 0;
    for (const std::uint64_t h : added_handles) {
        new_ref_bits += HandleRefBits(3, h);
    }
    std::int64_t kept_bits = 0;
    for (const auto& r : kept) kept_bits += r.bits;
    const std::int64_t handle_bits =
        (data_end_bit - hs) - (owned_end_bit - owned_start_bit) + kept_bits + new_ref_bits;

    io::BitWriter content;
    content.CopyBitsFrom(objects, data_start_bit, no_bit - data_start_bit);
    content.WriteBL(static_cast<std::uint32_t>(final_count));
    content.CopyBitsFrom(objects, no_bit + no_bits, hs - (no_bit + no_bits));
    content.CopyBitsFrom(objects, hs, owned_start_bit - hs);
    for (const auto& r : kept) content.CopyBitsFrom(objects, r.bit, r.bits);
    for (const std::uint64_t h : added_handles) content.WriteHandleRef(3, h);
    content.CopyBitsFrom(objects, owned_end_bit, data_end_bit - owned_end_bit);
    const std::int64_t content_bits = content.BitPosition();
    const auto content_bytes = content.Take();

    io::BitWriter main;
    main.AlignByte();
    const std::size_t ms_start = main.BytePosition();
    const int type_bits = TypeCodeBits(version, header_frame.TypeCode());
    if (!IsR2010Plus(version)) {

        const std::int64_t total_bits = type_bits + 32 + new_data_bits + handle_bits;
        const std::uint32_t size = static_cast<std::uint32_t>((total_bits + 7) / 8);
        main.WriteMS(size);
        {
            io::BitWriter tw;
            tw.WriteBS(header_frame.TypeCode());
            auto tb = tw.Take();
            main.CopyBitsFrom(tb, 0, type_bits);
        }
        main.WriteRL(static_cast<std::uint32_t>(type_bits + 32 + new_data_bits));
        main.CopyBitsFrom(content_bytes, 0, content_bits);
        main.AlignByte();
    } else {
        const std::int64_t p = type_bits + new_data_bits;
        const std::int64_t q = p + handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        const std::uint32_t size = static_cast<std::uint32_t>((q + pad) / 8);
        const std::uint32_t hs_bits = static_cast<std::uint32_t>(handle_bits + pad);
        main.WriteMS(size);
        main.WriteUMC(hs_bits);
        {
            io::BitWriter tw;
            tw.WriteBOT(header_frame.TypeCode());
            auto tb = tw.Take();
            main.CopyBitsFrom(tb, 0, type_bits);
        }
        main.CopyBitsFrom(content_bytes, 0, content_bits);
        main.AlignByte();
    }
    main.WriteCrc16DwgFrom(ms_start);
    return main.Take();
}

}
