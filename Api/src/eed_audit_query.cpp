#include "database_impl.hpp"

#include <string>
#include <vector>

#include "dwg/core/objects/eed_audit.hpp"

namespace dwg::api {

Database::EedAuditInfo Database::EedAudit() const {
    const auto core =
        dwg::core::objects::EedAuditOf(impl_->document.ObjectData(), impl_->document);

    EedAuditInfo out;
    out.sliced = core.sliced;
    out.chunks = core.chunks;
    out.unregistered = core.unregistered;
    out.abandon = core.abandon;
    out.col_mtext = core.col_mtext;
    out.col_chunks = core.col_chunks;
    out.bb01 = core.bb01;
    out.bb00 = core.bb00;
    out.bb_signed_trap = core.bb_signed_trap;
    out.col_handles = core.col_handles;
    out.abandon_lines = core.abandon_lines;
    out.objects_seen = impl_->document.ObjectsSeen();
    out.objects_decoded = impl_->document.ObjectsDecoded();
    out.object_errors = impl_->document.ObjectErrors();
    out.records = static_cast<int>(impl_->document.Frames().size());
    out.version = std::string(impl_->document.Signature());
    return out;
}

}
