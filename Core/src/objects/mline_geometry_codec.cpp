#include "dwg/core/objects/mline_geometry_codec.hpp"

#include <cmath>

namespace dwg::core::objects {
namespace {

constexpr int kMaxLines = 64;
constexpr int kMaxVerts = 20000;
constexpr int kMaxParams = 20000;

bool AllFinite(std::initializer_list<double> xs) noexcept {
    for (const double x : xs) {
        if (!std::isfinite(x)) return false;
    }
    return true;
}

}

bool TryParseMlineFrame(io::BitReader& br, MlineGeometry* out) {
    if (out == nullptr) return false;
    try {
        out->scale = br.ReadBD();
        out->justification = br.ReadRC();
        br.Read3BD(out->base_point.x, out->base_point.y, out->base_point.z);
        br.Read3BD(out->extrusion.x, out->extrusion.y, out->extrusion.z);
        out->flags = br.ReadBS();
        const std::uint8_t num_lines = br.ReadRC();
        const std::int16_t num_verts = br.ReadBS();
        if (!AllFinite({out->scale, out->base_point.x, out->base_point.y,
                        out->base_point.z, out->extrusion.x, out->extrusion.y,
                        out->extrusion.z})) {
            return false;
        }
        if (num_lines < 1 || num_lines > kMaxLines || num_verts < 0 ||
            num_verts > kMaxVerts) {
            return false;
        }
        out->num_lines = num_lines;
        out->vertices.reserve(static_cast<std::size_t>(num_verts));
        for (std::int16_t vi = 0; vi < num_verts; ++vi) {
            MlineVertexData vertex;
            br.Read3BD(vertex.position.x, vertex.position.y, vertex.position.z);
            br.Read3BD(vertex.direction.x, vertex.direction.y, vertex.direction.z);
            br.Read3BD(vertex.miter.x, vertex.miter.y, vertex.miter.z);
            if (!AllFinite({vertex.position.x, vertex.position.y, vertex.position.z,
                            vertex.direction.x, vertex.direction.y,
                            vertex.direction.z, vertex.miter.x, vertex.miter.y,
                            vertex.miter.z})) {
                return false;
            }
            vertex.lines.reserve(num_lines);
            for (std::uint8_t li = 0; li < num_lines; ++li) {
                MlineLineParams line;
                const std::int16_t num_seg = br.ReadBS();
                if (num_seg < 0 || num_seg > kMaxParams) return false;
                line.segment_params.reserve(static_cast<std::size_t>(num_seg));
                for (std::int16_t i = 0; i < num_seg; ++i) {
                    const double v = br.ReadBD();
                    if (!std::isfinite(v)) return false;
                    line.segment_params.push_back(v);
                }
                const std::int16_t num_area = br.ReadBS();
                if (num_area < 0 || num_area > kMaxParams) return false;
                line.area_fill_params.reserve(static_cast<std::size_t>(num_area));
                for (std::int16_t i = 0; i < num_area; ++i) {
                    const double v = br.ReadBD();
                    if (!std::isfinite(v)) return false;
                    line.area_fill_params.push_back(v);
                }
                vertex.lines.push_back(std::move(line));
            }
            out->vertices.push_back(std::move(vertex));
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteMlineFrame(io::BitWriter& w, const MlineGeometry& g) {
    w.WriteBD(g.scale);
    w.WriteRC(g.justification);
    w.Write3BD(g.base_point.x, g.base_point.y, g.base_point.z);
    w.Write3BD(g.extrusion.x, g.extrusion.y, g.extrusion.z);
    w.WriteBS(g.flags);
    w.WriteRC(g.num_lines);
    w.WriteBS(static_cast<std::int16_t>(g.vertices.size()));
    for (const auto& v : g.vertices) {
        w.Write3BD(v.position.x, v.position.y, v.position.z);
        w.Write3BD(v.direction.x, v.direction.y, v.direction.z);
        w.Write3BD(v.miter.x, v.miter.y, v.miter.z);
        for (const auto& line : v.lines) {
            w.WriteBS(static_cast<std::int16_t>(line.segment_params.size()));
            for (const double d : line.segment_params) w.WriteBD(d);
            w.WriteBS(static_cast<std::int16_t>(line.area_fill_params.size()));
            for (const double d : line.area_fill_params) w.WriteBD(d);
        }
    }
}

}
