#include "dwg/core/format/file_header.hpp"

#include <algorithm>

namespace dwg::core::format {
namespace {

std::uint32_t ReadU32At(std::span<const std::uint8_t> data, std::size_t off) noexcept {
    if (off + 4 > data.size()) return 0;
    return static_cast<std::uint32_t>(data[off]) |
           (static_cast<std::uint32_t>(data[off + 1]) << 8) |
           (static_cast<std::uint32_t>(data[off + 2]) << 16) |
           (static_cast<std::uint32_t>(data[off + 3]) << 24);
}

std::uint16_t ReadU16At(std::span<const std::uint8_t> data, std::size_t off) noexcept {
    if (off + 2 > data.size()) return 0;
    return static_cast<std::uint16_t>(data[off] | (data[off + 1] << 8));
}

bool IsPlausibleCodepage(std::uint16_t cp) noexcept {
    switch (cp) {
        case 30: case 31: case 32: case 38: case 39: case 40: case 41:
        case 28: case 29: case 44:
        case 25: case 26: case 27:
            return true;
        default:
            return false;
    }
}

}

FileHeader::FileHeader(std::span<const std::uint8_t> raw) noexcept
    : raw_(raw.subspan(0, std::min<std::size_t>(raw.size(), kHeaderSizeR2004Plus))) {

    const std::size_t sig_len = std::min<std::size_t>(6, raw_.size());
    version_string_ =
        std::string_view(reinterpret_cast<const char*>(raw_.data()), sig_len);
    version_ = ParseVersionSignature(version_string_);
    if (raw_.size() > 6) maintenance_release_ = raw_[6];

    if (IsR2004Plus(version_) && raw_.size() >= 0x30) ParseR2004Pointers(raw.size());

    if (raw_.size() >= 0x16) GuessCodepage();
}

void FileHeader::ParseR2004Pointers(std::size_t file_size) noexcept {
    locator_marker_ = ReadU32At(raw_, 0x24);
    if (locator_marker_ == 0) locator_marker_ = ReadU32At(raw_, 0x28);

    system_area_address_ = ReadU32At(raw_, 0x2C);
    if (system_area_address_ == 0) system_area_address_ = ReadU32At(raw_, 0x28);

    for (const std::size_t off : {std::size_t{0x0D}, std::size_t{0x0C}}) {
        if (off + 4 > raw_.size()) continue;
        const std::uint32_t v = ReadU32At(raw_, off);
        if (v > 0x80 && v < file_size) {
            preview_address_ = v;
            break;
        }
    }
}

void FileHeader::GuessCodepage() noexcept {

    const std::uint16_t a = ReadU16At(raw_, 0x11);
    const std::uint16_t b = ReadU16At(raw_, 0x13);
    if (IsPlausibleCodepage(b)) {
        codepage_guess_ = b;
    } else if (IsPlausibleCodepage(a)) {
        codepage_guess_ = a;
    } else {
        codepage_guess_ = 0;
    }
}

}
