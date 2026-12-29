#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace dwg::core::compression {

[[nodiscard]] std::vector<std::uint8_t> ReorderForCrc(std::span<const std::uint8_t> data);

[[nodiscard]] std::uint64_t UpdateSeed2(std::uint64_t initial_seed,
                                        std::uint32_t data_length) noexcept;

[[nodiscard]] std::uint64_t UpdateSeed1(std::uint64_t initial_seed,
                                        std::uint32_t data_length) noexcept;

[[nodiscard]] std::uint64_t NormalCrc64(std::uint64_t seed, std::uint32_t data_length,
                                        std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::uint64_t NormalCrc64Seed1(std::uint64_t seed, std::uint32_t data_length,
                                             std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::uint64_t MirroredCrc64(std::uint64_t seed, std::uint32_t data_length,
                                          std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::uint64_t CheckDataNormalCrc64(std::uint64_t random2,
                                                 std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::uint64_t CheckDataMirroredCrc64(std::uint64_t random1,
                                                   std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::uint64_t HeaderCrc64(std::span<const std::uint8_t> metadata) noexcept;

[[nodiscard]] std::uint32_t PageChecksum(std::uint32_t seed,
                                         std::span<const std::uint8_t> data) noexcept;

}
