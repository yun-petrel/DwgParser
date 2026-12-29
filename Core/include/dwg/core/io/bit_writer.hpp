#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"

namespace dwg::core::io {

class BitWriter {
public:
    BitWriter() = default;
    explicit BitWriter(std::vector<std::uint8_t> initial) : buf_(std::move(initial)) {}

    [[nodiscard]] std::size_t BytePosition() const noexcept { return buf_.size(); }
    [[nodiscard]] int BitOffset() const noexcept { return bit_pos_; }

    [[nodiscard]] std::int64_t BitPosition() const noexcept {
        return bit_pos_ == 0
                   ? static_cast<std::int64_t>(buf_.size()) * 8
                   : (static_cast<std::int64_t>(buf_.size()) - 1) * 8 + bit_pos_;
    }

    void WriteB(bool bit);
    void WriteBits(std::uint64_t value, int count);
    void WriteBB(std::uint8_t v) { WriteBits(v, 2); }
    void WriteRC(std::uint8_t v) { WriteBits(v, 8); }

    void WriteRS(std::uint16_t v);

    void WriteRL(std::uint32_t v);

    void WriteBS(std::int16_t v);

    void WriteBL(std::uint32_t v);

    void WriteBLL(std::uint64_t v);

    void WriteBD(double v);

    void WriteRD(double v);

    void WriteDD(double v, double default_value);

    void WriteBT(double v);

    void WriteBE(double x, double y, double z);

    void Write3BD(double x, double y, double z);

    void WriteHandleRef(int code, std::uint64_t value);

    void WriteBOT(std::int16_t v);

    void WriteUMC(std::uint64_t v);

    void WriteMS(std::uint32_t v);

    void WriteTV(std::string_view value, bool unicode);
    void WriteTV(std::string_view value) { WriteTV(value, false); }
    void WriteTU(std::string_view value) { WriteTV(value, true); }

    [[nodiscard]] static std::vector<std::uint8_t> EncodeTextForTv(std::string_view value,
                                                                   bool* gbk_used = nullptr);
    void WriteRawByte(std::uint8_t b) { buf_.push_back(b); }
    void WriteRawBytes(std::span<const std::uint8_t> bytes);

    void CopyBits(BitReader& reader, std::int64_t count);

    void CopyBitsFrom(std::span<const std::uint8_t> source, std::int64_t start_bit,
                      std::int64_t count);

    void AlignByte();

    void WriteCrc16DwgFrom(std::size_t start_byte);

    std::vector<std::uint8_t> Take();

private:
    std::vector<std::uint8_t> buf_;
    int bit_pos_ = 0;
};

}
