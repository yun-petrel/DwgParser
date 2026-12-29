#include "dwg/core/objects/wipeout_geometry_codec.hpp"

#include <cmath>

namespace dwg::core::objects {
namespace {

constexpr std::int64_t kMaxClipVerts = 8192;

bool IsPlausible(const WipeoutGeometry& g) noexcept {
    if (g.clip_boundary_type != 1 && g.clip_boundary_type != 2) return false;
    const std::size_t need = g.clip_boundary_type == 1 ? 2u : 3u;
    if (g.clip_vertices.size() < need) return false;
    if (!std::isfinite(g.image_width) || !std::isfinite(g.image_height)) return false;
    for (const auto& p : g.clip_vertices) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
    }
    return true;
}

bool ReadFields(io::BitReader& br, DwgVersion version, bool with_inline_handles,
                WipeoutGeometry* g) {
    g->class_version = br.ReadBL();
    br.Read3BD(g->insert_point.x, g->insert_point.y, g->insert_point.z);
    br.Read3BD(g->u_vector.x, g->u_vector.y, g->u_vector.z);
    br.Read3BD(g->v_vector.x, g->v_vector.y, g->v_vector.z);
    g->image_width = br.ReadRD();
    g->image_height = br.ReadRD();

    g->has_inline_handles = with_inline_handles;
    g->image_def = with_inline_handles ? br.ReadHandle() : io::HandleReference{};
    g->display_props = br.ReadBS();
    g->clipping = br.ReadB();
    g->brightness = br.ReadRC();
    g->contrast = br.ReadRC();
    g->fade = br.ReadRC();
    g->image_def_reactor = with_inline_handles ? br.ReadHandle() : io::HandleReference{};

    if (IsR2010Plus(version)) g->clip_mode = br.ReadB();
    g->clip_boundary_type = br.ReadBS();
    std::int64_t count = g->clip_boundary_type == 1 ? 2 : 0;
    if (g->clip_boundary_type != 1) {
        count = br.ReadBL();
        if (count < 0 || count > kMaxClipVerts) return false;
    }
    g->clip_vertices.clear();
    g->clip_vertices.reserve(static_cast<std::size_t>(count));
    for (std::int64_t i = 0; i < count; ++i) {
        Vec2 v{};
        br.Read2RD(v.x, v.y);
        g->clip_vertices.push_back(v);
    }
    return true;
}

}

bool TryParseWipeoutGeometry(io::BitReader& br, DwgVersion version, WipeoutGeometry* out) {
    if (out == nullptr) return false;
    const std::int64_t start = br.BitPosition();

    try {
        *out = WipeoutGeometry{};
        if (ReadFields(br, version, true, out) && IsPlausible(*out)) {
            return true;
        }
    } catch (const io::BitStreamError&) {

    }

    br.SeekBits(start);
    *out = WipeoutGeometry{};
    try {
        if (!ReadFields(br, version, false, out)) return false;
    } catch (const io::BitStreamError&) {
        return false;
    }
    return IsPlausible(*out);
}

void WriteWipeoutGeometry(io::BitWriter& w, DwgVersion version, const WipeoutGeometry& g) {
    w.WriteBL(static_cast<std::uint32_t>(g.class_version));
    w.Write3BD(g.insert_point.x, g.insert_point.y, g.insert_point.z);
    w.Write3BD(g.u_vector.x, g.u_vector.y, g.u_vector.z);
    w.Write3BD(g.v_vector.x, g.v_vector.y, g.v_vector.z);
    w.WriteRD(g.image_width);
    w.WriteRD(g.image_height);

    if (g.has_inline_handles) w.WriteHandleRef(g.image_def.code, g.image_def.value);
    w.WriteBS(g.display_props);
    w.WriteB(g.clipping);
    w.WriteRC(g.brightness);
    w.WriteRC(g.contrast);
    w.WriteRC(g.fade);
    if (g.has_inline_handles) {
        w.WriteHandleRef(g.image_def_reactor.code, g.image_def_reactor.value);
    }

    if (IsR2010Plus(version)) w.WriteB(g.clip_mode);
    w.WriteBS(g.clip_boundary_type);
    if (g.clip_boundary_type != 1) {
        w.WriteBL(static_cast<std::uint32_t>(g.clip_vertices.size()));
    }
    for (const auto& v : g.clip_vertices) {
        w.WriteRD(v.x);
        w.WriteRD(v.y);
    }
}

}
