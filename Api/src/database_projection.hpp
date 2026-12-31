// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "dwg/api/database.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {
class LayerRecordObject;
class LtypeRecordObject;
class StyleRecordObject;
class DimStyleRecordObject;
class MLineStyleRecordObject;
}

namespace dwg::api {

using LtypeIndex = std::unordered_map<std::uint64_t, const dwg::core::LtypeRecordObject*>;
using LayerIndex = std::unordered_map<std::uint64_t, const dwg::core::LayerRecordObject*>;
using StyleIndex = std::unordered_map<std::uint64_t, const dwg::core::StyleRecordObject*>;
using DimStyleIndex =
    std::unordered_map<std::uint64_t, const dwg::core::DimStyleRecordObject*>;
using MLineStyleIndex =
    std::unordered_map<std::uint64_t, const dwg::core::MLineStyleRecordObject*>;

using StyleNameMap = std::unordered_map<std::uint64_t, std::string>;
struct CompanionStyleNames {
    StyleNameMap materials;
    StyleNameMap plot_styles;
    StyleNameMap visual_styles;
    StyleNameMap table_styles;
    StyleNameMap mleader_styles;
};

CompanionStyleNames CollectCompanionStyleNames(
    const std::vector<std::unique_ptr<dwg::core::Entity>>& companions);

class TableIndexCollector final : public dwg::core::EntityVisitor {
public:
    TableIndexCollector(LayerIndex& layers, LtypeIndex& ltypes, StyleIndex& styles,
                        DimStyleIndex& dim_styles, MLineStyleIndex& mline_styles) noexcept
        : layers_(layers),
          ltypes_(ltypes),
          styles_(styles),
          dim_styles_(dim_styles),
          mline_styles_(mline_styles) {}

    void Visit(const dwg::core::LayerRecordObject& r) override;
    void Visit(const dwg::core::LtypeRecordObject& r) override;
    void Visit(const dwg::core::StyleRecordObject& r) override;
    void Visit(const dwg::core::DimStyleRecordObject& r) override;
    void Visit(const dwg::core::MLineStyleRecordObject& r) override;

private:
    LayerIndex& layers_;
    LtypeIndex& ltypes_;
    StyleIndex& styles_;
    DimStyleIndex& dim_styles_;
    MLineStyleIndex& mline_styles_;
};

class EntityInfoBuilder final : public dwg::core::EntityVisitor {
public:
    EntityInfoBuilder(const LayerIndex& layers, const LtypeIndex& ltypes,
                      const StyleIndex& styles, const DimStyleIndex& dim_styles,
                      const MLineStyleIndex& mline_styles,
                      const CompanionStyleNames& companion_names, double global_scale,
                      const std::unordered_map<std::uint64_t, double>& mleader_style_arrows,
                      const std::unordered_map<std::uint64_t, std::string>& block_names,
                      std::uint64_t model_space_handle = 0, std::uint64_t paper_space_handle = 0,
                      std::uint64_t current_dimstyle_handle = 0,
                      std::uint64_t material_global_handle = 0,
                      std::uint64_t material_by_block_handle = 0)
        : layers_(layers),
          ltypes_(ltypes),
          styles_(styles),
          dim_styles_(dim_styles),
          mline_styles_(mline_styles),
          companion_names_(companion_names),
          global_scale_(global_scale),
          mleader_style_arrows_(mleader_style_arrows),
          block_names_(block_names),
          model_space_handle_(model_space_handle),
          paper_space_handle_(paper_space_handle),
          current_dimstyle_handle_(current_dimstyle_handle),
          material_global_handle_(material_global_handle),
          material_by_block_handle_(material_by_block_handle) {}

    EntityInfo Build(const dwg::core::Entity& e);

