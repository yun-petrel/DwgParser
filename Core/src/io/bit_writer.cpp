#include "dwg/core/io/bit_writer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "dwg/core/compat/gbk.hpp"
#include "dwg/core/compat/utf8.hpp"
#include "dwg/core/compression/crc.hpp"

namespace dwg::core::io {

void BitWriter::WriteB(bool bit) {
    if (bit_pos_ == 0) buf_.push_back(0);
    if (bit) buf_.back() |= static_cast<std::uint8_t>(0x80 >> bit_pos_);
    bit_pos_ = (bit_pos_ + 1) & 7;
}

void BitWriter::WriteBits(std::uint64_t value, int count) {

    if (count <= 0) return;
    if (count > 64) count = 64;
    for (int i = count - 1; i >= 0; --i) {
        WriteB(((value >> i) & 1) != 0);
    }
}

void BitWriter::WriteRS(std::uint16_t v) {
    WriteBits(v & 0xFF, 8);
    WriteBits(v >> 8, 8);
}

void BitWriter::WriteRL(std::uint32_t v) {
    WriteRS(static_cast<std::uint16_t>(v & 0xFFFF));
    WriteRS(static_cast<std::uint16_t>(v >> 16));
}

void BitWriter::WriteBS(std::int16_t v) {
    if (v == 0) {
        WriteBB(2);
    } else if (v == 256) {
        WriteBB(3);
    } else if (v > 0 && v < 256) {
        WriteBB(1);
        WriteRC(static_cast<std::uint8_t>(v));
    } else {
        WriteBB(0);
        WriteRS(static_cast<std::uint16_t>(v));
    }
}

void BitWriter::WriteBOT(std::int16_t v) {

    if (v >= 0 && v <= 0xFF) {
        WriteBB(0);
        WriteRC(static_cast<std::uint8_t>(v));
    } else if (v >= 0x1F0 && v <= 0x2EF) {
        WriteBB(1);
        WriteRC(static_cast<std::uint8_t>(v - 0x1F0));
    } else {
        WriteBB(2);
        WriteRS(static_cast<std::uint16_t>(v));
    }
}

void BitWriter::WriteUMC(std::uint64_t v) {
    do {
        std::uint8_t b = static_cast<std::uint8_t>(v & 0x7F);
        v >>= 7;
        if (v != 0) b |= 0x80;
        WriteBits(b, 8);
    } while (v != 0);
}

void BitWriter::WriteMS(std::uint32_t v) {
    if (v < 0x8000) {
        WriteRS(static_cast<std::uint16_t>(v));
    } else {
        WriteRS(static_cast<std::uint16_t>((v & 0x7FFF) | 0x8000));
        WriteRS(static_cast<std::uint16_t>((v >> 15) & 0x7FFF));
    }
}

void BitWriter::WriteBL(std::uint32_t v) {
    if (v == 0) {
        WriteBB(2);
    } else if (v == 256) {
        WriteBB(3);
    } else if (v < 256) {
        WriteBB(1);
        WriteRC(static_cast<std::uint8_t>(v));
    } else {
        WriteBB(0);
        WriteRL(v);
    }
}

void BitWriter::WriteBLL(std::uint64_t v) {
    int len = 8;
    if (v == 0) len = 0;
    else if (v < 0x100ull) len = 1;
    else if (v < 0x10000ull) len = 2;
    else if (v < 0x100000000ull) len = 4;

    WriteBits(static_cast<std::uint64_t>(len), 3);
    for (int i = 0; i < len; ++i) WriteRC(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
}

void BitWriter::WriteBD(double v) {

    if (v == 1.0) {
        WriteBB(1);
    } else if (v == 0.0) {
        WriteBB(2);
    } else if (std::isnan(v)) {
        WriteBB(3);
    } else {
        WriteBB(0);
        WriteRD(v);
    }
}

void BitWriter::WriteRD(double v) {

    std::uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    for (int i = 0; i < 8; ++i) WriteRC(static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFF));
}

void BitWriter::WriteDD(double v, double default_value) {

    if (v == default_value || (std::isnan(v) && std::isnan(default_value))) {
        WriteBB(0);
        return;
    }
    std::uint64_t vb = 0;
    std::uint64_t db = 0;
    std::memcpy(&vb, &v, sizeof(vb));
    std::memcpy(&db, &default_value, sizeof(db));
    if ((vb >> 32) == (db >> 32)) {
        WriteBB(1);
        for (int i = 0; i < 4; ++i) WriteRC(static_cast<std::uint8_t>((vb >> (8 * i)) & 0xFF));
        return;
    }
    if ((vb >> 48) == (db >> 48)) {
        WriteBB(2);
        WriteRC(static_cast<std::uint8_t>((vb >> 32) & 0xFF));
        WriteRC(static_cast<std::uint8_t>((vb >> 40) & 0xFF));
        for (int i = 0; i < 4; ++i) WriteRC(static_cast<std::uint8_t>((vb >> (8 * i)) & 0xFF));
        return;
    }
    WriteBB(3);
    WriteRD(v);
}

void BitWriter::WriteBT(double v) {

    if (v == 0.0) {
        WriteB(true);
    } else {
        WriteB(false);
        WriteBD(v);
    }
}

void BitWriter::WriteBE(double x, double y, double z) {

    if (x == 0.0 && y == 0.0 && z == 1.0) {
        WriteB(true);
    } else {
        WriteB(false);
        WriteBD(x);
        WriteBD(y);
        WriteBD(z);
    }
}

void BitWriter::Write3BD(double x, double y, double z) {

    WriteBD(x);
    WriteBD(y);
    WriteBD(z);
}

void BitWriter::WriteHandleRef(int code, std::uint64_t value) {
    int counter = 0;
    std::uint64_t v = value;
    while (v != 0 && counter < 8) {
        v >>= 8;
        ++counter;
    }
    WriteRC(static_cast<std::uint8_t>(((code & 0xF) << 4) | counter));
    for (int i = counter - 1; i >= 0; --i) {
        WriteRC(static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF));
    }
}

