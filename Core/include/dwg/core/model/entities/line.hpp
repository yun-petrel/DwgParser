#pragma once

#include <memory>

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

class Line final : public Entity {
public:
    explicit Line(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kLine) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kSegment;
    }

    [[nodiscard]] Vec3 Start() const noexcept { return start_; }
    [[nodiscard]] Vec3 End() const noexcept { return end_; }

    void SetStart(const Vec3& p) noexcept {
        start_ = p;
        MarkModelEdited();
    }
    void SetEnd(const Vec3& p) noexcept {
        end_ = p;
        MarkModelEdited();
    }

    void SetEndpoints(const Vec3& start, const Vec3& end) noexcept {
        start_ = start;
        end_ = end;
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

    [[nodiscard]] double Length() const noexcept;

    [[nodiscard]] double AngleRadians() const noexcept;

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
    Vec3 start_{};
    Vec3 end_{};
    double thickness_ = 0.0;
    Vec3 extrusion_{0.0, 0.0, 1.0};
};

}
