#pragma once

#include <filesystem>
#include <string>

namespace dwg::rendering::detail {

[[nodiscard]] std::filesystem::path ExecutableDirectory();

[[nodiscard]] std::filesystem::path Utf8ToPath(const std::string& utf8);

[[nodiscard]] std::string PathToUtf8(const std::filesystem::path& path);

[[nodiscard]] std::filesystem::path ExtensionFontDirectory();

[[nodiscard]] std::string ExtensionFontDirectoryUtf8();

void SetExtensionFontDirectoryOverride(const std::string& utf8_dir);

void ResetShxFontCachesForTest();
void ResetTtfFontCachesForTest();

}
