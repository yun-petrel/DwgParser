#pragma once

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

class Ellipse final : public Entity {
public:
    explicit Ellipse(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kEllipse) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kCircular;
    }

    [[nodiscard]] Vec2 Center() const noexcept { return center_; }
    void SetCenter(const Vec2& p) {
        center_ = p;
        MarkModelEdited();
    }

    [[nodiscard]] double Elevation() const noexcept { return elevation_; }
    void SetElevation(double v) {
        elevation_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 MajorAxis() const noexcept { return major_axis_; }
    void SetMajorAxis(const Vec3& v) {
        major_axis_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 Extrusion() const noexcept { return extrusion_; }
    void SetExtrusion(const Vec3& v) {
        extrusion_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double AxisRatio() const noexcept { return axis_ratio_; }
    void SetAxisRatio(double v) {
        axis_ratio_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double StartAngle() const noexcept { return start_angle_; }
    void SetStartAngle(double v) {
        start_angle_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double EndAngle() const noexcept { return end_angle_; }
    void SetEndAngle(double v) {
        end_angle_ = v;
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
    [[nodiscard]] std::string Describe() const override;

private:
    Vec2 center_{};
    double elevation_ = 0.0;
    Vec3 major_axis_{};
    Vec3 extrusion_{0.0, 0.0, 1.0};
    double axis_ratio_ = 1.0;
    double start_angle_ = 0.0;
    double end_angle_ = 0.0;
};

}
