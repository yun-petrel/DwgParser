#include "dwg/api/write_export.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/format/container_r2004.hpp"
#include "dwg/core/format/container_r2007.hpp"
#include "dwg/core/format/header_vars.hpp"
#include "dwg/core/format/r2000_stream_rebuild.hpp"
#include "dwg/core/format/r2000_writer.hpp"
#include "dwg/core/format/r2004_writer.hpp"
#include "dwg/core/format/r2007_writer.hpp"
#include "dwg/core/format/r2010_writer.hpp"
#include "dwg/core/format/r2013_writer.hpp"
#include "dwg/core/format/r2018_writer.hpp"
#include "dwg/core/format/section_transform.hpp"
#include "dwg/core/format/summary_info.hpp"
#include "dwg/core/objects/polyline2d_frame_ops.hpp"
#include "dwg/core/objects/circle_geometry_codec.hpp"
#include "dwg/core/objects/dimension_geometry_codec.hpp"
#include "dwg/core/objects/ellipse_geometry_codec.hpp"
#include "dwg/core/objects/insert_geometry_codec.hpp"
#include "dwg/core/objects/line_geometry_codec.hpp"
#include "dwg/core/objects/lw_polyline_geometry_codec.hpp"
#include "dwg/core/objects/mleader_geometry_codec.hpp"
#include "dwg/core/objects/mtext_geometry_codec.hpp"
#include "dwg/core/objects/object_stream_edit.hpp"
#include "dwg/core/objects/point_geometry_codec.hpp"
#include "dwg/core/objects/polyline2d_geometry_codec.hpp"
#include "dwg/core/objects/table_geometry_codec.hpp"
#include "dwg/core/objects/text_geometry_codec.hpp"
#include "dwg/core/objects/viewport_geometry_codec.hpp"
#include "dwg/core/objects/wipeout_geometry_codec.hpp"
#include "dwg/core/version.hpp"
#include "utf8_path.hpp"
#include "write_export_internal.hpp"

