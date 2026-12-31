#include "dwg/api/block_expand.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "dwg/rendering/lineweight.hpp"
#include "dwg/core/model/entities/spline.hpp"

namespace dwg::api {

void ApplyBlockTransformInPlace(EntityInfo& out, const EntityInfo& e, const BlockXform& xf);
namespace {

std::vector<double> ScaledCopy(const std::vector<double>& raw, double scale) {
    if (raw.empty()) return {};
    std::vector<double> out(raw);
    if (scale > 0.0 && std::abs(scale - 1.0) > 1e-12)
        for (auto& v : out) v *= scale;
    return out;
}

constexpr int kMaxBlockDepth = 64;

constexpr long long kMaxArrayInstances = 4096;

bool IsInsertType(const std::string& t) noexcept { return t == "Insert" || t == "MInsert"; }

void BuildAcisEdges(const std::vector<Point>& pts,
                    std::vector<std::pair<Point, Point>>* out) {
    out->clear();
    if (pts.size() == 8) {
        std::vector<std::tuple<double, int, int>> d;
        d.reserve(28);
        for (int i = 0; i < 8; ++i)
            for (int j = i + 1; j < 8; ++j) {
                const double dx = pts[i].x - pts[j].x, dy = pts[i].y - pts[j].y,
                             dz = pts[i].z - pts[j].z;
                d.emplace_back(dx * dx + dy * dy + dz * dz, i, j);
            }
        std::sort(d.begin(), d.end());
        int deg[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        for (int k = 0; k < 12; ++k) {
            ++deg[std::get<1>(d[static_cast<std::size_t>(k)])];
            ++deg[std::get<2>(d[static_cast<std::size_t>(k)])];
        }
        for (int i = 0; i < 8; ++i)
            if (deg[i] != 3) return;
        for (int k = 0; k < 12; ++k)
            out->emplace_back(pts[std::get<1>(d[static_cast<std::size_t>(k)])],
                              pts[std::get<2>(d[static_cast<std::size_t>(k)])]);
    } else if (pts.size() == 4) {
        double cx = 0.0, cy = 0.0;
        for (const auto& p : pts) { cx += p.x; cy += p.y; }
        cx *= 0.25; cy *= 0.25;
        std::array<int, 4> idx{0, 1, 2, 3};
        std::sort(idx.begin(), idx.end(), [&](int a, int b) {
            return std::atan2(pts[static_cast<std::size_t>(a)].y - cy,
                              pts[static_cast<std::size_t>(a)].x - cx) <
                   std::atan2(pts[static_cast<std::size_t>(b)].y - cy,
                              pts[static_cast<std::size_t>(b)].x - cx);
        });
        for (int k = 0; k < 4; ++k)
            out->emplace_back(pts[static_cast<std::size_t>(idx[static_cast<std::size_t>(k)])],
                              pts[static_cast<std::size_t>(idx[static_cast<std::size_t>((k + 1) % 4)])]);
    }
}

bool IsLayoutRootLikeName(const std::string& name) noexcept {
    constexpr std::string_view kModel = "*model_space";
    constexpr std::string_view kPaper = "*paper_space";
    const auto lower_prefix = [&name](std::string_view prefix) {
        if (name.size() < prefix.size()) return false;
        for (std::size_t i = 0; i < prefix.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(name[i]);
            const char lowered = static_cast<char>(
                (c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c);
            if (lowered != prefix[i]) return false;
        }
        return true;
    };
    return lower_prefix(kModel) || lower_prefix(kPaper);
}

struct ExpandContext {
    std::unordered_map<std::uint64_t, const BlockHeaderInfo*> headers;
    std::unordered_map<std::uint64_t, const EntityInfo*> entities;
    std::unordered_set<std::uint64_t> members;

    std::unordered_map<std::uint64_t, std::vector<std::uint64_t>> derived_owned;
    std::vector<EntityInfo>* out_entities = nullptr;
    std::vector<SvgShape>* out_shapes = nullptr;
    SvgRenderStats* stats = nullptr;

    const std::vector<std::string>* only_layers = nullptr;

    const std::vector<int>* only_colors = nullptr;

    const std::vector<std::string>* hidden_layers = nullptr;

    const std::unordered_set<std::uint64_t>* hidden_handle_set = nullptr;

    std::vector<EntityInfo>* insert_anchors = nullptr;

    const LayerRenderPlan* layer_plan = nullptr;

    WorldXformLedger* world_ledger = nullptr;

    std::unordered_map<std::uint64_t, std::vector<double>> poly2d_bulges;

    std::unordered_map<std::uint64_t, std::vector<double>> poly2d_start_widths;
    std::unordered_map<std::uint64_t, std::vector<double>> poly2d_end_widths;

    [[nodiscard]] bool LayerAllowed(const EntityInfo& e) const {
        return LayerNameAllowed(e.layer_name);
    }

    [[nodiscard]] bool LayerNameAllowed(const std::string& layer_name) const {
        if (only_layers != nullptr && !only_layers->empty()) {
            return std::find(only_layers->begin(), only_layers->end(), layer_name) !=
                   only_layers->end();
        }
        if (hidden_layers != nullptr && !hidden_layers->empty()) {
            if (layer_name.empty()) return true;
            return std::find(hidden_layers->begin(), hidden_layers->end(), layer_name) ==
                   hidden_layers->end();
        }
        return true;
    }

    [[nodiscard]] bool PlanAllows(const EntityInfo& e) const {
        return layer_plan == nullptr || layer_plan->IsVisible(e.layer_handle);
    }

    [[nodiscard]] bool ColorAllowed(const EntityInfo& e,
                                    std::int16_t inherited_color = 0) const {
        if (only_colors == nullptr || only_colors->empty()) return true;
        const auto hit = [this](int aci) {
            return std::find(only_colors->begin(), only_colors->end(), aci) !=
                   only_colors->end();
        };
        if (e.has_true_color) {
            const std::uint32_t method = (e.true_color >> 24) & 0xFFu;
            if (method == 0xC2u) return false;
            if (method == 0xC3u) {

                const std::uint32_t aci = e.true_color & 0xFFu;
                return aci >= 1 && aci <= 255 && hit(static_cast<int>(aci));
            }

        }
        const int aci = e.color_index;
        if (aci == 256) {

            return e.layer_color_index >= 1 && e.layer_color_index <= 255
                       ? hit(e.layer_color_index)
                       : hit(256);
        }
        if (aci == 0) {

            if (inherited_color >= 1 && inherited_color <= 255) return hit(inherited_color);
            return hit(0);
        }
        return aci >= 1 && aci <= 255 && hit(aci);
    }
    std::vector<std::uint64_t> path;
    std::vector<const EntityInfo*> hosts;
};

bool ResolveInheritedLineWeight(const std::vector<const EntityInfo*>& hosts,
                                std::int16_t& out_raw) {
    for (std::size_t i = hosts.size(); i-- > 0;) {
        const auto& h = *hosts[i];
        const int mm = dwg::rendering::Lineweight::HundredthsMm(h.line_weight_raw);
        if (!dwg::rendering::Lineweight::IsInherited(mm)) {
            out_raw = h.line_weight_raw;
            return true;
        }
        if (mm == dwg::rendering::Lineweight::kByLayer && h.layer_line_weight_raw >= 0) {
            const int layer_mm =
                dwg::rendering::Lineweight::HundredthsMm(h.layer_line_weight_raw);
            if (!dwg::rendering::Lineweight::IsInherited(layer_mm)) {
                out_raw = h.layer_line_weight_raw;
                return true;
            }
        }

    }
    return false;
}

bool ResolveInheritedDashPattern(const std::vector<const EntityInfo*>& hosts,
                                 const std::vector<double>*& out_pattern) {
    for (std::size_t i = hosts.size(); i-- > 0;) {
        const auto& h = *hosts[i];
        if (h.ltype_flags == 3 || h.ltype_flags == 2) {
            out_pattern = &h.dash_pattern;
            return true;
        }

        if (h.ltype_flags == 0 && !h.dash_pattern.empty()) {
            out_pattern = &h.dash_pattern;
            return true;
        }
    }
    return false;
}

struct InheritedInk {

    std::int16_t aci = 0;
    std::uint32_t rgb = 0;
    bool has_rgb = false;
};

InheritedInk ResolveInheritedInk(const std::vector<const EntityInfo*>& hosts) {
    for (std::size_t i = hosts.size(); i-- > 0;) {
        const auto& h = *hosts[i];
        if (h.has_true_color && ((h.true_color >> 24) & 0xFFu) == 0xC2u)
            return {0, h.true_color & 0x00FFFFFFu, true};
        const int aci = EffectiveAciOf(h);

        if (aci >= 1 && aci <= 255)
            return {static_cast<std::int16_t>(aci), 0, false};

    }
    return {};
}

struct EffectiveLayer {
    std::string name;
    std::uint64_t handle = 0;
};

EffectiveLayer EffectiveLayerOf(const EntityInfo& e,
                                const std::vector<const EntityInfo*>& hosts) {
    if (e.layer_name != "0") return {e.layer_name, e.layer_handle};
    for (auto it = hosts.rbegin(); it != hosts.rend(); ++it) {
        const EntityInfo* h = *it;
        if (!h->layer_name.empty() && h->layer_name != "0") {
            return {h->layer_name, h->layer_handle};
        }
    }
    return {e.layer_name, e.layer_handle};
}

void ExpandEntity(const EntityInfo& e, const BlockXform& xf, int depth, ExpandContext& ctx) {

    if (e.is_erased || e.invisible) return;

    if (ctx.hidden_handle_set != nullptr && !ctx.hidden_handle_set->empty() &&
        ctx.hidden_handle_set->find(e.handle) != ctx.hidden_handle_set->end()) {
        return;
    }

    InheritedInk inherited_ink;
    if (!ctx.hosts.empty() && e.color_index == 0) {
        const bool tc_direct =
            e.has_true_color && ((e.true_color >> 24) & 0xFFu) == 0xC2u;
        const bool tc_byaci =
            e.has_true_color && ((e.true_color >> 24) & 0xFFu) == 0xC3u;
        if (!tc_direct && !tc_byaci) inherited_ink = ResolveInheritedInk(ctx.hosts);
    }

    const bool split_layers = ctx.layer_plan != nullptr && ctx.layer_plan->split_off_frozen;
    if (split_layers) {
        const bool whitelist = ctx.only_layers != nullptr && !ctx.only_layers->empty();
        if (whitelist && !ctx.LayerAllowed(e)) return;
        const EffectiveLayer eff = EffectiveLayerOf(e, ctx.hosts);
        const bool is_insert = IsInsertType(e.type);
        bool hidden = false;
        if (ctx.layer_plan->IsFrozen(eff.handle)) {
            hidden = true;
        } else if (!is_insert) {

            if (!ctx.layer_plan->IsVisible(eff.handle)) hidden = true;
            if (!whitelist && !ctx.LayerNameAllowed(eff.name)) hidden = true;
        }
        if (hidden) {
            if (ctx.stats != nullptr) ++ctx.stats->entities_hidden_layer;
            return;
        }
        if (!ctx.ColorAllowed(e, static_cast<std::int16_t>(inherited_ink.aci))) return;
    } else if (!ctx.LayerAllowed(e) || !ctx.PlanAllows(e) ||
        !ctx.ColorAllowed(e, static_cast<std::int16_t>(inherited_ink.aci))) {
        if (!ctx.PlanAllows(e)) ++ctx.stats->entities_hidden_layer;
        return;
    }

    if (e.type == "Table" && e.table_block_header_handle != 0) {
        const auto th = ctx.headers.find(e.table_block_header_handle);
        if (th != ctx.headers.end()) {
            const BlockHeaderInfo* thdr = th->second;
            const std::vector<std::uint64_t>* towned = nullptr;
            if (thdr->owned_resolved) {
                towned = &thdr->owned;
            } else {
                const auto d = ctx.derived_owned.find(thdr->handle);
                if (d != ctx.derived_owned.end()) towned = &d->second;
            }
            if (towned != nullptr && !towned->empty() && depth < kMaxBlockDepth &&
                std::find(ctx.path.begin(), ctx.path.end(), e.table_block_header_handle) ==
                    ctx.path.end()) {
                const double cs = std::cos(e.rotation);
                const double sn = std::sin(e.rotation);
                const BlockXform table_xf{cs, sn, -sn, cs, e.center.x, e.center.y};
                const BlockXform inner = xf.Compose(table_xf);
                ctx.path.push_back(e.table_block_header_handle);
                ctx.hosts.push_back(&e);

                for (const std::uint64_t h : *towned) {
                    const auto it = ctx.entities.find(h);
                    if (it == ctx.entities.end()) continue;
                    const std::string& t = it->second->type;
                    if (t != "Solid" && t != "Trace" && t != "3dFace") continue;
                    ExpandEntity(*it->second, inner, depth + 1, ctx);
                }
                for (const std::uint64_t h : *towned) {
                    const auto it = ctx.entities.find(h);
                    if (it == ctx.entities.end()) continue;
                    const std::string& t = it->second->type;
                    if (t == "Solid" || t == "Trace" || t == "3dFace") continue;
                    ExpandEntity(*it->second, inner, depth + 1, ctx);
                }
                ctx.hosts.pop_back();
                ctx.path.pop_back();
                return;
            }
        }
    }

    if ((e.type == "Solid3d" || e.type == "Region" || e.type == "Body") &&
        !e.vertices.empty()) {
        std::vector<std::pair<Point, Point>> edges;
        BuildAcisEdges(e.vertices, &edges);
        if (edges.empty()) return;
        for (const auto& [pa, pb] : edges) {
            EntityInfo line = e;
            line.type = "Line";
            line.vertices.clear();
            line.start = pa;
            line.end = pb;
            EntityInfo out = TransformInfo(line, xf);
            if (!ctx.hosts.empty()) {
                out.block_host_handle = ctx.hosts.back()->handle;
                if (inherited_ink.has_rgb) {
                    out.has_inherited_true_color = true;
                    out.inherited_true_color = inherited_ink.rgb;
                } else if (inherited_ink.aci >= 1) {
                    out.inherited_color_index = inherited_ink.aci;
                }
            }
            ctx.out_entities->push_back(std::move(out));
            ctx.out_shapes->push_back(SvgShape::kLine);

            if (ctx.world_ledger != nullptr) ctx.world_ledger->entities.push_back(xf);
        }
        return;
    }

    if (!IsInsertType(e.type)) {
        const SvgShape shape = SvgShapeOf(e);
        if (shape == SvgShape::kSkip) return;

        ctx.out_entities->push_back(e);
        EntityInfo& out = ctx.out_entities->back();
        ApplyBlockTransformInPlace(out, e, xf);

        if (e.type == "Polyline2D" && out.bulges.empty()) {
            const auto bit = ctx.poly2d_bulges.find(e.handle);
            if (bit != ctx.poly2d_bulges.end() && out.vertices.size() >= 2 &&
                bit->second.size() == out.vertices.size())
                out.bulges = bit->second;
        }

        if (xf.Det() < 0.0 && !out.bulges.empty())
            for (double& b : out.bulges) b = -b;

        if (e.type == "Polyline2D" && out.vertex_start_widths.empty() &&
            out.vertex_end_widths.empty()) {
            const auto sit = ctx.poly2d_start_widths.find(e.handle);
            const auto eit = ctx.poly2d_end_widths.find(e.handle);
            if (sit != ctx.poly2d_start_widths.end() &&
                eit != ctx.poly2d_end_widths.end() && out.vertices.size() >= 2 &&
                sit->second.size() == out.vertices.size() &&
                eit->second.size() == out.vertices.size()) {
                std::vector<double> sw(sit->second.size(), 0.0);
                std::vector<double> ew(eit->second.size(), 0.0);
                bool any_width = false;
                for (std::size_t i = 0; i < sw.size(); ++i) {
                    const double raw_s = sit->second[i];
                    const double raw_e = eit->second[i];
                    const double def_s = std::isfinite(out.pline_start_width) &&
                                                 out.pline_start_width > 0.0
                                             ? out.pline_start_width
                                             : 0.0;
                    const double def_e = std::isfinite(out.pline_end_width) &&
                                                 out.pline_end_width > 0.0
                                             ? out.pline_end_width
                                             : 0.0;
                    sw[i] = std::isfinite(raw_s) ? (raw_s >= 0.0 ? raw_s : def_s) : def_s;
                    ew[i] = std::isfinite(raw_e) ? (raw_e >= 0.0 ? raw_e : def_e) : def_e;
                    if (sw[i] > 0.0 || ew[i] > 0.0) any_width = true;
                }
                if (any_width) {
                    out.vertex_start_widths = std::move(sw);
                    out.vertex_end_widths = std::move(ew);
                }
            }
        }
        if (!ctx.hosts.empty()) {
            out.block_host_handle = ctx.hosts.back()->handle;

            if (ctx.hosts.back()->type != "Table" &&
                dwg::rendering::Lineweight::HundredthsMm(out.line_weight_raw) ==
                    dwg::rendering::Lineweight::kByBlock) {
                std::int16_t host_raw = -1;
                if (ResolveInheritedLineWeight(ctx.hosts, host_raw))
                    out.inherited_line_weight_raw = host_raw;
            }
            if (out.ltype_flags == 1) {
                const std::vector<double>* pat = nullptr;
                if (ResolveInheritedDashPattern(ctx.hosts, pat))
                    out.inherited_dash_pattern = ScaledCopy(*pat, xf.AvgScale());
            }

            if (inherited_ink.has_rgb) {
                out.has_inherited_true_color = true;
                out.inherited_true_color = inherited_ink.rgb;
            } else if (inherited_ink.aci >= 1) {
                out.inherited_color_index = inherited_ink.aci;
            }
        }
        ctx.out_shapes->push_back(shape);
        if (ctx.world_ledger != nullptr) ctx.world_ledger->entities.push_back(xf);
        return;
    }

    const auto hdr_it =
        e.block_handle != 0 ? ctx.headers.find(e.block_handle) : ctx.headers.end();
    const BlockHeaderInfo* header = hdr_it != ctx.headers.end() ? hdr_it->second : nullptr;

    const std::vector<std::uint64_t>* owned = nullptr;
    if (header != nullptr) {
        if (header->owned_resolved) {
            owned = &header->owned;
        } else {
            const auto d = ctx.derived_owned.find(header->handle);
            if (d != ctx.derived_owned.end()) owned = &d->second;
        }
    }
    const bool expandable =
        header != nullptr && owned != nullptr && !owned->empty() &&
        depth < kMaxBlockDepth &&
        std::find(ctx.path.begin(), ctx.path.end(), e.block_handle) == ctx.path.end();
    if (!expandable) {

        if (header == nullptr || owned == nullptr || owned->empty())
            ++ctx.stats->unresolved_inserts;
        else
            ++ctx.stats->insert_cycles;
        ctx.out_entities->push_back(TransformInfo(e, xf));
        ctx.out_shapes->push_back(SvgShape::kInsertMarker);
        if (ctx.world_ledger != nullptr) ctx.world_ledger->entities.push_back(xf);
        return;
    }

    ++ctx.stats->expanded_inserts;
    if (ctx.insert_anchors != nullptr) {
        EntityInfo anchor = TransformInfo(e, xf);

        if (!ctx.hosts.empty()) anchor.block_host_handle = ctx.hosts.back()->handle;
        ctx.insert_anchors->push_back(std::move(anchor));
        if (ctx.world_ledger != nullptr) ctx.world_ledger->anchors.push_back(xf);
    }
    ctx.path.push_back(e.block_handle);
    ctx.hosts.push_back(&e);

    std::int16_t cols = 1;
    std::int16_t rows = 1;
    if (e.is_minsert) {
        cols = e.minsert_cols < 1 ? 1 : e.minsert_cols;
        rows = e.minsert_rows < 1 ? 1 : e.minsert_rows;
        const long long count = static_cast<long long>(cols) * rows;
        if (count <= 1 || count > kMaxArrayInstances ||
            !std::isfinite(e.minsert_col_spacing) || !std::isfinite(e.minsert_row_spacing)) {
            cols = 1;
            rows = 1;
        }
    }
    for (std::int16_t r = 0; r < rows; ++r) {
        for (std::int16_t c = 0; c < cols; ++c) {
            BlockXform inner = xf.Compose(MakeInsertXform(e, *header));
            if (e.is_minsert && (c != 0 || r != 0)) {

                const double cos_r = std::cos(e.rotation);
                const double sin_r = std::sin(e.rotation);
                inner.tx += cos_r * (c * e.minsert_col_spacing) -
                            sin_r * (r * e.minsert_row_spacing);
                inner.ty += sin_r * (c * e.minsert_col_spacing) +
                            cos_r * (r * e.minsert_row_spacing);
            }
            for (const std::uint64_t h : *owned) {
                const auto it = ctx.entities.find(h);
                if (it != ctx.entities.end())
                    ExpandEntity(*it->second, inner, depth + 1, ctx);
            }
        }
    }
    ctx.hosts.pop_back();
    ctx.path.pop_back();
}

}

double BlockXform::AvgScale() const noexcept {
    return (std::hypot(a, b) + std::hypot(c, d)) * 0.5;
}

std::optional<BlockXform> BlockXform::Inverse() const noexcept {
    const double det = Det();
    if (!std::isfinite(det) || std::abs(det) < 1e-12) return std::nullopt;
    const double k = 1.0 / det;
    BlockXform r;
    r.a = d * k;
    r.b = -b * k;
    r.c = -c * k;
    r.d = a * k;

    r.tx = -(r.a * tx + r.c * ty);
    r.ty = -(r.b * tx + r.d * ty);
    return r;
}

BlockXform MakeInsertXform(const EntityInfo& ins, const BlockHeaderInfo& header) {
    const double cos_r = std::cos(ins.rotation);
    const double sin_r = std::sin(ins.rotation);
    const BlockXform rot{cos_r, sin_r, -sin_r, cos_r, 0.0, 0.0};
    const BlockXform scl{ins.scale_x, 0.0, 0.0, ins.scale_y, 0.0, 0.0};
    BlockXform mir{};
    if (ins.extrusion_z < 0.0) mir.a = -1.0;

    const BlockXform linear = rot.Compose(scl).Compose(mir);

    BlockXform out = linear;
    out.tx = ins.center.x - (linear.a * header.base_x + linear.c * header.base_y);
    out.ty = ins.center.y - (linear.b * header.base_x + linear.d * header.base_y);
    return out;
}

namespace {

struct ShapeLinearPlacement {
    double size = 1.0;
    double rotation = 0.0;
    double width_factor = 1.0;
    double oblique = 0.0;
};

bool DecomposeShapeLinear(const EntityInfo& e, const BlockXform& xf,
                          ShapeLinearPlacement* out) {
    if (out == nullptr || !(e.height > 0.0) || !std::isfinite(e.height) ||
        !std::isfinite(e.rotation) || !std::isfinite(xf.a) || !std::isfinite(xf.b) ||
        !std::isfinite(xf.c) || !std::isfinite(xf.d) || xf.Det() == 0.0) {
        return false;
    }

    const double raw_wf = e.text_width_factor;
    const double w0 =
        (std::isfinite(raw_wf) && raw_wf != 0.0) ? raw_wf : 1.0;
    double q0 = 0.0;
    if (std::isfinite(e.oblique_angle)) {
        q0 = std::tan(e.oblique_angle);
        if (!std::isfinite(q0)) q0 = 0.0;
    }

    const double cr = std::cos(e.rotation);
    const double sr = std::sin(e.rotation);

    const double h00 = cr * w0;
    const double h01 = cr * q0 - sr;
    const double h10 = sr * w0;
    const double h11 = sr * q0 + cr;

    const double m00 = e.height * (xf.a * h00 + xf.c * h10);
    const double m01 = e.height * (xf.a * h01 + xf.c * h11);
    const double m10 = e.height * (xf.b * h00 + xf.d * h10);
    const double m11 = e.height * (xf.b * h01 + xf.d * h11);
    if (!std::isfinite(m00) || !std::isfinite(m01) || !std::isfinite(m10) ||
        !std::isfinite(m11)) {
        return false;
    }

    const double phi = std::atan2(m10, m00);
    const double cp = std::cos(phi);
    const double sp = std::sin(phi);
    const double u00 = cp * m00 + sp * m10;
    const double u01 = cp * m01 + sp * m11;
    const double u11 = -sp * m01 + cp * m11;
    constexpr double kDegenerateEps = 1e-12;
    if (std::abs(u00) < kDegenerateEps || std::abs(u11) < kDegenerateEps) return false;

    double size = u11;
    double rotation = phi;
    if (size < 0.0) {

        size = -size;
        rotation += std::acos(-1.0);
    }

    const double width_factor = u00 / u11;
    const double shear = u01 / u11;
    if (!(size > 0.0) || !std::isfinite(size) || !std::isfinite(rotation) ||
        !std::isfinite(width_factor) || !std::isfinite(shear)) {
        return false;
    }

    out->size = size;
    out->rotation = rotation;
    out->width_factor = width_factor;
    out->oblique = std::atan(shear);
    return std::isfinite(out->oblique);
}

bool IsSimilarityXform(const BlockXform& xf, double* scale_out) {
    if (scale_out == nullptr) return false;
    const double s = xf.AvgScale();
    if (!(s > 1e-12) || !std::isfinite(s)) return false;
    const double u2 = xf.a * xf.a + xf.b * xf.b;
    const double v2 = xf.c * xf.c + xf.d * xf.d;
    const double uv = xf.a * xf.c + xf.b * xf.d;
    const double tol = 1e-8 * s * s;
    if (std::abs(u2 - v2) > tol || std::abs(uv) > tol) return false;
    *scale_out = s;
    return true;
}

void TransformSplineGeometry(EntityInfo& out, const EntityInfo& e, const BlockXform& xf,
                             double s) {
    if (e.type != "Spline") return;
    const auto dir = [&](const Point& v) { return xf.ApplyLinear(v); };
    const double z = e.vertices.empty() ? 0.0 : e.vertices.front().z;
    if (e.spline_nurbs) {
        if (!out.spline_ctrl_x.empty() &&
            out.spline_ctrl_x.size() == out.spline_ctrl_y.size()) {
            for (std::size_t i = 0; i < out.spline_ctrl_x.size(); ++i) {
                const Point q = xf.Apply(
                    Point{out.spline_ctrl_x[i], out.spline_ctrl_y[i], z});
                out.spline_ctrl_x[i] = q.x;
                out.spline_ctrl_y[i] = q.y;
            }
        } else if (!out.vertices.empty()) {
            out.spline_ctrl_x.clear();
            out.spline_ctrl_y.clear();
            out.spline_ctrl_x.reserve(out.vertices.size());
            out.spline_ctrl_y.reserve(out.vertices.size());
            for (const auto& p : out.vertices) {
                out.spline_ctrl_x.push_back(p.x);
                out.spline_ctrl_y.push_back(p.y);
            }
        }
        for (auto& p : out.spline_fit_points) p = xf.Apply(p);
        out.spline_begin_tangent = dir(e.spline_begin_tangent);
        out.spline_end_tangent = dir(e.spline_end_tangent);
        return;
    }
    for (auto& p : out.spline_fit_points) p = xf.Apply(p);
    double fit_scale = 0.0;
    if (IsSimilarityXform(xf, &fit_scale)) {
        const auto fit_dir = [&](const Point& v) {
            Point t = dir(v);
            t.x /= fit_scale;
            t.y /= fit_scale;
            return t;
        };
        out.spline_begin_tangent = fit_dir(e.spline_begin_tangent);
        out.spline_end_tangent = fit_dir(e.spline_end_tangent);
        if (!out.spline_ctrl_x.empty() &&
            out.spline_ctrl_x.size() == out.spline_ctrl_y.size()) {
            for (std::size_t i = 0; i < out.spline_ctrl_x.size(); ++i) {
                const Point q = xf.Apply(
                    Point{out.spline_ctrl_x[i], out.spline_ctrl_y[i], z});
                out.spline_ctrl_x[i] = q.x;
                out.spline_ctrl_y[i] = q.y;
            }
        }
        if (std::abs(fit_scale - 1.0) > 1e-12)
            for (auto& k : out.spline_knots) k *= fit_scale;
        return;
    }

    std::vector<double> cx = e.spline_ctrl_x;
    std::vector<double> cy = e.spline_ctrl_y;
    std::vector<double> knots = e.spline_knots;
    if (cx.empty() || cx.size() != cy.size() || cx.size() <= 3 ||
        knots.size() != cx.size() + 4) {
        std::vector<dwg::core::Vec3> fit;
        fit.reserve(e.spline_fit_points.size());
        for (const auto& p : e.spline_fit_points) fit.push_back({p.x, p.y, p.z});
        std::vector<dwg::core::Vec3> ctrl;
        if (dwg::core::FitSplineCubicCurve(
                fit, {e.spline_begin_tangent.x, e.spline_begin_tangent.y,
                      e.spline_begin_tangent.z},
                {e.spline_end_tangent.x, e.spline_end_tangent.y,
                 e.spline_end_tangent.z},
                &ctrl, &knots) &&
            ctrl.size() > 3 && knots.size() == ctrl.size() + 4) {
            cx.clear();
            cy.clear();
            cx.reserve(ctrl.size());
            cy.reserve(ctrl.size());
            for (const auto& p : ctrl) {
                cx.push_back(p.x);
                cy.push_back(p.y);
            }
        } else {
            cx.clear();
            cy.clear();
        }
    }
    if (!cx.empty() && cx.size() == cy.size() && knots.size() == cx.size() + 4) {
        out.spline_nurbs = true;
        out.spline_degree = 3;
        out.spline_rational = false;
        out.spline_weights.clear();
        out.spline_ctrl_x.clear();
        out.spline_ctrl_y.clear();
        out.vertices.clear();
        out.spline_ctrl_x.reserve(cx.size());
        out.spline_ctrl_y.reserve(cx.size());
        out.vertices.reserve(cx.size());
        for (std::size_t i = 0; i < cx.size(); ++i) {
            const Point q = xf.Apply(Point{cx[i], cy[i], z});
            out.spline_ctrl_x.push_back(q.x);
            out.spline_ctrl_y.push_back(q.y);
            out.vertices.push_back(q);
        }
        out.spline_knots = std::move(knots);
        out.spline_begin_tangent = dir(e.spline_begin_tangent);
        out.spline_end_tangent = dir(e.spline_end_tangent);
    } else {
        out.spline_begin_tangent = dir(e.spline_begin_tangent);
        out.spline_end_tangent = dir(e.spline_end_tangent);
    }
    (void)s;
}

}

void ApplyBlockTransformInPlace(EntityInfo& out, const EntityInfo& e, const BlockXform& xf) {

    if (xf.IsIdentity()) return;
    const double s = xf.AvgScale();
    switch (SvgShapeOf(e)) {
        case SvgShape::kLine:
            out.start = xf.Apply(e.start);
            out.end = xf.Apply(e.end);
            break;
        case SvgShape::kCircle:
            out.center = xf.Apply(e.center);
            out.radius = e.radius * s;
            break;
        case SvgShape::kArc: {
            out.center = xf.Apply(e.center);
            out.radius = e.radius * s;

            const double phi = std::atan2(xf.b, xf.a);
            if (xf.Det() < 0.0) {
                out.start_angle = phi - e.end_angle;
                out.end_angle = phi - e.start_angle;
            } else {
                out.start_angle = e.start_angle + phi;
                out.end_angle = e.end_angle + phi;
            }
            break;
        }
        case SvgShape::kPoint:
        case SvgShape::kInsertMarker:
        case SvgShape::kTolerance:
            out.center = xf.Apply(e.center);
            break;
        case SvgShape::kPolyline:
        case SvgShape::kPolygon:
            for (auto& p : out.vertices) p = xf.Apply(p);

            if (e.type == "Spline") {
                out.spline_begin_tangent = xf.ApplyLinear(e.spline_begin_tangent);
                out.spline_end_tangent = xf.ApplyLinear(e.spline_end_tangent);
            }
            break;
        case SvgShape::kHatch:

            for (auto& ring : out.hatch_rings)
                for (auto& p : ring) p = xf.Apply(p);
            for (auto& seg : out.hatch_pattern_segments) {
                seg.first = xf.Apply(seg.first);
                seg.second = xf.Apply(seg.second);
            }
            break;
        case SvgShape::kDimension:
            for (auto& p : out.vertices) p = xf.Apply(p);
            out.center = xf.Apply(e.center);
            break;
        case SvgShape::kShape:

            out.center = xf.Apply(e.center);
            if (ShapeLinearPlacement shape_place;
                DecomposeShapeLinear(e, xf, &shape_place)) {
                out.height = shape_place.size;
                out.rotation = shape_place.rotation;
                out.text_width_factor = shape_place.width_factor;
                out.oblique_angle = shape_place.oblique;
            } else {
                out.height = e.height * s;
                out.rotation = e.rotation + std::atan2(xf.b, xf.a);
            }
            break;
        case SvgShape::kText:
            out.center = xf.Apply(e.center);

            out.start = xf.Apply(e.start);
            out.alignment_point = xf.Apply(e.alignment_point);
            out.height = e.height * s;

            out.rotation = e.rotation + std::atan2(xf.b, xf.a);
            break;
        case SvgShape::kRect:
            out.center = xf.Apply(e.center);
            out.width = e.width * s;
            out.height = e.height * s;
            break;
        case SvgShape::kTable:
            out.center = xf.Apply(e.center);
            for (auto& w : out.table_col_widths) w *= s;
            for (auto& h : out.table_row_heights) h *= s;
            break;
        case SvgShape::kEllipse:
            out.center = xf.Apply(e.center);
            out.start = xf.ApplyLinear(e.start);
            out.radius = std::sqrt(out.start.x * out.start.x + out.start.y * out.start.y);

            if (xf.Det() < 0.0) {
                out.start_angle = -e.end_angle;
                out.end_angle = -e.start_angle;
            }
            break;
        case SvgShape::kMLeader:

            for (auto& p : out.vertices) p = xf.Apply(p);
            for (auto& p : out.mleader_flat_points) p = xf.Apply(p);
            for (auto& node : out.mleader_nodes) {
                for (auto& line : node.lines) {
                    for (auto& p : line.points) p = xf.Apply(p);
                    line.arrow_size *= s;
                }
                node.dogleg_from = xf.Apply(node.dogleg_from);
                node.dogleg_vector = xf.ApplyLinear(node.dogleg_vector);
                node.dogleg_length *= s;
            }
            out.mleader_content_pos = xf.Apply(e.mleader_content_pos);
            out.mleader_text_height = e.mleader_text_height * s;
            out.mleader_content_rotation = e.mleader_content_rotation + std::atan2(xf.b, xf.a);
            break;
        case SvgShape::kSkip:
            break;
    }

    if (e.type == "Spline") TransformSplineGeometry(out, e, xf, s);

    for (auto& d : out.dash_pattern) d *= s;
}

EntityInfo TransformInfo(const EntityInfo& e, const BlockXform& xf) {
    if (xf.IsIdentity()) return e;
    EntityInfo out = e;
    ApplyBlockTransformInPlace(out, e, xf);
    return out;
}

void ExpandForRender(std::span<const EntityInfo> entities,
                     std::span<const BlockHeaderInfo> blocks,
                     std::vector<EntityInfo>& out_entities,
                     std::vector<SvgShape>& out_shapes,
                     SvgRenderStats& stats,
                     const std::vector<std::string>* only_layers,
                     const std::vector<int>* only_colors,
                     const std::vector<std::string>* hidden_layers,
                     std::vector<EntityInfo>* insert_anchors,
                     const std::vector<std::uint64_t>* owner_roots,
                     bool owner_roots_exclude,
                     const LayerRenderPlan* layer_plan,
                     WorldXformLedger* world_ledger,
                     const std::vector<std::uint64_t>* hidden_handles,
                     const std::vector<std::uint64_t>* draw_order) {
    ExpandContext ctx;
    ctx.headers.reserve(blocks.size());
    for (const auto& b : blocks) {
        ctx.headers.emplace(b.handle, &b);
        if (IsLayoutRootLikeName(b.name)) continue;
        ctx.members.insert(b.owned.begin(), b.owned.end());
    }
    ctx.entities.reserve(entities.size());
    for (const auto& e : entities) ctx.entities.emplace(e.handle, &e);

    for (const auto& e : entities) {
        if (e.type != "Vertex2D") continue;
        if (!e.bulges.empty()) ctx.poly2d_bulges[e.owner_handle].push_back(e.bulges.front());
        if (!e.vertex_start_widths.empty())
            ctx.poly2d_start_widths[e.owner_handle].push_back(e.vertex_start_widths.front());
        if (!e.vertex_end_widths.empty())
            ctx.poly2d_end_widths[e.owner_handle].push_back(e.vertex_end_widths.front());
    }

    if (!entities.empty()) {
        std::unordered_map<std::uint64_t, std::vector<std::uint64_t>> by_owner;
        for (const auto& e : entities) {
            if (e.owner_handle == 0) continue;
            const auto it = ctx.headers.find(e.owner_handle);
            if (it == ctx.headers.end()) continue;
            if (it->second->owned_resolved) continue;
            if (IsLayoutRootLikeName(it->second->name)) continue;
            by_owner[e.owner_handle].push_back(e.handle);
        }
        for (auto& [block_handle, handles] : by_owner) {
            ctx.members.insert(handles.begin(), handles.end());

            ctx.derived_owned.emplace(block_handle, std::move(handles));
        }
    }

    ctx.out_entities = &out_entities;
    ctx.out_shapes = &out_shapes;
    ctx.insert_anchors = insert_anchors;
    ctx.stats = &stats;
    ctx.only_layers = only_layers;
    ctx.only_colors = only_colors;
    ctx.hidden_layers = hidden_layers;

    std::unordered_set<std::uint64_t> hidden_handle_set_storage;
    if (hidden_handles != nullptr && !hidden_handles->empty()) {
        hidden_handle_set_storage.reserve(hidden_handles->size() * 2 + 1);
        hidden_handle_set_storage.insert(hidden_handles->begin(), hidden_handles->end());
        ctx.hidden_handle_set = &hidden_handle_set_storage;
    }
    ctx.layer_plan = layer_plan;
    ctx.world_ledger = world_ledger;
    if (ctx.world_ledger != nullptr) {
        ctx.world_ledger->entities.clear();
        ctx.world_ledger->anchors.clear();
    }

    out_entities.clear();
    out_shapes.clear();

    if (out_entities.capacity() < entities.size()) out_entities.reserve(entities.size());
    if (out_shapes.capacity() < entities.size()) out_shapes.reserve(entities.size());

    const auto owner_skipped = [&](const EntityInfo& e) {
        if (owner_roots == nullptr || owner_roots->empty()) return false;
        const bool hit = std::find(owner_roots->begin(), owner_roots->end(),
                                   e.owner_handle) != owner_roots->end();
        return owner_roots_exclude ? hit : !hit;
    };
    std::vector<std::size_t> root_indices;
    root_indices.reserve(entities.size());
    for (std::size_t i = 0; i < entities.size(); ++i) {
        const auto& e = entities[i];
        if (ctx.members.count(e.handle) != 0) continue;
        if (owner_skipped(e)) continue;
        root_indices.push_back(i);
    }

    if (draw_order != nullptr && !draw_order->empty() && root_indices.size() > 1) {
        std::unordered_map<std::uint64_t, std::size_t> rank;
        rank.reserve(draw_order->size() * 2 + 1);
        for (std::size_t i = 0; i < draw_order->size(); ++i) {
            rank.emplace((*draw_order)[i], i);
        }
        const std::size_t tail = draw_order->size();
        std::stable_sort(root_indices.begin(), root_indices.end(),
                         [&](std::size_t a, std::size_t b) {
                             const auto ra = rank.find(entities[a].handle);
                             const auto rb = rank.find(entities[b].handle);
                             const std::size_t va = ra != rank.end() ? ra->second : tail;
                             const std::size_t vb = rb != rank.end() ? rb->second : tail;
                             return va < vb;
                         });
    }
    for (const std::size_t idx : root_indices) {
        ExpandEntity(entities[idx], BlockXform{}, 0, ctx);
    }
    stats.expanded_entities = out_entities.size();
}

}
