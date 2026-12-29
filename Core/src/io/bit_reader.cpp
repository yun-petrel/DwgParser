#include "dwg/core/io/bit_reader.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>

#include "dwg/core/compat/gbk.hpp"

namespace dwg::core::io {
namespace {

std::uint64_t BitsToU64(const std::uint8_t* bytes) noexcept {
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(bytes[i]) << (8 * i);
    return v;
}

double BitsToDouble(std::uint64_t bits) noexcept {
    double v = 0.0;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

std::uint64_t DoubleToBits(double v) noexcept {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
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

}

std::uint64_t HandleReference::Resolve(std::uint64_t owner_handle) const noexcept {

    switch (code) {
        case 6: return owner_handle + 1;
        case 8: return owner_handle >= 1 ? owner_handle - 1 : 0;
        case 10: return owner_handle + value;
        case 12: return owner_handle >= value ? owner_handle - value : 0;
        case 14: return owner_handle;
        default: return value;
    }
}

BitReader::BitReader(std::span<const std::uint8_t> data, std::size_t start_byte) noexcept
    : data_(data), byte_pos_(std::min(start_byte, data.size())) {}

void BitReader::SetPosition(std::size_t byte_pos, int bit_offset) noexcept {
    byte_pos_ = std::min(byte_pos, data_.size());
    bit_pos_ = std::clamp(bit_offset, 0, 7);
}

void BitReader::SeekBits(std::int64_t absolute_bit) noexcept {
    if (absolute_bit < 0) absolute_bit = 0;
    const auto max_bit = static_cast<std::int64_t>(data_.size()) * 8;
    if (absolute_bit > max_bit) absolute_bit = max_bit;
    byte_pos_ = static_cast<std::size_t>(absolute_bit >> 3);
    bit_pos_ = static_cast<int>(absolute_bit & 7);
}

void BitReader::AlignByte() noexcept {
    if (bit_pos_ != 0) {
        bit_pos_ = 0;
        ++byte_pos_;
    }
}

std::uint8_t BitReader::PeekByte() const {
    if (byte_pos_ >= data_.size()) {

        throw BitStreamError("位流已到末尾（bit=" +
                             std::to_string(static_cast<std::int64_t>(byte_pos_) * 8 + bit_pos_) +
                             "/" + std::to_string(data_.size() * 8) + "）");
    }
    return data_[byte_pos_];
}

void BitReader::AdvanceBit() noexcept {
    if (++bit_pos_ == 8) {
        bit_pos_ = 0;
        ++byte_pos_;
    }
}

std::uint8_t BitReader::ReadBit() {
    const std::uint8_t b = PeekByte();
    const int shift = 7 - bit_pos_;
    const std::uint8_t v = static_cast<std::uint8_t>((b >> shift) & 1u);
    AdvanceBit();
    return v;
}

std::uint64_t BitReader::ReadBits(int count) {
    std::uint64_t v = 0;
    for (int i = 0; i < count; ++i) v = (v << 1) | ReadBit();
    return v;
}

bool BitReader::ReadB() { return ReadBit() != 0; }
std::uint8_t BitReader::ReadBB() { return static_cast<std::uint8_t>(ReadBits(2)); }
std::uint8_t BitReader::ReadRC() { return static_cast<std::uint8_t>(ReadBits(8)); }

std::uint16_t BitReader::ReadRS() {
    const auto lo = static_cast<std::uint16_t>(ReadRC());
    const auto hi = static_cast<std::uint16_t>(ReadRC());
    return static_cast<std::uint16_t>(lo | (hi << 8));
}

std::uint16_t BitReader::ReadRS_BE() { return static_cast<std::uint16_t>(ReadBits(16)); }

std::uint32_t BitReader::ReadRL() {
    const std::uint32_t lo = ReadRS();
    const std::uint32_t hi = ReadRS();
    return lo | (hi << 16);
}

double BitReader::ReadRD() {
    std::uint8_t buf[8];
    for (auto& b : buf) b = ReadRC();
    return BitsToDouble(BitsToU64(buf));
}

std::int16_t BitReader::ReadBS() {
    const std::uint8_t two_bit = ReadBB();
    switch (two_bit) {
        case 0: return static_cast<std::int16_t>(ReadRS());
        case 1: return static_cast<std::int16_t>(ReadBits(8));
        case 2: return 0;
        default: return 256;
    }
}

std::int16_t BitReader::ReadBOT() {
    const std::uint8_t code = ReadBB();
    switch (code) {
        case 0: return static_cast<std::int16_t>(ReadRC());
        case 1: return static_cast<std::int16_t>(ReadRC() + 0x1F0);
        default: return static_cast<std::int16_t>(ReadRS());
    }
}

std::int32_t BitReader::ReadBL() {
    const std::uint8_t two_bit = ReadBB();
    switch (two_bit) {
        case 0: return static_cast<std::int32_t>(ReadRL());
        case 1: return static_cast<std::int32_t>(ReadRC());
        case 2: return 0;
        default: return 256;
    }
}

std::uint64_t BitReader::ReadBLL() {

    const int len = (static_cast<int>(ReadBB()) << 1) | (ReadB() ? 1 : 0);
    switch (len) {
        case 0: return 0;
        case 1: return ReadRC();
        case 2: return ReadRS();
        case 4: return ReadRL();
        default: break;
    }
    std::uint64_t v = 0;
    for (int i = 0; i < len; ++i) v |= static_cast<std::uint64_t>(ReadRC()) << (8 * i);
    return v;
}

double BitReader::ReadBD() {
    const std::uint8_t two_bit = ReadBB();
    switch (two_bit) {
        case 0: return ReadRD();
        case 1: return 1.0;
        case 2: return 0.0;
        default: return std::numeric_limits<double>::quiet_NaN();
    }
}

double BitReader::ReadDD(double default_value) {
    const std::uint8_t two_bit = ReadBB();
    if (two_bit == 0) return default_value;
    std::uint8_t buf[8];
    const std::uint64_t bits = DoubleToBits(default_value);
    for (int i = 0; i < 8; ++i) buf[i] = static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFFu);
    if (two_bit == 3) return ReadRD();
    if (two_bit == 2) {

        buf[4] = ReadRC();
        buf[5] = ReadRC();
        buf[0] = ReadRC();
        buf[1] = ReadRC();
        buf[2] = ReadRC();
        buf[3] = ReadRC();
        return BitsToDouble(BitsToU64(buf));
    }

    buf[0] = ReadRC();
    buf[1] = ReadRC();
    buf[2] = ReadRC();
    buf[3] = ReadRC();
    return BitsToDouble(BitsToU64(buf));
}

double BitReader::ReadBT() { return ReadB() ? 0.0 : ReadBD(); }

void BitReader::ReadBE(double& x, double& y, double& z) {
    if (ReadB()) {
        x = 0.0;
        y = 0.0;
        z = 1.0;
        return;
    }
    x = ReadBD();
    y = ReadBD();
    z = ReadBD();
    if (x == 0.0 && y == 0.0) z = z <= 0.0 ? -1.0 : 1.0;
}

std::int64_t BitReader::ReadMC() {
    std::uint32_t result = 0;
    bool negative = false;

    for (int shift = 0; shift <= 28; shift += 7) {
        std::uint8_t b = ReadRC();
        if ((b & 0x80) == 0) {
            if ((b & 0x40) != 0) {
                negative = true;
                b = static_cast<std::uint8_t>(b & 0xBF);
            }
            result |= static_cast<std::uint32_t>(b) << shift;
            return negative ? -static_cast<std::int64_t>(result) : static_cast<std::int64_t>(result);
        }
        result |= static_cast<std::uint32_t>(b & 0x7F) << shift;
    }
    return static_cast<std::int64_t>(result);
}

std::uint64_t BitReader::ReadUMC() {
    std::uint64_t result = 0;

    for (int shift = 0; shift <= 56; shift += 7) {
        const std::uint8_t b = ReadRC();
        if ((b & 0x80) == 0) {
            result |= static_cast<std::uint64_t>(b) << shift;
            return result;
        }
        result |= static_cast<std::uint64_t>(b & 0x7F) << shift;
    }

    for (;;) {
        const std::uint8_t b = ReadRC();
        if ((b & 0x80) == 0) break;
    }
    return result;
}

std::uint32_t BitReader::ReadMS() {
    std::uint32_t result = 0;

    for (int shift = 0; shift <= 15; shift += 15) {
        const std::uint16_t w = ReadRS();
        if ((w & 0x8000) == 0) {
            result |= static_cast<std::uint32_t>(w) << shift;
            return result;
        }
        result |= static_cast<std::uint32_t>(w & 0x7FFFu) << shift;
    }
    return result;
}

std::string BitReader::DecodeCodePageBytes(std::span<const std::uint8_t> bytes) const {

    std::size_t n = bytes.size();
    while (n > 0 && bytes[n - 1] == 0) --n;
    const auto trimmed = bytes.first(n);
    std::string out;

    if (legacy_codepage_ == 31 || legacy_codepage_ == 39) {
        if (dwg::core::compat::TryDecodeGbk(trimmed, out)) return out;
    }
    if (TryDecodeStrictUtf8(trimmed, out)) return out;
    if (dwg::core::compat::TryDecodeGbk(trimmed, out)) return out;
    out.clear();
    out.reserve(trimmed.size());
    for (const auto b : trimmed) AppendUtf8(out, b);
    return out;
}

std::string BitReader::ReadTV() {

    if (string_stream_ != nullptr) {
        std::string s = string_stream_->ReadTV();
        last_tv_trailing_nul_ = string_stream_->LastTvTrailingNul();
        return s;
    }
    const std::int16_t len = ReadBS();
    if (len < 0) {

        last_tv_trailing_nul_ = false;
        return {};
    }
    if (len == 0) {
        last_tv_trailing_nul_ = false;
        return {};
    }
    if (string_mode_ == StringMode::kTu) {

        last_tv_trailing_nul_ = false;

        if (static_cast<std::size_t>(len) * 16 > BitsRemaining()) return {};
        std::string out;
        out.reserve(static_cast<std::size_t>(len));

        for (std::int16_t i = 0; i < len; ++i) {
            const std::uint16_t c = ReadRS();
            if (c == 0) continue;
            if (c >= 0xD800 && c <= 0xDBFF) {
                if (i + 1 < len) {
                    const std::uint16_t c2 = ReadRS();
                    ++i;
                    if (c2 >= 0xDC00 && c2 <= 0xDFFF) {
                        AppendUtf8(out, 0x10000u + ((static_cast<std::uint32_t>(c) - 0xD800u) << 10) +
                                            (static_cast<std::uint32_t>(c2) - 0xDC00u));
                    } else {
                        AppendUtf8(out, 0xFFFD);
                        if (c2 != 0 && !(c2 >= 0xD800 && c2 <= 0xDFFF)) AppendUtf8(out, c2);
                    }
                } else {
                    AppendUtf8(out, 0xFFFD);
                }
                continue;
            }
            if (c >= 0xDC00 && c <= 0xDFFF) {
                AppendUtf8(out, 0xFFFD);
                continue;
            }
            AppendUtf8(out, c);
        }
        return out;
    }

    if (static_cast<std::size_t>(len) * 8 > BitsRemaining()) {
        last_tv_trailing_nul_ = false;
        return {};
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(len));
    for (auto& b : bytes) b = ReadRC();
    last_tv_trailing_nul_ = bytes.back() == 0;
    return DecodeCodePageBytes(bytes);
}

std::string BitReader::ReadTU() { return ReadTV(); }

HandleReference BitReader::ReadHandle() {
    const std::uint8_t code_and_counter = ReadRC();
    const int code = code_and_counter >> 4;
    const int counter = code_and_counter & 0x0F;
    if (counter > 8) {
        throw BitStreamError("句柄宽度 " + std::to_string(counter) +
                             " 字节超过 64 位上限（code=" + std::to_string(code) + "）");
    }
    std::uint64_t value = 0;
    for (int i = 0; i < counter; ++i) value = (value << 8) | ReadRC();
    return HandleReference{code, value};
}

void BitReader::Read2RD(double& x, double& y) {
    x = ReadRD();
    y = ReadRD();
}

void BitReader::Read3BD(double& x, double& y, double& z) {
    x = ReadBD();
    y = ReadBD();
    z = ReadBD();
}

void BitReader::Read2DD(double def_x, double def_y, double& x, double& y) {
    x = ReadDD(def_x);
    y = ReadDD(def_y);
}

void BitReader::Read2RD0(double& x, double& y) {
    if (ReadB()) {
        x = 0.0;
        y = 0.0;
        return;
    }
    Read2RD(x, y);
}

void BitReader::Read3BD1(double& x, double& y, double& z) {
    if (ReadB()) {
        x = 1.0;
        y = 1.0;
        z = 1.0;
        return;
    }
    Read3BD(x, y, z);
}

}
