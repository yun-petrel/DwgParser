#pragma once

#include "dwg/core/model/entity.hpp"
#include "dwg/core/model/entity_visitor.hpp"

namespace dwg::core {

class Polyline3d final : public Entity {
public:
    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kPointRun;
    }

    explicit Polyline3d(EntityHandle handle = 0) noexcept
        : Entity(handle, EntityType::kPolyline3d) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] std::uint8_t Flag() const noexcept { return flag_; }
    void SetFlag(std::uint8_t v) noexcept { flag_ = v; }

    [[nodiscard]] std::uint8_t CurveType() const noexcept { return curve_type_; }
    void SetCurveType(std::uint8_t v) noexcept { curve_type_ = v; }

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    EditStatus Translate(const Vec3& delta) override;
    EditStatus Apply(const edit::EditCommand& command) override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;
    [[nodiscard]] std::string Describe() const override;

private:
    std::uint8_t flag_ = 0;
    std::uint8_t curve_type_ = 0;
};

class Vertex3d final : public Entity {
public:
    [[nodiscard]] GeometryKind GeometryKindOf() const noexcept override {
        return GeometryKind::kPointRun;
    }

    explicit Vertex3d(EntityHandle handle = 0) noexcept
        : Entity(handle, EntityType::kVertex3d) {}
    void Accept(EntityVisitor& visitor) const override { visitor.Visit(*this); }
    using Entity::Accept;

    [[nodiscard]] Vec3 Position() const noexcept { return position_; }
    void SetPosition(const Vec3& p) {
        position_ = p;
        MarkModelEdited();
    }

    [[nodiscard]] std::uint8_t Flag() const noexcept { return flag_; }
    void SetFlag(std::uint8_t v) noexcept { flag_ = v; }

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    [[nodiscard]] std::vector<Grip> Grips() const override;
    EditStatus MoveGrip(std::uint32_t index, const Vec3& to) override;
    EditStatus Translate(const Vec3& delta) override;
    EditStatus Apply(const edit::EditCommand& command) override;
    [[nodiscard]] std::vector<edit::PropertyRow> CustomProperties() const override;
    [[nodiscard]] std::string Describe() const override;

private:
    Vec3 position_{};
    std::uint8_t flag_ = 0;
};

}
