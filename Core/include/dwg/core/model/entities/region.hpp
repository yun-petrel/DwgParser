#pragma once

#include <string>

#include "dwg/core/model/entities/modeler_geometry_entity.hpp"

namespace dwg::core {

class Region final : public ModelerGeometryEntity {
public:
    explicit Region(EntityHandle handle = 0) noexcept
        : ModelerGeometryEntity(handle, EntityType::kRegion) {}

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kArea;
    }

    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    EditStatus Translate(const Vec3& delta) override;
    [[nodiscard]] std::string Describe() const override;
};

}
