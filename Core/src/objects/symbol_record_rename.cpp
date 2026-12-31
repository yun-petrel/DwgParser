#include "dwg/core/objects/symbol_record_rename.hpp"

#include <string>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "edit_ops_strings.hpp"
#include "named_object_reencoder_internal.hpp"
#include "reader/entity_reader_families.hpp"
#include "string_region_writer.hpp"

namespace dwg::core::objects {
namespace {

using io::BitReader;
using io::BitWriter;
using named_object_detail::BeginBody;
using named_object_detail::FrameEnvelope;
using named_object_detail::TryReadEnvelope;

std::optional<std::vector<std::uint8_t>> RenameCentralTuImpl(
    std::span<const std::uint8_t> data, const FrameEnvelope& env, DwgVersion version,
    std::size_t tu_index, const std::string& expect_current, const std::string& new_name_utf8,
    std::string* why) {
    const auto fail = [why](std::string msg) {
        if (why != nullptr) *why = std::move(msg);
        return std::nullopt;
    };
    StringRegionSpan region;
    std::string rwhy;
    if (!TryReadStringRegionSpan(data, env.hs, &region, &rwhy))
        return fail("R2007+ 串区定位失败：" + rwhy);
    if (!region.has_strings) return fail("R2007+ 帧无集中串区（has_strings=0）");
    if (region.stream_start <= env.body_bit || region.footer_start >= env.hs)
        return fail("串区窗形制不合（起点/页脚越界）");
    std::int64_t target_start = region.stream_start;
    std::int64_t target_end = region.stream_start;
    std::string cur;
    try {
        BitReader sr(data);
        sr.SeekBits(region.stream_start);
        sr.SetStringMode(io::StringMode::kTu);
        for (std::size_t i = 0; i <= tu_index; ++i) {
            target_start = sr.BitPosition();
            if (target_start > region.footer_start) return fail("TU 序号越出串区窗");
            cur = sr.ReadTV();
            target_end = sr.BitPosition();
            if (target_end > region.footer_start) return fail("TU 串越出串区窗");
        }
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("串区 TU 走查越界：") + ex.what());
    }
    if (cur != expect_current)
        return fail("串区 TU 现值「" + cur + "」≠ 模型捕获「" + expect_current + "」");
    if (!named_object_detail::TuCentralFits(new_name_utf8))
        return fail("新名超出 TU 串区长度闸");

    try {
        BitWriter body;
        BeginBody(body, env.raw_type_code, version);
        body.CopyBitsFrom(data, env.body_bit, region.stream_start - env.body_bit);
        const std::int64_t new_stream_start = body.BitPosition();
        if (target_start > region.stream_start)
            body.CopyBitsFrom(data, region.stream_start, target_start - region.stream_start);
        WriteTuCentral(body, new_name_utf8);
        if (target_end < region.footer_start)
            body.CopyBitsFrom(data, target_end, region.footer_start - target_end);
        const std::int64_t new_data_size = body.BitPosition() - new_stream_start;
        if (new_data_size <= 0 || new_data_size > 0x7FFFFFFF)
            return fail("新串区位长不可表达");
        const std::int64_t footer_start = body.BitPosition();
        WriteStringFooter(body, static_cast<std::uint32_t>(new_data_size));
        body.WriteB(true);
        StringRegionWrite region_out;
        region_out.has_strings = true;
        region_out.data_size = static_cast<std::uint32_t>(new_data_size);
        region_out.footer_start = footer_start;
        region_out.hs_local = body.BitPosition();
        const std::int64_t crc_bit = (env.frame_end - 2) * 8;
        if (env.hs < 0 || env.hs >= crc_bit) return fail("源句柄流锚不合");
        body.CopyBitsFrom(data, env.hs, crc_bit - env.hs);
        std::string awhy;
        auto bytes = AssembleFrameChecked(body, region_out, version, &awhy);
        if (bytes.empty()) return fail("装壳自证失败：" + awhy);
        if (why != nullptr) why->clear();
        return bytes;
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("改名重发越界：") + ex.what());
    }
}

}

