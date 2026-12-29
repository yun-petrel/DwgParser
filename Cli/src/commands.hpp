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

#include <sstream>
#include <string>
#include <vector>

#include "args.hpp"
#include "dwg/api/database.hpp"

namespace dwg::api {
class Database;
}

namespace dwg_cli {

int RunInfo(const Invocation& inv);

void PrintInfoOf(const dwg::api::Database& db);

int RunSpaceSummary(const Invocation& inv);

int RunInfoWithSpaceSummary(const Invocation& inv);

int RunEntities(const Invocation& inv);

int RunObjects(const Invocation& inv);

int RunJson(const Invocation& inv);

[[nodiscard]] bool WriteJsonFile(const dwg::api::Database& db, const std::string& path);

int RunQueryMulti(const Invocation& inv);

int RunFieldize(const Invocation& inv);
int RunCensus(const Invocation& inv);

void PrintEntitiesOf(const dwg::api::Database& db);

int RunInspect(const Invocation& inv);

int RunSvg(const Invocation& inv);

int RunPng(const Invocation& inv);

int RunPngLayered(const Invocation& inv);

int RunSvgLayered(const Invocation& inv);

int RunPdf(const Invocation& inv);

int RunPdfLayered(const Invocation& inv);

int RunPngLayout(const Invocation& inv);
int RunPdfLayout(const Invocation& inv);

int RunWrite(const Invocation& inv);

int RunTypes(const Invocation& inv);

int RunDiagnostics(const Invocation& inv);

int RunTables(const Invocation& inv);

int RunVars(const Invocation& inv);

int RunStrings(const Invocation& inv);

int RunClasses(const Invocation& inv);

int RunPreview(const Invocation& inv);

int RunAcis(const Invocation& inv);

int RunEedAudit(const Invocation& inv);

[[nodiscard]] std::string BuildTypeCountsJson(const dwg::api::Database& db);

[[nodiscard]] std::vector<int> ParseColorWhitelist(const Invocation& inv);

[[nodiscard]] std::string JsonNumber(double v);

[[nodiscard]] std::string JsonEscape(const std::string& s);

void WriteEntitiesJson(std::ostringstream& os,
                       const std::vector<dwg::api::EntityInfo>& entities);

void WriteEntityJson(std::ostringstream& os, const dwg::api::EntityInfo& e);

void WriteArcAlignedEntitiesJson(std::ostringstream& os,
                                 const std::vector<dwg::api::Database::ArcAlignedTextInfo>& captures,
                                 bool has_preceding);

}
