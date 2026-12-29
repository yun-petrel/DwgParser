#pragma once

#include <cstdint>
#include <string>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

class Shape final : public Entity {
public:
    explicit Shape(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kShape) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kTextual;
    }

    [[nodiscard]] Vec3 Insertion() const noexcept { return insertion_; }
    void SetInsertion(const Vec3& p) {
        insertion_ = p;
        MarkModelEdited();
    }

    [[nodiscard]] double Size() const noexcept { return size_; }
    void SetSize(double v) {
        size_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double Rotation() const noexcept { return rotation_; }
    void SetRotation(double v) {
        rotation_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double WidthFactor() const noexcept { return width_factor_; }
    void SetWidthFactor(double v) {
        width_factor_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double ObliqueAngle() const noexcept { return oblique_angle_; }
    void SetObliqueAngle(double v) {
        oblique_angle_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] double Thickness() const noexcept { return thickness_; }
    void SetThickness(double v) {
        thickness_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] std::int16_t ShapeId() const noexcept { return shape_id_; }
    void SetShapeId(std::int16_t v) {
        shape_id_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] Vec3 Extrusion() const noexcept { return extrusion_; }
    void SetExtrusion(const Vec3& v) {
        extrusion_ = v;
        MarkModelEdited();
    }

    [[nodiscard]] EntityHandle StyleHandle() const noexcept { return style_handle_; }
    void SetStyleHandle(EntityHandle h) noexcept { style_handle_ = h; }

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
    Vec3 insertion_{};
    double size_ = 0.0;
    double rotation_ = 0.0;
    double width_factor_ = 1.0;
    double oblique_angle_ = 0.0;
    double thickness_ = 0.0;
    std::int16_t shape_id_ = 0;
    Vec3 extrusion_{0.0, 0.0, 1.0};
    EntityHandle style_handle_ = 0;
};

}
