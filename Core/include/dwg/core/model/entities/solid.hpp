#pragma once

#include <array>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

class SolidBase : public Entity {
public:

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kArea;
    }

    SolidBase(EntityHandle handle, EntityType type) noexcept : Entity(handle, type) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] const std::array<Vec2, 4>& Corners() const noexcept { return corners_; }

    void SetCorners(const std::array<Vec2, 4>& cs) {
        corners_ = cs;
        MarkModelEdited();
    }

    [[nodiscard]] double Elevation() const noexcept { return elevation_; }
    void SetElevation(double v) {
        elevation_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double Thickness() const noexcept { return thickness_; }
    void SetThickness(double v) {
        thickness_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 Extrusion() const noexcept { return extrusion_; }
    void SetExtrusion(const Vec3& v) {
        extrusion_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    [[nodiscard]] std::vector<Grip> Grips() const override;
    EditStatus MoveGrip(std::uint32_t index, const Vec3& to) override;
    EditStatus Translate(const Vec3& delta) override;
    EditStatus Transform(const Matrix2d& m) override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;
    EditStatus Apply(const edit::EditCommand& command) override;

protected:
    std::array<Vec2, 4> corners_{};
    double elevation_ = 0.0;
    double thickness_ = 0.0;
    Vec3 extrusion_{0.0, 0.0, 1.0};
};

class Solid final : public SolidBase {
public:
    explicit Solid(EntityHandle handle = 0) noexcept : SolidBase(handle, EntityType::kSolid) {}
    [[nodiscard]] std::string Describe() const override;
};

class Trace final : public SolidBase {
public:
    explicit Trace(EntityHandle handle = 0) noexcept : SolidBase(handle, EntityType::kTrace) {}
    [[nodiscard]] std::string Describe() const override;
};

}
