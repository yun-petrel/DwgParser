#pragma once

#include <string>
#include <string_view>

namespace dwg_cli {

[[nodiscard]] std::string WideToUtf8(const wchar_t* text);

[[nodiscard]] std::wstring Utf8ToWide(std::string_view text);

}