namespace dwg::api {
namespace {

using path_io::ReadWhole;
using path_io::WriteWhole;

dwg::core::format::HvBag EffectiveOverrideBag(
    const std::vector<HeaderVarOverride>& overrides,
    const dwg::core::format::HvBag& source_bag) {
    dwg::core::format::HvBag bag;
    for (const auto& o : overrides) {
        switch (o.kind) {
            case HeaderVarOverride::Kind::kHandle: {
                std::uint64_t code = o.handle_code;
                if (const auto it = source_bag.find(o.name); it != source_bag.end()) {
                    if (const auto* h =
                            std::get_if<dwg::core::format::HvHandle>(&it->second)) {
                        code = static_cast<std::uint64_t>(h->code);
                    }
                }
                bag[o.name] = dwg::core::format::HvHandle{static_cast<int>(code),
                                                          o.handle_value};
                break;
            }
            case HeaderVarOverride::Kind::kReal:
                bag[o.name] = o.real;
                break;
            case HeaderVarOverride::Kind::kInt:
                bag[o.name] = o.integer;
                break;
        }
    }
    return bag;
}

std::optional<std::string> HeaderOverrideLandingError(const dwg::core::format::HvBag& decoded,
                                                      const dwg::core::format::HvBag& overrides) {
    for (const auto& [name, want] : overrides) {
        const auto it = decoded.find(name);
        if (it == decoded.end()) {
            return "字段 '" + name + "' 覆盖后未在产物头部解出（不在目标版本字段表）";
        }
        if (!(it->second == want)) {
            return "字段 '" + name + "' 覆盖未落到产物（重解码值与请求不符）";
        }
    }
    return std::nullopt;
}

std::optional<std::vector<std::uint8_t>> ApplyR2000HeaderOverrides(
    const std::vector<std::uint8_t>& final_bytes,
    const std::vector<HeaderVarOverride>& overrides, dwg::core::Diagnostics& diags) {
    const auto version = dwg::core::DwgVersion::kAc1015;
    auto container = dwg::core::format::ContainerR2000::TryParse(final_bytes, diags);
    if (!container) {
        diags.Warn("头部覆盖: R2000 容器解析失败");
        return std::nullopt;
    }
    const auto rec = container->FindSection("Header");
    if (!rec.has_value() || rec->size == 0 ||
        static_cast<std::size_t>(rec->address) + rec->size > final_bytes.size()) {
        diags.Warn("头部覆盖: AcDb:Header 节缺席或越界");
        return std::nullopt;
    }
    const auto off = static_cast<std::ptrdiff_t>(rec->address);
    const std::span<const std::uint8_t> section{final_bytes.data() + off,
                                                static_cast<std::size_t>(rec->size)};
    dwg::core::format::HvBag source_bag;
    try {
        source_bag = dwg::core::format::DecodeHeaderVarsFull(section, version);
    } catch (const std::exception& e) {
        diags.Warn(std::string("头部覆盖: 源头部解不出（") + e.what() + "）");
        return std::nullopt;
    }
    for (const auto& o : overrides) {
        if (source_bag.find(o.name) == source_bag.end()) {
            diags.Warn("头部覆盖: 未知头部字段 '" + o.name + "'（不在 R2000 字段表）");
            return std::nullopt;
        }
    }
    const auto effective = EffectiveOverrideBag(overrides, source_bag);
    const auto patched =
        dwg::core::format::PatchHeaderVarsSection(section, version, effective);
    dwg::core::format::HvBag patched_bag;
    try {
        patched_bag = dwg::core::format::DecodeHeaderVarsFull(patched, version);
    } catch (const std::exception& e) {
        diags.Warn(std::string("头部覆盖: 补丁后头部解不出（") + e.what() + "）");
        return std::nullopt;
    }
    if (const auto err = HeaderOverrideLandingError(patched_bag, effective)) {
        diags.Warn("头部覆盖: " + *err);
        return std::nullopt;
    }
    if (patched.size() == section.size()) {

        std::vector<std::uint8_t> out = final_bytes;
        std::copy(patched.begin(), patched.end(), out.begin() + off);
        return out;
    }

    const std::vector<std::pair<std::string, std::vector<std::uint8_t>>> section_replacements{
        {"Header", patched}};
    return dwg::core::format::RebuildR2000FileWithFrameReplacements(final_bytes, {}, diags,
                                                                    &section_replacements);
}

}

const char* WriteResultName(WriteResult r) noexcept {
    switch (r) {
        case WriteResult::kOk: return "ok";
        case WriteResult::kVersionUnsupported: return "version-unsupported";
        case WriteResult::kReadFailed: return "read-failed";
        case WriteResult::kBuildFailed: return "build-failed";
        case WriteResult::kWriteFailed: return "write-failed";
    }
    return "unknown";
}

WriteResult RebuildSameContent(const std::vector<std::uint8_t>& source,
                               std::vector<std::uint8_t>* out_bytes, std::string* error) {
    const auto fail = [error](WriteResult r, std::string message) {
        if (error != nullptr) *error = std::move(message);
        return r;
    };
    if (out_bytes == nullptr) return fail(WriteResult::kBuildFailed, "输出缓冲为空");
    out_bytes->clear();

    if (source.size() < 6) return fail(WriteResult::kReadFailed, "文件过小，读不到版本签名");
    const auto version = dwg::core::ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(source.data()), 6));

    dwg::core::Diagnostics diags;
    std::optional<std::vector<std::uint8_t>> built;
    if (version == dwg::core::DwgVersion::kAc1015) {
        built = dwg::core::format::R2000Writer::TryBuild(source, diags);
    } else if (version == dwg::core::DwgVersion::kAc1021) {
        built = dwg::core::format::R2007Writer::TryBuild(source, diags);
    } else if (dwg::core::IsR2004Plus(version)) {

        if (version == dwg::core::DwgVersion::kAc1024) {
            built = dwg::core::format::R2010Writer::TryRecopy(source, diags);
            if (!built) built = dwg::core::format::R2010Writer::TryBuild(source, diags);
        } else if (version == dwg::core::DwgVersion::kAc1027) {
            built = dwg::core::format::R2013Writer::TryRecopy(source, diags);
            if (!built) built = dwg::core::format::R2013Writer::TryBuild(source, diags);
        } else if (version == dwg::core::DwgVersion::kAc1032) {
            built = dwg::core::format::R2018Writer::TryRecopy(source, diags);
            if (!built) built = dwg::core::format::R2018Writer::TryBuild(source, diags);
        } else {
            built = dwg::core::format::R2004Writer::TryRecopy(source, diags);
            if (!built) built = dwg::core::format::R2004Writer::TryBuild(source, diags);
        }
    } else {
        return fail(WriteResult::kVersionUnsupported,
                    std::string("写侧目前支持 AC1015（R2000）、AC1021（R2007）与 R2004 家族"
                                "（AC1018/1024/1027/1032），本文件是 ") +
                        std::string(dwg::core::VersionSignature(version)) + "（" +
                        std::string(dwg::core::GetVersionName(version)) + "）");
    }
    if (!built) {
        return fail(WriteResult::kBuildFailed,
                    "同内容重建失败（" + std::to_string(diags.Count()) + " 条诊断）\n" +
                        diags.ToText());
    }
    *out_bytes = std::move(*built);
    if (error != nullptr) error->clear();
    return WriteResult::kOk;
}

