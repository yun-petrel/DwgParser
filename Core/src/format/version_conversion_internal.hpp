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

#include <set>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/build_sections.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/header_vars.hpp"
#include "dwg/core/format/version_conversion.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/objects/modeler_geometry_codec.hpp"
#include "dwg/core/objects/named_object_reencoder.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::version_conversion_detail {

struct Canonical {
    DwgVersion source = DwgVersion::kUnknown;
    std::vector<std::uint8_t> plain_header;
    std::vector<std::uint8_t> second_header;
    std::vector<format::BuildSection> sections;
    std::vector<std::uint8_t> objects;
    std::vector<std::uint8_t> handles;
    std::vector<std::pair<std::uint64_t, std::uint32_t>> handle_pairs;

    std::uint16_t legacy_codepage = 0;

    std::vector<std::uint8_t> source_bytes;

    std::uint64_t preview_page_address = 0;
};

struct R2000VxPlan {
    std::uint64_t control_handle = 0;
    std::vector<std::uint64_t> paper_viewports;
    std::vector<std::uint64_t> record_handles;
    std::vector<std::uint64_t> all_viewports;
    std::map<std::uint64_t, std::uint64_t> viewport_to_record;

    std::uint64_t layer_zero_handle = 0;

    [[nodiscard]] bool active() const noexcept { return control_handle != 0; }

    [[nodiscard]] std::uint64_t LastHandle() const noexcept {
        return control_handle + record_handles.size();
    }
};

[[nodiscard]] R2000VxPlan BuildR2000VxPlan(const Canonical& doc, Diagnostics& diags);

void SynthesizeR2000VxHeaderVars(const Canonical& doc, const R2000VxPlan* vx_plan,
                                 format::HvBag& bag, ConvertStats& stats);

[[nodiscard]] std::vector<std::uint8_t> BuildR2000VxControlFrame(std::uint64_t control_handle);

[[nodiscard]] std::vector<std::uint8_t> BuildR2000VxRecordFrame(std::uint64_t own,
                                                                std::uint64_t control,
                                                                std::uint64_t viewport,
                                                                std::uint64_t prev);

void AppendR2000VxObjects(std::vector<std::uint8_t>* out,
                          std::vector<std::pair<std::uint64_t, std::uint32_t>>* pairs,
                          const R2000VxPlan& plan, ConvertStats& stats);

[[nodiscard]] bool BuildR2007Target(const Canonical& doc, DwgVersion target,
                                    ConvertStats& stats, std::vector<std::uint8_t>* out,
                                    Diagnostics& diags);

std::int16_t ReadFrameTypeCode(std::span<const std::uint8_t> frame, DwgVersion version);

std::size_t ComputeSourceFrameEnd(std::span<const std::uint8_t> objects, DwgVersion source,
                                  std::size_t ms_start);

std::set<std::uint64_t> LoadDropHandlesFromEnv();

objects::LtypeTableOrder BuildLtypeOrder(
    std::span<const std::uint8_t> data,
    const std::vector<std::pair<std::uint64_t, std::uint32_t>>& handle_map, DwgVersion source,
    Diagnostics& diags);

objects::EntityChainStampMap BuildR2000EntityChains(
    std::span<const std::uint8_t> objects,
    const std::vector<std::pair<std::uint64_t, std::uint32_t>>& handle_pairs,
    DwgVersion source, Diagnostics& diags);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildArcTextProxy(
    std::span<const std::uint8_t> source_frame, DwgVersion source, DwgVersion target,
    std::int16_t raw_type_code, const format::ClassTable* classes, std::string* why,
    std::string* note);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildAc1021CustomObjectProxy(
    std::span<const std::uint8_t> source_frame, DwgVersion source, DwgVersion target,
    std::int16_t raw_t, const format::ClassTable& classes, std::uint64_t handle,
    std::int16_t proxy_type, std::string* why);

void TraceHandleTypeCode(std::uint64_t handle, std::int16_t raw_t,
                         const format::ClassTable& classes);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> LoadInjectedFrame(std::uint64_t handle);

[[nodiscard]] bool TryCarryCustomObject(
    std::span<const std::uint8_t> objects, std::size_t ms_start, std::size_t src_end,
    std::int16_t raw_t, std::uint64_t handle, bool mapped, std::vector<std::uint8_t>& out,
    std::vector<std::pair<std::uint64_t, std::uint32_t>>& new_pairs, Diagnostics& diags);

