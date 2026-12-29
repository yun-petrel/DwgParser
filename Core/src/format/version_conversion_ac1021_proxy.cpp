#include "version_conversion_internal.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/minimal_proxy_frame.hpp"
#include "dwg/core/objects/proxy_graphics_transcode.hpp"

namespace dwg::core::version_conversion_detail {
namespace {

bool Fail(std::string* why, const std::string& message) {
    if (why != nullptr) *why = message;
    return false;
}

}

std::optional<std::vector<std::uint8_t>> BuildAc1021CustomObjectProxy(
    std::span<const std::uint8_t> source_frame, DwgVersion source, DwgVersion target,
    std::int16_t raw_t, const format::ClassTable& classes, std::uint64_t handle,
    std::int16_t proxy_type, std::string* why) {

    const format::ClassRecord* rec = nullptr;
    for (const auto& r : classes.Records()) {
        if (r.number == raw_t) {
            rec = &r;
            break;
        }
    }
    if (rec == nullptr) {
        Fail(why, "类表里查不到该 per-file 类号，无法固定 class_id/version");
        return std::nullopt;
    }

    if (const char* frame_dir = std::getenv("DWG_T1077_PROXY_FRAME_DIR");
        frame_dir != nullptr) {
        char path[512];
        std::snprintf(path, sizeof(path), "%s/%llX.bin", frame_dir,
                      static_cast<unsigned long long>(handle));
        std::ifstream ff(path, std::ios::binary);
        if (ff) {
            std::vector<std::uint8_t> direct{std::istreambuf_iterator<char>(ff),
                                             std::istreambuf_iterator<char>()};
            return direct;
        }
    }

    const std::uint32_t proxy_version =
        target == DwgVersion::kAc1018 ? 0x16u : 0x00E2001Du;
    std::vector<std::uint8_t> graphics_blob;
    std::vector<std::uint8_t> data_blob;
    auto load_blob = [](const char* env, std::vector<std::uint8_t>* blob) {
        const char* path = std::getenv(env);
        if (path == nullptr || *path == '\0') return true;
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        blob->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        return true;
    };
    if (!load_blob("DWG_T1077_PROXY_GRAPHICS_FILE", &graphics_blob)) {
        Fail(why, "代理图形实验文件读不进（DWG_T1077_PROXY_GRAPHICS_FILE）");
        return std::nullopt;
    }
    if (!load_blob("DWG_T1077_PROXY_DATA_FILE", &data_blob)) {
        Fail(why, "代理原始数据实验文件读不进（DWG_T1077_PROXY_DATA_FILE）");
        return std::nullopt;
    }

    if (proxy_type == objects::kProxyEntityTypeCode && graphics_blob.empty()) {
        objects::EntityCommonSection sec;
        std::string detail;
        if (objects::TryParseEntityCommonSection(source_frame, 0, source, &sec, &detail) &&
            sec.common.has_preview) {
            const std::int64_t bits = sec.preview_end_bit - sec.preview_start_bit;
            const std::int64_t off = sec.preview_start_bit / 8;
            if (bits > 0 && bits % 8 == 0 && sec.preview_start_bit % 8 == 0 &&
                off + bits / 8 <= static_cast<std::int64_t>(source_frame.size())) {
                graphics_blob.assign(source_frame.begin() + static_cast<std::ptrdiff_t>(off),
                                     source_frame.begin() +
                                         static_cast<std::ptrdiff_t>(off + bits / 8));
            }
        }
    }

    if (proxy_type == objects::kProxyEntityTypeCode && !graphics_blob.empty()) {
        std::string transcode_why;
        if (auto transcoded = objects::TranscodeProxyGraphicsForTarget(graphics_blob, target,
                                                                       &transcode_why)) {
            graphics_blob = std::move(*transcoded);
        }
    }

    const std::span<const std::uint8_t> graphics_span =
        proxy_type == objects::kProxyEntityTypeCode
            ? std::span<const std::uint8_t>(graphics_blob)
            : std::span<const std::uint8_t>();
    const std::span<const std::uint8_t> data_span =
        proxy_type == objects::kProxyEntityTypeCode
            ? std::span<const std::uint8_t>(data_blob)
            : std::span<const std::uint8_t>();
    std::int64_t data_bits = 0;
    if (const char* bits_env = std::getenv("DWG_T1077_PROXY_DATA_BITS"); bits_env != nullptr) {
        data_bits = std::strtoll(bits_env, nullptr, 10);
    }
    std::string proxy_why;
    auto proxy = objects::BuildMinimalProxyFrame(source_frame, source, target, proxy_type,
                                                 raw_t, proxy_version, graphics_span,
                                                 data_span, data_bits, &proxy_why);
    if (!proxy) {
        Fail(why, proxy_why);
        return std::nullopt;
    }
    return proxy;
}

}
