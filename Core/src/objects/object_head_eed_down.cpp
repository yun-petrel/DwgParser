#include "dwg/core/objects/object_head_eed_down.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"

namespace dwg::core::objects::eed_down {
namespace {

bool g_has_fallback = false;
std::string g_fallback_why;

void AppendUtf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

bool IsKnownEedCode(std::uint8_t code) noexcept {
    if (code <= 5) return true;
    if (code >= 10 && code <= 15) return true;
    return code == 40 || code == 41 || code == 42 || code == 70 || code == 71;
}

void WriteEmptyEedString(io::BitWriter& out) {
    out.WriteRC(0);
    out.WriteRC(1);
    out.WriteRC(static_cast<std::uint8_t>((kCodepage >> 8) & 0xFF));
    out.WriteRC(static_cast<std::uint8_t>(kCodepage & 0xFF));
    out.WriteRC(0);
}

void CarryEedItemTailOpaque(io::BitWriter& payload, std::span<const std::uint8_t> data,
                            std::int64_t group_start, io::BitReader& br,
                            std::int64_t payload_end) {
    if (payload_end > group_start)
        payload.CopyBitsFrom(data, group_start, payload_end - group_start);
    br.SeekBits(payload_end);
}

bool RewriteEedCode0String(io::BitWriter& payload, io::BitReader& br, std::int64_t payload_end,
                           std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr && why->empty()) *why = reason;
        return false;
    };
    const std::uint32_t units = br.ReadRS();
    if (br.BitPosition() + static_cast<std::int64_t>(units) * 16 > payload_end)
        return fail("code-0 串码元数越界（载荷尾段不是可解 TU 串）");
    std::string text;
    std::vector<std::uint16_t> chars(units);
    for (std::uint32_t i = 0; i < units; ++i) chars[i] = br.ReadRS();

    for (std::uint32_t i = 0; i < units; ++i) {
        const std::uint16_t c = chars[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < units && chars[i + 1] >= 0xDC00 &&
            chars[i + 1] <= 0xDFFF) {
            AppendUtf8(text, 0x10000u + ((static_cast<std::uint32_t>(c) - 0xD800u) << 10) +
                                (static_cast<std::uint32_t>(chars[i + 1]) - 0xDC00u));
            ++i;
            continue;
        }
        AppendUtf8(text, (c >= 0xD800 && c <= 0xDFFF) ? 0xFFFDu : c);
    }
    const std::vector<std::uint8_t> bytes = io::BitWriter::EncodeTextForTv(text);
    if (bytes.size() > 255) return fail("码页字节数超 RC 量程（>255）");
    payload.WriteRC(0);
    payload.WriteRC(static_cast<std::uint8_t>(bytes.size()));
    payload.WriteRC(static_cast<std::uint8_t>((kCodepage >> 8) & 0xFF));
    payload.WriteRC(static_cast<std::uint8_t>(kCodepage & 0xFF));
    for (const std::uint8_t b : bytes) payload.WriteRC(b);
    return true;
}

