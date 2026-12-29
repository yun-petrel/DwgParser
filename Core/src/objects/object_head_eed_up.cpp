#include "dwg/core/objects/object_head_eed_up.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/compat/gbk.hpp"
#include "dwg/core/io/bit_reader.hpp"

namespace dwg::core::objects::eed_up {
namespace {

constexpr std::uint16_t kCodepageGb936 = 936;
constexpr std::uint16_t kCodepage1252 = 1252;
constexpr std::uint8_t kCodepageGb936Marker = 0x27;

bool g_has_fallback = false;
std::string g_fallback_why;

bool IsKnownEedCode(std::uint8_t code) noexcept {
    if (code <= 5) return true;
    if (code >= 10 && code <= 15) return true;
    return code == 40 || code == 41 || code == 42 || code == 70 || code == 71;
}

std::vector<std::uint16_t> Utf8ToUnits(const std::string& utf8) {
    std::vector<std::uint16_t> units;
    std::size_t i = 0;
    while (i < utf8.size()) {
        const auto b0 = static_cast<std::uint8_t>(utf8[i]);
        std::uint32_t cp = 0xFFFD;
        std::size_t n = 1;
        if (b0 < 0x80) {
            cp = b0;
        } else if ((b0 & 0xE0) == 0xC0 && i + 1 < utf8.size()) {
            cp = (static_cast<std::uint32_t>(b0 & 0x1F) << 6) |
                 (static_cast<std::uint8_t>(utf8[i + 1]) & 0x3F);
            n = 2;
        } else if ((b0 & 0xF0) == 0xE0 && i + 2 < utf8.size()) {
            cp = (static_cast<std::uint32_t>(b0 & 0x0F) << 12) |
                 (static_cast<std::uint32_t>(static_cast<std::uint8_t>(utf8[i + 1]) & 0x3F) << 6) |
                 (static_cast<std::uint8_t>(utf8[i + 2]) & 0x3F);
            n = 3;
        } else if ((b0 & 0xF8) == 0xF0 && i + 3 < utf8.size()) {
            cp = (static_cast<std::uint32_t>(b0 & 0x07) << 18) |
                 (static_cast<std::uint32_t>(static_cast<std::uint8_t>(utf8[i + 1]) & 0x3F) << 12) |
                 (static_cast<std::uint32_t>(static_cast<std::uint8_t>(utf8[i + 2]) & 0x3F) << 6) |
                 (static_cast<std::uint8_t>(utf8[i + 3]) & 0x3F);
            n = 4;
        }
        i += n;
        if (cp >= 0x10000) {
            units.push_back(static_cast<std::uint16_t>(0xD800 + ((cp - 0x10000) >> 10)));
            units.push_back(static_cast<std::uint16_t>(0xDC00 + ((cp - 0x10000) & 0x3FF)));
        } else {
            units.push_back(static_cast<std::uint16_t>(cp));
        }
    }
    return units;
}

std::uint16_t Cp1252ToUnicode(std::uint8_t b) noexcept {
    static constexpr std::uint16_t kTable[32] = {
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
        0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
    };
    if (b >= 0x80 && b <= 0x9F) return kTable[b - 0x80];
    return b;
}

bool DecodeTvToUnits(std::uint16_t cp, const std::vector<std::uint8_t>& bytes,
                     std::vector<std::uint16_t>& units, std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr && why->empty()) *why = reason;
        return false;
    };
    if (cp == kCodepageGb936 || cp == kCodepageGb936Marker) {
        std::string utf8;
        if (!compat::TryDecodeGbk(bytes, utf8)) return fail("EED code-0 串非合法 GBK");
        units = Utf8ToUnits(utf8);
        return true;
    }
    if (cp == kCodepage1252) {
        units.reserve(bytes.size());
        for (const auto b : bytes) units.push_back(Cp1252ToUnicode(b));
        return true;
    }

