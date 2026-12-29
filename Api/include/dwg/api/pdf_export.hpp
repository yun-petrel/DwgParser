#pragma once

#include <string>

#include "dwg/api/database.hpp"
#include "dwg/api/svg_export.hpp"

namespace dwg::api {

bool WritePdfFile(const Database& db, const std::string& path, SvgRenderStats* stats,
                  bool dark = false);

[[nodiscard]] std::string RenderPdfLayoutPage(const Database& db,
                                              SvgRenderStats* stats = nullptr,
                                              bool dark = false,
                                              const PngLayerFilter* filter = nullptr);

[[nodiscard]] std::string RenderPdfLayoutPage(std::span<const EntityInfo> entities,
                                              std::span<const BlockHeaderInfo> blocks,
                                              SvgRenderStats* stats = nullptr,
                                              bool dark = false);

bool WritePdfLayoutPageFile(const Database& db, const std::string& path,
                            SvgRenderStats* stats = nullptr, bool dark = false,
                            const PngLayerFilter* filter = nullptr);
bool WritePdfLayeredFile(const Database& db, const std::string& path,
                         const PngLayerFilter& filter, SvgRenderStats* stats,
                         bool dark = false);

}
