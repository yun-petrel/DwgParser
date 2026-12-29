#include "dwg/core/compression/rs_encoder_ac21.hpp"

#include <array>
#include <cstring>

namespace dwg::core::compression {
namespace {

struct GfTables {
    std::array<std::uint8_t, 510> exp{};
    std::array<std::uint8_t, 256> log{};

    explicit GfTables(int prim_poly) noexcept {
        std::uint16_t x = 1;
        for (int i = 0; i < 255; ++i) {
            exp[i] = static_cast<std::uint8_t>(x);
            log[x] = static_cast<std::uint8_t>(i);
            x <<= 1;
            if ((x & 0x100) != 0) x ^= static_cast<std::uint16_t>(prim_poly);
        }
        for (int i = 255; i < 510; ++i) exp[i] = exp[i - 255];
    }

    [[nodiscard]] std::uint8_t Mul(std::uint8_t a, std::uint8_t b) const noexcept {
        if (a == 0 || b == 0) return 0;
        return exp[log[a] + log[b]];
    }
};

std::array<std::uint8_t, 17> GeneratorPoly(int nsym, int fcr, const GfTables& gf) noexcept {
    std::array<std::uint8_t, 17> gen{};
    gen[0] = 1;
    for (int i = 0; i < nsym; ++i) {
        const std::uint8_t alpha_i = gf.exp[(fcr + i) % kRsN];
        for (int j = i + 1; j >= 1; --j)
            gen[j] ^= gf.Mul(gen[j - 1], alpha_i);
    }
    return gen;
}

void EncodeBlock(std::span<const std::uint8_t> data, int data_start, int k, int nsym,
                 const std::array<std::uint8_t, 17>& gen, const GfTables& gf,
                 std::array<std::uint8_t, kRsN>& cw) noexcept {
    cw.fill(0);
    for (int i = 0; i < k; ++i) {
        const int si = data_start + i;
        cw[i] = si < static_cast<int>(data.size()) ? data[si] : static_cast<std::uint8_t>(0);
    }

    for (int i = 0; i < k; ++i) {
        const std::uint8_t feedback = static_cast<std::uint8_t>(cw[i] ^ cw[k]);
        if (feedback != 0) {
            for (int j = 0; j < nsym - 1; ++j)
                cw[k + j] = static_cast<std::uint8_t>(cw[k + j + 1] ^ gf.Mul(feedback, gen[j + 1]));
            cw[k + nsym - 1] = gf.Mul(feedback, gen[nsym]);
        } else {
            for (int j = 0; j < nsym - 1; ++j)
                cw[k + j] = cw[k + j + 1];
            cw[k + nsym - 1] = 0;
        }
    }
}

}

std::vector<std::uint8_t> EncodeRsAc21(std::span<const std::uint8_t> data, int factor,
                                       int block_size, int prim_poly) {
    const int nsym = kRsN - block_size;
    const GfTables gf(prim_poly);
    const auto gen = GeneratorPoly(nsym, block_size % kRsN, gf);

    std::vector<std::uint8_t> padded(static_cast<std::size_t>(factor) * block_size, 0);
    const std::size_t copy_len = std::min(data.size(), padded.size());
    std::memcpy(padded.data(), data.data(), copy_len);

    std::vector<std::uint8_t> buffer(static_cast<std::size_t>(factor) * kRsN, 0);
    std::array<std::uint8_t, kRsN> codeword{};
    for (int s = 0; s < factor; ++s) {
        EncodeBlock(padded, s * block_size, block_size, nsym, gen, gf, codeword);
        for (int i = 0; i < kRsN; ++i)
            buffer[static_cast<std::size_t>(i) * factor + s] = codeword[i];
    }
    return buffer;
}

void EncodeRsAc21Block(std::span<const std::uint8_t> data, int prim_poly,
                       std::span<std::uint8_t> codeword) {
    const int block_size = static_cast<int>(data.size());
    const int nsym = kRsN - block_size;
    if (block_size <= 0 || nsym <= 0 || static_cast<int>(codeword.size()) != kRsN) return;
    const GfTables gf(prim_poly);
    const auto gen = GeneratorPoly(nsym, block_size % kRsN, gf);
    std::array<std::uint8_t, kRsN> cw{};
    EncodeBlock(data, 0, block_size, nsym, gen, gf, cw);
    std::memcpy(codeword.data(), cw.data(), static_cast<std::size_t>(kRsN));
}

}
