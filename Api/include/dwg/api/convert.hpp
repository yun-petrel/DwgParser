#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "dwg/api/version.hpp"

namespace dwg::api {

enum class ConvertResult : std::uint8_t {
    kOk = 0,
    kReadFailed,
    kBuildFailed,
    kWriteFailed,

    kVerifyFailed,
};

[[nodiscard]] const char* ConvertResultName(ConvertResult r) noexcept;

struct ConvertOutcome {
    ConvertResult result = ConvertResult::kBuildFailed;

    int frames_reencoded = 0;
    int frames_carried = 0;
    int frames_rejected = 0;
    int frames_total = 0;
    int cross_family_carried = 0;
    std::map<std::int16_t, int> cross_family_by_type;
    int prune = 0;
    int prune_appid = 0;
    int prune_xrecord = 0;
    int prune_dict = 0;

    int sections_reencoded = 0;
    int sections_carried = 0;
    int sections_dropped = 0;
    std::vector<std::string> notes;
    std::string detail;
};

[[nodiscard]] ConvertOutcome ConvertVersionFile(const std::string& source_path,
                                                const std::string& out_path,
                                                DwgVersion target);

[[nodiscard]] ConvertOutcome ConvertVersionBytes(const std::vector<std::uint8_t>& source,
                                                 DwgVersion target,
                                                 std::vector<std::uint8_t>* out);

}
