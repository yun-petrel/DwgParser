#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "dwg/api/database.hpp"

namespace dwg::api {

[[nodiscard]] const EntityInfo* FindDimBlockText(std::uint64_t dim_block_handle,
                                                 std::span<const EntityInfo> entities,
                                                 std::span<const BlockHeaderInfo> blocks);

void ApplyDimBlockText(EntityInfo& dim, const EntityInfo& mtext,
                       bool display_text_only = false);

std::vector<EntityInfo> WithDimBlockTexts(std::span<const EntityInfo> entities,
                                          std::span<const BlockHeaderInfo> blocks);

void FillAngularDimBlockTexts(std::span<EntityInfo> entities,
                              std::span<const BlockHeaderInfo> blocks);

}
