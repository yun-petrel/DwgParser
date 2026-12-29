#include "dwg/core/format/header_vars.hpp"

#include <array>
#include <cstring>
#include <string_view>
#include <utility>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::format {
namespace {

constexpr std::array<const char*, 22> kOrder = {
    "R_13b1", "R_13b2", "R_13",   "R_13c3", "R_14",   "R_2000b", "R_2000",
    "R_2000i", "R_2002", "R_2004a", "R_2004b", "R_2004c", "R_2004", "R_2007a",
    "R_2007b", "R_2007", "R_2010b", "R_2010", "R_2013b", "R_2013", "R_2018b",
    "R_2018"};
constexpr int kIdxR2004a = 9;
constexpr int kIdxR2007 = 15;
constexpr int kIdxR2010 = 17;
constexpr int kIdxR2013b = 18;

int VersionIndex(DwgVersion v) {
    switch (v) {
        case DwgVersion::kAc1015: return 6;
        case DwgVersion::kAc1018: return 12;
        case DwgVersion::kAc1021: return 15;
        case DwgVersion::kAc1024: return 17;
        case DwgVersion::kAc1027: return 19;
        case DwgVersion::kAc1032: return 21;
        default: return 6;
    }
}

constexpr std::array<std::uint8_t, 16> kBeginSentinel = {
    0xcf, 0x7b, 0x1f, 0x23, 0xfd, 0xde, 0x38, 0xa9,
    0x5f, 0x7c, 0x68, 0xb8, 0x4e, 0x6d, 0x33, 0x5f};

}

