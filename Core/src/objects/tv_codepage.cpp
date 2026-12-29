#include "tv_codepage.hpp"

#include "dwg/core/compat/gbk.hpp"

namespace dwg::core::objects {
namespace {

std::size_t DecodeUtf8Cp(const std::string& s, std::size_t i, std::uint32_t* cp) {
    const auto b0 = static_cast<std::uint8_t>(s[i]);
    auto need = [&](std::size_t n) {
        if (i + n > s.size()) return false;
        for (std::size_t k = 1; k <= n; ++k) {
            if ((static_cast<std::uint8_t>(s[i + k]) & 0xC0) != 0x80) return false;
        }
        return true;
    };
    if (b0 < 0x80) { *cp = b0; return 1; }
    if ((b0 & 0xE0) == 0xC0 && need(1)) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x1F) << 6) |
              (static_cast<std::uint8_t>(s[i + 1]) & 0x3F);
        return 2;
    }
    if ((b0 & 0xF0) == 0xE0 && need(2)) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x0F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 6) |
              static_cast<std::uint8_t>(s[i + 2]) & 0x3F;
        return 3;
    }
    if ((b0 & 0xF8) == 0xF0 && need(3)) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x07) << 18) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 2]) & 0x3F) << 6) |
              static_cast<std::uint8_t>(s[i + 3]) & 0x3F;
        return 4;
    }
    *cp = 0xFFFD;
    return 1;
}

std::string ByteSummary(const std::string& value) {
    static constexpr std::size_t kMaxBytes = 16;
    std::string out;
    const std::size_t n = value.size() < kMaxBytes ? value.size() : kMaxBytes;
    for (std::size_t i = 0; i < n; ++i) {
        const auto b = static_cast<std::uint8_t>(value[i]);
        if (b >= 0x20 && b <= 0x7E) {
            out.push_back(static_cast<char>(b));
        } else {
            static const char* kHex = "0123456789abcdef";
            out.push_back('\\');
            out.push_back('x');
            out.push_back(kHex[(b >> 4) & 0xF]);
            out.push_back(kHex[b & 0xF]);
        }
    }
    return out;
}

}

std::vector<std::uint8_t> EncodeCodepageBytes(const std::string& value,
                                              Diagnostics* diags) {
    bool ascii = true;
    for (const char c : value) {
        if (static_cast<std::uint8_t>(c) > 0x7F) { ascii = false; break; }
    }
    if (ascii) return std::vector<std::uint8_t>(value.begin(), value.end());
    std::vector<std::uint8_t> gbk;
    bool ok = true;
    std::size_t i = 0;
    while (i < value.size()) {
        std::uint32_t cp = 0;
        i += DecodeUtf8Cp(value, i, &cp);
        if (cp < 0x80) {
            gbk.push_back(static_cast<std::uint8_t>(cp));
            continue;
        }
        const std::uint16_t code = compat::UnicodeToGbk(cp);
        if (code == 0) { ok = false; break; }
        gbk.push_back(static_cast<std::uint8_t>(code >> 8));
        gbk.push_back(static_cast<std::uint8_t>(code & 0xFF));
    }
    if (ok) {
        std::string back;
        if (compat::TryDecodeGbk(gbk, back) && back == value) return gbk;
    }

    if (diags != nullptr) {
        diags->Warn("码页编码往返失败，按 UTF-8 原样落墨：" + ByteSummary(value) + "…");
    }
    return std::vector<std::uint8_t>(value.begin(), value.end());
}

void WriteTvCodepage(io::BitWriter& w, const std::string& value, bool trailing_nul,
                     Diagnostics* diags) {
    std::vector<std::uint8_t> bytes = EncodeCodepageBytes(value, diags);

    if (trailing_nul && (bytes.empty() || bytes.back() != 0)) bytes.push_back(0);
    w.WriteBS(static_cast<std::int16_t>(bytes.size()));
    for (const auto b : bytes) w.WriteRC(b);
}

}
