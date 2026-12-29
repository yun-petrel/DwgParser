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

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "dwg/api/block_expand.hpp"
#include "dwg/api/database.hpp"

namespace dwg::api {

struct BlockAttribItem;

struct GripPoint {
    int index = 0;
    Point position{};
    std::string role;
};

enum class PropertyKind {
    Text,
    Number,
    Bool,
    Enum,
};

enum class LinetypeSlot : std::uint8_t {
    ByLayer = 0,
    ByBlock = 1,
    Continuous = 2,
    Explicit = 3,
};

namespace common_slot {
inline constexpr const char* kColor = "颜色";
inline constexpr const char* kLayer = "图层";
inline constexpr const char* kLinetype = "线型";
inline constexpr const char* kLinetypeScale = "线型比例";
inline constexpr const char* kLineWeight = "线宽";
inline constexpr const char* kVisible = "可见性";

inline constexpr const char* kGroup = "常规";
}

inline constexpr double kRadiansToDegrees = 57.295779513082320876798154814105;
inline constexpr double kDegreesToRadians = 0.01745329251994329576923690768489;

struct PropertyItem {
    std::string group;
    std::string name;
    std::string value;
    bool read_only = false;

    PropertyKind kind = PropertyKind::Text;

    bool degrees = false;

    struct Choice {
        std::string value;
        std::string label;
    };
    std::vector<Choice> choices;
};

struct EditOutcome {
    bool ok = false;
    std::string message;
};

enum class PickBoxMode { kWindow, kCrossing };

struct HistoryItem {
    std::string kind;
    std::uint64_t handle = 0;
    std::string type;
    std::string description;
    std::size_t members = 1;
};

struct Transform2d {
    double a = 1.0;
    double b = 0.0;
    double c = 0.0;
    double d = 1.0;
    double tx = 0.0;
    double ty = 0.0;

    [[nodiscard]] static Transform2d Rotation(double radians, double cx = 0.0, double cy = 0.0);

    [[nodiscard]] static Transform2d Scale(double k, double cx = 0.0, double cy = 0.0);

    [[nodiscard]] static Transform2d Translation(double dx, double dy);

    [[nodiscard]] Transform2d Compose(const Transform2d& inner) const noexcept;
};

class Editor {
public:
    explicit Editor(Database& db);
    ~Editor();
    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;
    Editor(Editor&&) noexcept;
    Editor& operator=(Editor&&) noexcept;

    [[nodiscard]] std::vector<std::uint64_t> Pick(Point at, double tolerance) const;

    [[nodiscard]] std::uint64_t PickFirst(Point at, double tolerance) const;

    [[nodiscard]] std::vector<std::uint64_t> PickWorld(
        std::span<const EntityInfo> world_entities,
        std::span<const BlockXform> world_xforms, Point probe, double tolerance) const;

    [[nodiscard]] std::vector<std::uint64_t> PickWorldPlanar(
        std::span<const EntityInfo> world_entities,
        std::span<const BlockXform> world_xforms, Point probe, double tolerance) const;

    [[nodiscard]] std::vector<std::uint64_t> PickBoxWorld(
        std::span<const EntityInfo> world_entities,
        std::span<const BlockXform> world_xforms, const Bounds& box,
        PickBoxMode mode) const;

    [[nodiscard]] std::vector<PropertyItem> Properties(std::uint64_t handle) const;

    [[nodiscard]] EditOutcome SetLayer(std::uint64_t handle, std::uint64_t layer_handle);

    [[nodiscard]] EditOutcome SetLinetype(std::uint64_t handle, std::uint64_t ltype_handle);

    [[nodiscard]] EditOutcome SetLinetypeSlot(std::uint64_t handle, LinetypeSlot slot);

    [[nodiscard]] EditOutcome SetLineWeight(std::uint64_t handle, int raw_code);

    [[nodiscard]] EditOutcome SetInvisible(std::uint64_t handle, bool invisible);

    [[nodiscard]] std::string LayerName(std::uint64_t layer_handle) const;

    [[nodiscard]] std::string LinetypeName(std::uint64_t ltype_handle) const;

    [[nodiscard]] std::uint64_t FindLinetype(const std::string& name) const;

    [[nodiscard]] std::uint64_t FindLayer(const std::string& name) const;

    [[nodiscard]] std::vector<std::string> LayerNames() const;

    [[nodiscard]] std::vector<std::string> LinetypeNames() const;

    [[nodiscard]] std::vector<GripPoint> Grips(std::uint64_t handle) const;

    [[nodiscard]] EditOutcome MoveGrip(std::uint64_t handle, int grip_index, Point to);

