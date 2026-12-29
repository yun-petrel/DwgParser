#pragma once

#include "dwg/core/model/entity.hpp"

namespace dwg::core {

class BlockMarker final : public Entity {
public:
    explicit BlockMarker(EntityHandle handle = 0) noexcept
        : Entity(handle, EntityType::kBlock) {}

    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    EditStatus Translate(const Vec3& delta) override;
    [[nodiscard]] std::string Describe() const override;
};

class EndBlk final : public Entity {
public:
    explicit EndBlk(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kEndBlk) {}
    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    EditStatus Translate(const Vec3& delta) override;
    [[nodiscard]] std::string Describe() const override;
};

class SeqEnd final : public Entity {
public:
    explicit SeqEnd(EntityHandle handle = 0) noexcept : Entity(handle, EntityType::kSeqEnd) {}
    [[nodiscard]] Box3 Bounds() const override;
    [[nodiscard]] bool HitTest(const Vec3& point, double tolerance) const override;
    EditStatus Translate(const Vec3& delta) override;
    [[nodiscard]] std::string Describe() const override;
};

}
