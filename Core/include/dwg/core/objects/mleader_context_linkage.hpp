#pragma once

#include <cstdint>
#include <string>

#include "dwg/core/model/matrix2d.hpp"

namespace dwg::core {

class Document;
struct MLeaderObjectContextDataCapture;

struct MLeaderContextResolution {

    MLeaderObjectContextDataCapture* context = nullptr;
    std::uint64_t context_handle = 0;
    std::string why;
};

[[nodiscard]] MLeaderContextResolution ResolveMLeaderContextData(const Document& doc,
                                                                 std::uint64_t mleader_handle);

[[nodiscard]] MLeaderContextResolution ResolveMLeaderContextData(Document& doc,
                                                                 std::uint64_t mleader_handle);

bool ApplyMLeaderTransformWithExternalContext(Document& doc, std::uint64_t mleader_handle,
                                              const Matrix2d& m, std::string* why = nullptr);

}
