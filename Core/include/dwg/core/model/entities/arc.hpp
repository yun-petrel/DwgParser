#pragma once

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

class Arc final : public Entity {
public:
    explicit Arc(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kArc) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kCircular;
    }
    [[nodiscard]] Vec3 Center() const noexcept { return center_; }
    [[nodiscard]] double Radius() const noexcept { return radius_; }

    [[nodiscard]] double StartAngle() const noexcept { return start_angle_; }

    [[nodiscard]] double EndAngle() const noexcept { return end_angle_; }

    void SetCenter(const Vec3& c) noexcept {
        center_ = c;
        MarkModelEdited();
    }
    void SetRadius(double r) noexcept {
        radius_ = r;
        MarkModelEdited();
    }
    void SetAngles(double start, double end) noexcept {
        start_angle_ = start;
        end_angle_ = end;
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

    [[nodiscard]] double SweepAngle() const noexcept;

    [[nodiscard]] double ArcLength() const noexcept;

    [[nodiscard]] Vec3 StartPoint() const noexcept;
    [[nodiscard]] Vec3 EndPoint() const noexcept;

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
    double start_angle_ = 0.0;
    double end_angle_ = 0.0;
    double thickness_ = 0.0;
    Vec3 extrusion_{0.0, 0.0, 1.0};
};

}
