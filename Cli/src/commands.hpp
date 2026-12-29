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
