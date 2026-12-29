#pragma once

#include <string>

#include "dwg/core/model/entities/modeler_geometry_entity.hpp"

namespace dwg::core {

class Solid3d final : public ModelerGeometryEntity {
public:
    explicit Solid3d(EntityHandle handle = 0) noexcept
        : ModelerGeometryEntity(handle, EntityType::kSolid3d) {
        MarkSolidFamily();
    }

    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    EditStatus Translate(const Vec3& delta) override;
    [[nodiscard]] std::string Describe() const override;
};

}
