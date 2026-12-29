#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dwg::core::format {

class Section {
public:
    Section() = default;
    Section(std::string name, std::int64_t data_offset, std::uint32_t compressed_size,
            std::uint32_t decompressed_size, bool is_compressed)
        : name_(std::move(name)),
          data_offset_(data_offset),
          compressed_size_(compressed_size),
          decompressed_size_(decompressed_size),
          is_compressed_(is_compressed) {}

    [[nodiscard]] const std::string& Name() const noexcept { return name_; }

    [[nodiscard]] std::int64_t DataOffset() const noexcept { return data_offset_; }
    [[nodiscard]] std::uint32_t CompressedSize() const noexcept { return compressed_size_; }
    [[nodiscard]] std::uint32_t DecompressedSize() const noexcept { return decompressed_size_; }
    [[nodiscard]] bool IsCompressed() const noexcept { return is_compressed_; }

    [[nodiscard]] const std::vector<std::uint8_t>& Data() const noexcept { return data_; }
    [[nodiscard]] std::vector<std::uint8_t>& MutableData() noexcept { return data_; }
    void SetData(std::vector<std::uint8_t> data) { data_ = std::move(data); }

private:
    std::string name_;
    std::int64_t data_offset_ = 0;
    std::uint32_t compressed_size_ = 0;
    std::uint32_t decompressed_size_ = 0;
    bool is_compressed_ = false;
    std::vector<std::uint8_t> data_;
};

}
