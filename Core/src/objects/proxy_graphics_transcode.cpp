#include "dwg/core/objects/proxy_graphics_transcode.hpp"

#include <array>
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

#include "dwg/core/compat/gbk.hpp"

namespace dwg::core::objects {
namespace {

constexpr std::uint32_t kGraphicsTypeUnicodeText2 = 38;
constexpr std::uint32_t kGraphicsTypeText2 = 11;
constexpr std::uint32_t kGraphicsTypePushModelTransform = 29;
constexpr std::uint32_t kGraphicsTypePopModelTransform = 31;

bool Fail(std::string* why, const std::string& message) {
    if (why != nullptr) *why = message;
    return false;
}

std::uint32_t ReadU32(std::span<const std::uint8_t> b, std::size_t off) {
    return static_cast<std::uint32_t>(b[off]) | (static_cast<std::uint32_t>(b[off + 1]) << 8) |
           (static_cast<std::uint32_t>(b[off + 2]) << 16) |
           (static_cast<std::uint32_t>(b[off + 3]) << 24);
}

void AppendU32(std::vector<std::uint8_t>* out, std::uint32_t v) {
    out->push_back(static_cast<std::uint8_t>(v & 0xFF));
    out->push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    out->push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
    out->push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
}

void AppendRecord(std::vector<std::uint8_t>* out, std::uint32_t type,
                  std::span<const std::uint8_t> payload) {
    AppendU32(out, static_cast<std::uint32_t>(payload.size() + 8));
    AppendU32(out, type);
    out->insert(out->end(), payload.begin(), payload.end());
}

void AppendPadded4(std::vector<std::uint8_t>* out, std::span<const std::uint8_t> bytes) {
    out->insert(out->end(), bytes.begin(), bytes.end());
    while (out->size() % 4 != 0) out->push_back(0);
}

bool AppendCodepageChar(std::vector<std::uint8_t>* out, std::uint32_t cp) {
    if (cp < 0x80) {
        out->push_back(static_cast<std::uint8_t>(cp));
        return true;
    }
    if (cp >= 0xD800 && cp <= 0xDFFF) return false;
    const std::uint16_t gbk = compat::UnicodeToGbk(cp);
    if (gbk != 0) {
        out->push_back(static_cast<std::uint8_t>(gbk >> 8));
        out->push_back(static_cast<std::uint8_t>(gbk & 0xFF));
        return true;
    }
    out->push_back(static_cast<std::uint8_t>('?'));
    return true;
}

bool ReadUtf16Z(std::span<const std::uint8_t> pay, std::size_t off, std::size_t* end,
                std::vector<std::uint32_t>* cps) {
    const std::size_t start = off;
    while (off + 2 <= pay.size()) {
        const std::uint32_t cp = static_cast<std::uint32_t>(pay[off]) |
                                 (static_cast<std::uint32_t>(pay[off + 1]) << 8);
        off += 2;
        if (cp == 0) {
            const std::size_t raw = off - start;
            off += (4 - raw % 4) % 4;
            if (off > pay.size()) return false;
            *end = off;
            return true;
        }
        if (cps != nullptr) cps->push_back(cp);
    }
    return false;
}

std::optional<std::vector<std::uint8_t>> ConvertUnicodeText2ToText2(
    std::span<const std::uint8_t> pay) {

    if (pay.size() < 72 + 4 + 60 + 16) return std::nullopt;
    std::vector<std::uint32_t> text;
    std::size_t text_end = 0;
    if (!ReadUtf16Z(pay, 72, &text_end, &text)) return std::nullopt;

    const std::size_t fixed_end = text_end + 60;
    if (fixed_end + 16 > pay.size()) return std::nullopt;
    std::size_t typeface_end = 0;
    std::size_t fname_end = 0;
    std::size_t big_end = 0;
    std::vector<std::uint32_t> typeface;
    if (!ReadUtf16Z(pay, fixed_end + 16, &typeface_end, &typeface)) return std::nullopt;
    if (!ReadUtf16Z(pay, typeface_end, &fname_end, nullptr)) return std::nullopt;
    if (!ReadUtf16Z(pay, fname_end, &big_end, nullptr)) return std::nullopt;
    if (big_end != pay.size()) return std::nullopt;

    std::vector<std::uint8_t> out;
    out.reserve(pay.size());

    out.insert(out.end(), pay.begin(), pay.begin() + 72);

    std::vector<std::uint8_t> text_bytes;
    for (const std::uint32_t cp : text) {
        if (!AppendCodepageChar(&text_bytes, cp)) return std::nullopt;
    }
    text_bytes.push_back(0);
    AppendPadded4(&out, text_bytes);

    out.insert(out.end(), pay.begin() + static_cast<std::ptrdiff_t>(text_end),
               pay.begin() + static_cast<std::ptrdiff_t>(fixed_end));

    std::vector<std::uint8_t> typeface_bytes;
    for (const std::uint32_t cp : typeface) {
        if (!AppendCodepageChar(&typeface_bytes, cp)) return std::nullopt;
    }
    typeface_bytes.push_back(0);
    AppendPadded4(&out, typeface_bytes);
    const std::uint8_t kEmptyString[] = {0};
    AppendPadded4(&out, std::span<const std::uint8_t>(kEmptyString, 1));
    return out;
}

}

std::optional<std::vector<std::uint8_t>> TranscodeProxyGraphicsForTarget(
    std::span<const std::uint8_t> source_graphics, DwgVersion target, std::string* why) {
    if (why != nullptr) why->clear();
    if (static_cast<std::uint16_t>(target) > static_cast<std::uint16_t>(DwgVersion::kAc1021)) {
        Fail(why, "目标档高于 AC1021：无 native 代理图形谱，不走重编码");
        return std::nullopt;
    }
    if (source_graphics.size() < 8) {
        Fail(why, "代理图形流不足 8B 头");
        return std::nullopt;
    }
    const std::uint32_t total = ReadU32(source_graphics, 0);
    const std::uint32_t count = ReadU32(source_graphics, 4);
    if (total != source_graphics.size()) {
        Fail(why, "代理图形流声明长度 " + std::to_string(total) + " 与载荷 " +
                       std::to_string(source_graphics.size()) + " 不符");
        return std::nullopt;
    }
    if (count > 100000) {
        Fail(why, "代理图形流原语数越界（" + std::to_string(count) + "）");
        return std::nullopt;
    }
    struct Record {
        std::uint32_t type = 0;
        std::size_t off = 0;
        std::size_t size = 0;
    };
    std::vector<Record> records;
    records.reserve(count);
    std::size_t pos = 8;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (pos + 8 > source_graphics.size()) {
            Fail(why, "第 " + std::to_string(i) + " 条原语头像越界");
            return std::nullopt;
        }
        const std::uint32_t size = ReadU32(source_graphics, pos);
        if (size < 8 || pos + size > source_graphics.size()) {
            Fail(why, "第 " + std::to_string(i) + " 条原语长度 " + std::to_string(size) +
                           " 越界");
            return std::nullopt;
        }
        records.push_back(Record{ReadU32(source_graphics, pos + 4), pos, size});
        pos += size;
    }
    if (pos != source_graphics.size()) {
        Fail(why, "代理图形流尾余 " + std::to_string(source_graphics.size() - pos) + "B");
        return std::nullopt;
    }

