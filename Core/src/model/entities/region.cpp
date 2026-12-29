#include "dwg/core/model/entities/region.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace dwg::core {

bool Region::HitTest(const Vec3& point, const double tolerance) const {

    if (!(tolerance >= 0.0) || !std::isfinite(tolerance)) return false;

    return Bounds().Contains(point, tolerance);
}

EditStatus Region::Translate(const Vec3& delta) {
    TranslateGeometry(delta);
    return EditStatus::Success();
}

std::string Region::Describe() const {
    std::ostringstream os;
    os << "Region h=0x" << std::hex << std::uppercase << HandleId() << std::dec;
    if (!GeometryCaptured()) {
        os << " (acis 未解，几何区原样搬运)";
        return os.str();
    }
    if (AcisEmpty()) {
        os << " (acis_empty)";
    } else if (AcisVersion() == 1) {
        os << " (SAT v1, " << SatBlockSizes().size() << " 块)";
    } else if (AcisVersion() == 2) {
        os << " (SAB v2, " << SabBytes().size() << "B)";
    }
    if (!AcisVertices().empty()) os << " verts=" << AcisVertices().size();
    return os.str();
}

}
