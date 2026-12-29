#pragma once

#include <cstdint>
#include <string>

namespace dwg::api {

enum class OwnedRepairResult : std::uint8_t {
    kOk = 0,

    kVersionUnsupported,

    kReadFailed,

    kBuildFailed,

    kWriteFailed,
};

[[nodiscard]] const char* OwnedRepairResultName(OwnedRepairResult r) noexcept;

struct OwnedRepairInfo {
    bool changed = false;
    int frames_scanned = 0;
    int duplicates_removed = 0;
    std::size_t source_bytes = 0;
    std::size_t product_bytes = 0;
};

[[nodiscard]] OwnedRepairResult WriteOwnedRepairedFile(const std::string& source_path,
                                                       const std::string& out_path,
                                                       std::string* out_detail,
                                                       OwnedRepairInfo* out_info = nullptr);

}
