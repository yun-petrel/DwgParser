#include "named_object_reencoder_internal.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/compat/gbk.hpp"
#include "dwg/core/compat/utf8.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"

#include "tv_codepage.hpp"
#include "dwg/core/objects/xrecord_resbuf_table.hpp"

namespace dwg::core::objects {
namespace named_object_detail {
namespace {

constexpr std::int64_t kMaxXrecordItems = 1000000;

std::string HexHandle(std::uint64_t v) {
    std::string s;
    for (; v != 0; v >>= 4) s.push_back("0123456789ABCDEF"[v & 0xF]);
    std::string out(s.rbegin(), s.rend());
    return out.empty() ? std::string("0") : out;
}

std::string TextSummary(const std::string& text) {
    static constexpr std::size_t kMaxBytes = 16;
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    const std::size_t n = text.size() < kMaxBytes ? text.size() : kMaxBytes;
    for (std::size_t i = 0; i < n; ++i) {
        const auto b = static_cast<std::uint8_t>(text[i]);
        if (b >= 0x20 && b <= 0x7E) {
            out.push_back(static_cast<char>(b));
        } else {
            out.push_back('\\');
            out.push_back('x');
            out.push_back(kHex[(b >> 4) & 0xF]);
            out.push_back(kHex[b & 0xF]);
        }
    }
    return out;
}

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

bool TryDecodeStrictUtf8(std::span<const std::uint8_t> bytes, std::string& out) {
    out.clear();
    out.reserve(bytes.size());
    std::size_t i = 0;
    while (i < bytes.size()) {
        const std::uint8_t b = bytes[i];
        if (b < 0x80) {
            out.push_back(static_cast<char>(b));
            ++i;
            continue;
        }
        int extra = 0;
        std::uint32_t cp = 0;
        if ((b & 0xE0) == 0xC0) {
            extra = 1;
            cp = b & 0x1Fu;
        } else if ((b & 0xF0) == 0xE0) {
            extra = 2;
            cp = b & 0x0Fu;
        } else if ((b & 0xF8) == 0xF0) {
            extra = 3;
            cp = b & 0x07u;
        } else {
            return false;
        }
        if (i + static_cast<std::size_t>(extra) >= bytes.size()) return false;
        for (int k = 1; k <= extra; ++k) {
            const std::uint8_t c = bytes[i + static_cast<std::size_t>(k)];
            if ((c & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (c & 0x3Fu);
        }
        if ((extra == 1 && cp < 0x80) || (extra == 2 && cp < 0x800) ||
            (extra == 3 && cp < 0x10000) || cp > 0x10FFFF ||
            (cp >= 0xD800 && cp <= 0xDFFF)) {
            return false;
        }
        AppendUtf8(out, cp);
        i += static_cast<std::size_t>(extra) + 1;
    }
    return true;
}

std::string DecodeTvPayload(std::span<const std::uint8_t> bytes,
                            std::uint16_t legacy_codepage) {
    std::size_t n = bytes.size();
    while (n > 0 && bytes[n - 1] == 0) --n;
    const auto trimmed = bytes.first(n);
    std::string text;
    if (legacy_codepage == 31 || legacy_codepage == 39) {
        if (compat::TryDecodeGbk(trimmed, text)) return text;
        text.clear();
    }
    if (TryDecodeStrictUtf8(trimmed, text)) return text;
    if (compat::TryDecodeGbk(trimmed, text)) return text;
    text.clear();
    for (const auto b : trimmed) AppendUtf8(text, b);
    return text;
}

std::string DecodeTuPayload(std::span<const std::uint8_t> bytes) {
    std::string text;
    const std::size_t units = bytes.size() / 2;
    for (std::size_t i = 0; i < units; ++i) {
        const std::uint16_t cu = static_cast<std::uint16_t>(
            bytes[i * 2] | (static_cast<std::uint16_t>(bytes[i * 2 + 1]) << 8));
        if (cu == 0) continue;
        if (cu >= 0xD800 && cu <= 0xDBFF) {
            if (i + 1 < units) {
                const std::uint16_t c2 = static_cast<std::uint16_t>(
                    bytes[(i + 1) * 2] |
                    (static_cast<std::uint16_t>(bytes[(i + 1) * 2 + 1]) << 8));
                ++i;
                if (c2 >= 0xDC00 && c2 <= 0xDFFF) {
                    AppendUtf8(text, 0x10000u + ((static_cast<std::uint32_t>(cu) - 0xD800u) << 10) +
                                          (static_cast<std::uint32_t>(c2) - 0xDC00u));
                } else {
                    AppendUtf8(text, 0xFFFD);
                    if (c2 != 0 && !(c2 >= 0xD800 && c2 <= 0xDFFF)) AppendUtf8(text, c2);
                }
            } else {
                AppendUtf8(text, 0xFFFD);
            }
            continue;
        }
        if (cu >= 0xDC00 && cu <= 0xDFFF) {
            AppendUtf8(text, 0xFFFD);
            continue;
        }
        AppendUtf8(text, cu);
    }
    return text;
}

std::vector<std::uint16_t> TuUnitsForText(const std::string& text) {
    std::vector<std::uint16_t> units;
    const std::wstring wide = ::dwg::core::Utf8ToWide(text);
    units.reserve(wide.size() + 1);
    for (const wchar_t wc : wide) {
        const auto cp = static_cast<std::uint32_t>(wc);
        if (cp <= 0xFFFF) {
            units.push_back(static_cast<std::uint16_t>(cp));
        } else {
            const std::uint32_t v = cp - 0x10000;
            units.push_back(static_cast<std::uint16_t>(0xD800 + (v >> 10)));
            units.push_back(static_cast<std::uint16_t>(0xDC00 + (v & 0x3FF)));
        }
    }
    units.push_back(0);
    return units;
}

struct XrecordItem {
    std::uint16_t code = 0;
    bool is_string = false;
    std::int64_t start_bit = 0;
    std::int64_t bit_len = 0;
    std::string text;
};

bool WalkXrecordItems(std::span<const std::uint8_t> data, std::int64_t start, std::int64_t end,
                      bool unicode_strings, std::uint16_t legacy_codepage,
                      std::vector<XrecordItem>* items,
                      std::int64_t* items_end, bool* truncated, std::string* why) {
    items->clear();
    *items_end = start;
    *truncated = false;
    try {
        io::BitReader br(data);
        br.SeekBits(start);
        while (br.BitPosition() < end) {
            if (static_cast<std::int64_t>(items->size()) > kMaxXrecordItems) {
                if (why != nullptr) *why = "resbuf 项数越卫";
                return false;
            }
            const std::int64_t item_start = br.BitPosition();
            const auto code = static_cast<std::uint16_t>(br.ReadRS());
            int val_bytes = 0;
            bool is_string = false;
            if (!TryClassifyResbuf(static_cast<int>(code), val_bytes, is_string)) {

                if (why != nullptr) {
                    *why = "组码表外 code=" + std::to_string(code) + "（帧内位 " +
                           std::to_string(item_start) + "）";
                }
                return false;
            }
            XrecordItem item;
            item.code = code;
            item.is_string = is_string;
            item.start_bit = item_start;
            if (is_string) {
                const std::int64_t len = br.ReadRS();
                const std::int64_t need = unicode_strings ? len * 16 : 8 + len * 8;
                if (len < 0 || br.BitPosition() + need > end) {
                    *truncated = true;
                    break;
                }
                std::vector<std::uint8_t> payload;
                if (unicode_strings) {
                    payload.resize(static_cast<std::size_t>(len) * 2);
                    for (auto& b : payload) b = br.ReadRC();
                    item.text = DecodeTuPayload(payload);
                } else {
                    (void)br.ReadRC();
                    payload.resize(static_cast<std::size_t>(len));
                    for (auto& b : payload) b = br.ReadRC();
                    item.text = DecodeTvPayload(payload, legacy_codepage);
                }
            } else if (val_bytes == -1) {
                const std::int64_t len = br.ReadRC();
                if (br.BitPosition() + len * 8 > end) {
                    *truncated = true;
                    break;
                }
                for (std::int64_t i = 0; i < len; ++i) (void)br.ReadRC();
            } else {
                if (br.BitPosition() + static_cast<std::int64_t>(val_bytes) * 8 > end) {
                    *truncated = true;
                    break;
                }
                for (int i = 0; i < val_bytes; ++i) (void)br.ReadRC();
            }
            item.bit_len = br.BitPosition() - item_start;
            items->push_back(std::move(item));
            *items_end = br.BitPosition();
        }
        if (!*truncated && br.BitPosition() != end) {
            if (why != nullptr) *why = "resbuf 走查未恰好止于声明末";
            return false;
        }
        return true;
    } catch (const io::BitStreamError& ex) {
        if (why != nullptr) *why = std::string("resbuf 越流末（") + ex.what() + "）";
        return false;
    }
}

bool EmitTranscodedString(io::BitWriter& body, const XrecordItem& item, bool unicode_target,
                          std::size_t ordinal, std::string* why) {
    body.WriteRS(item.code);
    if (unicode_target) {
        std::vector<std::uint16_t> units = TuUnitsForText(item.text);
        if (units.size() > 0xFFFFu) {
            *why = "串超 RS 长度域 code=" + std::to_string(item.code);
            return false;
        }
        body.WriteRS(static_cast<std::uint16_t>(units.size()));
        for (const auto u : units) body.WriteRS(u);
        return true;
    }

    std::vector<std::uint8_t> payload = EncodeCodepageBytes(item.text, nullptr);

    std::string back;
    if (!compat::TryDecodeGbk(payload, back) || back != item.text) {
        *why = "串不可编码/往返自证不符（第 " + std::to_string(ordinal) + " 项 code=" +
               std::to_string(item.code) + "，原文=[" + TextSummary(item.text) + "]）";
        return false;
    }
    if (payload.size() > 0xFFFFu) {
        *why = "串超 RS 长度域 code=" + std::to_string(item.code);
        return false;
    }
    body.WriteRS(static_cast<std::uint16_t>(payload.size()));
    body.WriteRC(0x27);
    for (const auto b : payload) body.WriteRC(b);
    return true;
}

}

NamedObjectFrame ReencodeXrecordFrame(std::span<const std::uint8_t> data,
                                      const FrameEnvelope& env, DwgVersion source,
                                      const format::TargetShape& dst,
                                      std::uint16_t legacy_codepage) {
    ObjectHead head;
    std::string why;
    if (!TryParseObjectHead(data, env.body_bit, source, &head, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "公共头解不动（" + why + "）");

    if (source == dst.version)
        return IdentityFrame(data, env, env.raw_type_code, env.canonical_type_code,
                             head.own.value);

    std::int64_t xdata_size = 0;
    std::int64_t xd_start = 0;
    std::int64_t xd_end = 0;
    std::int64_t copy_end = 0;
    bool source_trailing_bit = false;
    try {
        io::BitReader br(data);
        br.SeekBits(head.body_start_bit);
        xdata_size = br.ReadBL();
        if (xdata_size < 0)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "xdata_size 越界=" + std::to_string(xdata_size));
        xd_start = br.BitPosition();
        xd_end = xd_start + xdata_size * 8;
        if (xd_end > env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "xdata_size=" + std::to_string(xdata_size) + " 越句柄流起点");
        br.SeekBits(xd_end);
        (void)br.ReadBS();
        copy_end = br.BitPosition();

        if (IsR2007Plus(source) && br.BitPosition() == env.hs - 1) {
            if (br.ReadB())
                return Refuse(env.raw_type_code, env.canonical_type_code, head,
                              "帧式不符（cloning 后尾位非 0）");
            source_trailing_bit = true;
        }
        if (br.BitPosition() != env.hs)
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "数据区停点不闭合（cloning 后未落句柄流起点；放宽支本件不搬）");
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("数据区解不动（") + ex.what() + "）");
    }

