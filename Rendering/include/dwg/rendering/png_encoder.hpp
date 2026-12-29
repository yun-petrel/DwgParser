#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dwg/rendering/pixel_buffer.hpp"

namespace dwg::rendering {

[[nodiscard]] std::vector<std::uint8_t> EncodePngRgb(int width, int height,
                                                    const std::vector<std::uint8_t>& rgb);

[[nodiscard]] std::vector<std::uint8_t> EncodePng(const PixelBuffer& buffer);

bool WritePngRgbFile(const std::string& path, int width, int height,
                     const std::vector<std::uint8_t>& rgb);

[[nodiscard]] bool WritePngBytes(std::span<const std::uint8_t> bytes, const std::string& path);

[[nodiscard]] bool WritePngFile(const PixelBuffer& buffer, const std::string& path);

}
