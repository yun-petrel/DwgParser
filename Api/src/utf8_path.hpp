#pragma once

#include "dwg/core/io/atomic_write.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace dwg::api {
namespace path_io {

using dwg::core::io::Utf8Path;
using dwg::core::io::WriteWhole;

namespace detail {

inline bool ReadWholeInto(const std::string& path, std::vector<std::uint8_t>& out,
                          bool use_seek) {
    const auto fs_path = Utf8Path(path);
    std::ifstream in(fs_path, std::ios::binary);
    if (!in) return false;
    std::size_t size = 0;
    if (use_seek) {
        in.seekg(0, std::ios::end);
        const auto end = in.tellg();
        if (end < 0) return false;
        in.seekg(0);
        size = static_cast<std::size_t>(end);
    } else {
        std::error_code ec;
        const auto bytes = std::filesystem::file_size(fs_path, ec);
        if (ec) return false;
        size = static_cast<std::size_t>(bytes);
    }
    out.assign(size, 0);
    if (size != 0) {
        in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    }
    return static_cast<bool>(in);
}

}

inline bool ReadWhole(const std::string& path, std::vector<std::uint8_t>& out) {
    return detail::ReadWholeInto(path, out, false);
}

inline std::vector<std::uint8_t> ReadWhole(const std::string& path, bool* ok) {
    std::vector<std::uint8_t> bytes;
    const bool good = detail::ReadWholeInto(path, bytes, true);
    if (ok != nullptr) *ok = good;
    if (!good) bytes.clear();
    return bytes;
}

}
}
