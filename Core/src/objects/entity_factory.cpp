#include "dwg/core/objects/entity_factory.hpp"

#include <algorithm>

namespace dwg::core::objects {

EntityFactory& EntityFactory::Instance() {
    static EntityFactory instance;

    EnsureBuiltinEntitiesRegistered(instance);
    return instance;
}

bool EntityFactory::Register(EntityType type, std::string_view display_name,
                             std::function<std::unique_ptr<Entity>(EntityHandle)> create) {
    const bool fresh = registry_.find(type) == registry_.end();
    registry_[type] = EntityDescriptor{type, display_name, std::move(create)};
    return fresh;
}

std::unique_ptr<Entity> EntityFactory::Create(EntityType type, EntityHandle handle) const {
    const auto it = registry_.find(type);
    if (it == registry_.end() || !it->second.create) return nullptr;
    return it->second.create(handle);
}

std::vector<EntityDescriptor> EntityFactory::Registered() const {

    std::vector<EntityDescriptor> out;
    out.reserve(registry_.size());
    for (const auto& [type, desc] : registry_) out.push_back(desc);
    return out;
}

bool EntityFactory::Has(EntityType type) const { return registry_.find(type) != registry_.end(); }

std::string_view EntityFactory::DisplayName(EntityType type) const {
    const auto it = registry_.find(type);
    return it == registry_.end() ? std::string_view{"Unknown"} : it->second.display_name;
}

}