    std::vector<XrecordItem> items;
    std::int64_t items_end = xd_start;
    bool truncated = false;
    if (!WalkXrecordItems(data, xd_start, xd_end, IsR2007Plus(source), legacy_codepage, &items,
                          &items_end, &truncated, &why))
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "resbuf 逐枚解不动（" + why + "）");
    std::string note;
    if (truncated) {
        const std::int64_t residue = xd_end - items_end;
        if (items.empty())
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "resbuf 首项即残（声明 " + std::to_string(xdata_size) + " B，残 " +
                              std::to_string(residue / 8) + " B）");

        note = "XRECORD resbuf 尾部残项 " + std::to_string(residue / 8) +
               " B 已丢弃（h=0x" + HexHandle(head.own.value) + "，源档放宽支帧）";
    }

    const bool src_unicode = IsR2007Plus(source);
    const bool dst_unicode = dst.unicode_strings;
    io::BitWriter items_stream;
    for (std::size_t oi = 0; oi < items.size(); ++oi) {
        const auto& item = items[oi];
        if (!item.is_string || src_unicode == dst_unicode)
            items_stream.CopyBitsFrom(data, item.start_bit,
                                      item.bit_len);
        else if (std::string emit_why;
                 !EmitTranscodedString(items_stream, item, dst_unicode, oi, &emit_why))
            return Refuse(env.raw_type_code, env.canonical_type_code, head,
                          "resbuf 串项重发被拒（" + emit_why + "）");
    }
    const std::int64_t new_xdata_bits = items_stream.BitPosition();
    if (new_xdata_bits % 8 != 0)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "重发项流非整字节边界（" + std::to_string(new_xdata_bits) + " 位）");
    const std::int64_t new_xdata_size = new_xdata_bits / 8;
    if (static_cast<std::uint32_t>(new_xdata_size) > 0x7FFFFFFFu)
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      "重发 xdata_size=" + std::to_string(new_xdata_size) + " 越 BL 射程");

    io::BitWriter body;
    BeginBody(body, env.raw_type_code, dst.version);
    WriteObjectHead(body, data, head, source, dst);
    body.WriteBL(static_cast<std::uint32_t>(new_xdata_size));
    if (new_xdata_size > 0) body.WriteRawBytes(items_stream.Take());

    body.CopyBitsFrom(data, xd_end, copy_end - xd_end);
    if (dst.r2007_plus && (!IsR2007Plus(source) || source_trailing_bit)) body.WriteB(false);
    const std::int64_t hs_local = body.BitPosition();
    HandleStreamHead hs_head;
    std::int64_t hs_src_end = env.hs;
    try {
        io::BitReader hb(data);
        hb.SeekBits(env.hs);
        ReadHandleStreamHead(hb, source, head, &hs_head);
        hs_src_end = hb.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return Refuse(env.raw_type_code, env.canonical_type_code, head,
                      std::string("句柄流解不动（") + ex.what() + "）");
    }
    WriteHandleStreamHead(body, hs_head, head, dst);
    CopyTailPadding(body, data, hs_src_end, env, false);

    NamedObjectFrame out;
    out.status = NamedObjectStatus::kReencoded;
    out.bytes = AssembleFrame(body, hs_local, dst.version);
    out.raw_type_code = env.raw_type_code;
    out.canonical_type_code = env.canonical_type_code;
    out.own_handle = head.own.value;
    out.note = std::move(note);
    return out;
}

}
}
