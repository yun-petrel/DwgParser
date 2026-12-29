#pragma once

#include <sstream>

#include "dwg/api/database.hpp"

namespace dwg_cli {

void WriteDimensionStyleKeys(std::ostringstream& os, const dwg::api::EntityInfo& e);

void WriteDimensionDisplayTextKey(std::ostringstream& os, const dwg::api::EntityInfo& e);

void WriteDimensionPointsArray(std::ostringstream& os, const dwg::api::EntityInfo& e);

}
