#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dwg_cli {

struct JsonValue {
    enum class Kind : std::uint8_t { kNull, kBool, kNumber, kString, kArray, kObject };

    Kind kind = Kind::kNull;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<JsonValue> array;

    std::vector<std::pair<std::string, JsonValue>> object;

    [[nodiscard]] const JsonValue* Find(std::string_view key) const;
};

[[nodiscard]] std::optional<JsonValue> JsonParse(const std::string& text, std::string& err);

}
