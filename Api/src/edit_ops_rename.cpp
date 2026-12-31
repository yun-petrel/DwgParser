#include "dwg/api/edit_ops_apply.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "dwg/api/database.hpp"
#include "dwg/core/document.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/model/entities/object_records.hpp"
#include "dwg/core/objects/object_frame.hpp"
#include "dwg/core/objects/symbol_record_rename.hpp"
#include "database_projection.hpp"
#include "edit_ops_apply_internal.hpp"
#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/container_r2000.hpp"
#include "dwg/core/objects/object_stream_edit.hpp"
#include "dwg/core/objects/object_walker.hpp"
#include "write_export_internal.hpp"

namespace dwg::api {
namespace {

namespace core = dwg::core;

std::string HexStr64(std::uint64_t v) {
    static const char* kD = "0123456789ABCDEF";
    std::string s;
    do {
        s.insert(s.begin(), kD[v & 0xF]);
        v >>= 4;
    } while (v != 0);
    return s;
}

bool EqNoCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

std::size_t Utf8CpCount(std::string_view s) noexcept {
    std::size_t n = 0;
    for (const unsigned char b : s)
        if ((b & 0xC0) != 0x80) ++n;
    return n;
}

bool ForbiddenChar(unsigned char c) noexcept {
    switch (c) {
        case '<': case '>': case '/': case '\\': case '"': case ':': case ';':
        case '?': case '*': case '|': case ',': case '=': case '`':
            return true;
        default:
            return c < 0x20 || c == 0x7F;
    }
}

bool ValidateRecordName(const std::string& name, const char* label, std::string* why) {
    const auto fail = [&](std::string msg) {
        if (why != nullptr) *why = std::string(label) + "：" + msg;
        return false;
    };
    if (name.empty()) return fail("名不能为空");
    if (Utf8CpCount(name) > 255) return fail("名不能超过 255 个字符");
    const auto is_ws = [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    if (is_ws(static_cast<unsigned char>(name.front())) ||
        is_ws(static_cast<unsigned char>(name.back()))) {
        return fail("名不能以空白开头或结尾");
    }
    for (const unsigned char c : name) {
        if (ForbiddenChar(c)) {
            if (c < 0x20 || c == 0x7F) return fail("名含控制字符");
            return fail("名含非法字符");
        }
    }
    if (why != nullptr) why->clear();
    return true;
}

enum class TargetKind : std::uint8_t {
    kLayer, kTextStyle, kDimStyle, kTableStyle, kBlock, kLinetype,
};

const char* LabelOf(TargetKind k) noexcept {
    switch (k) {
        case TargetKind::kLayer: return "图层";
        case TargetKind::kTextStyle: return "文字样式";
        case TargetKind::kDimStyle: return "标注样式";
        case TargetKind::kTableStyle: return "表格样式";
        case TargetKind::kBlock: return "块";
        case TargetKind::kLinetype: return "线型";
    }
    return "记录";
}

TargetKind KindOfOp(EditOp::Kind k) noexcept {
    switch (k) {
        case EditOp::Kind::kRenameLayer: return TargetKind::kLayer;
        case EditOp::Kind::kRenameTextStyle: return TargetKind::kTextStyle;
        case EditOp::Kind::kRenameDimStyle: return TargetKind::kDimStyle;
        case EditOp::Kind::kRenameTableStyle: return TargetKind::kTableStyle;
        case EditOp::Kind::kRenameBlock: return TargetKind::kBlock;
        case EditOp::Kind::kRenameLinetype: return TargetKind::kLinetype;
        default: return TargetKind::kLayer;
    }
}

bool IsRenameOp(EditOp::Kind k) noexcept {
    return k == EditOp::Kind::kRenameLayer || k == EditOp::Kind::kRenameTextStyle ||
           k == EditOp::Kind::kRenameDimStyle || k == EditOp::Kind::kRenameTableStyle ||
           k == EditOp::Kind::kRenameBlock || k == EditOp::Kind::kRenameLinetype;
}

std::string EffectiveName(const core::Document& doc, const CompanionStyleNames& comp,
                          const std::map<std::uint64_t, std::string>& overlay,
                          std::uint64_t handle, TargetKind kind) {
    const auto oit = overlay.find(handle);
    if (oit != overlay.end()) return oit->second;
    if (kind == TargetKind::kTableStyle) {
        const auto it = comp.table_styles.find(handle);
        if (it != comp.table_styles.end() && !it->second.empty()) return it->second;
    }
    for (const auto& obj : doc.TableObjects()) {
        if (!obj || obj->HandleId() != handle) continue;
        if (const auto* lr = dynamic_cast<const core::LayerRecordObject*>(obj.get()))
            return lr->Name();
        if (const auto* st = dynamic_cast<const core::StyleRecordObject*>(obj.get()))
            return st->Name();
        if (const auto* ds = dynamic_cast<const core::DimStyleRecordObject*>(obj.get()))
            return ds->Data().name;
        if (const auto* bh = dynamic_cast<const core::BlockHeaderObject*>(obj.get()))
            return bh->Name();
        if (const auto* lt = dynamic_cast<const core::LtypeRecordObject*>(obj.get()))
            return lt->Name();
        return {};
    }
    for (const auto& obj : doc.CompanionObjects()) {
        if (!obj || obj->HandleId() != handle) continue;
        if (const auto* ts = dynamic_cast<const core::TableStyleObject*>(obj.get()))
            return ts->Name();
    }
    return {};
}

}

std::string PlanSymbolRenames(
    const core::Document& doc, std::span<const std::uint8_t> objects,
    const std::vector<core::objects::ObjectFrame>& frames,
    const std::map<std::uint64_t, std::size_t>& frame_by_handle, core::DwgVersion version,
    std::uint16_t codepage, const std::vector<EditOp>& ops, std::vector<OpOutcome>* outcomes,
    std::map<std::uint64_t, std::vector<std::uint8_t>>* rename_frames) {
    const CompanionStyleNames comp = CollectCompanionStyleNames(doc.CompanionObjects());
    std::map<std::uint64_t, std::string> overlay;

    for (std::size_t i = 0; i < ops.size(); ++i) {
        const EditOp& op = ops[i];
        if (!IsRenameOp(op.kind)) continue;
        const TargetKind kind = KindOfOp(op.kind);
        const char* label = LabelOf(kind);
        const std::string& selector =
            (kind == TargetKind::kLayer) ? op.layer_name : op.rename_old_name;
        const std::string& new_name = op.rename_new_name;
        auto& o = (*outcomes)[i];
        o.op_name = [&] {
            switch (kind) {
                case TargetKind::kLayer: return "renameLayer";
                case TargetKind::kTextStyle: return "renameTextStyle";
                case TargetKind::kDimStyle: return "renameDimStyle";
                case TargetKind::kTableStyle: return "renameTableStyle";
                case TargetKind::kBlock: return "renameBlock";
                case TargetKind::kLinetype: return "renameLinetype";
            }
            return "renameTableRecord";
        }();
        const auto reject = [&](std::string why) {
            o.status = OpOutcome::Status::kRejected;
            o.applied = false;
            o.handle = 0;
            o.reason = std::move(why);
            return "";
        };
        if (op.target != 0 && !selector.empty()) {
            const std::string cur = EffectiveName(doc, comp, overlay, op.target, kind);
            if (cur.empty() || !EqNoCase(cur, selector))
                return reject(std::string(label) + "改名：句柄与旧名「" + selector +
                              "」不符");
        }

        std::uint64_t target = op.target;
        std::string current;
        if (target != 0) {
            bool found = false;
            for (const auto& obj : doc.TableObjects()) {
                if (obj && obj->HandleId() == target) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                for (const auto& obj : doc.CompanionObjects()) {
                    if (obj && obj->HandleId() == target) {
                        found = true;
                        break;
                    }
                }
            }
            if (!found) return reject("句柄 0x" + HexStr64(target) + " 不在本图记录集");

            for (const auto& obj : doc.TableObjects()) {
                if (!obj || obj->HandleId() != target) continue;
                const bool ok =
                    (kind == TargetKind::kLayer &&
                     dynamic_cast<const core::LayerRecordObject*>(obj.get()) != nullptr) ||
                    (kind == TargetKind::kTextStyle &&
                     dynamic_cast<const core::StyleRecordObject*>(obj.get()) != nullptr) ||
                    (kind == TargetKind::kDimStyle &&
                     dynamic_cast<const core::DimStyleRecordObject*>(obj.get()) != nullptr) ||
                    (kind == TargetKind::kBlock &&
                     dynamic_cast<const core::BlockHeaderObject*>(obj.get()) != nullptr) ||
                    (kind == TargetKind::kLinetype &&
                     dynamic_cast<const core::LtypeRecordObject*>(obj.get()) != nullptr);
                if (!ok) return reject(std::string(label) + "改名：句柄 0x" + HexStr64(target) +
                                       " 的类型不符");
            }
            if (kind == TargetKind::kTableStyle) {
                bool is_ts = false;
                for (const auto& obj : doc.CompanionObjects()) {
                    if (obj && obj->HandleId() == target &&
                        dynamic_cast<const core::TableStyleObject*>(obj.get()) != nullptr)
                        is_ts = true;
                }
                if (!is_ts)
                    return reject("表格样式改名：句柄 0x" + HexStr64(target) + " 的类型不符");
            }
            current = EffectiveName(doc, comp, overlay, target, kind);
        } else {
            if (selector.empty())
                return reject(std::string(label) + "改名：缺 handle 与旧名选择器");
            std::uint64_t exact = 0, ci = 0;
            const auto consider = [&](std::uint64_t h, const std::string& nm) {
                if (nm.empty()) return;
                if (nm == selector && exact == 0) exact = h;
                if (EqNoCase(nm, selector) && ci == 0) ci = h;
            };
            if (kind == TargetKind::kTableStyle) {
                for (const auto& obj : doc.CompanionObjects()) {
                    if (const auto* ts = dynamic_cast<const core::TableStyleObject*>(obj.get()))
                        consider(ts->HandleId(),
                                 EffectiveName(doc, comp, overlay, ts->HandleId(), kind));
                }
            } else {
                for (const auto& obj : doc.TableObjects()) {
                    if (!obj) continue;
                    if (kind == TargetKind::kLayer) {
                        if (const auto* x = dynamic_cast<const core::LayerRecordObject*>(obj.get()))
                            consider(x->HandleId(), EffectiveName(doc, comp, overlay, x->HandleId(), kind));
                    } else if (kind == TargetKind::kTextStyle) {
                        if (const auto* x = dynamic_cast<const core::StyleRecordObject*>(obj.get()))
                            consider(x->HandleId(), EffectiveName(doc, comp, overlay, x->HandleId(), kind));
                    } else if (kind == TargetKind::kDimStyle) {
                        if (const auto* x = dynamic_cast<const core::DimStyleRecordObject*>(obj.get()))
                            consider(x->HandleId(), EffectiveName(doc, comp, overlay, x->HandleId(), kind));
                    } else if (kind == TargetKind::kBlock) {
                        if (const auto* x = dynamic_cast<const core::BlockHeaderObject*>(obj.get()))
                            consider(x->HandleId(), EffectiveName(doc, comp, overlay, x->HandleId(), kind));
                    } else if (kind == TargetKind::kLinetype) {
                        if (const auto* x = dynamic_cast<const core::LtypeRecordObject*>(obj.get()))
                            consider(x->HandleId(), EffectiveName(doc, comp, overlay, x->HandleId(), kind));
                    }
                }
            }
            target = exact != 0 ? exact : ci;
            if (target == 0)
                return reject(std::string(label) + "「" + selector + "」不在本图");
            current = EffectiveName(doc, comp, overlay, target, kind);
        }
        o.handle = target;

        std::string why;
        if (!ValidateRecordName(new_name, label, &why)) return reject(why);
        if (kind == TargetKind::kLayer) {
            if (EqNoCase(current, "0")) return reject("不能重命名图层 0");
            for (const auto& obj : doc.TableObjects()) {
                if (const auto* lr = dynamic_cast<const core::LayerRecordObject*>(obj.get())) {
                    if (lr->HandleId() == target) {
                        if (lr->XrefDep()) return reject("不能重命名外部参照依赖图层");
                    }
                }
            }
        } else if (kind == TargetKind::kBlock) {
            for (const auto& obj : doc.TableObjects()) {
                if (const auto* bh = dynamic_cast<const core::BlockHeaderObject*>(obj.get())) {
                    if (bh->HandleId() != target) continue;
                    if (current.empty() || current[0] == '*' || bh->Anonymous())
                        return reject("不能重命名匿名或系统块");
                    if (bh->BlkIsXref() || bh->XrefDep())
                        return reject("不能重命名外部参照块");
                }
            }
        } else if (kind == TargetKind::kLinetype) {
            if (EqNoCase(current, "ByLayer") || EqNoCase(current, "ByBlock") ||
                EqNoCase(current, "Continuous"))
                return reject("不能重命名系统线型「" + current + "」");
            for (const auto& obj : doc.TableObjects()) {
                if (const auto* lt = dynamic_cast<const core::LtypeRecordObject*>(obj.get())) {
                    if (lt->HandleId() == target && lt->XrefDep())
                        return reject("不能重命名外部参照依赖的线型");
                }
            }
        } else if (kind == TargetKind::kDimStyle) {
            for (const auto& obj : doc.TableObjects()) {
                if (const auto* ds = dynamic_cast<const core::DimStyleRecordObject*>(obj.get())) {
                    if (ds->HandleId() == target && ds->Data().xref_dep)
                        return reject("不能重命名外部参照依赖的标注样式");
                }
            }
        } else if (kind == TargetKind::kTableStyle) {
            if (EqNoCase(current, "Standard"))
                return reject("不能重命名标准表格样式「" + current + "」");
        }

        if (!EqNoCase(current, new_name)) {
            bool dup = false;
            if (kind == TargetKind::kLayer) {
                for (const auto& obj : doc.TableObjects())
                    if (const auto* x = dynamic_cast<const core::LayerRecordObject*>(obj.get()))
                        if (x->HandleId() != target &&
                            EqNoCase(EffectiveName(doc, comp, overlay, x->HandleId(), kind),
                                     new_name))
                            dup = true;
            } else if (kind == TargetKind::kTextStyle) {
                for (const auto& obj : doc.TableObjects())
                    if (const auto* x = dynamic_cast<const core::StyleRecordObject*>(obj.get()))
                        if (x->HandleId() != target &&
                            EqNoCase(EffectiveName(doc, comp, overlay, x->HandleId(), kind),
                                     new_name))
                            dup = true;
            } else if (kind == TargetKind::kDimStyle) {
                for (const auto& obj : doc.TableObjects())
                    if (const auto* x = dynamic_cast<const core::DimStyleRecordObject*>(obj.get()))
                        if (x->HandleId() != target &&
                            EqNoCase(EffectiveName(doc, comp, overlay, x->HandleId(), kind),
                                     new_name))
                            dup = true;
            } else if (kind == TargetKind::kBlock) {
                for (const auto& obj : doc.TableObjects())
                    if (const auto* x = dynamic_cast<const core::BlockHeaderObject*>(obj.get()))
                        if (x->HandleId() != target &&
                            EqNoCase(EffectiveName(doc, comp, overlay, x->HandleId(), kind),
                                     new_name))
                            dup = true;
            } else if (kind == TargetKind::kLinetype) {
                for (const auto& obj : doc.TableObjects())
                    if (const auto* x = dynamic_cast<const core::LtypeRecordObject*>(obj.get()))
                        if (x->HandleId() != target &&
                            EqNoCase(EffectiveName(doc, comp, overlay, x->HandleId(), kind),
                                     new_name))
                            dup = true;
            } else if (kind == TargetKind::kTableStyle) {
                for (const auto& obj : doc.CompanionObjects())
                    if (const auto* x = dynamic_cast<const core::TableStyleObject*>(obj.get()))
                        if (x->HandleId() != target &&
                            EqNoCase(EffectiveName(doc, comp, overlay, x->HandleId(), kind),
                                     new_name))
                            dup = true;
            }
            if (dup)
                return reject(std::string(label) + "改名：" + label + "「" + new_name +
                              "」已存在");
        }

        const auto fit = frame_by_handle.find(target);
        if (fit == frame_by_handle.end())
            return reject("句柄 0x" + HexStr64(target) + " 不在本图对象流");
        if (rename_frames->count(target) != 0)
            return reject("同单重复改名句柄 0x" + HexStr64(target) + "（须分单）");
        if (current != new_name) {

            std::string own_current = current;
            if (kind == TargetKind::kTableStyle) {
                for (const auto& obj : doc.CompanionObjects())
                    if (obj && obj->HandleId() == target)
                        if (const auto* ts =
                                dynamic_cast<const core::TableStyleObject*>(obj.get()))
                            own_current = ts->Name();
            }
            if (!own_current.empty()) {
                std::string frame_why;
                auto bytes = core::objects::RenameSymbolRecordFrame(
                    objects, frames[fit->second].MsStart(), version, own_current, new_name,
                    codepage, &frame_why);
                if (!bytes)
                    return reject(std::string(label) + "改名帧手术失败：" + frame_why);
                (*rename_frames)[target] = std::move(*bytes);
            }

            if (kind == TargetKind::kTableStyle) {
                bool dict_done = false;
                for (const auto& obj : doc.CompanionObjects()) {
                    if (!obj) continue;
                    const core::DictionaryObject* dict =
                        dynamic_cast<const core::DictionaryObject*>(obj.get());
                    const core::DictionaryWdfltObject* wdflt = nullptr;
                    if (dict == nullptr)
                        wdflt = dynamic_cast<const core::DictionaryWdfltObject*>(obj.get());
                    if (dict == nullptr && wdflt == nullptr) continue;
                    const std::vector<std::string>& keys =
                        dict != nullptr ? dict->Keys() : wdflt->EntryNames();
                    const std::vector<std::uint64_t>& items =
                        dict != nullptr ? dict->ItemHandles() : wdflt->ItemHandles();
                    for (std::size_t k = 0; k < keys.size() && k < items.size(); ++k) {
                        if (items[k] != target || keys[k].empty()) continue;
                        const auto dfit = frame_by_handle.find(obj->HandleId());
                        if (dfit == frame_by_handle.end())
                            return reject("ACAD_TABLESTYLE 字典 0x" + HexStr64(obj->HandleId()) +
                                          " 不在本图对象流");
                        std::string dwhy;
                        auto dbytes = core::objects::RenameDictionaryKeyFrame(
                            objects, frames[dfit->second].MsStart(), version, k, keys[k],
                            new_name, codepage, &dwhy);
                        if (!dbytes)
                            return reject("表格样式改名字典键手术失败：" + dwhy);
                        if (rename_frames->count(obj->HandleId()) != 0)
                            return reject("同单字典帧撞账 0x" + HexStr64(obj->HandleId()));
                        (*rename_frames)[obj->HandleId()] = std::move(*dbytes);
                        dict_done = true;
                        break;
                    }
                    if (dict_done) break;
                }
                if (!dict_done)
                    return reject("ACAD_TABLESTYLE 字典条目定位失败（宁拒不写）");
            }
        }
        overlay[target] = new_name;
        o.status = OpOutcome::Status::kApplied;
        o.applied = true;
        o.reason.clear();
    }
    return "";
}

bool ApplyR2000RenameOps(const std::string& source_path, const std::string& out_path,
                         const std::vector<EditOp>& ops, EditOpsResult* result,
                         std::string* failure) {
    const auto fail = [failure](std::string why) {
        if (failure != nullptr) *failure = std::move(why);
        return false;
    };
    bool ok = false;
    const auto source = path_io::ReadWhole(source_path, &ok);
    if (!ok || source.size() < 6) return fail("读不进源文件: " + source_path);
    const auto version = core::ParseVersionSignature(
        std::string_view(reinterpret_cast<const char*>(source.data()), 6));
    if (version != core::DwgVersion::kAc1015) return fail("R2000 改名腿版本不符");
    core::Diagnostics diags;
    auto container = core::format::ContainerR2000::TryParse(source, diags);
    if (!container) return fail("R2000 容器解析失败\n" + diags.ToText());
    std::vector<std::pair<std::uint64_t, std::uint32_t>> map_pairs;
    for (const auto& [handle, offset] : container->ObjectMap()) {
        if (offset != 0 && static_cast<std::uint64_t>(offset) + 2 < source.size())
            map_pairs.emplace_back(handle, offset);
    }
    auto walk = core::objects::WalkObjects(source, map_pairs, core::DwgVersion::kAc1015, diags);
    if (walk.frames.empty()) return fail("对象流无可定位帧");
    std::map<std::uint64_t, std::size_t> frame_by_handle;
    for (std::size_t i = 0; i < walk.frames.size(); ++i)
        frame_by_handle.emplace(walk.frames[i].Handle(), i);
    const auto doc = core::Document::LoadFromBytes(source_path, source);
    std::map<std::uint64_t, std::vector<std::uint8_t>> rename_frames;
    const std::string why = PlanSymbolRenames(doc, source, walk.frames, frame_by_handle,
                                              core::DwgVersion::kAc1015, doc.Codepage(), ops,
                                              &result->outcomes, &rename_frames);
    if (!why.empty()) return fail(why);
    const core::objects::GeometryEditMap empty_map;
    const auto classes = ParseClassesForEdits(source, version, diags);
    auto patched = core::objects::EditR2000ObjectStreamResizing(
        source, empty_map, diags, &classes, &rename_frames);
    if (!patched) return fail("R2000 改名重排失败\n" + diags.ToText());
    for (const auto& [handle, _] : rename_frames) {
        (void)_;
        if (std::find(patched->edited_handles.begin(), patched->edited_handles.end(), handle) ==
            patched->edited_handles.end()) {
            return fail("句柄 0x" + HexStr64(handle) + " 未能应用改名补丁");
        }
    }
    if (!path_io::WriteWhole(out_path, patched->content))
        return fail("写不进产物: " + out_path);
    result->written = true;
    for (auto& o : result->outcomes) {
        if (o.status == OpOutcome::Status::kApplied) o.verified = true;
    }
    result->detail = "操作单：R2000 改名 " + std::to_string(rename_frames.size()) + " 帧（" +
                     std::to_string(source.size()) + " → " +
                     std::to_string(patched->content.size()) + " 字节）";
    return true;
}

}
