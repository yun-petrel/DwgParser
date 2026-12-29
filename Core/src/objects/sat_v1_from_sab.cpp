#include "dwg/core/objects/sat_v1_from_sab.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace dwg::core::objects::sat_v1_from_sab {
namespace {

bool g_asm_header = false;

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
};

struct Record {
    std::string name;
    std::vector<std::int32_t> ptrs;
    std::vector<std::uint32_t> uints;
    std::vector<Vec3> v13;
    std::vector<Vec3> v14;
    std::vector<double> doubles;
    std::vector<std::uint8_t> enums;
    std::vector<std::string> strings;
};

bool StartsWith(std::span<const std::uint8_t> d, std::string_view s) {
    return d.size() >= s.size() && std::equal(s.begin(), s.end(), d.begin());
}

bool FindAscii(std::span<const std::uint8_t> d, std::string_view s, std::size_t* at) {
    if (s.empty() || d.size() < s.size()) return false;
    for (std::size_t i = 0; i + s.size() <= d.size(); ++i) {
        if (std::equal(s.begin(), s.end(), d.begin() + static_cast<std::ptrdiff_t>(i))) {
            *at = i;
            return true;
        }
    }
    return false;
}

std::uint32_t ReadU32(std::span<const std::uint8_t> d, std::size_t off) {
    return static_cast<std::uint32_t>(d[off]) | (static_cast<std::uint32_t>(d[off + 1]) << 8) |
           (static_cast<std::uint32_t>(d[off + 2]) << 16) |
           (static_cast<std::uint32_t>(d[off + 3]) << 24);
}

