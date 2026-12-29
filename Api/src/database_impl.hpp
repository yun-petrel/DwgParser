#pragma once

#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "dwg/api/database.hpp"
#include "dwg/core/document.hpp"

namespace dwg::api {

class Database::Impl {
public:
    dwg::core::Document document;
    mutable std::vector<EntityInfo> entities;
    mutable std::vector<SectionInfo> sections;
    mutable bool entities_projected = false;
    mutable std::vector<FrameInfo> frames;
    mutable bool frames_projected = false;
    mutable bool sections_projected = false;
    mutable std::vector<TableObjectInfo> tables;
    mutable bool tables_projected = false;
    mutable std::vector<TableStyleInfo> table_styles;
    mutable bool table_styles_projected = false;
    mutable std::vector<BlockHeaderInfo> block_headers;
    mutable bool block_headers_projected = false;
    mutable std::vector<ArcAlignedTextInfo> arc_aligned;
    mutable bool arc_aligned_projected = false;

    std::vector<std::pair<std::size_t, std::function<void()>>> change_listeners;
    std::size_t next_listener_key = 1;
    std::uint64_t mutation_count = 0;

    void NotifyChanged() {
        ++mutation_count;
        const auto snapshot = change_listeners;
        for (const auto& [key, listener] : snapshot) listener();
    }
};

}
