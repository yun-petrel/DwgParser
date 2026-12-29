#include "dwg/core/model/entities/arc_aligned_text_capture.hpp"

#include <cmath>
#include <cstring>
#include <string>

namespace dwg::core {
namespace {

constexpr int kArcAlignedRecordSize = 180;
constexpr int kArcAlignedFirstRecordOffset = 136;
constexpr int kArcAlignedMaxChars = 4096;

bool IsArcAlignedAcceptableCode(int c) noexcept {
    return (c >= 0x20 && c <= 0x7E) || (c >= 0x4E00 && c <= 0x9FFF) || c == 0x3000;
}

std::uint32_t U32At(const std::uint8_t* data, std::int64_t off) noexcept {
    std::uint32_t v = 0;
    std::memcpy(&v, data + off, sizeof v);
    return v;
}

double F64At(const std::uint8_t* data, std::int64_t off) noexcept {
    double v = 0.0;
    std::memcpy(&v, data + off, sizeof v);
    return v;
}

std::string ReadArcAlignedFont(const std::uint8_t* data, std::int64_t off,
                               std::int64_t limit_byte) noexcept {
    std::string out;
    for (int k = 0; k < 64 && off + 2 <= limit_byte; ++k, off += 2) {
        const auto u = static_cast<std::uint16_t>(data[off] | (data[off + 1] << 8));
        if (u == 0) break;
        if (u < 0x20 || u > 0x7E) return {};
        out.push_back(static_cast<char>(u));
    }
    return out;
}

void AppendUtf8(std::string& s, std::uint32_t cp) {
    if (cp < 0x80) {
        s.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        s.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        s.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

}

ArcAlignedTextCapture TryDecodeArcAlignedText(std::span<const std::uint8_t> data,
                                              std::int64_t carry_start_bit,
                                              std::int64_t handle_stream_start_bit,
                                              DwgVersion version,
                                              const format::ClassTable* classes,
                                              std::int16_t type_code) {
    ArcAlignedTextCapture cap;

    if (version != DwgVersion::kAc1024 && version != DwgVersion::kAc1027 &&
        version != DwgVersion::kAc1032) {
        cap.fail_reason = "版本不在 AC1024/AC1027/AC1032 三档（不出档）";
        return cap;
    }

    if (classes == nullptr) {
        cap.fail_reason = "类表缺席（per-file 类号解析不出类名）";
        return cap;
    }
    const auto name = classes->NameOf(type_code);
    std::string up(name);
    for (auto& c : up) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    if (up != "ARCALIGNEDTEXT") {
        cap.fail_reason = "类名不是 ARCALIGNEDTEXT";
        return cap;
    }

    const auto* bytes = data.data();
    const std::int64_t size = static_cast<std::int64_t>(data.size());
    const std::int64_t carry_byte = carry_start_bit >> 3;
    const std::int64_t limit_byte = handle_stream_start_bit >> 3;
    if (limit_byte <= carry_byte + kArcAlignedFirstRecordOffset ||
        carry_byte < 0 || limit_byte > size) {
        cap.fail_reason = "搜索域为空或越界";
        return cap;
    }

    std::int64_t hit = -1;
    for (std::int64_t o = carry_byte;
         o + kArcAlignedFirstRecordOffset + 16 <= limit_byte; ++o) {
        if (U32At(bytes, o) != kArcAlignedFirstRecordOffset) continue;
        if (U32At(bytes, o + 4) != 29) continue;
        if (U32At(bytes, o + kArcAlignedFirstRecordOffset) != kArcAlignedRecordSize)
            continue;
        if (U32At(bytes, o + kArcAlignedFirstRecordOffset + 4) != 38) continue;
        if (hit >= 0) {
            cap.fail_reason = "特征签名多命中（判据①不过）";
            return cap;
        }
        hit = o;
    }
    if (hit < 0) {
        cap.fail_reason = "特征签名未命中（判据①不过）";
        return cap;
    }
    const std::int64_t p = hit - 8;

    std::int64_t rec = p + kArcAlignedFirstRecordOffset;
    while (rec + kArcAlignedRecordSize <= limit_byte) {
        if (U32At(bytes, rec + 8) != kArcAlignedRecordSize) break;
        if (U32At(bytes, rec + 12) != 38) break;
        const std::uint32_t raw = U32At(bytes, rec + 88);
        const int c = static_cast<int>(raw & 0xFFFF);
        if (raw > 0xFFFF || !IsArcAlignedAcceptableCode(c)) {
            cap.fail_reason = "字符码越域（判据④不过）";
            return cap;
        }
        ArcAlignedChar ch;
        ch.code = c;
        ch.offset_x = F64At(bytes, rec + 16);
        ch.offset_y = F64At(bytes, rec + 24);
        ch.tangent_x = F64At(bytes, rec + 64);
        ch.tangent_y = F64At(bytes, rec + 72);
        ch.height = F64At(bytes, rec + 100);
        cap.chars.push_back(ch);
        rec += kArcAlignedRecordSize;
        if (static_cast<int>(cap.chars.size()) > kArcAlignedMaxChars) {
            cap.fail_reason = "字符数越上限（判据②不过）";
            return cap;
        }
    }
    if (cap.chars.empty()) {
        cap.fail_reason = "字符记录零条（判据②不过）";
        return cap;
    }

    if (rec > limit_byte) {
        cap.fail_reason = "记录区越句柄流起点（判据③不过）";
        return cap;
    }

    for (const auto& ch : cap.chars) AppendUtf8(cap.text, static_cast<std::uint32_t>(ch.code));
    cap.total_bytes = static_cast<int>(rec - p);
    cap.first_record_offset = kArcAlignedFirstRecordOffset;
    cap.center_x = F64At(bytes, p + 40);
    cap.center_y = F64At(bytes, p + 72);
    cap.text_height = cap.chars.front().height;
    cap.font_name = ReadArcAlignedFont(bytes, p + kArcAlignedFirstRecordOffset + 168,
                                       limit_byte);
    cap.captured = true;
    cap.fail_reason.clear();
    return cap;
}

ArcAlignedTextReadout ReadArcAlignedTextLayout(const ArcAlignedTextCapture& cap) {
    ArcAlignedTextReadout out;
    out.text = cap.text;
    out.cx = cap.center_x;
    out.cy = cap.center_y;
    out.height = cap.text_height;
    out.count = static_cast<int>(cap.chars.size());
    if (cap.chars.empty()) return out;
    double sum = 0.0;
    int n = 0;
    for (const auto& ch : cap.chars) {
        const double d = std::sqrt(ch.offset_x * ch.offset_x + ch.offset_y * ch.offset_y);
        if (d > 1e-9) {
            sum += d;
            ++n;
        }
    }
    const auto& first = cap.chars.front();
    out.start_rad = std::atan2(first.offset_y, first.offset_x);
    out.height = first.height > 0 ? first.height : cap.text_height;
    if (out.text.empty()) {

        for (const auto& ch : cap.chars)
            if (ch.code > 0) AppendUtf8(out.text, static_cast<std::uint32_t>(ch.code));
    }
    out.radius = n > 0 ? sum / n : 0.0;
    return out;
}

namespace {

double AdvanceOf(char32_t c, double h) noexcept {
    if (c >= 0x2E80) return h;
    switch (c) {
        case U' ': return 0.35 * h;
        case U'i': case U'l': case U'j': case U'I':
            return 0.30 * h;
        case U't': case U'f': case U'.': case U',': case U':': case U';':
        case U'\'': case U'!': case U'|':
            return 0.38 * h;
        case U'r': case U'(': case U')': case U'[': case U']':
            return 0.45 * h;
        case U'm': case U'w': case U'M': case U'W':
            return 1.10 * h;
        default:
            return (c >= U'a' && c <= U'z') ? 0.70 * h : 0.91 * h;
    }
}

char32_t NextCodepoint(const std::string& s, std::size_t& i) noexcept {
    const auto c0 = static_cast<unsigned char>(s[i]);
    if (c0 < 0x80) {
        ++i;
        return c0;
    }
    if ((c0 >> 5) == 0x6 && i + 1 < s.size()) {
        const auto cp = static_cast<char32_t>(((c0 & 0x1F) << 6) |
                                              (s[i + 1] & 0x3F));
        i += 2;
        return cp;
    }
    if ((c0 >> 4) == 0xE && i + 2 < s.size()) {
        const auto cp = static_cast<char32_t>(((c0 & 0x0F) << 12) |
                                              ((s[i + 1] & 0x3F) << 6) |
                                              (s[i + 2] & 0x3F));
        i += 3;
        return cp;
    }
    ++i;
    return U'?';
}

}

std::vector<ArcAlignedCharPlacement> LayoutArcAlignedText(const std::string& text,
                                                          double cx, double cy,
                                                          double radius,
                                                          double start_rad,
                                                          double height,
                                                          bool clockwise) {
    std::vector<ArcAlignedCharPlacement> list;
    if (text.empty() || radius <= 1e-9 || height <= 1e-9) return list;
    std::vector<char32_t> cps;
    for (std::size_t i = 0; i < text.size();) cps.push_back(NextCodepoint(text, i));
    if (cps.empty()) return list;
    const double dir = clockwise ? -1.0 : 1.0;

    double ang = start_rad - dir * AdvanceOf(cps.front(), height) / 2.0 / radius;
    for (const char32_t cp : cps) {
        const double adv = AdvanceOf(cp, height);
        ang += dir * adv / 2.0 / radius;
        ArcAlignedCharPlacement placement;
        placement.x = cx + radius * std::cos(ang);
        placement.y = cy + radius * std::sin(ang);

        placement.rotation = ang + dir * 3.14159265358979323846 / 2.0;
        AppendUtf8(placement.ch, static_cast<std::uint32_t>(cp));
        list.push_back(std::move(placement));
        ang += dir * adv / 2.0 / radius;
    }
    return list;
}

}
