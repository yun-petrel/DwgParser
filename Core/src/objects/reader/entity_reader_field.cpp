#include "entity_reader_dispatch.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/objects/field_capture.hpp"
#include "dwg/core/version.hpp"
#include "entity_reader_families.hpp"

namespace dwg::core::objects {
namespace {

constexpr std::int64_t kMaxChildSlots = 20000;

std::string ReadTuPayload(io::BitReader& br) {
    const std::int32_t n = br.ReadBS();
    std::string utf8;
    utf8.reserve(static_cast<std::size_t>(n < 0 ? 0 : n) + 4);
    for (std::int32_t i = 0; i + 1 < n; i += 2) {
        const std::uint32_t u = static_cast<std::uint32_t>(br.ReadRC()) |
                                 (static_cast<std::uint32_t>(br.ReadRC()) << 8);
        if (u < 0x80) {
            utf8.push_back(static_cast<char>(u));
        } else if (u < 0x800) {
            utf8.push_back(static_cast<char>(0xC0 | (u >> 6)));
            utf8.push_back(static_cast<char>(0x80 | (u & 0x3F)));
        } else if (u >= 0xD800 && u <= 0xDBFF && i + 3 < n) {

            const std::uint32_t lo = static_cast<std::uint32_t>(br.ReadRC()) |
                                     (static_cast<std::uint32_t>(br.ReadRC()) << 8);
            i += 2;
            const std::uint32_t cp =
                0x10000 + ((u - 0xD800) << 10) + (lo < 0xDC00 ? 0 : lo - 0xDC00);
            utf8.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            utf8.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            utf8.push_back(static_cast<char>(0xE0 | (u >> 12)));
            utf8.push_back(static_cast<char>(0x80 | ((u >> 6) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | (u & 0x3F)));
        }
    }

    while (!utf8.empty() && utf8.back() == '\0') utf8.pop_back();
    return utf8;
}

std::string TrimTailNul(std::string s) {
    while (!s.empty() && s.back() == '\0') s.pop_back();
    return s;
}

}

std::optional<FieldCapture> TryDecodeField(std::span<const std::uint8_t> data,
                                           std::uint64_t handle, std::int64_t carry_start_bit,
                                           std::size_t obj_start_byte, std::uint32_t bitsize,
                                           std::int64_t handle_stream_start,
                                           std::int64_t body_end_bits, DwgVersion version) {
    std::optional<FieldCapture> cap(std::in_place);
    cap->handle = handle;
    io::BitReader br(data, 0);

    const std::int64_t data_end = handle_stream_start;
    if (data_end <= carry_start_bit + 32 || data_end > body_end_bits) {
        cap->fail_reason = "帧界";
        return cap;
    }

    auto fail = [&](io::BitReader& b, const std::string& why) {
        cap->fail_reason = why;
        cap->fail_bit = b.BitPosition() - carry_start_bit;
        cap->walk_end_bit = -1;
        cap->captured = false;
    };

    const bool central = IsR2007Plus(version);
    try {

        br.SeekBits(carry_start_bit + (IsR2010Plus(version) ? 0 : 32));
        if (!central) {

            cap->own_handle = br.ReadHandle().value;
            cap->unknown_bs = br.ReadBS();
            cap->num_childs = br.ReadBS();
            if (cap->num_childs < 0 || cap->num_childs > kMaxChildSlots)
                throw io::BitStreamError("num_childs 越界");
            if (IsR2004Plus(version)) cap->is_xdic_missing = br.ReadB();
            const std::string id = br.ReadTV();
            const std::string code = br.ReadTV();
            const std::int32_t num_reactors = br.ReadBS();
            if (num_reactors < 0 || num_reactors > 100000)
                throw io::BitStreamError("num_reactors 越界");
            const std::string format1 = br.ReadTV();
            const std::string format2 = br.ReadTV();
            const std::int32_t eval_option = br.ReadBS();
            const std::int32_t filing_option = br.ReadBS();
            const std::int32_t field_state = br.ReadBS();
            const std::int32_t eval_status = br.ReadBS();
            const std::int32_t eval_error_code = br.ReadBS();
            const std::string eval_error_msg = br.ReadTV();
            const std::int32_t value_dt = br.ReadBS();
            std::int64_t value_long = 0;
            double value_double = 0.0;
            std::string value_string;
            switch (value_dt) {
                case 0: value_long = br.ReadBS(); break;
                case 2: value_double = br.ReadBD(); break;
                case 4: value_string = br.ReadTV(); break;
                default: throw io::BitStreamError("主值 dt=" + std::to_string(value_dt) + " 未定谱");
            }
            const std::string value_string_301 = br.ReadTV();
            const std::int32_t vsl_98 = br.ReadBS();
            const std::int32_t num_child_values = br.ReadBS();
            if (num_child_values < 0 || num_child_values > kMaxChildSlots)
                throw io::BitStreamError("num_childval 越界");
            std::vector<FieldChildValue> childs;
            childs.reserve(static_cast<std::size_t>(num_child_values));
            for (std::int32_t i = 0; i < num_child_values; ++i) {
                FieldChildValue cv;
                cv.key = br.ReadTV();
                cv.data_type = br.ReadBS();
                switch (cv.data_type) {
                    case 0: cv.long_value = br.ReadBS(); break;
                    case 2: cv.double_value = br.ReadBD(); break;
                    case 4: cv.string_value = br.ReadTV(); break;
                    default:
                        throw io::BitStreamError("childval[" + std::to_string(i) + "].dt=" +
                                                 std::to_string(cv.data_type) + " 未定谱");
                }
                childs.push_back(std::move(cv));
            }
            if (br.BitPosition() != data_end)
                throw io::BitStreamError("停点不闭合（差 " +
                                         std::to_string(br.BitPosition() - data_end) + " 位）");

            cap->id = TrimTailNul(id);
            cap->code = TrimTailNul(code);
            cap->num_reactors = num_reactors;
            cap->format1 = TrimTailNul(format1);
            cap->format2 = TrimTailNul(format2);
            cap->evaluation_option = eval_option;
            cap->filing_option = filing_option;
            cap->field_state = field_state;
            cap->evaluation_status = eval_status;
            cap->evaluation_error_code = eval_error_code;
            cap->evaluation_error_msg = TrimTailNul(eval_error_msg);
            cap->value_data_type = value_dt;
            cap->value_long = value_long;
            cap->value_double = value_double;
            cap->value_string = value_string;
            cap->value_string_301 = TrimTailNul(value_string_301);
            cap->value_string_length_98 = vsl_98;
            cap->num_child_values = num_child_values;
            cap->child_values = std::move(childs);
            cap->walk_end_bit = br.BitPosition();
            cap->captured = true;
            return cap;
        }

        io::BitReader strings(data, 0);
        strings.SetStringMode(io::StringMode::kTu);
        if (!families::LocateStringArea(data, obj_start_byte, bitsize, &strings))
            throw io::BitStreamError("集中流串区量不出");
        const std::int64_t area_start = strings.BitPosition();
        const std::int64_t area_end = CentralFooterStart(data, data_end);
        if (area_end <= area_start) throw io::BitStreamError("集中流串区量不出");

        std::vector<std::string> central;
        for (int i = 0; i < 6; ++i) central.push_back(strings.ReadTV());

        cap->own_handle = br.ReadHandle().value;
        cap->unknown_bs = br.ReadBS();
        cap->num_childs = br.ReadBS();
        if (cap->num_childs < 0 || cap->num_childs > kMaxChildSlots)
            throw io::BitStreamError("num_childs 越界");
        cap->is_xdic_missing = br.ReadB();

        const bool has_ds_data =
            (version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032) ? br.ReadB()
                                                                              : false;
        const std::int32_t num_reactors = br.ReadBS();
        const std::int32_t unknown_z1 = br.ReadBS();
        const std::int32_t eval_option = br.ReadBS();
        const std::int32_t filing_option = br.ReadBS();
        const std::int32_t field_state = br.ReadBS();
        const std::int32_t eval_status = br.ReadBS();
        const std::int32_t eval_error_code = br.ReadBS();
        const std::int32_t main_fmt = br.ReadBS();
        const std::int32_t main_dt = br.ReadBS();
        std::int64_t main_long = 0;
        double main_double = 0.0;
        std::string main_string;
        switch (main_dt) {
            case 0: main_long = br.ReadBL(); break;
            case 2: main_double = br.ReadBD(); break;
            case 4: main_string = ReadTuPayload(br); break;
            default: throw io::BitStreamError("主值 dt=" + std::to_string(main_dt) + " 未定谱");
        }
        const std::int32_t main_unit = br.ReadBS();

        const std::int32_t vsl_98 =
            !TrimTailNul(central[5]).empty() ? static_cast<std::int32_t>(br.ReadBS()) : 0;
        const std::int32_t num_child_values = br.ReadBS();
        if (num_child_values < 0 || num_child_values > kMaxChildSlots)
            throw io::BitStreamError("num_childval 越界");
        for (std::int32_t i = 0; i < 3 * num_child_values; ++i)
            central.push_back(strings.ReadTV());
        if (strings.BitPosition() != area_end)
            throw io::BitStreamError("串区不闭合（游标 " +
                                     std::to_string(strings.BitPosition()) + " vs 区末 " +
                                     std::to_string(area_end) + "）");

        std::vector<FieldChildValue> childs;
        childs.reserve(static_cast<std::size_t>(num_child_values));
        for (std::int32_t i = 0; i < num_child_values; ++i) {
            FieldChildValue cv;
            cv.key = central[static_cast<std::size_t>(6 + 3 * i)];
            cv.format_flags = br.ReadBS();
            cv.data_type = br.ReadBS();
            switch (cv.data_type) {
                case 0: cv.long_value = br.ReadBL(); break;
                case 2: cv.double_value = br.ReadBD(); break;
                case 4: cv.string_value = ReadTuPayload(br); break;
                default:
                    throw io::BitStreamError("childval[" + std::to_string(i) + "].dt=" +
                                             std::to_string(cv.data_type) + " 未定谱");
            }
            cv.unit_type = br.ReadBS();
            childs.push_back(std::move(cv));
        }
        if (br.BitPosition() != area_start)
            throw io::BitStreamError("标量段不闭合（游标 " + std::to_string(br.BitPosition()) +
                                     " vs 串区首 " + std::to_string(area_start) + "）");

        cap->has_ds_data = has_ds_data;
        cap->id = TrimTailNul(central[0]);
        cap->code = TrimTailNul(central[1]);
        cap->num_reactors = num_reactors;
        cap->unknown_z1 = unknown_z1;
        cap->format1.clear();
        cap->format2.clear();
        cap->evaluation_option = eval_option;
        cap->filing_option = filing_option;
        cap->field_state = field_state;
        cap->evaluation_status = eval_status;
        cap->evaluation_error_code = eval_error_code;
        cap->evaluation_error_msg = TrimTailNul(central[2]);
        cap->main_fmt = main_fmt;
        cap->value_data_type = main_dt;
        cap->value_long = main_long;
        cap->value_double = main_double;
        cap->value_string = main_string;
        cap->main_unit_type = main_unit;
        cap->value_string_301 = TrimTailNul(central[5]);
        cap->value_string_length_98 = vsl_98;
        cap->main_format_string_300 = TrimTailNul(central[3]);
        cap->main_value_string_302 = TrimTailNul(central[4]);
        cap->num_child_values = num_child_values;
        cap->child_values = std::move(childs);
        cap->child_format_string_300 = TrimTailNul(central[7]);
        cap->child_value_string_302 = TrimTailNul(central[8]);
        cap->central_strings = std::move(central);
        cap->string_area_start_bit = area_start;
        cap->string_area_end_bit = area_end;
        cap->walk_end_bit = br.BitPosition();
        cap->captured = true;
        return cap;
    } catch (const io::BitStreamError& ex) {
        fail(br, ex.what());
        return cap;
    } catch (const std::exception& ex) {
        fail(br, ex.what());
        return cap;
    }
}

}