    bool ascii = true;
    for (const auto b : bytes) {
        if (b >= 0x80) {
            ascii = false;
            break;
        }
    }
    if (ascii) {
        units.assign(bytes.begin(), bytes.end());
        return true;
    }
    return fail("EED code-0 代码页未证（仅 GBK/ASCII/CP1252）");
}

bool RewriteCode0(io::BitWriter& payload, io::BitReader& br, std::int64_t payload_end,
                  std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr && why->empty()) *why = reason;
        return false;
    };
    if (br.BitPosition() + 8 > payload_end) return fail("EED code-0 长度字节越界");
    const std::uint8_t len = br.ReadRC();
    if (br.BitPosition() + 16 > payload_end) return fail("EED code-0 代码页越界");
    const std::uint8_t cp_hi = br.ReadRC();
    const std::uint8_t cp_lo = br.ReadRC();
    const std::uint16_t cp = static_cast<std::uint16_t>((cp_hi << 8) | cp_lo);
    if (br.BitPosition() + static_cast<std::int64_t>(len) * 8 > payload_end)
        return fail("EED code-0 串越出 item 载荷");
    std::vector<std::uint8_t> bytes(len);
    for (std::uint8_t i = 0; i < len; ++i) bytes[i] = br.ReadRC();
    std::vector<std::uint16_t> units;
    if (!DecodeTvToUnits(cp, bytes, units, why)) return false;
    if (units.size() > 0xFFFF) return fail("EED code-0 TU 码元数越 RS 量程");
    payload.WriteRC(0);
    payload.WriteRS(static_cast<std::uint16_t>(units.size()));
    for (const std::uint16_t u : units) payload.WriteRS(u);
    return true;
}

bool RewriteItemPayload(io::BitWriter& payload, std::span<const std::uint8_t> data,
                        io::BitReader& br, std::int64_t payload_end,
                        std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr && why->empty()) *why = reason;
        return false;
    };
    while (br.BitPosition() < payload_end) {
        const std::int64_t group_start = br.BitPosition();
        const std::uint8_t code = br.ReadRC();
        switch (code) {
            case 0:
                br.SeekBits(group_start + 8);

                if (std::getenv("DWG_EED_UP_LEGACY_WIDTHS") == nullptr && br.ReadRC() == 0) {
                    if (group_start + 32 > payload_end) return fail("EED code-0 空串越界");
                    payload.CopyBitsFrom(data, group_start, 32);
                    br.SeekBits(group_start + 32);
                    break;
                }
                br.SeekBits(group_start + 8);
                if (!RewriteCode0(payload, br, payload_end, why)) return false;
                break;
            case 1:
            case 70:
                if (group_start + 24 > payload_end) return fail("EED 组码 1/70 越界");
                payload.CopyBitsFrom(data, group_start, 24);
                br.SeekBits(group_start + 24);
                break;
            case 2:
                if (group_start + 16 > payload_end) return fail("EED 组码 2 越界");
                payload.CopyBitsFrom(data, group_start, 16);
                br.SeekBits(group_start + 16);
                break;
            case 3:
            case 5: {

                const bool legacy = std::getenv("DWG_EED_UP_LEGACY_WIDTHS") != nullptr;
                const std::int64_t bits = legacy ? 40 : 72;
                if (group_start + bits > payload_end) return fail("EED 组码 3/5 越界");
                payload.CopyBitsFrom(data, group_start, bits);
                br.SeekBits(group_start + bits);
                break;
            }
            case 71:

                if (group_start + 40 > payload_end) return fail("EED 组码 71 越界");
                payload.CopyBitsFrom(data, group_start, 40);
                br.SeekBits(group_start + 40);
                break;
            case 4: {
                if (group_start + 16 > payload_end) return fail("EED 组码 4 长度越界");
                br.SeekBits(group_start + 8);
                const std::uint8_t len = br.ReadRC();
                const std::int64_t end = group_start + 16 + static_cast<std::int64_t>(len) * 8;
                if (end > payload_end) return fail("EED 组码 4 载荷越界");
                payload.CopyBitsFrom(data, group_start, end - group_start);
                br.SeekBits(end);
                break;
            }
            case 10:
            case 11:
            case 12:
            case 13:
            case 14:
            case 15:
                if (group_start + 200 > payload_end) return fail("EED 3RD 组码越界");
                payload.CopyBitsFrom(data, group_start, 200);
                br.SeekBits(group_start + 200);
                break;
            case 40:
            case 41:
            case 42:
                if (group_start + 72 > payload_end) return fail("EED RD 组码越界");
                payload.CopyBitsFrom(data, group_start, 72);
                br.SeekBits(group_start + 72);
                break;
            default: {

                if (!IsKnownEedCode(code)) {
                    payload.CopyBitsFrom(data, group_start, payload_end - group_start);
                    br.SeekBits(payload_end);
                    return true;
                }
                return fail("EED 组码越界");
            }
        }
    }
    return br.BitPosition() == payload_end;
}