WriteResult WriteSameContentFile(const std::string& source_path, const std::string& out_path,
                                 std::string* out_detail) {
    std::vector<std::uint8_t> source;
    if (!ReadWhole(source_path, source)) {
        if (out_detail != nullptr) *out_detail = "读不进源文件: " + source_path;
        return WriteResult::kReadFailed;
    }

    std::vector<std::uint8_t> built;
    std::string error;
    const auto rc = RebuildSameContent(source, &built, &error);
    if (rc != WriteResult::kOk) {
        if (out_detail != nullptr) *out_detail = std::move(error);
        return rc;
    }

    if (!WriteWhole(out_path, built)) {
        if (out_detail != nullptr) *out_detail = "写不进产物: " + out_path;
        return WriteResult::kWriteFailed;
    }
    if (out_detail != nullptr) {

        const bool identical = built.size() == source.size() &&
                               std::equal(built.begin(), built.end(), source.begin());
        *out_detail = "源 " + std::to_string(source.size()) + " 字节 → 产物 " +
                      std::to_string(built.size()) + " 字节（同内容重建，" +
                      (identical ? "本族无节级压缩，产物与源逐字节相同"
                                 : "页载荷已重压，字节与源不同")
                      + "）";
    }
    return WriteResult::kOk;
}

WriteResult WriteEditedFile(const std::string& source_path, const std::string& out_path,
                            const std::vector<EntityGeometryEdit>& edits,
                            std::string* out_detail,
                            const std::vector<HeaderVarOverride>* header_overrides,
                            const SummaryInfoOverride* summary_info) {
    const auto fail = [out_detail](WriteResult r, std::string message) {
        if (out_detail != nullptr) *out_detail = std::move(message);
        return r;
    };

    const bool has_overrides = header_overrides != nullptr && !header_overrides->empty();
    const bool has_summary = summary_info != nullptr;
    if (edits.empty() && !has_overrides && !has_summary) {
        return fail(WriteResult::kBuildFailed, "改值写出：编辑清单为空");
    }

    std::vector<std::uint8_t> source;
    if (!ReadWhole(source_path, source)) {
        return fail(WriteResult::kReadFailed, "读不进源文件: " + source_path);
    }
    if (source.size() < 6) return fail(WriteResult::kReadFailed, "文件过小，读不到版本签名");
    const auto version = dwg::core::ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(source.data()), 6));
    if (has_summary && version == dwg::core::DwgVersion::kAc1015) {
        return fail(WriteResult::kBuildFailed,
                    "图形特性写回失败：AC1015（R2000）容器不含 AcDb:SummaryInfo 节，"
                    "写侧仅支持 2004+ 图形（AC1018/1024/1027/1032/1021）");
    }

    std::optional<dwg::core::objects::GeometryEditMap> edit_map_opt;
    if (!edits.empty()) {
        std::string map_error;
        edit_map_opt = BuildGeometryEditMap(edits, version, &map_error);
        if (!edit_map_opt.has_value()) {
            return fail(WriteResult::kBuildFailed, std::move(map_error));
        }
    }
    auto edit_map = edit_map_opt.has_value() ? std::move(*edit_map_opt)
                                             : dwg::core::objects::GeometryEditMap{};

    dwg::core::Diagnostics diags;
    std::optional<std::vector<std::uint8_t>> built;
    std::vector<std::uint64_t> edited_handles;
    bool edit_failed = false;

    const auto classes = ParseClassesForEdits(source, version, diags);

    if (version == dwg::core::DwgVersion::kAc1015) {
        if (edits.empty()) {

            built = source;
        } else {

            std::string cascade_why;
            std::vector<std::uint8_t> cascade_content;
            const auto cascade =
                ApplyPolyline2dVertexEdits(source, version, edits, diags, &edited_handles,
                                           &cascade_content, &cascade_why);
            if (cascade == Polyline2dCascade::kFailed) {
                return fail(WriteResult::kBuildFailed, cascade_why);
            }
            if (cascade == Polyline2dCascade::kOk) {
                built = std::move(cascade_content);
            }
            if (cascade == Polyline2dCascade::kNotApplicable) {

                auto patched = dwg::core::objects::EditR2000ObjectStreamResizing(
                    source, edit_map, diags, &classes);
                if (!patched) {
                    return fail(WriteResult::kBuildFailed,
                                "改值写出失败（R2000 变长编辑）：" +
                                    std::string(kEditLengthHint) + "\n" + diags.ToText());
                }
                edited_handles = patched->edited_handles;
                built = std::move(patched->content);
            }

        }
    } else {

        if (version != dwg::core::DwgVersion::kAc1021 && !dwg::core::IsR2004Plus(version)) {
            return fail(WriteResult::kVersionUnsupported,
                        std::string("改值写出目前支持 AC1015（R2000）、AC1021（R2007）与 "
                                    "R2004 家族，本文件是 ") +
                            std::string(dwg::core::VersionSignature(version)));
        }

        bool prep_tried = false;
        std::optional<dwg::core::objects::R2004PlusSectionEdits> prep;
        std::string header_patch_why;
        std::string summary_patch_why;
        bool summary_patched = false;
        const dwg::core::format::SectionTransform transform =
            [&](const dwg::core::format::SectionEditInput& in)
            -> std::optional<std::vector<std::uint8_t>> {
            if (in.name == "AcDb:SummaryInfo") {
                if (!has_summary) return std::nullopt;
                const auto base = dwg::core::format::ParseSummaryInfo(in.content, version);
                if (!base.has_value()) {
                    summary_patch_why = "源 AcDb:SummaryInfo 节体解不出";
                    return std::nullopt;
                }
                dwg::core::format::SummaryInfoRecord rec = *base;

                rec.title = summary_info->title;
                rec.subject = summary_info->subject;
                rec.author = summary_info->author;
                rec.keywords = summary_info->keywords;
                rec.comments = summary_info->comments;
                rec.hyperlink_base = summary_info->hyperlink_base;
                rec.custom_properties = summary_info->custom_properties;
                auto encoded = dwg::core::format::EncodeSummaryInfo(rec, version);
                if (!encoded.has_value()) {
                    summary_patch_why = "图形特性覆盖重编码失败（字段超长或节体自检不通过）";
                    return std::nullopt;
                }
                summary_patched = true;
                return encoded;
            }
            if (in.name == "AcDb:Header") {
                if (!has_overrides) return std::nullopt;
                dwg::core::format::HvBag source_bag;
                try {
                    source_bag = dwg::core::format::DecodeHeaderVarsFull(in.content, version);
                } catch (const std::exception& e) {
                    header_patch_why = std::string("源头部解不出（") + e.what() + "）";
                    return std::nullopt;
                }
                for (const auto& o : *header_overrides) {
                    if (source_bag.find(o.name) == source_bag.end()) {
                        header_patch_why = "未知头部字段 '" + o.name + "'";
                        return std::nullopt;
                    }
                }
                const auto effective = EffectiveOverrideBag(*header_overrides, source_bag);
                auto patched =
                    dwg::core::format::PatchHeaderVarsSection(in.content, version, effective);
                try {
                    const auto re_bag =
                        dwg::core::format::DecodeHeaderVarsFull(patched, version);
                    if (const auto err = HeaderOverrideLandingError(re_bag, effective)) {
                        header_patch_why = *err;
                        return std::nullopt;
                    }
                } catch (const std::exception& e) {
                    header_patch_why = std::string("补丁后头部解不出（") + e.what() + "）";
                    return std::nullopt;
                }
                return patched;
            }
            if (edits.empty()) return std::nullopt;
            if (in.name != "AcDb:AcDbObjects" && in.name != "AcDb:Handles") {
                return std::nullopt;
            }
            if (!prep_tried) {
                prep_tried = true;
                prep = dwg::core::objects::EditR2004PlusSections(source, version, edit_map,
                                                                 diags, &classes);
                if (!prep) {
                    edit_failed = true;
                    return std::nullopt;
                }
                edited_handles = prep->edited_handles;
            }
            if (!prep) return std::nullopt;
            return std::move(in.name == "AcDb:AcDbObjects" ? prep->objects_content
                                                           : prep->handles_content);
        };
        if (version == dwg::core::DwgVersion::kAc1021) {
            built = dwg::core::format::R2007Writer::TryBuild(source, diags, transform);
        } else if (version == dwg::core::DwgVersion::kAc1024) {
            built = dwg::core::format::R2010Writer::TryBuild(source, diags, transform);
        } else if (version == dwg::core::DwgVersion::kAc1027) {
            built = dwg::core::format::R2013Writer::TryBuild(source, diags, transform);
        } else if (version == dwg::core::DwgVersion::kAc1032) {
            built = dwg::core::format::R2018Writer::TryBuild(source, diags, transform);
        } else {
            built = dwg::core::format::R2004Writer::TryBuild(source, diags, transform);
        }
        if (edit_failed) {
            return fail(WriteResult::kBuildFailed,
                        "改值写出失败（对象流编辑）：" + std::string(kEditLengthHint) +
                            "\n" + diags.ToText());
        }
        if (!header_patch_why.empty()) {
            return fail(WriteResult::kBuildFailed,
                        "头部变量覆盖写出失败：" + header_patch_why);
        }
        if (!summary_patch_why.empty()) {
            return fail(WriteResult::kBuildFailed,
                        "图形特性写回失败：" + summary_patch_why);
        }
        if (has_summary && !summary_patched) {
            return fail(WriteResult::kBuildFailed,
                        "图形特性写回失败：源文件不含 AcDb:SummaryInfo 节");
        }
    }

    if (!built) {
        return fail(WriteResult::kBuildFailed,
                    "改值写出失败（容器重建，" + std::to_string(diags.Count()) +
                        " 条诊断）：\n" + diags.ToText());
    }

    if (has_overrides && version == dwg::core::DwgVersion::kAc1015) {
        dwg::core::Diagnostics patch_diags;
        auto patched = ApplyR2000HeaderOverrides(*built, *header_overrides, patch_diags);
        if (!patched) {
            return fail(WriteResult::kBuildFailed,
                        "头部变量覆盖写出失败：\n" + patch_diags.ToText());
        }
        built = std::move(*patched);
    }

    if (!built) {
        return fail(WriteResult::kBuildFailed,
                    "改值写出失败（容器重建，" + std::to_string(diags.Count()) +
                        " 条诊断）：\n" + diags.ToText());
    }

    for (const auto& e : edits) {
        const auto h = e.handle;
        if (std::find(edited_handles.begin(), edited_handles.end(), h) ==
            edited_handles.end()) {
            return fail(WriteResult::kBuildFailed,
                        "改值写出失败：句柄 0x" + Hex64(h) +
                            " 未能应用编辑（实体不存在、字段与族不匹配或帧解不动）");
        }
    }

    if (!WriteWhole(out_path, *built)) {
        return fail(WriteResult::kWriteFailed, "写不进产物: " + out_path);
    }
    if (out_detail != nullptr) {
        std::string what;
        if (!edited_handles.empty()) {
            what += std::to_string(edited_handles.size()) + " 枚实体已改";
        }
        if (has_overrides) {
            if (!what.empty()) what += " + ";
            what += "头部变量 " + std::to_string(header_overrides->size()) + " 项已改";
        }
        if (has_summary) {
            if (!what.empty()) what += " + ";
            what += "图形特性已改（" +
                    std::to_string(summary_info->custom_properties.size()) + " 项自定义属性）";
        }
        if (what.empty()) what = "无编辑（同内容重建）";
        *out_detail = "改值写出：" + what + "（" + std::to_string(source.size()) + " → " +
                      std::to_string(built->size()) +
                      " 字节；未编辑面逐字节原样）";
    }
    return WriteResult::kOk;
}