    [[nodiscard]] EditOutcome Translate(std::uint64_t handle, double dx, double dy,
                                        double dz = 0.0);

    [[nodiscard]] EditOutcome TranslateGroup(const std::vector<std::uint64_t>& handles,
                                             double dx, double dy, double dz = 0.0);

    [[nodiscard]] EditOutcome Transform(std::uint64_t handle, const Transform2d& m);

    [[nodiscard]] EditOutcome TransformGroup(const std::vector<std::uint64_t>& handles,
                                             const Transform2d& m);

    [[nodiscard]] EditOutcome SetScalar(std::uint64_t handle, const std::string& key,
                                        double value);

    [[nodiscard]] EditOutcome SetText(std::uint64_t handle, const std::string& key,
                                      const std::string& value);

    [[nodiscard]] EditOutcome SetLwPolylineVertices(
        std::uint64_t handle, const std::vector<std::array<double, 2>>& pts,
        const std::vector<double>& bulges);

    [[nodiscard]] EditOutcome SetLwPolylineVertices(
        std::uint64_t handle, const std::vector<std::array<double, 2>>& pts,
        const std::vector<double>& bulges, const std::vector<double>& start_widths,
        const std::vector<double>& end_widths);

    [[nodiscard]] EditOutcome SetColorIndex(std::uint64_t handle, int aci);

    [[nodiscard]] EditOutcome SetColorIndexGroup(const std::vector<std::uint64_t>& handles,
                                                 int aci);

    [[nodiscard]] EditOutcome SetLineWeightGroup(const std::vector<std::uint64_t>& handles,
                                                 int raw_code);

    [[nodiscard]] EditOutcome SetInvisibleGroup(const std::vector<std::uint64_t>& handles,
                                                bool invisible);

    [[nodiscard]] EditOutcome SetLinetypeScaleGroup(const std::vector<std::uint64_t>& handles,
                                                    double scale);

    [[nodiscard]] EditOutcome SetScalarGroup(const std::vector<std::uint64_t>& handles,
                                             const std::string& key, double value);

    [[nodiscard]] EditOutcome SetTextGroup(const std::vector<std::uint64_t>& handles,
                                           const std::string& key, const std::string& value);

    [[nodiscard]] EditOutcome SetLayerGroup(const std::vector<std::uint64_t>& handles,
                                            std::uint64_t layer_handle);

    [[nodiscard]] EditOutcome SetLinetypeGroup(const std::vector<std::uint64_t>& handles,
                                               std::uint64_t ltype_handle);

    [[nodiscard]] EditOutcome SetLinetypeSlotGroup(const std::vector<std::uint64_t>& handles,
                                                   LinetypeSlot slot);

    [[nodiscard]] std::vector<std::string> CreatableTypes() const;

    [[nodiscard]] std::uint64_t Create(const std::string& type_name,
                                       std::uint64_t layer_handle = 0);

    [[nodiscard]] std::uint64_t CreateInsert(const std::string& block_name, double x,
                                             double y, double scale,
                                             double rotation_deg,
                                             std::uint64_t layer_handle = 0);

    [[nodiscard]] std::uint64_t CreateDimension(
        const std::string& dim_kind, const std::vector<std::array<double, 2>>& pts,
        double text_x, double text_y, double measurement,
        std::uint64_t layer_handle = 0);

    [[nodiscard]] std::uint64_t CreateLwPolyline(
        const std::vector<std::array<double, 2>>& pts, bool closed,
        std::uint64_t layer_handle = 0);

    [[nodiscard]] std::uint64_t CreateLwPolylineEx(
        const std::vector<std::array<double, 2>>& pts,
        const std::vector<double>& bulges, const std::vector<double>& start_widths,
        const std::vector<double>& end_widths, bool closed, double constant_width,
        std::uint64_t layer_handle = 0);

    [[nodiscard]] std::uint64_t CreateEllipse(
        double cx, double cy, double major_x, double major_y, double axis_ratio,
        std::uint64_t layer_handle = 0);

    [[nodiscard]] std::uint64_t CreateAttrib(const BlockAttribItem& spec,
                                             std::uint64_t owner);

    bool Remove(std::uint64_t handle);

    bool Undo();
    bool Redo();
    [[nodiscard]] bool CanUndo() const;
    [[nodiscard]] bool CanRedo() const;

    [[nodiscard]] int UndoDepth() const;

    [[nodiscard]] std::vector<HistoryItem> History() const;

    class Impl;

private:
    std::unique_ptr<Impl> impl_;
};

[[nodiscard]] int AciNearestFromRgb(int r, int g, int b);

}