bool WalkEedUpgrade(io::BitWriter* out, std::span<const std::uint8_t> data,
                    std::int64_t eed_start, std::int64_t eed_end, std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr && why->empty()) *why = reason;
        return false;
    };
    if (eed_start < 0 || eed_end <= eed_start) return fail("EED 位窗非法");
    try {
        io::BitReader br(data);
        br.SeekBits(eed_start);
        int guard = 0;
        while (br.BitPosition() < eed_end) {
            if (guard++ > 4096) return fail("EED item 数越界");
            const std::int16_t size = br.ReadBS();
            if (size == 0) {
                if (out != nullptr) out->WriteBS(0);
                return br.BitPosition() <= eed_end;
            }
            if (size < 0) return fail("EED item size 为负");
            const io::HandleReference app = br.ReadHandle();
            const std::int64_t payload_end =
                br.BitPosition() + static_cast<std::int64_t>(size) * 8;
            if (payload_end > eed_end) return fail("EED item 载荷越出位窗（size 不自洽）");
            io::BitWriter payload;
            if (!RewriteItemPayload(payload, data, br, payload_end, why)) return false;
            if (br.BitPosition() != payload_end) return fail("EED item 载荷停点未闭合");
            payload.AlignByte();
            const std::vector<std::uint8_t> bytes = payload.Take();
            if (bytes.size() > 0x7FFF) return fail("EED item 新 size 越 BS 量程");
            if (out != nullptr) {
                out->WriteBS(static_cast<std::int16_t>(bytes.size()));
                out->WriteHandleRef(app.code, app.value);
                for (const std::uint8_t b : bytes) out->WriteRC(b);
            }
        }
        return fail("EED 未以 BS 0 收口");
    } catch (const io::BitStreamError& ex) {
        return fail(ex.what());
    }
}

}

bool CanUpgrade(std::span<const std::uint8_t> data, std::int64_t eed_start,
                std::int64_t eed_end) {
    return WalkEedUpgrade(nullptr, data, eed_start, eed_end, nullptr);
}

bool TryWrite(io::BitWriter& out, std::span<const std::uint8_t> data, std::int64_t eed_start,
              std::int64_t eed_end, std::string* why) {
    if (why != nullptr) why->clear();
    std::string local_why;
    std::string* sink = (why != nullptr) ? why : &local_why;
    if (!WalkEedUpgrade(nullptr, data, eed_start, eed_end, sink)) return false;
    if (!WalkEedUpgrade(&out, data, eed_start, eed_end, sink)) return false;
    return true;
}

void ResetFallback() noexcept {
    g_has_fallback = false;
    g_fallback_why.clear();
}

void NoteFallback(const std::string& why) {
    g_has_fallback = true;
    if (!why.empty()) g_fallback_why = why;
}

bool HasFallback() noexcept { return g_has_fallback; }

std::string LastFallback() noexcept { return g_fallback_why; }

}