WriteResult WriteHeaderOverridesFile(const std::string& source_path, const std::string& out_path,
                                     const std::vector<HeaderVarOverride>& overrides,
                                     std::string* out_detail) {
    if (overrides.empty()) {
        if (out_detail != nullptr) *out_detail = "头部变量覆盖写出：覆盖清单为空";
        return WriteResult::kBuildFailed;
    }
    return WriteEditedFile(source_path, out_path, {}, out_detail, &overrides);
}

WriteResult WriteSummaryInfoFile(const std::string& source_path, const std::string& out_path,
                                 const SummaryInfoOverride& summary_info,
                                 std::string* out_detail) {
    return WriteEditedFile(source_path, out_path, {}, out_detail, nullptr, &summary_info);
}

std::vector<HeaderVarOverride> BuildCurrentStyleHeaderOverrides(const dwg::api::Database& db,
                                                                const CurrentStyleNames& names) {

    std::uint64_t layer = 0;
    std::uint64_t dimstyle = 0;
    std::uint64_t textstyle = 0;
    if (!names.layer.empty() || !names.dimstyle.empty() || !names.textstyle.empty()) {
        for (const auto& t : db.TableObjects()) {
            if (layer == 0 && !names.layer.empty() && t.kind == "Layer" && t.name == names.layer) {
                layer = t.handle;
            } else if (dimstyle == 0 && !names.dimstyle.empty() && t.kind == "Dimstyle" &&
                       t.name == names.dimstyle) {
                dimstyle = t.handle;
            } else if (textstyle == 0 && !names.textstyle.empty() && t.kind == "Style" &&
                       t.name == names.textstyle) {
                textstyle = t.handle;
            }
        }
    }

    std::vector<HeaderVarOverride> out;
    const auto push = [&](const char* field, std::uint64_t handle) {
        if (handle == 0) return;
        HeaderVarOverride o;
        o.kind = HeaderVarOverride::Kind::kHandle;
        o.name = field;
        o.handle_code = 5;
        o.handle_value = handle;
        out.push_back(std::move(o));
    };
    push("CLAYER", layer);
    push("DIMSTYLE", dimstyle);
    push("TEXTSTYLE", textstyle);
    return out;
}

}
