#include "dwg/core/format/r2010plus_writer_base.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <string_view>

#include "dwg/core/format/r2010_writer.hpp"
#include "dwg/core/format/r2013_writer.hpp"
#include "dwg/core/format/r2018_writer.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {

namespace {

template <class Derived>
bool SignatureOk(const std::vector<std::uint8_t>& product, Diagnostics& diags,
                 const char* what) {
    if (product.size() >= 6) {
        std::array<char, 6> sig{};
        std::memcpy(sig.data(), product.data(), 6);
        if (std::string_view(sig.data(), 6) == VersionSignature(Derived::kVersion)) return true;
    }
    diags.Warn(std::string(Derived::kName) + "：" + what + "产物签名非 " +
               std::string(VersionSignature(Derived::kVersion)));
    return false;
}

}

template <class Derived>
std::optional<std::vector<std::uint8_t>> R2010PlusWriterBase<Derived>::TryRecopy(
    std::span<const std::uint8_t> source, Diagnostics& diags) {

    if (source.size() < 6) {
        diags.Warn(std::string(Derived::kName) + "：源不足 6 字节，读不到版本签名（期望 " +
                   std::string(VersionSignature(Derived::kVersion)) + "）");
        return std::nullopt;
    }
    std::array<char, 6> sig{};
    std::memcpy(sig.data(), source.data(), 6);
    if (std::string_view(sig.data(), 6) != VersionSignature(Derived::kVersion)) {
        diags.Warn(std::string(Derived::kName) + "：源签名 " + std::string(sig.data(), 6) +
                   " 非本写器档位（期望 " +
                   std::string(VersionSignature(Derived::kVersion)) + "）");
        return std::nullopt;
    }
    auto built = R2004Writer::TryRecopy(source, diags);
    if (!built) return std::nullopt;
    if (!SignatureOk<Derived>(*built, diags, "recopy ")) return std::nullopt;
    return built;
}

template <class Derived>
std::optional<std::vector<std::uint8_t>> R2010PlusWriterBase<Derived>::TryBuild(
    std::span<const std::uint8_t> source, Diagnostics& diags,
    const SectionTransform& transform) {

    if (source.size() < 6) {
        diags.Warn(std::string(Derived::kName) + "：源不足 6 字节，读不到版本签名（期望 " +
                   std::string(VersionSignature(Derived::kVersion)) + "）");
        return std::nullopt;
    }
    std::array<char, 6> sig{};
    std::memcpy(sig.data(), source.data(), 6);
    if (std::string_view(sig.data(), 6) != VersionSignature(Derived::kVersion)) {
        diags.Warn(std::string(Derived::kName) + "：源签名 " + std::string(sig.data(), 6) +
                   " 非本写器档位（期望 " +
                   std::string(VersionSignature(Derived::kVersion)) + "）");
        return std::nullopt;
    }
    auto built = R2004Writer::TryBuild(source, diags, transform);
    if (!built) return std::nullopt;
    if (!SignatureOk<Derived>(*built, diags, "build ")) return std::nullopt;
    return built;
}

template <class Derived>
std::optional<std::vector<std::uint8_t>> R2010PlusWriterBase<Derived>::TryBuildFromSections(
    const R2004Writer::BuildRequest& request, Diagnostics& diags) {

    if (request.version != Derived::kVersion) {
        diags.Warn(std::string(Derived::kName) + "：请求档位 " +
                   std::string(VersionSignature(request.version)) + " 非本写器档位（期望 " +
                   std::string(VersionSignature(Derived::kVersion)) + "）");
        return std::nullopt;
    }
    auto built = R2004Writer::TryBuildFromSections(request, diags);
    if (!built) return std::nullopt;

    if (built->size() < 0x28) {
        diags.Warn(std::string(Derived::kName) + "：产物不足 0x28 字节，明文头不完整");
        return std::nullopt;
    }
    std::array<char, 6> sig{};
    std::memcpy(sig.data(), built->data(), 6);
    if (std::string_view(sig.data(), 6) != VersionSignature(Derived::kVersion) ||
        (*built)[0x0B] != Derived::PlainHeaderMaintenance() || (*built)[0x11] != 0x21 ||
        (*built)[0x12] != Derived::WriterMaintenance() || (*built)[0x13] != 0x27) {
        diags.Warn(std::string(Derived::kName) + "：产物明文头自检不符（签名/维护字节）");
        return std::nullopt;
    }
    return built;
}

template class R2010PlusWriterBase<R2010Writer>;
template class R2010PlusWriterBase<R2013Writer>;
template class R2010PlusWriterBase<R2018Writer>;

}
