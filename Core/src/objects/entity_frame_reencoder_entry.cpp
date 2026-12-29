#include "dwg/core/objects/entity_frame_reencoder.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "entity_frame_reencoder_entry_internal.hpp"

namespace dwg::core::objects {

std::optional<ReencodedFrame> ReencodeEntityFrame(std::span<const std::uint8_t> data,
                                                  std::size_t ms_start, DwgVersion version,
                                                  Diagnostics& diags,
                                                  const GeometryEditMap* edits,
                                                  const format::ClassTable* classes,
                                                  bool allow_resize,
                                                  const format::TargetShape* dst) {
    return detail::ReencodeEntityFrameImpl(data, ms_start, version, version, diags, edits,
                                           classes, allow_resize, dst, 0,
                                           nullptr,
                                           nullptr,
                                           nullptr);
}

std::optional<ReencodedFrame> ReencodeEntityFrameTo(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion source_version,
    DwgVersion target_version, Diagnostics& diags, const GeometryEditMap* edits,
    const format::ClassTable* classes, std::uint16_t legacy_codepage,
    const std::map<std::uint64_t, std::vector<std::uint8_t>>* acis_payloads,
    const EntityChainStampMap* chain_stamps, const ViewportVxStampMap* vx_stamps) {

    return detail::ReencodeEntityFrameImpl(
        data, ms_start, source_version, target_version, diags, edits, classes,
        source_version != target_version, nullptr, legacy_codepage,
        acis_payloads, chain_stamps, vx_stamps);
}

}
