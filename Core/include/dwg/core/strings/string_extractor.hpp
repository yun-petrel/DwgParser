#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dwg::core {

enum class StringKind {
    Text,
    FontRef,
    Path,
    ClassName,
    SymbolTable,
};

struct ExtractedString {
    std::int64_t offset = 0;
    std::string value;
    StringKind kind = StringKind::Text;
    bool from_decompressed = false;
};

class StringExtractor {
public:

    static constexpr int kMinLength = 3;

    [[nodiscard]] static std::vector<ExtractedString> Extract(
        std::span<const std::uint8_t> data, std::int64_t base_offset = 0,
        bool from_decompressed = false);

    [[nodiscard]] static StringKind ClassifyValue(std::string_view v);

    [[nodiscard]] static ExtractedString Classify(std::int64_t offset, std::string value,
                                                  bool from_decompressed);
};

}
