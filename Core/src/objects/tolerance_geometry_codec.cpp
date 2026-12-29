#include "dwg/core/objects/tolerance_geometry_codec.hpp"

#include <stdexcept>
#include <string>

#include "dwg/core/diagnostics.hpp"
#include "edit_ops_strings.hpp"
#include "tv_codepage.hpp"

namespace dwg::core::objects {
namespace {

using io::BitReader;
using io::BitWriter;

[[nodiscard]] bool StringsInline(DwgVersion v) {
    return static_cast<std::uint16_t>(v) < static_cast<std::uint16_t>(DwgVersion::kAc1021);
}

void WriteToleranceVectors(BitWriter& w, const ToleranceGeometry& g) {
    w.Write3BD(g.insertion.x, g.insertion.y, g.insertion.z);
    w.Write3BD(g.direction.x, g.direction.y, g.direction.z);
    w.Write3BD(g.normal.x, g.normal.y, g.normal.z);
}

}

bool TryParseToleranceGeometry(io::BitReader& br, DwgVersion version,
                               std::int64_t window_end_bit,
                               ToleranceGeometry* out) {
    if (out == nullptr) return false;
    try {
        double ix = 0.0, iy = 0.0, iz = 0.0;
        br.Read3BD(ix, iy, iz);
        out->insertion = Vec3{ix, iy, iz};
        double dx = 0.0, dy = 0.0, dz = 0.0;
        br.Read3BD(dx, dy, dz);
        out->direction = Vec3{dx, dy, dz};
        double nx = 0.0, ny = 0.0, nz = 1.0;
        br.Read3BD(nx, ny, nz);
        out->normal = Vec3{nx, ny, nz};

        if (StringsInline(version)) {

            out->content_len = br.ReadBS();
            out->content_bytes.clear();
            if (out->content_len > 0) {
                out->content_bytes.resize(static_cast<std::size_t>(out->content_len));
                for (auto& b : out->content_bytes) b = br.ReadRC();
            }
        }

        const std::int64_t pos = br.BitPosition();
        if (pos > window_end_bit) return false;
        out->tail_bit_len = window_end_bit - pos;
        out->tail_bytes.assign(static_cast<std::size_t>((out->tail_bit_len + 7) / 8), 0);
        for (std::int64_t i = 0; i < out->tail_bit_len; ++i) {
            if (br.ReadB()) {
                out->tail_bytes[static_cast<std::size_t>(i >> 3)] |=
                    static_cast<std::uint8_t>(0x80u >> (i & 7));
            }
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteToleranceGeometry(io::BitWriter& w, DwgVersion version,
                            const ToleranceGeometry& g) {
    WriteToleranceVectors(w, g);

    if (StringsInline(version)) {
        w.WriteBS(g.content_len);
        for (const auto b : g.content_bytes) w.WriteRC(b);
    }

    for (std::int64_t i = 0; i < g.tail_bit_len; ++i) {
        w.WriteB(((g.tail_bytes[static_cast<std::size_t>(i >> 3)] >>
                   (7 - (i & 7))) & 1) != 0);
    }
}

bool WriteToleranceGeometryCrossVersion(io::BitWriter& w, DwgVersion dst_version,
                                        const ToleranceGeometry& g, std::string_view text,
                                        Diagnostics* diags) {
    try {
        WriteToleranceVectors(w, g);
        const std::string value(text);
        if (StringsInline(dst_version)) {

            WriteTvCodepage(w, value, false, diags);
            return true;
        }

        const std::int64_t region_start = w.BitPosition();
        w.WriteTU(value);
        const std::int64_t region_bits = w.BitPosition() - region_start;
        if (region_bits <= 0 || region_bits > 0x7FFFFFFF) return false;
        WriteStringFooter(w, static_cast<std::uint32_t>(region_bits));
        w.WriteB(true);
        return true;
    } catch (const std::length_error&) {
        return false;
    } catch (const io::BitStreamError&) {
        return false;
    }
}

}
