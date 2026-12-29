// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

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
