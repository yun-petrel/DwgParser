#include <cmath>

#include "dwg/core/model/entities/wipeout.hpp"
#include "dwg/core/objects/reader/entity_reader.hpp"
#include "entity_reader_families.hpp"

namespace dwg::core::objects::families {
namespace {

bool IsPlausible(const Wipeout& w) noexcept {
    const std::int16_t t = w.ClipBoundaryType();
    if (t != 1 && t != 2) return false;
    const std::size_t need = t == 1 ? 2u : 3u;
    if (w.ClipVertices().size() < need) return false;
    if (!std::isfinite(w.ImageWidth()) || !std::isfinite(w.ImageHeight())) return false;
    for (const auto& p : w.ClipVertices()) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
    }
    return true;
}

void ReadFields(io::BitReader& br, DwgVersion version, bool with_inline_handles, Wipeout& w) {
    w.SetClassVersion(br.ReadBL());
    double px = 0.0, py = 0.0, pz = 0.0;
    br.Read3BD(px, py, pz);
    w.SetInsertPoint(Vec3{px, py, pz});
    double ux = 0.0, uy = 0.0, uz = 0.0;
    br.Read3BD(ux, uy, uz);
    w.SetUVector(Vec3{ux, uy, uz});
    double vx = 0.0, vy = 0.0, vz = 0.0;
    br.Read3BD(vx, vy, vz);
    w.SetVVector(Vec3{vx, vy, vz});
    w.SetImageWidth(br.ReadRD());
    w.SetImageHeight(br.ReadRD());

    w.SetHasInlineHandles(with_inline_handles);
    if (with_inline_handles) {
        w.SetImageDefHandle(br.ReadHandle().value);
    } else {
        w.SetImageDefHandle(0);
    }
    w.SetDisplayProps(br.ReadBS());
    w.SetClipping(br.ReadB());
    w.SetBrightness(br.ReadRC());
    w.SetContrast(br.ReadRC());
    w.SetFade(br.ReadRC());
    if (with_inline_handles) {
        w.SetImageDefReactorHandle(br.ReadHandle().value);
    } else {
        w.SetImageDefReactorHandle(0);
    }
    if (IsR2010Plus(version)) w.SetClipMode(br.ReadB());
    const std::int16_t boundary_type = br.ReadBS();
    w.SetClipBoundaryType(boundary_type);
    std::int64_t count = boundary_type == 1 ? 2 : 0;
    if (boundary_type != 1) {
        count = br.ReadBL();

        if (count < 0 || count > 8192) return;
    }
    auto& verts = w.MutableClipVertices();
    verts.clear();
    verts.reserve(static_cast<std::size_t>(count));
    for (std::int64_t i = 0; i < count; ++i) {
        double x = 0.0, y = 0.0;
        br.Read2RD(x, y);
        verts.push_back(Vec2{x, y});
    }
}

}

std::unique_ptr<Entity> ReadWipeout(io::BitReader& br, DwgVersion version,
                                    std::uint64_t handle) {
    const std::int64_t start = br.BitPosition();

    auto wipeout = std::make_unique<Wipeout>(handle);
    bool ok = true;
    try {
        ReadFields(br, version, true, *wipeout);
        ok = IsPlausible(*wipeout);
    } catch (const io::BitStreamError&) {
        ok = false;
    }
    if (ok) return wipeout;

    br.SeekBits(start);
    wipeout = std::make_unique<Wipeout>(handle);
    ReadFields(br, version, false, *wipeout);
    if (!IsPlausible(*wipeout)) return nullptr;
    return wipeout;
}

}
