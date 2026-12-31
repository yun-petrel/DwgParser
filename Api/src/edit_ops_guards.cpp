#include "edit_ops_guards.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/document.hpp"
#include "dwg/core/format/r2004_writer.hpp"
#include "dwg/core/format/r2007_writer.hpp"
#include "dwg/core/format/r2010_writer.hpp"
#include "dwg/core/format/r2013_writer.hpp"
#include "dwg/core/format/r2018_writer.hpp"
#include "dwg/core/objects/edit_ops.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "edit_ops_apply_internal.hpp"

namespace dwg::api {

std::string VerifyProductFamilies(const GuardInput& in, const GuardPlans& plans,
                                  const std::vector<std::uint8_t>& built) {
    const std::string& out_path = in.out_path;

    if (plans.has_transplant) {
        auto product = core::Document::LoadFromBytes(out_path, built);
        const std::string verify_why =
            edit_ops_detail::VerifyTransplantProduct(product, *plans.transplant);
        if (!verify_why.empty()) return verify_why;
    }

    if (plans.clone != nullptr && !plans.clone->empty()) {
        auto product = core::Document::LoadFromBytes(out_path, built);
        for (const auto& p : *plans.clone) {
            const std::string verify_why = edit_ops_detail::VerifyCloneProduct(product, p);
            if (!verify_why.empty()) return verify_why;
        }
    }

    if (plans.shrink != nullptr && !plans.shrink->empty()) {
        auto product = core::Document::LoadFromBytes(out_path, built);
        const std::string verify_why = edit_ops_detail::VerifyTableRowShrinkProduct(
            product, built, in.version, *plans.shrink);
        if (!verify_why.empty()) return verify_why;
    }

    if (plans.remove != nullptr && !plans.remove->empty()) {
        auto product = core::Document::LoadFromBytes(out_path, built);
        const std::string verify_why = edit_ops_detail::VerifyTableRowRemoveProduct(
            product, built, in.version, *plans.remove);
        if (!verify_why.empty()) return verify_why;
    }

    return {};
}

std::string ApplyLayoutAndViewFitStages(const GuardInput& in, const GuardPlans& plans,
                                        std::optional<std::vector<std::uint8_t>>* built) {
    const std::string& out_path = in.out_path;

    if (plans.has_layout_add_delete) {
        const std::string verify_why = VerifyLayoutFamilyProduct(
            out_path, **built, *in.ops, *plans.layout);
        if (!verify_why.empty()) return verify_why;
    }

    if (plans.has_view_fit) {
        std::vector<std::uint8_t> fitted;
        std::string fit_why =
            ApplyViewFitPass(in.source_path, **built, *in.ops, in.outcomes, &fitted);
        if (!fit_why.empty()) return fit_why;
        *built = std::move(fitted);
    }

    return {};
}

std::string RebuildObjectAndHandleSections(const GuardInput& in, const GuardPlans& plans,
                                           GuardProduct* out) {
    const auto& pending_delete = *plans.pending_delete;
    const auto& value_frames = *plans.value_frames;
    const auto& value_shifts = *plans.value_shifts;
    const auto& added = *plans.added;

    std::vector<core::objects::ObjectFrame> ordered(in.frames.begin(), in.frames.end());
    std::sort(ordered.begin(), ordered.end(),
              [](const auto& a, const auto& b) { return a.MsStart() < b.MsStart(); });
    struct Del { std::uint32_t start; std::uint32_t end; };
    std::vector<Del> dels;
    for (const auto& f : ordered) {
        if (pending_delete.count(f.Handle()) == 0) continue;
        dels.push_back({f.MsStart(), f.BodyEnd() + 2});
    }
    std::vector<std::uint8_t> buf;
    buf.reserve(in.objects.size() + 256);
    {
        std::size_t cursor = 0;
        std::size_t del_i = 0;
        for (const auto& f : ordered) {
            const std::size_t fs = f.MsStart();
            const std::size_t fe = static_cast<std::size_t>(f.BodyEnd()) + 2;
            if (fe <= cursor) continue;

            buf.insert(buf.end(), in.objects.begin() + static_cast<std::ptrdiff_t>(cursor),
                       in.objects.begin() + static_cast<std::ptrdiff_t>(fs));
            if (del_i < dels.size() && dels[del_i].start == fs) {
                ++del_i;
            } else {
                const auto vit = value_frames.find(f.Handle());
                if (vit != value_frames.end()) {
                    buf.insert(buf.end(), vit->second.begin(), vit->second.end());
                } else {
                    buf.insert(buf.end(), in.objects.begin() + static_cast<std::ptrdiff_t>(fs),
                               in.objects.begin() + static_cast<std::ptrdiff_t>(fe));
                }
            }
            cursor = fe;
        }
        buf.insert(buf.end(), in.objects.begin() + static_cast<std::ptrdiff_t>(cursor),
                   in.objects.end());
    }
    std::vector<std::pair<std::uint64_t, std::uint64_t>> extra;
    for (const auto& a : added) {
        extra.emplace_back(a.handle, buf.size());
        buf.insert(buf.end(), a.frame.begin(), a.frame.end());
    }

    auto map_offset = [&](std::uint64_t old_off) -> std::int64_t {
        std::int64_t shifted = static_cast<std::int64_t>(old_off);
        for (const auto& d : dels) {
            if (static_cast<std::uint64_t>(d.end) <= old_off) {
                shifted -= static_cast<std::int64_t>(d.end - d.start);
            }
        }
        for (const auto& v : value_shifts) {
            if (v.old_end <= old_off) shifted += v.delta;
        }
        return shifted;
    };
    auto handles_out = RewriteHandles(in.handles, map_offset, extra, pending_delete);
    if (!handles_out) return "HANDLES 页重排失败";

    bool objects_sent = false;
    bool handles_sent = false;
    const core::format::SectionTransform transform =
        [&](const core::format::SectionEditInput& ed)
        -> std::optional<std::vector<std::uint8_t>> {
        if (ed.name == "AcDb:AcDbObjects" && !objects_sent) {
            objects_sent = true;
            return buf;
        }
        if (ed.name == "AcDb:Handles" && !handles_sent) {
            handles_sent = true;
            return std::move(*handles_out);
        }
        return std::nullopt;
    };
    std::optional<std::vector<std::uint8_t>> built;

    if (in.version == core::DwgVersion::kAc1021) {
        built = core::format::R2007Writer::TryBuild(in.source, *in.diags, transform);
    } else if (in.version == core::DwgVersion::kAc1024) {
        built = core::format::R2010Writer::TryBuild(in.source, *in.diags, transform);
    } else if (in.version == core::DwgVersion::kAc1027) {
        built = core::format::R2013Writer::TryBuild(in.source, *in.diags, transform);
    } else if (in.version == core::DwgVersion::kAc1032) {
        built = core::format::R2018Writer::TryBuild(in.source, *in.diags, transform);
    } else {
        built = core::format::R2004Writer::TryBuild(in.source, *in.diags, transform);
    }
    if (!built) {
        return "容器重建失败（" + std::to_string(in.diags->Count()) + " 条诊断）\n" +
               in.diags->ToText();
    }

    out->objects = std::move(buf);
    out->handles = std::move(*handles_out);
    out->built = std::move(built);
    return {};
}

GuardInput MakeGuardInput(std::span<const std::uint8_t> source,
                          const std::string& source_path, const std::string& out_path,
                          core::DwgVersion version, std::span<const std::uint8_t> objects,
                          std::span<const core::objects::ObjectFrame> frames,
                          std::span<const std::uint8_t> handles,
                          const std::vector<EditOp>* ops,
                          std::vector<OpOutcome>* outcomes, core::Diagnostics* diags) {
    GuardInput in;
    in.source = source;
    in.source_path = source_path;
    in.out_path = out_path;
    in.version = version;
    in.objects = objects;
    in.frames = frames;
    in.handles = handles;
    in.ops = ops;
    in.outcomes = outcomes;
    in.diags = diags;
    return in;
}

GuardPlans MakeGuardPlans(
    const LayoutFamilyPlan* layout, bool has_layout_add_delete, bool has_view_fit,
    const edit_ops_detail::TransplantPlan* transplant, bool has_transplant,
    const std::vector<edit_ops_detail::TableClonePlan>* clone,
    const std::vector<edit_ops_detail::TableRowShrinkRecord>* shrink,
    const std::vector<edit_ops_detail::TableRowRemoveRecord>* remove,
    const std::set<std::uint64_t>* pending_delete,
    const std::map<std::uint64_t, std::vector<std::uint8_t>>* value_frames,
    const std::vector<ValueShift>* value_shifts,
    const std::vector<core::objects::EditOpsReport::Added>* added) {
    GuardPlans p;
    p.layout = layout;
    p.has_layout_add_delete = has_layout_add_delete;
    p.has_view_fit = has_view_fit;
    p.transplant = transplant;
    p.has_transplant = has_transplant;
    p.clone = clone;
    p.shrink = shrink;
    p.remove = remove;
    p.pending_delete = pending_delete;
    p.value_frames = value_frames;
    p.value_shifts = value_shifts;
    p.added = added;
    return p;
}

}
