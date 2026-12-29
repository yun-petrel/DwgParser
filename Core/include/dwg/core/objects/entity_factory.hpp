#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/core/model/entity.hpp"

namespace dwg::core::objects {

struct CreateParams {
    EntityHandle handle = 0;

    Vec3 position{};
    double scale = 0.0;
};

struct EntityDescriptor {
    EntityType type = EntityType::kUnknown;
    std::string_view display_name;

    std::function<std::unique_ptr<Entity>(EntityHandle)> create;
};

class EntityFactory {
public:
    static EntityFactory& Instance();

    bool Register(EntityType type, std::string_view display_name,
                  std::function<std::unique_ptr<Entity>(EntityHandle)> create);

    [[nodiscard]] std::unique_ptr<Entity> Create(EntityType type, EntityHandle handle) const;

    [[nodiscard]] std::vector<EntityDescriptor> Registered() const;

    [[nodiscard]] bool Has(EntityType type) const;

    [[nodiscard]] std::string_view DisplayName(EntityType type) const;

private:
    EntityFactory() = default;
    std::map<EntityType, EntityDescriptor> registry_;
};

void EnsureBuiltinEntitiesRegistered(EntityFactory& factory);

}