    std::vector<std::uint8_t> out;
    out.reserve(source_graphics.size() + 144);
    AppendU32(&out, 0);
    AppendU32(&out, count + 2);

    const std::array<double, 16> identity = {1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0,
                                             0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};
    std::vector<std::uint8_t> identity_bytes(sizeof(identity));
    std::memcpy(identity_bytes.data(), identity.data(), sizeof(identity));
    AppendRecord(&out, kGraphicsTypePushModelTransform, identity_bytes);

    const bool need_text2 =
        static_cast<std::uint16_t>(target) <= static_cast<std::uint16_t>(DwgVersion::kAc1018);
    for (const Record& r : records) {
        const auto payload =
            source_graphics.subspan(r.off + 8, r.size - 8);
        if (need_text2 && r.type == kGraphicsTypeUnicodeText2) {
            auto converted = ConvertUnicodeText2ToText2(payload);
            if (!converted) {
                Fail(why, "UnicodeText2 原语转 Text2 失败（布局或码页越界）");
                return std::nullopt;
            }
            AppendRecord(&out, kGraphicsTypeText2, *converted);
        } else {
            AppendRecord(&out, r.type, payload);
        }
    }
    AppendRecord(&out, kGraphicsTypePopModelTransform, std::span<const std::uint8_t>{});
    if (out.size() > 0xFFFFFFFFu) {
        Fail(why, "代理图形流超出 32 位长度域");
        return std::nullopt;
    }
    const std::uint32_t out_total = static_cast<std::uint32_t>(out.size());
    out[0] = static_cast<std::uint8_t>(out_total & 0xFF);
    out[1] = static_cast<std::uint8_t>((out_total >> 8) & 0xFF);
    out[2] = static_cast<std::uint8_t>((out_total >> 16) & 0xFF);
    out[3] = static_cast<std::uint8_t>((out_total >> 24) & 0xFF);
    return out;
}

}
