#include "dwg/core/model/entities/block_markers.hpp"

#include <iomanip>
#include <sstream>

namespace dwg::core {

#define DWG_MARKER_IMPLS(CLASS)                                                          \
    Box3 CLASS::Bounds() const { return Box3{}; }                                        \
    bool CLASS::HitTest(const Vec3& , double ) const { return false; } \
    EditStatus CLASS::Translate(const Vec3& ) {                                 \
        return EditStatus::Fail(#CLASS " 是结构标记伪实体，无几何可平移");                 \
    }

DWG_MARKER_IMPLS(BlockMarker)
DWG_MARKER_IMPLS(EndBlk)
DWG_MARKER_IMPLS(SeqEnd)

std::string BlockMarker::Describe() const {
    std::ostringstream os;
    os << "Block h=0x" << std::hex << std::uppercase << HandleId();
    return os.str();
}

std::string EndBlk::Describe() const {
    std::ostringstream os;
    os << "EndBlk h=0x" << std::hex << std::uppercase << HandleId();
    return os.str();
}

std::string SeqEnd::Describe() const {
    std::ostringstream os;
    os << "SeqEnd h=0x" << std::hex << std::uppercase << HandleId();
    return os.str();
}

}