[[nodiscard]] bool RebuildAndRecordProxy499(
    std::span<const std::uint8_t> objects, std::size_t ms_start, DwgVersion source,
    DwgVersion target, std::uint64_t handle, Diagnostics& diags,
    std::map<std::uint64_t, std::pair<std::int16_t, std::uint32_t>>& replace499);

[[nodiscard]] bool FrameDroppedByDebugHook(std::span<const std::uint8_t> objects,
                                           std::size_t ms_start, std::size_t frame_index,
                                           DwgVersion source, std::uint64_t handle,
                                           Diagnostics& diags);

struct PrecheckFrameRef {
    std::uint64_t handle = 0;
    std::uint32_t offset = 0;
};

[[nodiscard]] bool InlineAcisPayloadsForDowngrade(
    std::span<const format::BuildSection> sections, std::span<const std::uint8_t> objects,
    DwgVersion source, DwgVersion target, const std::vector<PrecheckFrameRef>& order,
    objects::AcisPayloadMap* payloads_out, Diagnostics& diags);

[[nodiscard]] bool PrecheckCustomObjectsForR2013Target(
    std::span<const std::uint8_t> objects, DwgVersion source, DwgVersion target,
    const std::vector<PrecheckFrameRef>& order, const format::ClassTable& classes,
    bool proxy_experiment, bool carry_experiment, Diagnostics& diags);

[[nodiscard]] bool RebuildProxy499Frame(std::span<const std::uint8_t> objects,
                                        std::span<const std::uint8_t> frame_span,
                                        std::size_t ms_start, DwgVersion source,
                                        DwgVersion target, std::uint64_t handle,
                                        Diagnostics& diags, std::int16_t* class_id_out,
                                        std::uint32_t* version_out, std::string* why);

bool ReencodeObjectStream(Canonical& doc, DwgVersion target,
                          const std::map<std::int16_t, std::int16_t>& class_rekey,
                          const format::ClassTable& classes, ConvertStats& stats,
                          Diagnostics& diags, const R2000VxPlan* vx_plan = nullptr);

struct FrameAccountInput {
    int reencoded = 0;
    int carried = 0;
    int rejected = 0;
    int named_reencoded = 0;
    int named_loss = 0;
    int rescan_reencoded = 0;
    int rescan_carried = 0;
    int proxy_built = 0;
    int class_rekeyed = 0;
    std::size_t frame_count = 0;
    std::map<std::int16_t, int> cross_family_carried;
};

[[nodiscard]] bool FinalizeFrameAccount(const FrameAccountInput& in, DwgVersion source,
                                        DwgVersion target, ConvertStats& stats,
                                        Diagnostics& diags,
                                        const format::ClassTable& classes);

std::vector<format::ClassRecord> ExtractClassRecords(const Canonical& doc);

std::map<std::int16_t, std::int16_t> BuildClassRekeyMap(
    const std::vector<format::ClassRecord>& records, DwgVersion source, DwgVersion target);

void ReencodeClassesSection(Canonical& doc, DwgVersion target,
                            std::vector<format::ClassRecord> records,
                            ConvertStats& stats);

bool PatchHeaderSection(Canonical& doc, DwgVersion target, ConvertStats& stats,
                        Diagnostics& diags, const R2000VxPlan* vx_plan);
void PatchTemplateSection(Canonical& doc, DwgVersion target, ConvertStats& stats);

struct R2013PruneCounts {
    int appid = 0;
    int dict = 0;
    int xrecord = 0;
    [[nodiscard]] int Total() const noexcept { return appid + dict + xrecord; }
};

bool BuildR2013PruneSet(std::span<const std::uint8_t> source, DwgVersion target,
                        std::set<std::uint64_t>* out, std::vector<std::string>* notes,
                        R2013PruneCounts* counts = nullptr);

void AddR2013PruneToDropSet(const Canonical& doc, DwgVersion target,
                            std::set<std::uint64_t>* drop, Diagnostics& diags,
                            R2013PruneCounts* counts = nullptr);

std::string BuildCrossFamilyRefusalMessage(
    const std::map<std::int16_t, int>& carried_by_type,
    const std::map<std::int16_t, std::vector<std::uint64_t>>& handles_by_type,
    DwgVersion source, DwgVersion target, const format::ClassTable& classes,
    int* total_out);

}
