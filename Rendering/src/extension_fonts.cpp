#include "extension_fonts.hpp"

#include <mutex>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

namespace dwg::rendering::detail {
namespace {

std::mutex g_dir_mutex;
std::string g_override_utf8;

}

std::filesystem::path Utf8ToPath(const std::string& utf8) {
    const std::u8string u8(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size());
    return std::filesystem::path(u8);
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const std::u8string u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::filesystem::path ExecutableDirectory() {
#if defined(_WIN32)
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n =
            ::GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (n == 0) return {};
        if (static_cast<std::size_t>(n) < buffer.size()) {
            buffer.resize(static_cast<std::size_t>(n));
            return std::filesystem::path(buffer).parent_path();
        }
        if (buffer.size() >= 32768u) return {};
        buffer.resize(buffer.size() * 2u);
    }
#elif defined(__linux__)
    std::vector<char> buffer(256);
    for (;;) {
        const ssize_t n = ::readlink("/proc/self/exe", buffer.data(), buffer.size());
        if (n <= 0) return {};
        if (static_cast<std::size_t>(n) < buffer.size()) {
            return std::filesystem::path(
                       std::string(buffer.data(), static_cast<std::size_t>(n)))
                .parent_path();
        }
        if (buffer.size() >= (1u << 20)) return {};
        buffer.resize(buffer.size() * 2u);
    }
#else
    return {};
#endif
}

std::filesystem::path ExtensionFontDirectory() {
    {
        std::lock_guard<std::mutex> lock(g_dir_mutex);
        if (!g_override_utf8.empty()) return Utf8ToPath(g_override_utf8);
    }
    const std::filesystem::path exe_dir = ExecutableDirectory();
    if (exe_dir.empty()) return {};
    return exe_dir / "fonts";
}

std::string ExtensionFontDirectoryUtf8() { return PathToUtf8(ExtensionFontDirectory()); }

void SetExtensionFontDirectoryOverride(const std::string& utf8_dir) {
    std::lock_guard<std::mutex> lock(g_dir_mutex);
    g_override_utf8 = utf8_dir;
}

}