    void Visit(const dwg::core::Line& v) override;
    void Visit(const dwg::core::Circle& v) override;
    void Visit(const dwg::core::Arc& v) override;
    void Visit(const dwg::core::Ellipse& v) override;
    void Visit(const dwg::core::Point& v) override;
    void Visit(const dwg::core::LwPolyline& v) override;
    void Visit(const dwg::core::Polyline2d& v) override;
    void Visit(const dwg::core::Polyline3d& v) override;
    void Visit(const dwg::core::Vertex2d& v) override;
    void Visit(const dwg::core::Vertex3d& v) override;
    void Visit(const dwg::core::Spline& v) override;
    void Visit(const dwg::core::MLine& v) override;
    void Visit(const dwg::core::SolidBase& v) override;
    void Visit(const dwg::core::Face3d& v) override;
    void Visit(const dwg::core::InfiniteLineBase& v) override;
    void Visit(const dwg::core::ModelerGeometryEntity& v) override;
    void Visit(const dwg::core::Mesh& v) override;

    void Visit(const dwg::core::Shape& v) override;
    void Visit(const dwg::core::TextBase& v) override;
    void Visit(const dwg::core::Text& v) override;
    void Visit(const dwg::core::MText& v) override;
    void Visit(const dwg::core::MLeader& v) override;
    void Visit(const dwg::core::Leader& v) override;
    void Visit(const dwg::core::Tolerance& v) override;
    void Visit(const dwg::core::DimensionBase& v) override;

    void Visit(const dwg::core::Insert& v) override;
    void Visit(const dwg::core::Viewport& v) override;
    void Visit(const dwg::core::Hatch& v) override;
    void Visit(const dwg::core::Table& v) override;
    void Visit(const dwg::core::Wipeout& v) override;

private:

    void FillTextStyleHandle(std::uint64_t style_handle);

    void FillStyleFonts(std::uint64_t style_handle);

    void FillStyleFontsInto(std::uint64_t style_handle, std::string& main_font,
                            std::string& big_font);

    EntityInfo info_;
    const LayerIndex& layers_;
    const LtypeIndex& ltypes_;
    const StyleIndex& styles_;
    const DimStyleIndex& dim_styles_;
    const MLineStyleIndex& mline_styles_;
    const CompanionStyleNames& companion_names_;
    double global_scale_;

    const std::unordered_map<std::uint64_t, double>& mleader_style_arrows_;

    const std::unordered_map<std::uint64_t, std::string>& block_names_;

    std::uint64_t model_space_handle_ = 0;
    std::uint64_t paper_space_handle_ = 0;

    std::uint64_t current_dimstyle_handle_ = 0;

    std::uint64_t material_global_handle_ = 0;
    std::uint64_t material_by_block_handle_ = 0;
};

class TableObjectInfoBuilder final : public dwg::core::EntityVisitor {
public:
    std::optional<TableObjectInfo> Build(const dwg::core::Entity& obj);

    void Visit(const dwg::core::SymbolTableControlObject& v) override;
    void Visit(const dwg::core::LayerRecordObject& v) override;
    void Visit(const dwg::core::BlockHeaderObject& v) override;
    void Visit(const dwg::core::LtypeRecordObject& v) override;
    void Visit(const dwg::core::StyleRecordObject& v) override;
    void Visit(const dwg::core::DimStyleRecordObject& v) override;
    void Visit(const dwg::core::LayoutRecordObject& v) override;
    void Visit(const dwg::core::VportRecordObject& v) override;
    void Visit(const dwg::core::AppidRecordObject& v) override;
    void Visit(const dwg::core::MLineStyleRecordObject& v) override;

private:
    bool matched_ = false;
    TableObjectInfo info_;
};

class BlockHeaderInfoBuilder final : public dwg::core::EntityVisitor {
public:
    std::optional<BlockHeaderInfo> Build(const dwg::core::Entity& obj);

    void Visit(const dwg::core::BlockHeaderObject& v) override;

private:
    bool matched_ = false;
    BlockHeaderInfo info_;
};

}
