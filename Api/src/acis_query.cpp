#include "database_impl.hpp"

#include <string>
#include <vector>

#include "dwg/core/model/entities/modeler_geometry_entity.hpp"

namespace dwg::api {

std::vector<Database::AcisPayloadInfo> Database::AcisPayloads() const {
    std::vector<Database::AcisPayloadInfo> out;
    for (const auto& e : impl_->document.Entities()) {
        const auto* m = dynamic_cast<const dwg::core::ModelerGeometryEntity*>(e.get());
        if (m == nullptr) continue;
        const auto& data = m->AcisData();
        if (!data.has_value() || data->empty()) continue;
        AcisPayloadInfo info;
        info.handle = m->HandleId();
        info.type = std::string(m->TypeName());
        info.data = *data;
        info.vertices.reserve(m->AcisVertices().size());
        for (const auto& v : m->AcisVertices()) info.vertices.push_back(Point{v.x, v.y, v.z});
        out.push_back(std::move(info));
    }
    return out;
}

}
