#include "dwg/core/compression/lz77_ac21.hpp"

#include <algorithm>
#include <cstring>

#include "dwg/core/compression/rs_decoder.hpp"

namespace dwg::core::compression {
namespace {

using Bytes = std::span<const std::uint8_t>;

std::size_t CopyCompressedBytes(Bytes src, std::size_t sp, std::vector<std::uint8_t>& dst,
                                std::size_t dp, std::size_t length) {
    auto copy1 = [&](std::size_t off) { dst[dp++] = src[sp + off]; };
    auto copy2 = [&](std::size_t off) {
        dst[dp] = src[sp + off + 1];
        dst[dp + 1] = src[sp + off];
        dp += 2;
    };
    auto copy3 = [&](std::size_t off) {
        dst[dp] = src[sp + off + 2];
        dst[dp + 1] = src[sp + off + 1];
        dst[dp + 2] = src[sp + off];
        dp += 3;
    };
    auto copy_n = [&](std::size_t n, std::size_t off) {
        std::memcpy(dst.data() + dp, src.data() + sp + off, n);
        dp += n;
    };
    auto copy4 = [&](std::size_t off) { copy_n(4, off); };
    auto copy8 = [&](std::size_t off) { copy_n(8, off); };

    auto copy16 = [&](std::size_t off) {
        std::memcpy(dst.data() + dp, src.data() + sp + off + 8, 8);
        std::memcpy(dst.data() + dp + 8, src.data() + sp + off, 8);
        dp += 16;
    };

    while (length >= 32) {
        copy16(16);
        copy16(0);
        sp += 32;
        length -= 32;
    }

    switch (length) {
        case 0: break;
        case 1: copy1(0); break;
        case 2: copy2(0); break;
        case 3: copy3(0); break;
        case 4: copy4(0); break;
        case 5: copy1(4); copy4(0); break;
        case 6: copy1(5); copy4(1); copy1(0); break;
        case 7: copy2(5); copy4(1); copy1(0); break;
        case 8: copy8(0); break;
        case 9: copy1(8); copy8(0); break;
        case 10: copy1(9); copy8(1); copy1(0); break;
        case 11: copy2(9); copy8(1); copy1(0); break;
        case 12: copy4(8); copy8(0); break;
        case 13: copy1(12); copy4(8); copy8(0); break;
        case 14: copy1(13); copy4(9); copy8(1); copy1(0); break;
        case 15: copy2(13); copy4(9); copy8(1); copy1(0); break;
        case 16: copy16(0); break;
        case 17: copy8(9); copy1(8); copy8(0); break;
        case 18: copy1(17); copy16(1); copy1(0); break;
        case 19: copy3(16); copy16(0); break;
        case 20: copy4(16); copy16(0); break;
        case 21: copy1(20); copy4(16); copy16(0); break;
        case 22: copy2(20); copy4(16); copy16(0); break;
        case 23: copy3(20); copy4(16); copy16(0); break;
        case 24: copy8(16); copy16(0); break;
        case 25: copy8(17); copy1(16); copy16(0); break;
        case 26: copy1(25); copy8(17); copy1(16); copy16(0); break;
        case 27: copy2(25); copy8(17); copy1(16); copy16(0); break;
        case 28: copy4(24); copy8(16); copy16(0); break;
        case 29: copy1(28); copy4(24); copy8(16); copy16(0); break;
        case 30: copy2(28); copy4(24); copy8(16); copy16(0); break;
        case 31: copy1(30); copy4(26); copy8(18); copy16(2); copy2(0); break;
        default:

            break;
    }
    return dp;
}

bool ReadLiteralLength(Bytes src, std::size_t& sp, std::size_t src_end, std::uint8_t opcode,
                       std::uint32_t& length, std::string& error) {
    length = static_cast<std::uint32_t>(opcode) + 8;
    if (length == 0x17) {
        if (sp >= src_end) {
            error = "解压错误：字面长度读越界";
            return false;
        }
        std::uint32_t n = src[sp++];
        length += n;
        if (n == 0xFF) {
            do {
                if (src_end - sp < 2) {
                    error = "解压错误：字面长度读越界";
                    return false;
                }
                n = src[sp++];
                n |= static_cast<std::uint32_t>(src[sp++]) << 8;
                length += n;
            } while (n == 0xFFFF);
        }
    }
    return true;
}

bool ReadInstructions(Bytes src, std::size_t& sp, std::size_t src_end, std::uint8_t& opcode,
                     std::uint32_t& offset, std::uint32_t& length, std::string& error) {
    auto fail = [&error] {
        error = "解压错误：指令读越界";
        return false;
    };

    switch (opcode >> 4) {
        case 0:
            length = static_cast<std::uint32_t>((opcode & 0xF) + 0x13);
            if (src_end - sp < 2) return fail();
            offset = src[sp++];
            opcode = src[sp++];
            length += static_cast<std::uint32_t>((opcode >> 3) & 0x10);
            offset = static_cast<std::uint32_t>((((opcode & 0x78) << 5) + 1) + offset);
            break;
        case 1:
            length = static_cast<std::uint32_t>((opcode & 0xF) + 3);
            if (src_end - sp < 2) return fail();
            offset = src[sp++];
            opcode = src[sp++];
            offset = static_cast<std::uint32_t>((((opcode & 0xF8) << 5) + 1) + offset);
            break;
        case 2:
            if (src_end - sp < 2) return fail();
            offset = src[sp++];
            offset = ((static_cast<std::uint32_t>(src[sp++]) << 8) & 0xFF00u) | offset;
            length = static_cast<std::uint32_t>(opcode & 7);
            if ((opcode & 8) == 0) {
                if (src_end - sp < 1) return fail();
                opcode = src[sp++];
                length += static_cast<std::uint32_t>(opcode & 0xF8);
            } else {
                ++offset;
                if (src_end - sp < 1) return fail();
                length += static_cast<std::uint32_t>(src[sp++] << 3);
                if (src_end - sp < 1) return fail();
                opcode = src[sp++];
                length = static_cast<std::uint32_t>((((opcode & 0xF8) << 8) + length) + 0x100);
            }
            break;
        default:
            length = static_cast<std::uint32_t>(opcode >> 4);
            offset = static_cast<std::uint32_t>(opcode & 15);
            if (src_end - sp < 1) return fail();
            opcode = src[sp++];
            offset = static_cast<std::uint32_t>((((opcode & 0xF8) << 1) + offset) + 1);
            break;
    }
    return true;
}

}

std::optional<Lz77Ac21Result> DecompressAc21(Bytes source, std::size_t decompressed_size) {
    Lz77Ac21Result result;
    if (decompressed_size == 0 ||
        decompressed_size > static_cast<std::size_t>(kMaxReasonableSize)) {
        return std::nullopt;
    }
    if (source.empty()) {
        return std::nullopt;
    }

    auto& dst = result.output;
    dst.assign(decompressed_size, 0);
    const std::size_t dst_end = dst.size();
    const std::size_t src_end = source.size();
    std::size_t dp = 0;
    std::size_t sp = 0;

    std::uint8_t opcode = source[sp++];
    std::uint32_t length = 0;
    std::uint32_t offset = 0;

    if ((opcode & 0xF0) == 0x20) {
        if (src_end - sp < 3) {
            return std::nullopt;
        }
        sp += 2;
        length = static_cast<std::uint32_t>(source[sp++] & 0x07);
        if (length == 0) {
            return std::nullopt;
        }
    } else {
        if (!ReadLiteralLength(source, sp, src_end, opcode, length, result.error))
            return std::nullopt;
        if (length == 0) {
            return std::nullopt;
        }
    }

    std::size_t guard = 0;
    const std::size_t guard_limit = src_end * 4 + 1024;

    while (sp < src_end) {
        if (++guard > guard_limit) {
            return std::nullopt;
        }
        if (length == 0) {
            if (!ReadLiteralLength(source, sp, src_end, opcode, length, result.error))
                return std::nullopt;
        }
        if (dp + length > dst_end || sp + length > src_end) {
            return std::nullopt;
        }
        dp = CopyCompressedBytes(source, sp, dst, dp, length);
        sp += length;
        length = 0;

        if (sp >= src_end) break;

        opcode = source[sp++];
        if (!ReadInstructions(source, sp, src_end, opcode, offset, length, result.error))
            return std::nullopt;

        while (true) {
            if (++guard > guard_limit) {
                return std::nullopt;
            }
            if (dp + length > dst_end) {
                return std::nullopt;
            }

            if (offset > dp) {
                return std::nullopt;
            }

            const std::size_t from = dp - offset;
            for (std::uint32_t i = 0; i < length; ++i) dst[dp + i] = dst[from + i];
            dp += length;
            length = static_cast<std::uint32_t>(opcode & 7);

            if (length != 0 || sp >= src_end) break;

            opcode = source[sp++];
            if ((opcode >> 4) == 0) break;
            if ((opcode >> 4) == 0x0F) opcode &= 0xF;

            if (!ReadInstructions(source, sp, src_end, opcode, offset, length, result.error))
                return std::nullopt;
        }
    }

    if (dp != decompressed_size) {
        return std::nullopt;
    }
    return result;
}

}
