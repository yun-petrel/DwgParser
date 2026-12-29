#include "dwg/core/format/class_table.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <span>
#include <vector>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

namespace dwg::core::format {
namespace {

constexpr std::array<std::uint8_t, 16> kClassesBeginSentinel{
    0x8D, 0xA1, 0xC4, 0xB8, 0xC4, 0xA9, 0xF8, 0xC5,
    0xC0, 0xDC, 0xF4, 0x5F, 0xE7, 0xCF, 0xB6, 0x8A};

std::uint32_t ReadLeU32(std::span<const std::uint8_t> data, std::size_t offset) noexcept {
    return static_cast<std::uint32_t>(data[offset]) |
           (static_cast<std::uint32_t>(data[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(data[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(data[offset + 3]) << 24);
}

bool HasBeginSentinel(std::span<const std::uint8_t> data) noexcept {
    return data.size() >= kClassesBeginSentinel.size() &&
           std::equal(kClassesBeginSentinel.begin(), kClassesBeginSentinel.end(), data.begin());
}

std::string UpperAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return s;
}

std::string_view NormalizedClassKey(std::string_view name) {
    if (name.starts_with("ACDB")) name.remove_prefix(4);
    else if (name.starts_with("ACAD_")) name.remove_prefix(5);
    return name;
}

std::int16_t CanonicalCodeOfName(std::string_view name) noexcept {
    const auto key = NormalizedClassKey(name);
    if (key == "WIPEOUT") return 513;
    if (key == "MESH") return 545;
    if (key == "TABLE") return 530;
    if (key == "TABLECONTENT") return 531;
    if (key == "TABLEGEOMETRY") return 532;
    if (key == "MULTILEADER") return 534;
    if (key == "LWPOLYLINE") return 0x4D;
    if (key == "HATCH") return 0x4E;

    if (key == "DICTIONARYWDFLT") return 500;
    if (key == "DICTIONARYWITHDEFAULT") return 500;
    if (key == "TABLESTYLE") return 504;
    if (key == "DICTIONARYVAR") return 503;
    if (key == "SCALE") return 506;
    if (key == "MLEADERSTYLE") return 507;
    if (key == "MATERIAL") return 508;
    if (key == "VISUALSTYLE") return 509;
    if (key == "SECTIONVIEWSTYLE") return 510;
    if (key == "DETAILVIEWSTYLE") return 511;
    if (key == "CELLSTYLEMAP") return 512;
    if (key == "LAYOUT") return 0x52;
    if (key == "PLACEHOLDER") return 0x50;
    if (key == "DATATABLE") return 533;
    if (key == "IMAGEDEF") return 543;
    if (key == "DIMASSOC") return 518;
    if (key == "SORTENTSTABLE") return 517;
    if (key == "RASTERVARIABLES") return 542;
    if (key == "SUN") return 552;
    if (key == "FIELDLIST") return 527;
    if (key == "FIELD") return 568;
    if (key == "PDFDEFINITION") return 544;
    if (key == "_MLEADEROBJECTCONTEXTDATA_CLASS") return 567;
    if (key == "DATALINK") return 565;
    if (key == "_DATALINK") return 565;
    if (key == "ASSOCVERTEXACTIONPARAM") return 523;
    if (key == "ASSOCNETWORK") return 520;
    if (key == "ASSOCACTION") return 521;
    if (key == "ASSOCARRAYACTIONBODY") return 522;
    if (key == "ASSOCDEPENDENCY") return 524;
    if (key == "ASSOCGEOMDEPENDENCY") return 529;
    if (key == "ASSOCPERSSUBENTMANAGER") return 540;
    return 0;
}

void ParseR2000(std::span<const std::uint8_t> data, std::vector<ClassRecord>& out) {
    std::size_t record_offset = 0;
    std::uint32_t record_len = 0;
    if (HasBeginSentinel(data) && data.size() >= 20 + 18) {
        record_len = ReadLeU32(data, 16);

        if (record_len != 0 &&
            20u + static_cast<std::uint64_t>(record_len) + 18u <= data.size())
            record_offset = 20;
        else record_len = 0;
    }
    if (record_offset == 0 && data.size() >= 22) {
        record_len = ReadLeU32(data, 0);
        if (record_len == 0 || 4u + static_cast<std::uint64_t>(record_len) + 2u > data.size())
            return;
        record_offset = 4;
    }
    if (record_offset == 0) return;

    io::BitReader br(data, record_offset);
    br.SetStringMode(io::StringMode::kTv);
    const auto end = static_cast<std::size_t>(record_offset) + record_len;
    try {
        while (br.BytePosition() < end - 1) {
            ClassRecord rec;
            rec.number = br.ReadBS();
            rec.proxy_flag = br.ReadBS();
            rec.app_name = br.ReadTV();
            rec.cpp_name = br.ReadTV();
            rec.dxf_name = br.ReadTV();
            rec.zombie = br.ReadB();
            rec.item_class_id = br.ReadBS();
            if (rec.number == 0 && rec.dxf_name.empty()) break;
            if (rec.number != 500 + static_cast<std::int16_t>(out.size())) break;
            out.push_back(std::move(rec));
        }
    } catch (const io::BitStreamError&) {

    }
}

void ParseR2004Inline(std::span<const std::uint8_t> data, std::vector<ClassRecord>& out,
                      bool versions_as_bl) {
    if (data.size() < 38 || !HasBeginSentinel(data)) return;
    const std::uint32_t record_len = ReadLeU32(data, 16);

    if (record_len == 0 || 20u + static_cast<std::uint64_t>(record_len) + 18u > data.size())
        return;
    const std::size_t end = 20u + static_cast<std::size_t>(record_len);

    io::BitReader br(data, 20);
    br.SetStringMode(io::StringMode::kTv);
    try {
        const std::int16_t max_num = br.ReadBS();
        if (max_num < 500) return;
        const int num_classes = max_num - 499;
        (void)br.ReadRS();
        if (!br.ReadB()) return;

        std::vector<ClassRecord> parsed;
        parsed.reserve(static_cast<std::size_t>(num_classes));
        for (int i = 0; i < num_classes; ++i) {
            ClassRecord rec;
            rec.number = br.ReadBS();
            if (rec.number == 0) break;
            if (rec.number != 500 + i) return;
            rec.proxy_flag = br.ReadBS();
            rec.app_name = br.ReadTV();
            rec.cpp_name = br.ReadTV();
            rec.dxf_name = br.ReadTV();
            rec.zombie = br.ReadB();
            rec.item_class_id = br.ReadBS();
            rec.num_instances = br.ReadBL();
            if (versions_as_bl) {
                rec.dwg_version = br.ReadBL();
                rec.maint_version = br.ReadBL();
            } else {
                rec.dwg_version = br.ReadBS();
                rec.maint_version = br.ReadBS();
            }
            rec.unknown_1 = br.ReadBL();
            rec.unknown_2 = br.ReadBL();
            parsed.push_back(std::move(rec));
            if (br.BytePosition() > end) return;
        }
        if (parsed.empty() || parsed.front().dxf_name.empty()) return;
        out = std::move(parsed);
    } catch (const io::BitStreamError&) {

    }
}

bool LocateR2007StringStream(std::span<const std::uint8_t> data, std::uint32_t bitsize,
                             bool extra_rl, io::BitReader& str) {
    const std::int64_t total_bits = static_cast<std::int64_t>(data.size()) * 8;
    const std::int64_t end_bit =
        static_cast<std::int64_t>(bitsize) + (extra_rl ? 191 : 159);
    if (end_bit < 0 || end_bit + 1 > total_bits) return false;

    str.SetPosition(static_cast<std::size_t>(end_bit >> 3), static_cast<int>(end_bit & 7));
    if (!str.ReadB()) return false;

    std::int64_t start_bit = end_bit - 16;
    if (start_bit < 0) return false;
    str.SetPosition(static_cast<std::size_t>(start_bit >> 3), static_cast<int>(start_bit & 7));
    std::uint32_t data_size = str.ReadRS();
    if ((data_size & 0x8000) != 0) {
        start_bit -= 16;
        if (start_bit < 0) return false;
        str.SetPosition(static_cast<std::size_t>(start_bit >> 3), static_cast<int>(start_bit & 7));
        data_size = (data_size & 0x7FFF) | (static_cast<std::uint32_t>(str.ReadRS()) << 15);
    }
    start_bit -= data_size;
    if (start_bit < 0 || start_bit >= total_bits) return false;
    str.SetPosition(static_cast<std::size_t>(start_bit >> 3), static_cast<int>(start_bit & 7));
    str.SetStringMode(io::StringMode::kTu);
    return true;
}

void ParseR2007(std::span<const std::uint8_t> data, std::vector<ClassRecord>& out,
                bool extra_rl) {
    if (data.size() < 42 || !HasBeginSentinel(data)) return;
    const std::uint32_t record_len = ReadLeU32(data, 16);
    if (record_len == 0 || 20u + static_cast<std::uint64_t>(record_len) > data.size()) return;

    io::BitReader br(data, 20);
    try {
        if (extra_rl) (void)br.ReadRL();
        const std::uint32_t bitsize = br.ReadRL();
        const std::int16_t max_num = br.ReadBS();
        if (max_num < 500 || max_num > 5000) return;
        const int num_classes = max_num - 499;
        (void)br.ReadRC();
        (void)br.ReadRC();
        if (!br.ReadB()) return;

        io::BitReader str(data);
        if (!LocateR2007StringStream(data, bitsize, extra_rl, str)) return;

        std::vector<ClassRecord> parsed;
        parsed.reserve(static_cast<std::size_t>(num_classes));
        for (int i = 0; i < num_classes; ++i) {
            ClassRecord rec;
            rec.number = br.ReadBS();
            if (rec.number == 0) break;
            if (rec.number != 500 + i) return;
            rec.proxy_flag = br.ReadBS();
            rec.app_name = str.ReadTV();
            rec.cpp_name = str.ReadTV();
            rec.dxf_name = str.ReadTV();
            rec.zombie = br.ReadB();
            rec.item_class_id = br.ReadBS();
            rec.num_instances = br.ReadBL();
            rec.dwg_version = br.ReadBL();
            rec.maint_version = br.ReadBL();
            rec.unknown_1 = br.ReadBL();
            rec.unknown_2 = br.ReadBL();
            parsed.push_back(std::move(rec));
        }
        if (parsed.empty() || parsed.front().dxf_name.empty()) return;
        out = std::move(parsed);
    } catch (const io::BitStreamError&) {

    }
}

}

std::int16_t ClassFixedCodeOf(std::string_view dxf_name) noexcept {

    std::string upper(dxf_name);
    for (char& c : upper) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    const auto key = NormalizedClassKey(upper);
    if (key == "PLACEHOLDER") return 0x50;
    if (key == "LAYOUT") return 0x52;
    if (key == "LWPOLYLINE") return 0x4D;
    if (key == "HATCH") return 0x4E;
    return 0;
}

namespace {

constexpr std::array<std::uint8_t, 16> kClassesEndSentinel{
    0x72, 0x5E, 0x3B, 0x47, 0x3B, 0x56, 0x07, 0x3A,
    0x3F, 0x23, 0x0B, 0xA0, 0x18, 0x30, 0x49, 0x75};

void FinishClassesSection(io::BitWriter& out, std::vector<std::uint8_t> head,
                          bool trailing_zeros) {
    const std::uint16_t crc =
        ComputeCrc16Dwg(std::span<const std::uint8_t>(head).subspan(16));
    io::BitWriter tail(std::move(head));
    tail.WriteRS(crc);
    for (const auto b : kClassesEndSentinel) tail.WriteRC(b);
    if (trailing_zeros) {
        for (int i = 0; i < 8; ++i) tail.WriteRC(0);
    }
    out = std::move(tail);
}

void WriteTuNoNul(io::BitWriter& w, const std::string& value) {

    std::int32_t count = 0;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if ((static_cast<std::uint8_t>(value[i]) & 0xC0) != 0x80) ++count;
    }
    w.WriteBS(static_cast<std::int16_t>(count));
    for (std::size_t i = 0; i < value.size();) {
        const auto b0 = static_cast<std::uint8_t>(value[i]);
        if (b0 < 0x80) {
            w.WriteRS(b0);
            ++i;
            continue;
        }

        std::uint32_t cp = 0xFFFD;
        if ((b0 & 0xE0) == 0xC0 && i + 1 < value.size()) {
            cp = ((b0 & 0x1F) << 6) | (static_cast<std::uint8_t>(value[i + 1]) & 0x3F);
            i += 2;
        } else if ((b0 & 0xF0) == 0xE0 && i + 2 < value.size()) {
            cp = ((b0 & 0x0F) << 12) |
                 ((static_cast<std::uint8_t>(value[i + 1]) & 0x3F) << 6) |
                 (static_cast<std::uint8_t>(value[i + 2]) & 0x3F);
            i += 3;
        } else {
            ++i;
        }
        w.WriteRS(static_cast<std::uint16_t>(cp & 0xFFFF));
    }
}

std::vector<std::uint8_t> BuildR2000ClassesBytes(std::span<const ClassRecord> records) {
    io::BitWriter body;
    for (const auto& r : records) {
        body.WriteBS(r.number);
        body.WriteBS(r.proxy_flag);
        body.WriteTV(r.app_name, false);
        body.WriteTV(r.cpp_name, false);
        body.WriteTV(r.dxf_name, false);
        body.WriteB(r.zombie);
        body.WriteBS(r.item_class_id);
    }
    body.AlignByte();
    const auto recs = body.Take();

    io::BitWriter w;
    for (const auto b : kClassesBeginSentinel) w.WriteRC(b);
    w.WriteRL(static_cast<std::uint32_t>(recs.size()));
    for (const auto b : recs) w.WriteRC(b);
    FinishClassesSection(w, w.Take(), false);
    return w.Take();
}

std::vector<std::uint8_t> BuildR2004ClassesBytes(std::span<const ClassRecord> records) {
    io::BitWriter body;
    body.WriteBS(static_cast<std::int16_t>(499 + records.size()));
    body.WriteRS(0);
    body.WriteB(true);

    const auto write_tv_nul = [&body](const std::string& value) {
        std::string with_nul = value;
        with_nul.push_back('\0');
        body.WriteTV(with_nul, false);
    };
    for (const auto& r : records) {
        body.WriteBS(r.number);
        body.WriteBS(r.proxy_flag);
        write_tv_nul(r.app_name);
        write_tv_nul(r.cpp_name);
        write_tv_nul(r.dxf_name);
        body.WriteB(r.zombie);
        body.WriteBS(r.item_class_id);
        body.WriteBL(static_cast<std::uint32_t>(r.num_instances));
        body.WriteBL(static_cast<std::uint32_t>(r.dwg_version));
        body.WriteBL(static_cast<std::uint32_t>(r.maint_version));
        body.WriteBL(static_cast<std::uint32_t>(r.unknown_1));
        body.WriteBL(static_cast<std::uint32_t>(r.unknown_2));
    }

    while ((body.BitPosition() % 8) != 0) body.WriteB(true);
    const auto recs = body.Take();

    io::BitWriter w;
    for (const auto b : kClassesBeginSentinel) w.WriteRC(b);
    w.WriteRL(static_cast<std::uint32_t>(recs.size()));
    for (const auto b : recs) w.WriteRC(b);
    FinishClassesSection(w, w.Take(), true);
    return w.Take();
}

std::vector<std::uint8_t> BuildR2007ClassesBytes(std::span<const ClassRecord> records,
                                                 bool extra_rl) {
    auto write_streams = [&records](io::BitWriter& main, io::BitWriter& str) {
        for (const auto& r : records) {
            main.WriteBS(r.number);
            main.WriteBS(r.proxy_flag);
            main.WriteB(r.zombie);
            main.WriteBS(r.item_class_id);
            main.WriteBL(static_cast<std::uint32_t>(r.num_instances));
            main.WriteBL(static_cast<std::uint32_t>(r.dwg_version));
            main.WriteBL(static_cast<std::uint32_t>(r.maint_version));
            main.WriteBL(static_cast<std::uint32_t>(r.unknown_1));
            main.WriteBL(static_cast<std::uint32_t>(r.unknown_2));
            WriteTuNoNul(str, r.app_name);
            WriteTuNoNul(str, r.cpp_name);
            WriteTuNoNul(str, r.dxf_name);
        }
    };

    io::BitWriter main1, str1;
    write_streams(main1, str1);
    const std::int64_t main_bits = main1.BitPosition();
    const std::int64_t str_bits = str1.BitPosition();

    const std::int64_t head_bits = 18 + 8 + 8 + 1;
    const std::int64_t size_bits = str_bits >= 0x8000 ? 32 : 16;
    const std::int64_t data_bits = head_bits + main_bits + str_bits + size_bits + 1;
    const std::int64_t data_bytes = (data_bits + 7) / 8;
    const std::uint32_t size = static_cast<std::uint32_t>(4 + data_bytes);
    const std::uint32_t bitsize = static_cast<std::uint32_t>(data_bits + 32);

    io::BitWriter main2, str2;
    write_streams(main2, str2);
    const auto main_bytes = main2.Take();
    const auto str_bytes = str2.Take();

    io::BitWriter w;
    for (const auto b : kClassesBeginSentinel) w.WriteRC(b);
    w.WriteRL(size);
    if (extra_rl) w.WriteRL(0);
    w.WriteRL(bitsize);
    w.WriteBS(static_cast<std::int16_t>(499 + records.size()));
    w.WriteRC(0);
    w.WriteRC(0);
    w.WriteB(true);
    w.CopyBitsFrom(main_bytes, 0, main_bits);
    w.CopyBitsFrom(str_bytes, 0, str_bits);
    if (str_bits >= 0x8000) {
        w.WriteRS(static_cast<std::uint16_t>(str_bits >> 15));
        w.WriteRS(static_cast<std::uint16_t>((str_bits & 0x7FFF) | 0x8000));
    } else {
        w.WriteRS(static_cast<std::uint16_t>(str_bits));
    }
    w.WriteB(true);

    while ((w.BitPosition() % 8) != 0) w.WriteB(true);
    FinishClassesSection(w, w.Take(), true);
    return w.Take();
}

}

std::vector<std::uint8_t> EncodeClassesSection(std::span<const ClassRecord> records,
                                               DwgVersion target_version) {
    if (target_version == DwgVersion::kAc1015) return BuildR2000ClassesBytes(records);
    if (target_version == DwgVersion::kAc1018) return BuildR2004ClassesBytes(records);

    return BuildR2007ClassesBytes(records, target_version >= DwgVersion::kAc1024);
}

ClassTable ClassTable::Parse(std::span<const std::uint8_t> data, DwgVersion source_version) {
    ClassTable table;
    if (data.empty()) return table;

    if (source_version < DwgVersion::kAc1018) {
        ParseR2000(data, table.records_);
    } else if (source_version == DwgVersion::kAc1018) {
        ParseR2004Inline(data, table.records_, false);
        if (table.records_.empty()) ParseR2004Inline(data, table.records_, true);
    } else {
        ParseR2007(data, table.records_, false);
        if (table.records_.empty()) ParseR2007(data, table.records_, true);
    }
    return table;
}

std::string_view ClassTable::NameOf(std::int16_t type_code) const noexcept {
    const int index = type_code - 500;
    if (index < 0 || static_cast<std::size_t>(index) >= records_.size()) return {};
    return records_[static_cast<std::size_t>(index)].dxf_name;
}

std::int16_t ClassTable::Normalize(std::int16_t type_code) const noexcept {
    if (type_code < 500) return type_code;
    const auto name = NameOf(type_code);
    if (name.empty()) return type_code;
    const std::int16_t canonical = CanonicalCodeOfName(name);
    if (canonical != 0) return canonical;

    return static_cast<std::int16_t>(type_code + 1000);
}

ClassTable ClassTable::AdoptForTest(std::vector<ClassRecord> records) {
    ClassTable table;
    table.records_ = std::move(records);
    return table;
}

std::string_view ClassTable::CanonicalName(std::int16_t canonical_code) noexcept {
    switch (canonical_code) {
        case 500: return "DICTIONARYWDFLT";
        case 503: return "DICTIONARYVAR";
        case 504: return "TABLESTYLE";
        case 506: return "SCALE";
        case 507: return "MLEADERSTYLE";
        case 508: return "MATERIAL";
        case 509: return "VISUALSTYLE";
        case 510: return "SECTIONVIEWSTYLE";
        case 511: return "DETAILVIEWSTYLE";
        case 512: return "CELLSTYLEMAP";
        case 513: return "WIPEOUT";
        case 545: return "MESH";
        case 517: return "SORTENTSTABLE";
        case 518: return "DIMASSOC";
        case 527: return "FIELDLIST";
        case 530: return "TABLE";
        case 531: return "TABLECONTENT";
        case 532: return "TABLEGEOMETRY";
        case 533: return "DATATABLE";
        case 534: return "MULTILEADER";
        case 540: return "ASSOCPERSSUBENTMANAGER";
        case 542: return "RASTERVARIABLES";
        case 543: return "IMAGEDEF";
        case 544: return "PDFDEFINITION";
        case 552: return "SUN";
        case 565: return "DATALINK";
        case 567: return "_MLEADEROBJECTCONTEXTDATA_CLASS";
        case 568: return "FIELD";
        case 0x4D: return "LWPOLYLINE";
        case 0x4E: return "HATCH";
        case 0x50: return "PLACEHOLDER";
        case 0x52: return "LAYOUT";
        default: return {};
    }
}

}
