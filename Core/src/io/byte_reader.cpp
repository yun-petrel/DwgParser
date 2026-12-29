#include "dwg/core/io/byte_reader.hpp"

#include <cstring>

namespace dwg::core::io {
namespace {

std::uint64_t LoadLittleEndian(std::span<const std::uint8_t> bytes) noexcept {
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < bytes.size(); ++i)
        v |= static_cast<std::uint64_t>(bytes[i]) << (8 * i);
    return v;
}

}

bool ByteReader::Ensure(std::size_t count) noexcept {

    if (count > Remaining()) {
        ok_ = false;
        return false;
    }
    return true;
}

void ByteReader::Skip(std::ptrdiff_t count) noexcept {

    const auto target = static_cast<std::ptrdiff_t>(position_) + count;
    if (target < 0) {
        position_ = 0;
    } else if (static_cast<std::size_t>(target) > data_.size()) {
        position_ = data_.size();
    } else {
        position_ = static_cast<std::size_t>(target);
    }
}

std::uint8_t ByteReader::ReadByte() noexcept {
    if (!Ensure(1)) return 0;
    return data_[position_++];
}

std::uint16_t ByteReader::ReadUInt16() noexcept {
    if (!Ensure(2)) return 0;
    const auto v = static_cast<std::uint16_t>(LoadLittleEndian(data_.subspan(position_, 2)));
    position_ += 2;
    return v;
}

std::uint32_t ByteReader::ReadUInt32() noexcept {
    if (!Ensure(4)) return 0;
    const auto v = static_cast<std::uint32_t>(LoadLittleEndian(data_.subspan(position_, 4)));
    position_ += 4;
    return v;
}

std::uint64_t ByteReader::ReadUInt64() noexcept {
    if (!Ensure(8)) return 0;
    const auto v = LoadLittleEndian(data_.subspan(position_, 8));
    position_ += 8;
    return v;
}

std::int16_t ByteReader::ReadInt16() noexcept {
    return static_cast<std::int16_t>(ReadUInt16());
}
std::int32_t ByteReader::ReadInt32() noexcept {
    return static_cast<std::int32_t>(ReadUInt32());
}
std::int64_t ByteReader::ReadInt64() noexcept {
    return static_cast<std::int64_t>(ReadUInt64());
}

double ByteReader::ReadDouble() noexcept {
    const std::uint64_t bits = ReadUInt64();
    double v = 0.0;
    static_assert(sizeof(v) == sizeof(bits));
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

float ByteReader::ReadSingle() noexcept {
    const std::uint32_t bits = ReadUInt32();
    float v = 0.0f;
    static_assert(sizeof(v) == sizeof(bits));
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

std::size_t ByteReader::ReadBytes(std::span<std::uint8_t> out) noexcept {
    const std::size_t n = out.size() < Remaining() ? out.size() : Remaining();
    if (n < out.size()) ok_ = false;
    if (n > 0) {
        std::memcpy(out.data(), data_.data() + position_, n);
        position_ += n;
    }
    return n;
}

std::span<const std::uint8_t> ByteReader::Slice(std::size_t count) noexcept {
    if (!Ensure(count)) return {};
    const auto s = data_.subspan(position_, count);
    position_ += count;
    return s;
}

std::string ByteReader::ReadCString() noexcept {
    const std::size_t start = position_;
    while (position_ < data_.size() && data_[position_] != 0) ++position_;
    const auto view = data_.subspan(start, position_ - start);
    std::string s(reinterpret_cast<const char*>(view.data()), view.size());
    if (position_ < data_.size()) ++position_;
    return s;
}

std::string ByteReader::ReadLengthPrefixedString() noexcept {
    const std::uint16_t len = ReadUInt16();
    if (!ok_ || len == 0) return {};
    if (len > Remaining()) {
        ok_ = false;
        return {};
    }
    const auto view = data_.subspan(position_, len);
    position_ += len;
    std::string s(reinterpret_cast<const char*>(view.data()), view.size());

    while (!s.empty() && s.back() == '\0') s.pop_back();
    return s;
}

std::string ByteReader::ReadUnicodeString() noexcept {
    std::string out;
    const auto append = [&out](std::uint32_t cp) {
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
    };
    while (Remaining() >= 2) {
        const std::uint16_t c = ReadUInt16();
        if (c == 0) break;
        if (c >= 0xD800 && c <= 0xDBFF && Remaining() >= 2) {
            const std::uint16_t c2 = PeekUInt16(position_);
            if (c2 >= 0xDC00 && c2 <= 0xDFFF) {
                position_ += 2;
                append(0x10000u + ((static_cast<std::uint32_t>(c) - 0xD800u) << 10) +
                       (static_cast<std::uint32_t>(c2) - 0xDC00u));
                continue;
            }
        }

        if (c >= 0xD800 && c <= 0xDFFF) {
            append(0xFFFD);
            continue;
        }
        append(c);
    }
    return out;
}

std::uint32_t ByteReader::PeekUInt32(std::size_t offset) const noexcept {

    if (offset > data_.size() || data_.size() - offset < 4) return 0;
    return static_cast<std::uint32_t>(LoadLittleEndian(data_.subspan(offset, 4)));
}

std::uint16_t ByteReader::PeekUInt16(std::size_t offset) const noexcept {
    if (offset > data_.size() || data_.size() - offset < 2) return 0;
    return static_cast<std::uint16_t>(LoadLittleEndian(data_.subspan(offset, 2)));
}

}
