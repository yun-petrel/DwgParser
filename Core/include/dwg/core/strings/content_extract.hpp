#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "dwg/core/objects/object_scanner.hpp"
#include "dwg/core/strings/string_extractor.hpp"

namespace dwg::core {

class Document;

[[nodiscard]] std::vector<ExtractedString> ExtractStrings(const Document& doc,
                                                          int max_length = 200);

[[nodiscard]] int StringRank(StringKind kind);

[[nodiscard]] std::vector<ClassOccurrence> ScanObjectClasses(const Document& doc);

[[nodiscard]] bool HasPreviewBitmap(const Document& doc);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> TryExtractPreview(
    const Document& doc);

}
