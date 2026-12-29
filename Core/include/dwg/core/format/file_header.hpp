#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "dwg/core/version.hpp"

namespace dwg::core::format {

inline constexpr std::size_t kHeaderSizeR2004Plus = 0x80;

class FileHeader {
public:

    explicit FileHeader(std::span<const std::uint8_t> raw) noexcept;

    [[nodiscard]] std::span<const std::uint8_t> Raw() const noexcept { return raw_; }

    [[nodiscard]] std::string_view VersionString() const noexcept { return version_string_; }
    [[nodiscard]] DwgVersion Version() const noexcept { return version_; }

    [[nodiscard]] std::uint8_t MaintenanceRelease() const noexcept { return maintenance_release_; }

    [[nodiscard]] std::uint32_t LocatorMarker() const noexcept { return locator_marker_; }

    [[nodiscard]] std::uint32_t SystemAreaAddress() const noexcept { return system_area_address_; }

    [[nodiscard]] std::optional<std::uint32_t> PreviewAddress() const noexcept {
        return preview_address_;
    }

    [[nodiscard]] std::uint16_t CodepageGuess() const noexcept { return codepage_guess_; }

private:

    void ParseR2004Pointers(std::size_t file_size) noexcept;
    void GuessCodepage() noexcept;

    std::span<const std::uint8_t> raw_;
    std::string_view version_string_;
    DwgVersion version_ = DwgVersion::kUnknown;
    std::uint8_t maintenance_release_ = 0;
    std::uint32_t locator_marker_ = 0;
    std::uint32_t system_area_address_ = 0;
    std::optional<std::uint32_t> preview_address_;
    std::uint16_t codepage_guess_ = 0;
};

}
