#pragma once

#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::objects {

void WriteSyntheticSplineBody(io::BitWriter& w, DwgVersion version, const EditOp& op);

void WriteSyntheticHatchBody(io::BitWriter& w, DwgVersion version, const EditOp& op);

}