void BitWriter::CopyBitsFrom(std::span<const std::uint8_t> source,
                             std::int64_t start_bit, std::int64_t count) {
    if (count <= 0) return;
    BitReader reader(source);
    reader.SetPosition(static_cast<std::size_t>(start_bit >> 3),
                       static_cast<int>(start_bit & 7));
    CopyBits(reader, count);
}

void BitWriter::WriteRawBytes(std::span<const std::uint8_t> bytes) {

    if (bit_pos_ == 0) {
        buf_.insert(buf_.end(), bytes.begin(), bytes.end());
        return;
    }
    for (const auto b : bytes) WriteBits(b, 8);
}

void BitWriter::CopyBits(BitReader& reader, std::int64_t count) {
    while (count >= 32) {
        WriteBits(reader.ReadBits(32), 32);
        count -= 32;
    }
    if (count > 0) {
        WriteBits(reader.ReadBits(static_cast<int>(count)), static_cast<int>(count));
    }
}

std::vector<std::uint8_t> BitWriter::EncodeTextForTv(std::string_view value, bool* gbk_used) {
    if (gbk_used != nullptr) *gbk_used = false;
    bool ascii = true;
    for (const char ch : value) {
        if (static_cast<unsigned char>(ch) > 0x7F) {
            ascii = false;
            break;
        }
    }

    if (ascii) return std::vector<std::uint8_t>(value.begin(), value.end());

    const std::wstring wide = Utf8ToWide(value);
    std::vector<std::uint8_t> gbk;
    gbk.reserve(wide.size() * 2);
    for (const wchar_t wc : wide) {
        const auto cp = static_cast<std::uint32_t>(wc);
        if (cp < 0x80) {
            gbk.push_back(static_cast<std::uint8_t>(cp));
            continue;
        }

        if (cp >= 0xD800 && cp <= 0xDFFF) return std::vector<std::uint8_t>(value.begin(), value.end());
        const std::uint16_t code = compat::UnicodeToGbk(cp);
        if (code == 0) return std::vector<std::uint8_t>(value.begin(), value.end());
        gbk.push_back(static_cast<std::uint8_t>(code >> 8));
        gbk.push_back(static_cast<std::uint8_t>(code & 0xFF));
    }
    if (gbk_used != nullptr) *gbk_used = true;
    return gbk;
}

void BitWriter::WriteTV(std::string_view value, bool unicode) {
    if (value.empty()) {
        WriteBS(0);
        return;
    }
    if (unicode) {

        const std::wstring wide = Utf8ToWide(value);
        std::vector<std::uint16_t> units;
        units.reserve(wide.size());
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
        if (units.size() + 1 > 32767) throw std::length_error("TV/TU 长度超过 BS 域（32767）");
        WriteBS(static_cast<std::int16_t>(units.size() + 1));
        for (const std::uint16_t u : units) WriteRS(u);
        WriteRS(0);
        return;
    }

    const std::vector<std::uint8_t> bytes = EncodeTextForTv(value);
    if (bytes.size() > 32767) throw std::length_error("TV 长度超过 BS 域（32767）");
    WriteBS(static_cast<std::int16_t>(bytes.size()));
    for (const std::uint8_t b : bytes) WriteRC(b);
}

void BitWriter::AlignByte() {
    while (bit_pos_ != 0) WriteB(false);
}

void BitWriter::WriteCrc16DwgFrom(std::size_t start_byte) {

    const std::uint16_t crc = ComputeCrc16Dwg(
        std::span<const std::uint8_t>(buf_).subspan(start_byte));
    WriteRS(crc);
}

std::vector<std::uint8_t> BitWriter::Take() {
    AlignByte();
    return std::move(buf_);
}

}
