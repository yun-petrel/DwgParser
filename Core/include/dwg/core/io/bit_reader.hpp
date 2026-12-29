// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace dwg::core::io {

class BitStreamError : public std::runtime_error {
public:
    explicit BitStreamError(const std::string& what) : std::runtime_error(what) {}
};

struct HandleReference {
    int code = 0;
    std::uint64_t value = 0;

    [[nodiscard]] bool IsNone() const noexcept { return code == 0 && value == 0; }

    [[nodiscard]] std::uint64_t Resolve(std::uint64_t owner_handle) const noexcept;
};

enum class StringMode : std::uint8_t {
    kTv = 0,
    kTu = 1,
};

class BitReader {
public:
    explicit BitReader(std::span<const std::uint8_t> data, std::size_t start_byte = 0) noexcept;

    [[nodiscard]] std::size_t BytePosition() const noexcept { return byte_pos_; }
    [[nodiscard]] int BitOffset() const noexcept { return bit_pos_; }

    [[nodiscard]] std::int64_t BitPosition() const noexcept {
        return static_cast<std::int64_t>(byte_pos_) * 8 + bit_pos_;
    }
    [[nodiscard]] bool EndOfStream() const noexcept { return byte_pos_ >= data_.size(); }
    [[nodiscard]] std::span<const std::uint8_t> Data() const noexcept { return data_; }

    [[nodiscard]] std::size_t BytesRemaining() const noexcept {
        return byte_pos_ >= data_.size() ? 0 : data_.size() - byte_pos_;
    }

    void SetPosition(std::size_t byte_pos, int bit_offset) noexcept;

    void SeekBits(std::int64_t absolute_bit) noexcept;
    void AlignByte() noexcept;

    std::uint8_t ReadBit();
    std::uint64_t ReadBits(int count);

    bool ReadB();
    std::uint8_t ReadBB();
    std::uint8_t ReadRC();
    std::uint16_t ReadRS();
    std::uint16_t ReadRS_BE();
    std::uint32_t ReadRL();
    double ReadRD();
    std::int16_t ReadBS();

    std::int16_t ReadBOT();
    std::int32_t ReadBL();

    std::uint64_t ReadBLL();
    double ReadBD();

    double ReadDD(double default_value);

    double ReadBT();

    void ReadBE(double& x, double& y, double& z);

    std::int64_t ReadMC();

    std::uint64_t ReadUMC();

    std::uint32_t ReadMS();

    void SetStringMode(StringMode mode) noexcept { string_mode_ = mode; }
    [[nodiscard]] StringMode GetStringMode() const noexcept { return string_mode_; }

    [[nodiscard]] bool LastTvTrailingNul() const noexcept { return last_tv_trailing_nul_; }

    void AttachStringStream(BitReader* stream) noexcept {
        string_stream_ = stream;
        string_stream_start_bit_ = stream != nullptr ? stream->BitPosition() : -1;
    }

    [[nodiscard]] std::int64_t StringStreamStartBit() const noexcept {
        return string_stream_start_bit_;
    }

    BitReader* DetachStringStream() noexcept {
        BitReader* saved = string_stream_;
        string_stream_ = nullptr;
        string_stream_start_bit_ = -1;
        return saved;
    }

    void BeginEedTrace() noexcept {
        if (eed_start_bit_ < 0) eed_start_bit_ = BitPosition();
    }
    void EndEedTrace() noexcept { eed_end_bit_ = BitPosition(); }
    [[nodiscard]] std::int64_t EedStartBit() const noexcept { return eed_start_bit_; }
    [[nodiscard]] std::int64_t EedEndBit() const noexcept { return eed_end_bit_; }

    std::string ReadTV();

    std::string ReadTU();

    HandleReference ReadHandle();

    void Read2RD(double& x, double& y);
    void Read3BD(double& x, double& y, double& z);
    void Read2DD(double def_x, double def_y, double& x, double& y);

    double ReadBD0() { return ReadB() ? 0.0 : ReadRD(); }
    double ReadBD1() { return ReadB() ? 1.0 : ReadBD(); }
    std::int64_t ReadBL0() { return ReadB() ? 0 : ReadBL(); }
    std::int64_t ReadBS1() { return ReadB() ? 1 : ReadBS(); }
    void Read2RD0(double& x, double& y);
    void Read3BD1(double& x, double& y, double& z);

    std::string DecodeCodePageBytes(std::span<const std::uint8_t> bytes) const;

    void SetLegacyCodepage(std::uint16_t cp) noexcept { legacy_codepage_ = cp; }

private:
    std::uint16_t legacy_codepage_ = 0;
    [[nodiscard]] std::uint8_t PeekByte() const;
    void AdvanceBit() noexcept;

    [[nodiscard]] std::size_t BitsRemaining() const noexcept {
        const std::size_t whole = BytesRemaining() * 8;
        const auto used = static_cast<std::size_t>(bit_pos_);
        return whole > used ? whole - used : 0;
    }

    std::span<const std::uint8_t> data_;
    std::size_t byte_pos_ = 0;
    int bit_pos_ = 0;
    StringMode string_mode_ = StringMode::kTv;
    bool last_tv_trailing_nul_ = false;
    BitReader* string_stream_ = nullptr;
    std::int64_t string_stream_start_bit_ = -1;
    std::int64_t eed_start_bit_ = -1;
    std::int64_t eed_end_bit_ = -1;
};

}