double ReadF64(std::span<const std::uint8_t> d, std::size_t off) {
    std::uint64_t bits = 0;
    for (int i = 0; i < 8; ++i) bits |= static_cast<std::uint64_t>(d[off + i]) << (8 * i);
    double v = 0.0;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

bool IsFiniteVec(const Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool ParseSab(std::span<const std::uint8_t> d, std::vector<Record>* out, std::string* why) {
    const auto fail = [why](const std::string& s) {
        if (why != nullptr) *why = s;
        return false;
    };
    if (!StartsWith(d, "ACIS BinaryFile")) return fail("SAB 头不是 ACIS BinaryFile");
    std::size_t end_at = 0;
    if (!FindAscii(d, "End-of-ACIS-data", &end_at)) {

        static constexpr std::uint8_t kEndAsm[] = {0x0e, 0x03, 'E', 'n', 'd', 0x0e, 0x02,
                                                   'o',  'f',  0x0e, 0x03, 'A', 'S', 'M'};
        std::size_t at = 0;
        bool found = false;
        for (std::size_t i = 0; i + sizeof(kEndAsm) <= d.size(); ++i) {
            if (std::equal(std::begin(kEndAsm), std::end(kEndAsm), d.begin() + static_cast<std::ptrdiff_t>(i))) {
                at = i;
                found = true;
                break;
            }
        }
        if (!found) return fail("SAB 缺 End-of-ACIS-data/End-of-ASM-data");
        end_at = at;
    }

    std::size_t pos = 0;
    std::vector<Record> records;
    while (pos < end_at) {
        const std::uint8_t tag = d[pos];
        if (tag == 0x0e || tag == 0x11) {
            if (tag == 0x0e) {
                if (pos + 1 >= d.size()) return fail("SAB 0e 字符串越界");
                pos += 2 + d[pos + 1];
            } else {
                ++pos;
            }
            continue;
        }
        if (tag != 0x0d) {
            ++pos;
            continue;
        }
        if (pos + 2 > d.size()) return fail("SAB 记录名越界");
        const std::size_t n = d[pos + 1];
        if (n == 0 || pos + 2 + n > d.size()) return fail("SAB 记录名长度非法");
        Record rec;
        rec.name.assign(reinterpret_cast<const char*>(d.data() + pos + 2), n);
        for (const char c : rec.name) {
            if (c < 32 || c > 126) return fail("SAB 记录名含非打印字符");
        }
        if (rec.name.rfind("End-of", 0) == 0) break;
        pos += 2 + n;
        while (pos < d.size() && d[pos] != 0x11) {
            const std::uint8_t t = d[pos++];
            switch (t) {
                case 0x0c:
                    if (pos + 4 > d.size()) return fail("SAB 0c 指针越界");
                    rec.ptrs.push_back(static_cast<std::int32_t>(ReadU32(d, pos)));
                    pos += 4;
                    break;
                case 0x04:
                    if (pos + 4 > d.size()) return fail("SAB 04 整数越界");
                    rec.uints.push_back(ReadU32(d, pos));
                    pos += 4;
                    break;
                case 0x13:
                case 0x14: {
                    if (pos + 24 > d.size()) return fail("SAB 13/14 向量越界");
                    Vec3 v{ReadF64(d, pos), ReadF64(d, pos + 8), ReadF64(d, pos + 16)};
                    pos += 24;
                    (t == 0x13 ? rec.v13 : rec.v14).push_back(v);
                    break;
                }
                case 0x06:
                    if (pos + 8 > d.size()) return fail("SAB 06 double 越界");
                    rec.doubles.push_back(ReadF64(d, pos));
                    pos += 8;
                    break;
                case 0x0a:
                case 0x0b:
                    rec.enums.push_back(t);
                    break;
                case 0x07:
                case 0x0e: {
                    if (pos + 1 > d.size()) return fail("SAB 字符串越界");
                    const std::size_t len = d[pos];
                    if (pos + 1 + len > d.size()) return fail("SAB 字符串长度越界");
                    rec.strings.emplace_back(reinterpret_cast<const char*>(d.data() + pos + 1), len);
                    pos += 1 + len;
                    break;
                }
                default:
                    return fail("SAB 未知 tag 0x" + std::to_string(static_cast<int>(t)));
            }
        }
        if (pos >= d.size()) return fail("SAB 记录未以 0x11 收口");
        ++pos;
        if (rec.name == "data") break;
        if (rec.name == "asmheader") continue;
        records.push_back(std::move(rec));
    }
    if (records.empty()) return fail("SAB 无实体记录");
    *out = std::move(records);
    return true;
}

std::string RefOf(std::int32_t ptr, std::size_t record_count, bool* ok) {
    if (ptr < 0) return "$-1";
    if (ptr == 0) return "$0";

    const std::int32_t ref = ptr - 1;
    if (ref < 0 || static_cast<std::size_t>(ref) >= record_count) {
        *ok = false;
        return "$-1";
    }
    return "$" + std::to_string(ref);
}

std::string Refs(const Record& r, std::size_t record_count, bool* ok) {
    std::string out;

    for (std::size_t i = 0; i < r.ptrs.size(); ++i) {
        if (i == 1) continue;
        if (!out.empty()) out.push_back(' ');
        out += RefOf(r.ptrs[i], record_count, ok);
    }
    return out;
}

std::string Num(double v) {
    std::ostringstream os;
    os << std::setprecision(19) << v;
    return os.str();
}

std::string Vec(const Vec3& v) { return Num(v.x) + " " + Num(v.y) + " " + Num(v.z); }

std::string EnumWord(std::uint8_t e, const char* kind) {
    if (std::strcmp(kind, "face") == 0) {
        if (e == 0x0b) return "forward";
        if (e == 0x0a) return "double";
        if (e == 0x0b) return "out";
    }
    if (std::strcmp(kind, "coedge") == 0)
        return e == 0x0b ? "forward" : (e == 0x0a ? "reversed" : "");
    if (std::strcmp(kind, "edge") == 0) return e == 0x0b ? "forward" : "";
    return "";
}

bool IsKnownName(const std::string& n) {
    return n == "asmheader" || n == "body" || n == "lump" || n == "shell" || n == "face" ||
           n == "attrib" || n == "transform" ||
           n == "loop" || n == "surface" || n == "coedge" || n == "edge" || n == "vertex" ||
           n == "curve" || n == "point";
}

}

bool TryConvert(std::span<const std::uint8_t> sab, std::int16_t entity_type,
                std::string* sat_text, std::string* why) {
    if (sat_text != nullptr) sat_text->clear();
    if (why != nullptr) why->clear();

    if (entity_type != 0x25 && entity_type != 0x26 && entity_type != 0x27) {
        if (why != nullptr) *why = "SAB→SAT v1 只接 ACIS 三族（0x25/0x26/0x27）";
        return false;
    }
    std::vector<Record> records;
    if (!ParseSab(sab, &records, why)) return false;
    g_asm_header = false;
    {
        static constexpr std::uint8_t kAsmHeader[] = {0x0d, 0x09, 'a', 's', 'm', 'h', 'e', 'a', 'd'};
        for (std::size_t i = 0; i + sizeof(kAsmHeader) <= sab.size(); ++i) {
            if (std::equal(std::begin(kAsmHeader), std::end(kAsmHeader),
                           sab.begin() + static_cast<std::ptrdiff_t>(i))) {
                g_asm_header = true;
                break;
            }
        }
    }
    for (const auto& r : records) {
        if (!IsKnownName(r.name)) {
            if (why != nullptr) *why = "SAB 实体名不在白名单：" + r.name;
            return false;
        }
    }
    const std::size_t n = records.size();
    for (const auto& r : records) {
        for (const auto p : r.ptrs) {
            if (p > 0 && static_cast<std::size_t>(p) - 1 >= n) {
                if (why != nullptr)
                    *why = "SAB 引用越界：" + r.name + " ptr=" + std::to_string(p) +
                           " n=" + std::to_string(n);
                return false;
            }
        }
    }
    std::ostringstream out;
    std::string header = "400 " + std::to_string(n) + " 1 0";
    while (header.size() < 20) header.push_back(' ');
    out << header << "\r\n";
    out << "16 Autodesk AutoCAD 20 ASM 230.1.0.65535 NT 24 Wed Dec  2 20:27:28 2026 \r\n";
    out << "1 9.999999999999999547e-07 1.000000000000000036e-10 \r\n";
    bool ok = true;
    for (const auto& r : records) {
        if (why != nullptr) *why = "SAB 记录 " + r.name;
        if (r.name == "body" || r.name == "lump" || r.name == "shell" || r.name == "loop" ||
            r.name == "vertex") {
            out << r.name << ' ' << Refs(r, n, &ok) << " #";
        } else if (r.name == "face") {

            if (r.enums.size() != 2 && r.enums.size() != 3) return false;
            const bool forward = r.enums[0] == 0x0b;
            if (!forward && r.enums[0] != 0x0a) return false;
            if (r.enums[1] != 0x0a && r.enums[1] != 0x0b) return false;
            if (r.enums.size() == 3 && r.enums[2] != 0x0b) return false;
            out << "face " << Refs(r, n, &ok) << ' ' << (forward ? "forward" : "reversed") << ' '
                << (r.enums[1] == 0x0a ? "double" : "single");
            if (r.enums.size() == 3) out << " out";
            out << " #";
        } else if (r.name == "attrib") {
            std::string refs;
            for (std::size_t i = 0; i < r.ptrs.size(); ++i) {
                if (!refs.empty()) refs.push_back(' ');
                refs += RefOf(r.ptrs[i], n, &ok);
            }
            if (r.uints.empty()) return false;
            if (entity_type == 0x25) {
                out << "color-adesk-attrib " << refs << ' ' << r.uints.back() << " #";
            } else {

                const std::size_t first =
                    (r.uints[0] == 0xFFFFFFFFu) ? 1 : 0;
                if (r.uints.size() <= first) return false;
                out << "persubent-acadSolidHistory-attrib " << refs;
                for (std::size_t i = first; i < r.uints.size(); ++i) out << ' ' << r.uints[i];
                out << " #";
            }
        } else if (r.name == "transform") {

            if (r.v14.size() != 4 || r.doubles.empty() || r.enums.size() != 3) return false;
            out << "transform " << Refs(r, n, &ok);
            for (const auto& v : r.v14) out << ' ' << Vec(v);
            out << ' ' << Num(r.doubles[0]) << ' '
                << (r.enums[0] == 0x0b ? "no_rotate" : "rotate") << ' '
                << (r.enums[1] == 0x0b ? "no_reflect" : "reflect") << ' '
                << (r.enums[2] == 0x0b ? "no_shear" : "shear") << " #";
        } else if (r.name == "surface") {
            if (r.v13.empty() || r.v14.size() < 2 || r.enums.size() != 5) return false;
            if (!IsFiniteVec(r.v13[0]) || !IsFiniteVec(r.v14[0]) || !IsFiniteVec(r.v14[1]))
                return false;
            if (!std::all_of(r.enums.begin(), r.enums.end(),
                             [](std::uint8_t e) { return e == 0x0b; }))
                return false;
            out << "plane-surface " << Refs(r, n, &ok) << ' ' << Vec(r.v13[0]) << ' '
                << Vec(r.v14[0]) << ' ' << Vec(r.v14[1]) << " forward_v I I I I #";
        } else if (r.name == "coedge") {
            if (r.enums.size() != 1) return false;
            const std::string w = EnumWord(r.enums[0], "coedge");
            if (w.empty()) return false;
            std::string refs;
            std::vector<std::string> vals;
            for (std::size_t i = 0; i < r.ptrs.size(); ++i) {
                if (i == 1) continue;
                vals.push_back(RefOf(r.ptrs[i], n, &ok));
            }
            if (vals.size() != 7) return false;
            refs = vals[0] + " " + vals[1] + " " + vals[2] + " " + vals[3] + " " + vals[4] +
                   " " + w + " " + vals[5] + " " + vals[6];
            out << "coedge " << refs << " #";
        } else if (r.name == "edge") {
            if (r.enums.size() != 1) return false;
            const std::string w = EnumWord(r.enums[0], "edge");
            if (w.empty()) return false;
            out << "edge " << Refs(r, n, &ok) << ' ' << w << " #";
        } else if (r.name == "curve") {
            if (r.v13.empty() || r.v14.empty() || r.enums.size() != 2) return false;
            const bool finite_params = r.enums[0] == 0x0a && r.enums[1] == 0x0a;
            const bool infinite_params = r.enums[0] == 0x0b && r.enums[1] == 0x0b;
            if (!finite_params && !infinite_params) return false;
            if (!IsFiniteVec(r.v13[0]) || !IsFiniteVec(r.v14[0])) return false;
            out << "straight-curve " << Refs(r, n, &ok) << ' ' << Vec(r.v13[0]) << ' '
                << Vec(r.v14[0]);
            if (finite_params && r.doubles.size() >= 2) {
                out << " F " << Num(r.doubles[0]) << " F " << Num(r.doubles[1]);
            } else {
                out << " I I";
            }
            out << " #";
        } else if (r.name == "point") {
            if (r.v13.empty() || !IsFiniteVec(r.v13[0])) return false;
            out << "point " << Refs(r, n, &ok) << ' ' << Vec(r.v13[0]) << " #";
        } else {
            return false;
        }
        out << "\r\n";
        if (!ok) {
            if (why != nullptr) *why = "SAB 引用越界（记录数=" + std::to_string(n) + "）";
            return false;
        }
    }
    if (why != nullptr) why->clear();
    if (sat_text != nullptr) *sat_text = out.str();
    return true;
}

}
