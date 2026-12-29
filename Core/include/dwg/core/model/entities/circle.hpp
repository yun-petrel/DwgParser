#pragma once

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

class Circle final : public Entity {
public:
    explicit Circle(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kCircle) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kCircular;
    }
    [[nodiscard]] Vec3 Center() const noexcept { return center_; }
    [[nodiscard]] double Radius() const noexcept { return radius_; }

    void SetCenter(const Vec3& c) noexcept {
        center_ = c;
        MarkModelEdited();
    }
    void SetRadius(double r) noexcept {
        radius_ = r;
        MarkModelEdited();
    }
    void SetCenterRadius(const Vec3& c, double r) noexcept {
        center_ = c;
        radius_ = r;
        MarkModelEdited();
    }

    [[nodiscard]] double Thickness() const noexcept { return thickness_; }
    void SetThickness(double v) noexcept {
        thickness_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 Extrusion() const noexcept { return extrusion_; }
    void SetExtrusion(const Vec3& v) noexcept {
        extrusion_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double Diameter() const noexcept { return radius_ * 2.0; }
    [[nodiscard]] double Circumference() const noexcept;
    [[nodiscard]] double Area() const noexcept;

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    [[nodiscard]] std::vector<Grip> Grips() const override;
    EditStatus MoveGrip(std::uint32_t index, const Vec3& to) override;
    EditStatus Translate(const Vec3& delta) override;
    EditStatus Transform(const Matrix2d& m) override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;
    EditStatus Apply(const edit::EditCommand& command) override;

    [[nodiscard]] std::string Describe() const override;

private:
    Vec3 center_{};
    double radius_ = 0.0;
    double thickness_ = 0.0;
    Vec3 extrusion_{0.0, 0.0, 1.0};
};

}