std::optional<std::vector<std::uint8_t>> RenameInlineTvFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::int64_t tv_bit, const std::string& expect_current,
    const std::string& new_name_utf8, std::uint16_t codepage, std::string* why) {
    const auto fail = [why](std::string msg) {
        if (why != nullptr) *why = std::move(msg);
        return std::nullopt;
    };
    if (tv_bit < 0 || static_cast<std::uint64_t>(tv_bit) >= data.size() * 8ULL)
        return fail("内联 TV 锚越界");
    FrameEnvelope env;
    std::string ewhy;
    if (!TryReadEnvelope(data, ms_start, version, nullptr, &env, &ewhy))
        return fail("帧信封解不动：" + ewhy);
    const std::int64_t crc_bit = (env.frame_end - 2) * 8;
    if (tv_bit <= env.body_bit || tv_bit >= crc_bit) return fail("内联 TV 锚不在数据区");
    try {
        BitReader br(data);
        br.SeekBits(tv_bit);
        br.SetLegacyCodepage(codepage);
        const std::string cur = br.ReadTV();
        const std::int64_t tv_end = br.BitPosition();
        if (cur != expect_current)
            return fail("内联 TV 现值「" + cur + "」≠ 模型捕获「" + expect_current + "」");
        if (tv_end > env.hs) return fail("内联 TV 越出数据区");

        const auto bytes = EncodeCodepage(new_name_utf8);
        std::string back;
        {
            BitReader db(bytes);
            db.SetLegacyCodepage(codepage);
            back = db.DecodeCodePageBytes(bytes);
        }
        if (back != new_name_utf8)
            return fail("新名无法按本图码页编码（往返不自洽）");
        if (bytes.size() > 32767) return fail("新名超出内联 TV 长度闸");

        BitWriter body;
        BeginBody(body, env.raw_type_code, version);
        body.CopyBitsFrom(data, env.body_bit, tv_bit - env.body_bit);
        WriteTvInline(body, new_name_utf8);
        if (tv_end < env.hs) body.CopyBitsFrom(data, tv_end, env.hs - tv_end);
        const std::int64_t hs_local = body.BitPosition();
        body.CopyBitsFrom(data, env.hs, crc_bit - env.hs);
        auto out = named_object_detail::AssembleFrame(body, hs_local, version);
        if (why != nullptr) why->clear();
        return out;
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("内联 TV 改名越界：") + ex.what());
    }
}

std::optional<std::vector<std::uint8_t>> RenameCentralTuAtFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::size_t tu_index, const std::string& expect_current, const std::string& new_name_utf8,
    std::string* why) {
    FrameEnvelope env;
    std::string ewhy;
    if (!TryReadEnvelope(data, ms_start, version, nullptr, &env, &ewhy)) {
        if (why != nullptr) *why = "帧信封解不动：" + ewhy;
        return std::nullopt;
    }
    return RenameCentralTuImpl(data, env, version, tu_index, expect_current, new_name_utf8,
                               why);
}

std::optional<std::vector<std::uint8_t>> RenameDictionaryKeyFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    std::size_t key_index, const std::string& expect_current, const std::string& new_name_utf8,
    std::uint16_t codepage, std::string* why) {
    if (IsR2007Plus(version))
        return RenameCentralTuAtFrame(data, ms_start, version, key_index, expect_current,
                                      new_name_utf8, why);
    const auto fail = [why](std::string msg) {
        if (why != nullptr) *why = std::move(msg);
        return std::nullopt;
    };
    FrameEnvelope env;
    std::string ewhy;
    if (!TryReadEnvelope(data, ms_start, version, nullptr, &env, &ewhy))
        return fail("帧信封解不动：" + ewhy);
    std::int64_t tv_bit = -1;
    try {
        BitReader br(data);
        br.SeekBits(env.body_bit);
        (void)br.ReadHandle();
        if (!families::SkipEed(br)) return fail("EED 链解不动");
        const std::int64_t reactors = br.ReadBL();
        if (reactors < 0 || reactors > 100'000) return fail("reactors 计数越界");
        if (IsR2004Plus(version)) (void)br.ReadB();
        if (version >= DwgVersion::kAc1027) (void)br.ReadB();
        const std::int64_t num_items = br.ReadBL();
        if (num_items < 0 || static_cast<std::size_t>(num_items) <= key_index)
            return fail("字典键序号越出 num_items");
        (void)br.ReadBS();
        (void)br.ReadRC();
        br.SetLegacyCodepage(codepage);
        for (std::size_t i = 0; i <= key_index; ++i) {
            tv_bit = br.BitPosition();
            const std::string cur = br.ReadTV();
            if (i == key_index) {
                if (cur != expect_current)
                    return fail("字典键现值「" + cur + "」≠ 模型捕获「" + expect_current + "」");
            }
        }
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("字典数据区走查越界：") + ex.what());
    }
    return RenameInlineTvFrame(data, ms_start, version, tv_bit, expect_current, new_name_utf8,
                               codepage, why);
}

std::optional<std::vector<std::uint8_t>> RenameSymbolRecordFrame(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion version,
    const std::string& expect_current, const std::string& new_name_utf8,
    std::uint16_t codepage, std::string* why) {
    const auto fail = [why](std::string msg) {
        if (why != nullptr) *why = std::move(msg);
        return std::nullopt;
    };
    FrameEnvelope env;
    std::string ewhy;
    if (!TryReadEnvelope(data, ms_start, version, nullptr, &env, &ewhy))
        return fail("帧信封解不动：" + ewhy);
    if (IsR2007Plus(version)) {
        return RenameCentralTuImpl(data, env, version, 0, expect_current, new_name_utf8, why);
    }

    std::int64_t tv_bit = -1;
    try {
        BitReader br(data);
        br.SeekBits(env.body_bit);
        (void)br.ReadHandle();
        if (!families::SkipEed(br)) return fail("EED 链解不动");
        const std::int64_t reactors = br.ReadBL();
        if (reactors < 0 || reactors > 100'000) return fail("reactors 计数越界");
        if (IsR2004Plus(version)) (void)br.ReadB();
        if (version >= DwgVersion::kAc1027) (void)br.ReadB();
        tv_bit = br.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return fail(std::string("公共头走查越界：") + ex.what());
    }
    return RenameInlineTvFrame(data, ms_start, version, tv_bit, expect_current, new_name_utf8,
                               codepage, why);
}

}
