#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dwg::core::io {

class ByteReader {
public:
    explicit ByteReader(std::span<const std::uint8_t> data, std::size_t start = 0) noexcept
        : data_(data), position_(start > data.size() ? data.size() : start) {}

    [[nodiscard]] std::span<const std::uint8_t> Data() const noexcept { return data_; }
    [[nodiscard]] std::size_t Length() const noexcept { return data_.size(); }
    [[nodiscard]] std::size_t Position() const noexcept { return position_; }
    [[nodiscard]] std::size_t Remaining() const noexcept { return data_.size() - position_; }
    [[nodiscard]] bool EndOfStream() const noexcept { return position_ >= data_.size(); }

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    void ClearError() noexcept { ok_ = true; }

    void Seek(std::size_t offset) noexcept {
        position_ = offset > data_.size() ? data_.size() : offset;
    }
    void Skip(std::ptrdiff_t count) noexcept;

    std::uint8_t ReadByte() noexcept;
    std::uint16_t ReadUInt16() noexcept;
    std::uint32_t ReadUInt32() noexcept;
    std::uint64_t ReadUInt64() noexcept;
    std::int16_t ReadInt16() noexcept;
    std::int32_t ReadInt32() noexcept;
    std::int64_t ReadInt64() noexcept;
    double ReadDouble() noexcept;
    float ReadSingle() noexcept;

    std::size_t ReadBytes(std::span<std::uint8_t> out) noexcept;

    [[nodiscard]] std::span<const std::uint8_t> Slice(std::size_t count) noexcept;

    [[nodiscard]] std::string ReadCString() noexcept;

    [[nodiscard]] std::string ReadLengthPrefixedString() noexcept;

    [[nodiscard]] std::string ReadUnicodeString() noexcept;

    [[nodiscard]] std::uint32_t PeekUInt32(std::size_t offset) const noexcept;
    [[nodiscard]] std::uint16_t PeekUInt16(std::size_t offset) const noexcept;

private:
    [[nodiscard]] bool Ensure(std::size_t count) noexcept;

    std::span<const std::uint8_t> data_;
    std::size_t position_ = 0;
    bool ok_ = true;
};

}