bool RewriteEedItemPayload(io::BitWriter& payload, std::span<const std::uint8_t> data,
                           io::BitReader& br, std::int64_t payload_end, std::string* why) {

    bool pending_empty = false;
    std::int64_t pending_start = 0;
    while (br.BitPosition() < payload_end) {
        const std::int64_t group_start = br.BitPosition();
        const std::uint8_t code = br.ReadRC();
        if (pending_empty && IsKnownEedCode(code)) {
            WriteEmptyEedString(payload);
            pending_empty = false;
        }
        const auto too_short = [&] {
            if (why != nullptr && why->empty())
                *why = "EED 组码 " + std::to_string(static_cast<int>(code)) + " 载荷越界";
            return false;
        };
        switch (code) {
            case 0: {
                if (br.BitPosition() + 16 > payload_end) return too_short();
                const std::uint16_t units = br.ReadRS();
                if (br.BitPosition() + static_cast<std::int64_t>(units) * 16 > payload_end) {

                    if (units != 0) {
                        CarryEedItemTailOpaque(payload, data, group_start, br, payload_end);
                        return br.BitPosition() == payload_end;
                    }
                }
                if (units == 0) {
                    pending_empty = true;
                    pending_start = group_start;
                    break;
                }
                br.SeekBits(group_start + 8);
                if (!RewriteEedCode0String(payload, br, payload_end, why)) return false;
                break;
            }
            case 1:
            case 70: {
                if (group_start + 8 + 16 > payload_end) return too_short();
                payload.CopyBitsFrom(data, group_start, 8 + 16);
                br.SeekBits(group_start + 8 + 16);
                break;
            }
            case 2: {
                if (group_start + 8 + 8 > payload_end) return too_short();
                payload.CopyBitsFrom(data, group_start, 8 + 8);
                br.SeekBits(group_start + 8 + 8);
                break;
            }
            case 3:
            case 5:
            case 71: {
                if (group_start + 8 + 32 > payload_end) return too_short();
                payload.CopyBitsFrom(data, group_start, 8 + 32);
                br.SeekBits(group_start + 8 + 32);
                break;
            }
            case 4: {
                if (group_start + 8 + 8 > payload_end) return too_short();
                const std::uint8_t len = br.ReadRC();
                const std::int64_t end = group_start + 8 + static_cast<std::int64_t>(len) * 8;
                if (end > payload_end) return too_short();
                payload.CopyBitsFrom(data, group_start, end - group_start);
                br.SeekBits(end);
                break;
            }
            case 10: case 11: case 12: case 13: case 14: case 15: {
                if (group_start + 8 + 192 > payload_end) return too_short();
                payload.CopyBitsFrom(data, group_start, 8 + 192);
                br.SeekBits(group_start + 8 + 192);
                break;
            }
            case 40: case 41: case 42: {
                if (group_start + 8 + 64 > payload_end) return too_short();
                payload.CopyBitsFrom(data, group_start, 8 + 64);
                br.SeekBits(group_start + 8 + 64);
                break;
            }
            default:

                if (pending_empty) {
                    payload.CopyBitsFrom(data, pending_start, 24);
                    pending_empty = false;
                }
                CarryEedItemTailOpaque(payload, data, group_start, br, payload_end);
                return br.BitPosition() == payload_end;
        }
    }
    if (pending_empty) WriteEmptyEedString(payload);
    return br.BitPosition() == payload_end;
}

bool WalkEedDowngrade(io::BitWriter* out, std::span<const std::uint8_t> data,
                      std::int64_t eed_start, std::int64_t eed_end, std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr && why->empty()) *why = reason;
        return false;
    };
    if (eed_start <= 0 || eed_end <= eed_start) return fail("EED 位窗非法");
    try {
        io::BitReader br(data);
        br.SeekBits(eed_start);
        while (br.BitPosition() < eed_end) {
            const std::int16_t size = br.ReadBS();
            if (size == 0) {
                if (out != nullptr) out->WriteBS(0);
                return true;
            }
            if (size < 0) return fail("EED item size 为负");
            const io::HandleReference app = br.ReadHandle();
            const std::int64_t payload_end =
                br.BitPosition() + static_cast<std::int64_t>(size) * 8;
            if (payload_end > eed_end) return fail("EED item 载荷超出位窗（size 与锚不自洽）");
            io::BitWriter payload;
            if (!RewriteEedItemPayload(payload, data, br, payload_end, why)) return false;
            if (br.BitPosition() != payload_end) return fail("EED item 载荷停点未闭合");
            payload.AlignByte();
            const std::vector<std::uint8_t> bytes = payload.Take();
            if (bytes.size() > 0x7FFF) return fail("EED item 新 size 超 BS 量程");
            if (out != nullptr) {
                out->WriteBS(static_cast<std::int16_t>(bytes.size()));
                out->WriteHandleRef(app.code, app.value);
                io::BitReader payload_reader(bytes);
                out->CopyBits(payload_reader, static_cast<std::int64_t>(bytes.size()) * 8);
            }
        }
        return true;
    } catch (const io::BitStreamError& ex) {
        return fail(ex.what());
    }
}

}

bool CanDowngrade(std::span<const std::uint8_t> data, std::int64_t eed_start,
                  std::int64_t eed_end) {
    return WalkEedDowngrade(nullptr, data, eed_start, eed_end, nullptr);
}

bool TryWrite(io::BitWriter& out, std::span<const std::uint8_t> data, std::int64_t eed_start,
              std::int64_t eed_end, std::string* why) {
    if (why != nullptr) why->clear();
    std::string local_why;
    std::string* sink = (why != nullptr) ? why : &local_why;
    if (!WalkEedDowngrade(nullptr, data, eed_start, eed_end, sink)) return false;
    if (!WalkEedDowngrade(&out, data, eed_start, eed_end, sink)) return false;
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
