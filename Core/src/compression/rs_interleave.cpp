#include "dwg/core/compression/rs_interleave.hpp"

#include <algorithm>

namespace dwg::core::compression {

std::vector<std::uint8_t> DeinterleaveRs(std::span<const std::uint8_t> file, std::size_t start,
                                         std::uint32_t blocks, RsBlockShape shape) {
    if (blocks == 0 || shape.data_bytes == 0 || shape.parity_total == 0) return {};
    const std::size_t src_len =
        std::min<std::size_t>(static_cast<std::size_t>(shape.parity_total) * blocks,
                              start < file.size() ? file.size() - start : 0);
    const std::size_t actual_blocks =
        std::min<std::size_t>(blocks, src_len / shape.parity_total);
    if (actual_blocks == 0) return {};

    std::vector<std::uint8_t> out(actual_blocks * shape.data_bytes, 0);

    for (std::size_t i = 0; i < actual_blocks; ++i) {
        for (std::size_t j = 0; j < shape.data_bytes; ++j) {
            const std::size_t sp = start + i + static_cast<std::size_t>(blocks) * j;
            if (sp >= file.size()) break;
            out[i * shape.data_bytes + j] = file[sp];
        }
    }
    return out;
}

std::size_t RsDataLength(std::size_t disk_length, RsBlockShape shape) noexcept {
    if (shape.parity_total == 0) return 0;

    return disk_length / shape.parity_total * shape.data_bytes +
           std::min<std::size_t>(disk_length % shape.parity_total, shape.data_bytes);
}

}