HeaderVars DecodeHeaderVars(std::span<const std::uint8_t> data, DwgVersion version) {
    if (data.size() < 24) throw io::BitStreamError("头部变量节不足 24 字节");
    for (std::size_t i = 0; i < kBeginSentinel.size(); ++i) {
        if (data[i] != kBeginSentinel[i])
            throw io::BitStreamError("头部变量节 begin sentinel 不符");
    }

    const int vi = VersionIndex(version);
    io::BitReader main(data);
    main.SeekBits(128);
    (void)main.ReadRL();
    if (vi >= kIdxR2007) {

        if (vi >= kIdxR2010) (void)main.ReadRL();
        (void)main.ReadRL();
    }

    HeaderVars out;

    if (vi >= kIdxR2013b) (void)main.ReadBLL();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    if (vi <= 12) {
        (void)main.ReadTV();
        (void)main.ReadTV();
        (void)main.ReadTV();
        (void)main.ReadTV();
    }
    (void)main.ReadBL();
    (void)main.ReadBL();
    if (vi <= 4) (void)main.ReadBS();
    if (vi <= 6) (void)main.ReadHandle();

    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    out.psltscale = main.ReadB();
    (void)main.ReadB();
    if (vi >= kIdxR2004a) (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadB();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    out.pdmode = main.ReadBS();
    if (vi >= kIdxR2004a) {
        (void)main.ReadBL();
        (void)main.ReadBL();
        (void)main.ReadBL();
    }
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    (void)main.ReadBS();
    out.ltscale = main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    out.pdsize = main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    (void)main.ReadBD();
    out.celtscale = main.ReadBD();
    out.decoded = true;
    return out;
}

enum class HvCondKind { kSince, kUntil, kPre, kVersions, kCepsn3 };
struct HvCond {
    HvCondKind kind;
    const char* a;
    const char* b;
};
struct HvField {
    const char* name;
    const char* type;
    std::uint8_t cond_count = 0;
    HvCond conds[2] = {};
};

const std::array<HvField, 359> kHvFields = {
    {
#include "hv_field_table.inc"
    }
};

int VersionIndexOf(const char* name) {
    if (name == nullptr) return -1;
    for (int i = 0; i < static_cast<int>(kOrder.size()); ++i)
        if (std::strcmp(kOrder[static_cast<std::size_t>(i)], name) == 0) return i;
    return -1;
}

bool HvActive(const HvField& f, int vi) {
    for (int i = 0; i < f.cond_count; ++i) {
        const auto& c = f.conds[static_cast<std::size_t>(i)];
        switch (c.kind) {
            case HvCondKind::kSince:
                if (vi < VersionIndexOf(c.a)) return false;
                break;
            case HvCondKind::kUntil:
                if (vi > VersionIndexOf(c.a)) return false;
                break;
            case HvCondKind::kPre:
                if (vi >= VersionIndexOf(c.a)) return false;
                break;
            case HvCondKind::kVersions:
                if (vi < VersionIndexOf(c.a) || vi > VersionIndexOf(c.b)) return false;
                break;
            case HvCondKind::kCepsn3:
                break;
        }
    }
    return true;
}

bool HvCpsnGate(const HvBag& values) {
    const auto it = values.find("CEPSNTYPE");
    if (it == values.end()) return false;
    const auto* i = std::get_if<std::int64_t>(&it->second);
    return i != nullptr && *i == 3;
}

HvCmc ReadHvCmc(io::BitReader& main, io::BitReader& str, bool r7, bool r2004) {
    const std::int64_t index = main.ReadBS();
    if (!r2004) {
        if (index == 256) return HvCmc{0, static_cast<std::int64_t>(static_cast<std::int32_t>(0xC0000000u)), 0, {}, {}};
        if (index == 0) return HvCmc{0, static_cast<std::int64_t>(static_cast<std::int32_t>(0xC1000000u)), 0, {}, {}};
        return HvCmc{index,
                     static_cast<std::int64_t>(static_cast<std::int32_t>(0xC2000000u |
                                                                          (static_cast<std::uint32_t>(index) & 0xFFFFFFu))),
                     0, {}, {}};
    }
    const std::int64_t rgb = main.ReadBL();
    const int flag = main.ReadRC();
    std::string name;
    std::string book;
    if (flag < 4) {
        io::BitReader& s = r7 ? str : main;
        if ((flag & 1) != 0) name = s.ReadTV();
        if ((flag & 2) != 0) book = s.ReadTV();
    }
    return HvCmc{index, rgb, flag, std::move(name), std::move(book)};
}

HvBag DecodeHeaderVarsFull(std::span<const std::uint8_t> data, DwgVersion version) {
    if (data.size() < 32) throw io::BitStreamError("头部变量节不足 32 字节");
    for (std::size_t i = 0; i < kBeginSentinel.size(); ++i) {
        if (data[i] != kBeginSentinel[i])
            throw io::BitStreamError("头部变量节 begin sentinel 不符");
    }

    const int vi = VersionIndex(version);
    const bool r7 = vi >= kIdxR2007;
    io::BitReader main(data);
    main.SeekBits(128);
    (void)main.ReadRL();
    io::BitReader str(data);
    io::BitReader hdl(data);
    if (r7) {

        const bool has_hi = vi >= kIdxR2010;
        if (has_hi) (void)main.ReadRL();
        const std::int64_t bitsize = main.ReadRL();
        hdl.SeekBits(160 + (has_hi ? 32 : 0) + bitsize);
        const std::int64_t sbase = hdl.BitPosition() - 1;
        io::BitReader sb(data);
        sb.SeekBits(sbase);
        const bool endbit = sb.ReadB() != 0;
        int dsz = 0;
        if (endbit) {
            io::BitReader s2(data);
            s2.SeekBits(sbase - 16);
            dsz = s2.ReadRS();
            if ((dsz & 0x8000) != 0) {
                io::BitReader s3(data);
                s3.SeekBits(sbase - 32);
                const int hi = s3.ReadRS();
                dsz = (dsz & 0x7FFF) | (hi << 15);
            }
        }
        str.SeekBits(sbase - 16 - dsz);
        str.SetStringMode(io::StringMode::kTu);
    }

    HvBag values;
    auto read_handle = [](io::BitReader& r) {
        const auto h = r.ReadHandle();
        return HvHandle{h.code, h.value};
    };
    for (const auto& f : kHvFields) {
        if (!HvActive(f, vi)) continue;
        if (std::strcmp(f.name, "CPSNID") == 0 && !HvCpsnGate(values)) continue;
        if (r7 && (std::strcmp(f.name, "unknown_54") == 0 || std::strcmp(f.name, "unknown_55") == 0 ||
                   std::strcmp(f.name, "unknown_56") == 0 || std::strcmp(f.name, "unknown_57") == 0))
            continue;

        const std::string_view t{f.type};
        if (t == "B") {
            values.emplace(f.name, main.ReadB());
        } else if (t == "BS" || t == "BSd") {
            values.emplace(f.name, static_cast<std::int64_t>(main.ReadBS()));
        } else if (t == "BL" || t == "BLx" || t == "BLd") {
            values.emplace(f.name, static_cast<std::int64_t>(main.ReadBL()));
        } else if (t == "BD") {
            values.emplace(f.name, main.ReadBD());
        } else if (t == "RC") {
            values.emplace(f.name, static_cast<std::int64_t>(main.ReadRC()));
        } else if (t == "TV") {
            values.emplace(f.name, main.ReadTV());
            values.tv_trailing_nul.emplace(f.name, main.LastTvTrailingNul());
        } else if (t == "T") {
            values.emplace(f.name, str.ReadTV());
        } else if (t == "TIMEBLL") {
            const std::int64_t a = main.ReadBL();
            const std::int64_t b = main.ReadBL();
            values.emplace(f.name, HvTime{a, b});
        } else if (t == "BLL") {
            values.emplace(f.name, static_cast<std::int64_t>(main.ReadBLL()));
        } else if (t == "CMC") {
            values.emplace(f.name, ReadHvCmc(main, str, r7, vi >= kIdxR2004a));
        } else if (t == "DH") {
            values.emplace(f.name, read_handle(main));
        } else if (t == "H") {
            values.emplace(f.name, read_handle(r7 ? hdl : main));
        } else if (t == "3BD") {
            double x = 0.0, y = 0.0, z = 0.0;
            main.Read3BD(x, y, z);
            values.emplace(f.name, Hv3Bd{x, y, z});
        } else if (t == "2RD") {
            double x = 0.0, y = 0.0;
            main.Read2RD(x, y);
            values.emplace(f.name, Hv2Rd{x, y});
        } else {
            throw io::BitStreamError("未知头部变量类型");
        }
    }
    if (r7) {

        for (const char* name : {"unknown_54", "unknown_55", "unknown_56", "unknown_57"}) {
            values.emplace(name, static_cast<std::int64_t>(hdl.ReadBS()));
        }

        values.emplace("trailer_bs1", static_cast<std::int64_t>(hdl.ReadBS()));
        values.emplace("trailer_bs2", static_cast<std::int64_t>(hdl.ReadBS()));
        values.emplace("trailer_flag", static_cast<std::int64_t>(hdl.ReadB() ? 1 : 0));
    }
    const std::int64_t data_end_bit = r7 ? hdl.BitPosition() : main.BitPosition();
    values.pad_count = static_cast<int>((8 - (data_end_bit & 7)) & 7);
    if (values.pad_count > 0 && data.size() >= 18) {
        const std::size_t last_data = data.size() - 19;
        const auto mask = static_cast<std::uint8_t>((1u << values.pad_count) - 1u);
        values.pad_bits = static_cast<std::uint8_t>(data[last_data] & mask);
    }
    if (!r7 && data.size() >= 18) {
        const std::size_t aligned_end = static_cast<std::size_t>((data_end_bit + 7) / 8);
        const std::size_t crc_start = data.size() - 18;
        if (aligned_end < crc_start)
            values.trailing_data.assign(data.begin() + static_cast<std::ptrdiff_t>(aligned_end),
                                         data.begin() + static_cast<std::ptrdiff_t>(crc_start));
    }
    return values;
}

constexpr std::array<std::uint8_t, 16> kEndSentinel = {
    0x30, 0x84, 0xe0, 0xdc, 0x02, 0x21, 0xc7, 0x56,
    0xa0, 0x83, 0x97, 0x47, 0xb1, 0x92, 0xcc, 0xa0};

std::int64_t HvSizeFieldBits(std::int64_t str_bits) {
    return str_bits >= 0x8000 ? 32 : 16;
}

void HvWriteSizeField(io::BitWriter& w, std::int64_t str_bits) {
    if (str_bits < 0x8000) {
        w.WriteRS(static_cast<std::uint16_t>(str_bits));
        return;
    }
    w.WriteRS(static_cast<std::uint16_t>(str_bits >> 15));
    w.WriteRS(static_cast<std::uint16_t>((str_bits & 0x7FFF) | 0x8000u));
}

void HvWriteTuNoNul(io::BitWriter& w, const std::string& s) {
    if (s.empty()) {
        w.WriteBS(0);
        return;
    }

    if (s.size() > 32767) {
        throw io::BitStreamError("头部变量 TU 串超长（" + std::to_string(s.size()) +
                                 " 字符，上限 32767）");
    }
    w.WriteBS(static_cast<std::int16_t>(s.size()));
    for (const char c : s) w.WriteRS(static_cast<std::uint16_t>(static_cast<std::uint8_t>(c)));
}

void HvWriteTv(io::BitWriter& w, const std::string& s, bool nul_terminated) {
    if (s.empty()) {
        w.WriteBS(0);
        return;
    }
    const std::size_t stored = s.size() + (nul_terminated ? 1 : 0);

    if (stored > 32767) {
        throw io::BitStreamError("头部变量 TV 串超长（" + std::to_string(s.size()) +
                                 " 字符，上限 32766）");
    }
    w.WriteBS(static_cast<std::int16_t>(stored));
    for (const char c : s) w.WriteRC(static_cast<std::uint8_t>(c));
    if (nul_terminated) w.WriteRC(0);
}

void HvWriteTrailer(io::BitWriter& w, bool r7, const HvBag& values) {
    if (r7) {
        for (const char* name : {"unknown_54", "unknown_55", "unknown_56", "unknown_57"}) {
            const auto it = values.find(name);
            const auto* iv = it != values.end() ? std::get_if<std::int64_t>(&it->second) : nullptr;
            w.WriteBS(static_cast<std::int16_t>(iv != nullptr ? *iv : 0xFFFF));
        }
    }
    const auto int_of = [&values](const char* name, std::int64_t fallback) {
        const auto it = values.find(name);
        const auto* iv = it != values.end() ? std::get_if<std::int64_t>(&it->second) : nullptr;
        return iv != nullptr ? *iv : fallback;
    };
    w.WriteBS(static_cast<std::int16_t>(r7 ? int_of("trailer_bs1", 0) : 0));
    w.WriteBS(static_cast<std::int16_t>(r7 ? int_of("trailer_bs2", 0) : 0));
    w.WriteB(r7 && int_of("trailer_flag", 0) != 0);
}

bool HvPadBit(const HvBag& values) {
    const auto it = values.find("trailer_flag");
    const auto* iv = it != values.end() ? std::get_if<std::int64_t>(&it->second) : nullptr;
    return iv != nullptr && *iv != 0;
}

HvValue HvDefaultFor(const char* name, const std::string& type, int vi) {
    if (vi >= kIdxR2004a) {
        if (std::strcmp(name, "OBSCOLOR") == 0 || std::strcmp(name, "INTERSECTIONCOLOR") == 0)
            return HvValue{std::int64_t{257}};
        if (std::strcmp(name, "SORTENTS") == 0) return HvValue{std::int64_t{127}};
        if (std::strcmp(name, "HIDETEXT") == 0) return HvValue{std::int64_t{1}};
        if (std::strcmp(name, "DIMASSOC") == 0) return HvValue{std::int64_t{2}};
    }
    if (type == "B") return HvValue{false};
    if (type == "BS" || type == "BSd") {
        if (std::strcmp(name, "unknown_54") == 0 || std::strcmp(name, "unknown_55") == 0 ||
            std::strcmp(name, "unknown_56") == 0 || std::strcmp(name, "unknown_57") == 0)
            return HvValue{std::int64_t{static_cast<std::int16_t>(0xFFFF)}};
        return HvValue{std::int64_t{0}};
    }
    if (type == "BL" || type == "BLx" || type == "BLd") return HvValue{std::int64_t{0}};
    if (type == "BD") return HvValue{0.0};
    if (type == "RC") return HvValue{std::int64_t{0}};
    if (type == "TV" || type == "T") return HvValue{std::string{}};
    if (type == "TIMEBLL") return HvValue{HvTime{}};
    if (type == "BLL") return HvValue{std::int64_t{0}};
    if (type == "CMC") return HvValue{HvCmc{}};
    if (type == "DH" || type == "H") return HvValue{HvHandle{}};
    if (type == "3BD") return HvValue{Hv3Bd{}};
    if (type == "2RD") return HvValue{Hv2Rd{}};
    return HvValue{std::int64_t{0}};
}

bool HvAsBool(const HvValue& v) {
    const auto* b = std::get_if<bool>(&v);
    return b != nullptr && *b;
}

std::int64_t HvAsInt(const HvValue& v) {
    const auto* i = std::get_if<std::int64_t>(&v);
    return i != nullptr ? *i : std::int64_t{0};
}

double HvAsDouble(const HvValue& v) {
    const auto* d = std::get_if<double>(&v);
    return d != nullptr ? *d : 0.0;
}

std::string HvAsString(const HvValue& v) {
    const auto* s = std::get_if<std::string>(&v);
    return s != nullptr ? *s : std::string{};
}

void HvEncodeMainAndStr(io::BitWriter& main_w, io::BitWriter& str_w, const HvBag& values,
                        int vi) {
    const bool r7 = vi >= kIdxR2007;
    const bool r2004 = vi >= kIdxR2004a;
    for (const auto& f : kHvFields) {
        if (!HvActive(f, vi)) continue;
        if (std::strcmp(f.name, "CPSNID") == 0 && !HvCpsnGate(values)) continue;
        if (r7 && (std::strcmp(f.name, "unknown_54") == 0 || std::strcmp(f.name, "unknown_55") == 0 ||
                   std::strcmp(f.name, "unknown_56") == 0 || std::strcmp(f.name, "unknown_57") == 0))
            continue;
        const HvValue raw = [&]() -> HvValue {
            const auto it = values.find(f.name);
            return it != values.end() ? it->second : HvDefaultFor(f.name, f.type, vi);
        }();
        const std::string_view t{f.type};
        if (t == "B") {
            main_w.WriteB(HvAsBool(raw));
        } else if (t == "BS" || t == "BSd") {
            main_w.WriteBS(static_cast<std::int16_t>(HvAsInt(raw)));
        } else if (t == "BL" || t == "BLx" || t == "BLd") {
            main_w.WriteBL(static_cast<std::uint32_t>(HvAsInt(raw)));
        } else if (t == "BD") {
            main_w.WriteBD(HvAsDouble(raw));
        } else if (t == "RC") {
            main_w.WriteRC(static_cast<std::uint8_t>(HvAsInt(raw) & 0xFFu));
        } else if (t == "TV") {
            bool nul_terminated = vi < kIdxR2004a;
            const auto nul = values.tv_trailing_nul.find(f.name);
            if (nul != values.tv_trailing_nul.end()) nul_terminated = nul->second;
            HvWriteTv(main_w, HvAsString(raw), nul_terminated);
        } else if (t == "T") {
            HvWriteTuNoNul(str_w, HvAsString(raw));
        } else if (t == "TIMEBLL") {
            const auto tm = std::get<HvTime>(raw);
            main_w.WriteBL(static_cast<std::uint32_t>(tm.a));
            main_w.WriteBL(static_cast<std::uint32_t>(tm.b));
        } else if (t == "BLL") {
            main_w.WriteBLL(static_cast<std::uint64_t>(HvAsInt(raw)));
        } else if (t == "CMC") {
            const auto cmc = std::get<HvCmc>(raw);
            if (!r2004) {

                const int mth = static_cast<int>((static_cast<std::uint32_t>(cmc.rgb) >> 24) & 0xFFu);
                main_w.WriteBS(static_cast<std::int16_t>(mth == 0xC0   ? 256
                                                         : mth == 0xC1 ? 0
                                                                       : cmc.index));
            } else {
                main_w.WriteBS(static_cast<std::int16_t>(cmc.index));
                main_w.WriteBL(static_cast<std::uint32_t>(cmc.rgb));
                main_w.WriteRC(static_cast<std::uint8_t>(cmc.flag));
                if (cmc.flag < 4) {
                    io::BitWriter& s = r7 ? str_w : main_w;
                    if ((cmc.flag & 1) != 0) HvWriteTuNoNul(s, cmc.name);
                    if ((cmc.flag & 2) != 0) HvWriteTuNoNul(s, cmc.book);
                }
            }
        } else if (t == "DH") {
            const auto dh = std::get<HvHandle>(raw);
            main_w.WriteHandleRef(dh.code, dh.value);
        } else if (t == "H") {

            if (!r7) {
                const auto h = std::get<HvHandle>(raw);
                main_w.WriteHandleRef(h.code, h.value);
            }
        } else if (t == "3BD") {
            const auto b3 = std::get<Hv3Bd>(raw);
            main_w.Write3BD(b3.x, b3.y, b3.z);
        } else if (t == "2RD") {
            const auto r2 = std::get<Hv2Rd>(raw);
            main_w.WriteRD(r2.x);
            main_w.WriteRD(r2.y);
        }
    }

    if (!r7 && vi >= kIdxR2004a) HvWriteTrailer(main_w, r7, values);
}

void HvEncodeHandle(io::BitWriter& hdl_w, const HvBag& values, int vi) {
    if (vi < kIdxR2007) return;
    for (const auto& f : kHvFields) {
        if (!HvActive(f, vi)) continue;
        if (std::strcmp(f.name, "CPSNID") == 0 && !HvCpsnGate(values)) continue;
        if (std::strcmp(f.type, "H") != 0) continue;
        const auto it = values.find(f.name);
        HvHandle h = it != values.end() ? std::get<HvHandle>(it->second) : HvHandle{5, 0};
        hdl_w.WriteHandleRef(h.code, h.value);
    }
}

std::vector<std::uint8_t> EncodeHeaderVarsFull(const HvBag& values, DwgVersion target) {
    const int vi = VersionIndex(target);
    const bool r7 = vi >= kIdxR2007;
    const bool has_hi = r7 && vi >= kIdxR2010;

    io::BitWriter mw;
    io::BitWriter sw;
    io::BitWriter hw;
    HvEncodeMainAndStr(mw, sw, values, vi);
    HvEncodeHandle(hw, values, vi);
    const std::int64_t main_bits = mw.BitPosition();
    const std::int64_t str_bits = r7 ? sw.BitPosition() : 0;
    const std::int64_t hdl_bits = r7 ? hw.BitPosition() : 0;

    const std::int64_t trailer_bits = r7 ? 77 : 5;
    const std::int64_t size_bits = r7 ? HvSizeFieldBits(str_bits) : 0;
    const std::int64_t bitsize = r7 ? 32 + main_bits + str_bits + size_bits + 1 : 0;
    const std::int64_t data_bits = r7 ? main_bits + str_bits + size_bits + 1 + hdl_bits + trailer_bits
                                      : main_bits;
    const std::size_t trailing_bytes =
        !r7 && vi < kIdxR2004a ? values.trailing_data.size() : 0;
    const std::int64_t data_bytes = (data_bits + 7) / 8 + trailing_bytes;
    const std::int64_t size = (r7 ? 4 : 0) + data_bytes;

    io::BitWriter final_w;
    for (const auto b : kBeginSentinel) final_w.WriteRC(b);
    final_w.WriteRL(static_cast<std::uint32_t>(size));
    if (r7) {
        if (has_hi) final_w.WriteRL(0);
        final_w.WriteRL(static_cast<std::uint32_t>(bitsize));
    }

    io::BitWriter mw2;
    io::BitWriter sw2;
    io::BitWriter hw2;
    HvEncodeMainAndStr(mw2, sw2, values, vi);
    HvEncodeHandle(hw2, values, vi);
    const auto mw_bytes = mw2.Take();
    final_w.CopyBitsFrom(mw_bytes, 0, main_bits);
    if (r7) {
        const auto sw_bytes = sw2.Take();
        final_w.CopyBitsFrom(sw_bytes, 0, str_bits);
        HvWriteSizeField(final_w, str_bits);
        final_w.WriteB(true);
        const auto hw_bytes = hw2.Take();
        final_w.CopyBitsFrom(hw_bytes, 0, hdl_bits);
        HvWriteTrailer(final_w, r7, values);
    }

    const bool pad_bit = r7 && HvPadBit(values);
    const int pad_count = static_cast<int>((8 - (final_w.BitPosition() & 7)) & 7);
    const bool preserve_pad = values.pad_count == pad_count;
    for (int i = 0; i < pad_count; ++i) {
        const bool bit = preserve_pad
                             ? ((values.pad_bits >> (pad_count - 1 - i)) & 1u) != 0
                             : pad_bit;
        final_w.WriteB(bit);
    }
    if (!r7 && vi < kIdxR2004a) {
        for (const auto b : values.trailing_data) final_w.WriteRC(b);
    }
    final_w.WriteCrc16DwgFrom(16);
    for (const auto b : kEndSentinel) final_w.WriteRC(b);
    return final_w.Take();
}

std::vector<std::uint8_t> PatchHeaderVarsSection(std::span<const std::uint8_t> section,
                                                 DwgVersion version,
                                                 const HvBag& overrides) {
    if (overrides.empty() || section.size() < 32) return {section.begin(), section.end()};
    try {
        HvBag bag = DecodeHeaderVarsFull(section, version);
        for (const auto& [name, value] : overrides) bag[name] = value;
        return EncodeHeaderVarsFull(bag, version);
    } catch (...) {
        return {section.begin(), section.end()};
    }
}

}
