#include "dwg/rendering/png_encoder.hpp"

#include <array>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/io/atomic_write.hpp"
#include "dwg/rendering/zlib_deflate.hpp"

namespace dwg::rendering {
namespace {

constexpr std::uint32_t kLBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19,
                                      23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115,
                                      131, 163, 195, 227, 258};
constexpr std::uint32_t kLExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2,
                                       2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::uint32_t kDBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65,
                                      97, 129, 193, 257, 385, 513, 769, 1025, 1537,
                                      2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr std::uint32_t kDExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                                       6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

void PutU32Be(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v >> 24));
    out.push_back(static_cast<std::uint8_t>(v >> 16));
    out.push_back(static_cast<std::uint8_t>(v >> 8));
    out.push_back(static_cast<std::uint8_t>(v));
}

void WriteChunk(std::vector<std::uint8_t>& out, const char(&type)[5],
                const std::vector<std::uint8_t>& data) {
    PutU32Be(out, static_cast<std::uint32_t>(data.size()));
    const auto type_ptr = reinterpret_cast<const std::uint8_t*>(type);
    const std::size_t type_at = out.size();
    out.insert(out.end(), type_ptr, type_ptr + 4);
    out.insert(out.end(), data.begin(), data.end());

    const auto span = std::span<const std::uint8_t>(out.data() + type_at, 4u + data.size());
    PutU32Be(out, dwg::core::ComputeCrc32(span));
}

std::uint32_t Adler32(const std::uint8_t* data, std::size_t len) {
    constexpr std::uint32_t kMod = 65521u;
    std::uint32_t a = 1, b = 0;
    for (std::size_t i = 0; i < len; ++i) {
        a = (a + data[i]) % kMod;
        b = (b + a) % kMod;
    }
    return (b << 16) | a;
}

struct BitWriter {
    std::vector<std::uint8_t>& out;
    std::uint32_t bits = 0;
    int count = 0;

    void Write(std::uint32_t value, int n) {
        bits |= value << count;
        count += n;
        while (count >= 8) {
            out.push_back(static_cast<std::uint8_t>(bits & 0xFFu));
            bits >>= 8;
            count -= 8;
        }
    }

    void Flush() {
        if (count > 0) {
            out.push_back(static_cast<std::uint8_t>(bits & 0xFFu));
            bits = 0;
            count = 0;
        }
    }
};

void WriteFixedLiteral(BitWriter& bw, std::uint32_t symbol) {
    const auto emit = [&bw](std::uint32_t code, int bits) {
        std::uint32_t reversed = 0;
        for (int i = 0; i < bits; ++i) reversed = (reversed << 1) | ((code >> i) & 1u);
        bw.Write(reversed, bits);
    };
    if (symbol < 144) {
        emit(0x30u + symbol, 8);
    } else if (symbol < 256) {
        emit(0x190u + (symbol - 144), 9);
    } else if (symbol < 280) {
        emit(symbol - 256, 7);
    } else {
        emit(0xC0u + (symbol - 280), 8);
    }
}

void WriteFixedDistance(BitWriter& bw, std::uint32_t symbol) {
    std::uint32_t reversed = 0;
    for (int i = 0; i < 5; ++i) reversed = (reversed << 1) | ((symbol >> i) & 1u);
    bw.Write(reversed, 5);
}

std::uint32_t LengthSymbol(std::uint32_t len) {
    for (int i = 28; i >= 0; --i)
        if (len >= kLBase[i]) return static_cast<std::uint32_t>(i);
    return 0;
}

std::uint32_t DistSymbol(std::uint32_t dist) {
    for (int i = 29; i >= 0; --i)
        if (dist >= kDBase[i]) return static_cast<std::uint32_t>(i);
    return 0;
}

