#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/version.hpp"

namespace dwg::core::objects {

using HandleRekeyMap = std::map<std::uint64_t, std::uint64_t>;

struct FrameRefRecord {
    int code = 0;
    std::uint64_t value = 0;
    std::uint64_t resolved = 0;
};

[[nodiscard]] bool TryRekeyFrame(std::span<const std::uint8_t> frame, DwgVersion version,
                                 const HandleRekeyMap& map, bool cross_file,
                                 std::vector<std::uint8_t>* out, int* touched,
                                 std::string* why);

[[nodiscard]] bool TryRelayoutFrame(std::span<const std::uint8_t> frame, DwgVersion version,
                                    const HandleRekeyMap& map, bool cross_file,
                                    const std::set<std::uint64_t>* null_out,
                                    std::vector<std::uint8_t>* out, int* touched,
                                    std::string* why);

[[nodiscard]] bool TryRewriteFrameType(std::span<const std::uint8_t> frame, DwgVersion version,
                                       std::int16_t new_type, std::vector<std::uint8_t>* out,
                                       std::string* why);

[[nodiscard]] bool TryReemitFrameType(std::span<const std::uint8_t> frame, DwgVersion version,
                                      std::int16_t new_type, std::vector<std::uint8_t>* out,
                                      std::string* why);

[[nodiscard]] bool TryListFrameRefs(std::span<const std::uint8_t> frame, DwgVersion version,
                                    std::vector<FrameRefRecord>* refs, std::string* why);

[[nodiscard]] bool TryReadFrameOwnHandle(std::span<const std::uint8_t> frame,
                                         DwgVersion version, std::uint64_t* own,
                                         std::string* why);

void FinalizeFrameCrc(std::vector<std::uint8_t>* frame);

void WriteBitsBE(std::vector<std::uint8_t>& data, int bit_pos, std::uint64_t value, int bits);

}