std::vector<std::uint8_t> DeflateFixed(const std::uint8_t* data, std::size_t len) {
    std::vector<std::uint8_t> out;
    out.reserve(len + len / 8 + 64);
    BitWriter bw{out};

    bw.Write(1, 1);
    bw.Write(1, 2);

    constexpr std::size_t kWindow = 32768;
    constexpr std::size_t kMinMatch = 3;
    constexpr std::size_t kMaxMatch = 258;

    constexpr std::uint32_t kHashBits = 15;
    constexpr std::uint32_t kHashSize = 1u << kHashBits;
    std::vector<std::int32_t> head(static_cast<std::size_t>(kHashSize), -1);
    std::vector<std::int32_t> prev(kWindow, -1);

    const auto hash_at = [&](std::size_t i) -> std::uint32_t {
        const std::uint32_t a = i < len ? data[i] : 0;
        const std::uint32_t b = i + 1 < len ? data[i + 1] : 0;
        const std::uint32_t c = i + 2 < len ? data[i + 2] : 0;
        return ((a << 16) | (b << 8) | c) * 2654435761u >> (32 - kHashBits);
    };

    std::size_t i = 0;
    while (i < len) {
        std::uint32_t best_len = 0, best_dist = 0;
        if (i + kMinMatch <= len) {
            const std::uint32_t h = hash_at(i);
            std::int32_t cand = head[h];
            int chain = 128;
            const std::size_t max_len = std::min(kMaxMatch, len - i);
            while (cand >= 0 && chain-- > 0) {
                const std::size_t j = static_cast<std::size_t>(cand);
                const std::size_t dist = i - j;
                if (dist > kWindow) break;

                if (data[j + best_len] == data[i + best_len]) {
                    std::uint32_t l = 0;
                    while (l < max_len && data[j + l] == data[i + l]) ++l;
                    if (l > best_len) {
                        best_len = l;
                        best_dist = static_cast<std::uint32_t>(dist);
                        if (l >= max_len) break;
                    }
                }
                cand = prev[j % kWindow];
            }
        }

        if (best_len >= kMinMatch) {
            WriteFixedLiteral(bw, 257u + LengthSymbol(best_len));
            const std::uint32_t ls = LengthSymbol(best_len);
            if (kLExtra[ls] > 0)
                bw.Write(best_len - kLBase[ls], static_cast<int>(kLExtra[ls]));

            const std::uint32_t ds = DistSymbol(best_dist);
            WriteFixedDistance(bw, ds);
            if (kDExtra[ds] > 0)
                bw.Write(best_dist - kDBase[ds], static_cast<int>(kDExtra[ds]));

            for (std::uint32_t k = 0; k < best_len && i + k + 2 < len; ++k) {
                const std::size_t p = i + k;
                const std::uint32_t hh = hash_at(p);
                prev[p % kWindow] = head[hh];
                head[hh] = static_cast<std::int32_t>(p);
            }
            i += best_len;
        } else {
            WriteFixedLiteral(bw, data[i]);
            if (i + 2 < len) {
                const std::uint32_t hh = hash_at(i);
                prev[i % kWindow] = head[hh];
                head[hh] = static_cast<std::int32_t>(i);
            }
            ++i;
        }
    }

    WriteFixedLiteral(bw, 256u);
    bw.Flush();
    return out;
}

void ZlibCompress(const std::uint8_t* data, std::size_t len, std::vector<std::uint8_t>& out) {
    out.push_back(0x78);
    out.push_back(0x9C);
    const std::vector<std::uint8_t> deflated = DeflateFixed(data, len);
    out.insert(out.end(), deflated.begin(), deflated.end());
    const std::uint32_t adler = Adler32(data, len);
    PutU32Be(out, adler);
}

std::vector<std::uint8_t> BuildRawScanlines(const PixelBuffer& buffer) {
    const int w = buffer.Width();
    const int h = buffer.Height();
    const std::size_t row_bytes = 1u + static_cast<std::size_t>(w) * 4u;
    std::vector<std::uint8_t> raw(row_bytes * static_cast<std::size_t>(h));
    const auto& src = buffer.Pixels();
    for (int y = 0; y < h; ++y) {
        const std::size_t row_off = static_cast<std::size_t>(y) * row_bytes;
        raw[row_off] = 0;
        const std::size_t s0 = static_cast<std::size_t>(y) * w * 4u;
        const std::size_t d0 = row_off + 1u;
        for (int x = 0; x < w; ++x) {
            const std::size_t si = s0 + static_cast<std::size_t>(x) * 4u;
            const std::size_t di = d0 + static_cast<std::size_t>(x) * 4u;
            raw[di] = src[si + 2];
            raw[di + 1] = src[si + 1];
            raw[di + 2] = src[si];
            raw[di + 3] = src[si + 3];
        }
    }
    return raw;
}

bool BuildRawScanlinesRgb(int width, int height, const std::vector<std::uint8_t>& rgb,
                          std::vector<std::uint8_t>& raw) {
    if (width <= 0 || height <= 0) return false;
    const std::size_t expected =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3u;
    if (rgb.size() != expected) return false;
    raw.clear();
    raw.reserve(expected + static_cast<std::size_t>(height));
    const std::size_t row_bytes = static_cast<std::size_t>(width) * 3u;
    for (int y = 0; y < height; ++y) {
        raw.push_back(0x00);
        const auto* row = rgb.data() + static_cast<std::size_t>(y) * row_bytes;
        raw.insert(raw.end(), row, row + row_bytes);
    }
    return true;
}

}

std::vector<std::uint8_t> CompressZlib(std::span<const std::uint8_t> data) {

    std::vector<std::uint8_t> out;
    ZlibCompress(data.data(), data.size(), out);
    return out;
}

std::vector<std::uint8_t> EncodePngRgb(int width, int height,
                                       const std::vector<std::uint8_t>& rgb) {
    std::vector<std::uint8_t> raw;
    if (!BuildRawScanlinesRgb(width, height, rgb, raw)) return {};

    std::vector<std::uint8_t> idat;
    ZlibCompress(raw.data(), raw.size(), idat);

    std::vector<std::uint8_t> out;
    out.reserve(idat.size() + 64u);
    const std::uint8_t signature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    out.insert(out.end(), signature, signature + 8);

    std::vector<std::uint8_t> ihdr;
    PutU32Be(ihdr, static_cast<std::uint32_t>(width));
    PutU32Be(ihdr, static_cast<std::uint32_t>(height));
    ihdr.push_back(8);
    ihdr.push_back(2);
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    WriteChunk(out, "IHDR", ihdr);
    WriteChunk(out, "IDAT", idat);
    WriteChunk(out, "IEND", {});
    return out;
}

std::vector<std::uint8_t> EncodePng(const PixelBuffer& buffer) {
    std::vector<std::uint8_t> out;
    out.reserve(1024);

    const std::array<std::uint8_t, 8> signature{0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    out.insert(out.end(), signature.begin(), signature.end());

    std::vector<std::uint8_t> ihdr;
    ihdr.reserve(13);
    PutU32Be(ihdr, static_cast<std::uint32_t>(buffer.Width()));
    PutU32Be(ihdr, static_cast<std::uint32_t>(buffer.Height()));
    ihdr.push_back(8);
    ihdr.push_back(6);
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    WriteChunk(out, "IHDR", ihdr);

    const std::vector<std::uint8_t> raw = BuildRawScanlines(buffer);
    std::vector<std::uint8_t> idat;
    ZlibCompress(raw.data(), raw.size(), idat);
    WriteChunk(out, "IDAT", idat);

    static const std::vector<std::uint8_t> kEmpty;
    WriteChunk(out, "IEND", kEmpty);
    return out;
}

bool WritePngBytes(std::span<const std::uint8_t> bytes, const std::string& path) {

    return dwg::core::io::WriteWhole(path, bytes);
}

bool WritePngRgbFile(const std::string& path, int width, int height,
                     const std::vector<std::uint8_t>& rgb) {
    const auto bytes = EncodePngRgb(width, height, rgb);
    if (bytes.empty()) return false;
    return WritePngBytes(bytes, path);
}

bool WritePngFile(const PixelBuffer& buffer, const std::string& path) {
    return WritePngBytes(EncodePng(buffer), path);
}

}
