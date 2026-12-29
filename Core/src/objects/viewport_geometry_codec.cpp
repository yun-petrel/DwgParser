#include "dwg/core/objects/viewport_geometry_codec.hpp"

#include <vector>

#include "tv_codepage.hpp"

namespace dwg::core::objects {
namespace {

bool IsAc1018Plus(DwgVersion v) {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(DwgVersion::kAc1018);
}
bool IsAc1021Plus(DwgVersion v) {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(DwgVersion::kAc1021);
}

std::vector<std::uint16_t> ToUtf16Units(const std::string& value) {
    std::vector<std::uint16_t> units;
    std::size_t i = 0;
    while (i < value.size()) {
        const std::uint32_t cp = static_cast<std::uint8_t>(value[i]);
        if (cp < 0x80) { units.push_back(static_cast<std::uint16_t>(cp)); ++i; continue; }
        std::size_t len = 0; std::uint32_t code = 0;
        if ((cp & 0xE0) == 0xC0) { len = 2; code = cp & 0x1F; }
        else if ((cp & 0xF0) == 0xE0) { len = 3; code = cp & 0x0F; }
        else if ((cp & 0xF8) == 0xF0) { len = 4; code = cp & 0x07; }
        else { units.push_back(0xFFFD); ++i; continue; }
        bool ok = i + len <= value.size();
        for (std::size_t k = 1; ok && k < len; ++k) {
            const std::uint32_t cc = static_cast<std::uint8_t>(value[i + k]);
            if ((cc & 0xC0) != 0x80) { ok = false; break; }
            code = (code << 6) | (cc & 0x3F);
        }
        if (!ok) { units.push_back(0xFFFD); ++i; continue; }
        if (code >= 0x10000) {
            code -= 0x10000;
            units.push_back(static_cast<std::uint16_t>(0xD800 + (code >> 10)));
            units.push_back(static_cast<std::uint16_t>(0xDC00 + (code & 0x3FF)));
        } else {
            units.push_back(static_cast<std::uint16_t>(code));
        }
        i += len;
    }
    return units;
}

bool ReadTuRaw(io::BitReader& s, std::string* value, bool* trailing_nul) {
    const std::int16_t len = s.ReadBS();
    if (len < 0) { value->clear(); *trailing_nul = false; return true; }
    if (static_cast<std::size_t>(len) > s.BytesRemaining() / 2) return false;
    std::vector<std::uint16_t> units(static_cast<std::size_t>(len));
    for (std::int16_t i = 0; i < len; ++i) units[static_cast<std::size_t>(i)] = s.ReadRS();
    *trailing_nul = !units.empty() && units.back() == 0;

    std::string text;
    text.reserve(units.size());
    for (std::size_t i = 0; i < units.size();) {
        const std::uint16_t u = units[i];
        if (u >= 0xD800 && u <= 0xDBFF && i + 1 < units.size()) {
            const std::uint16_t lo = units[i + 1];
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                const std::uint32_t cp = 0x10000 +
                    ((static_cast<std::uint32_t>(u) - 0xD800) << 10) +
                    (static_cast<std::uint32_t>(lo) - 0xDC00);
                text.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                text.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                text.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                text.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                i += 2;
                continue;
            }
        }
        if (u < 0x80) text.push_back(static_cast<char>(u));
        else if (u < 0x800) {
            text.push_back(static_cast<char>(0xC0 | (u >> 6)));
            text.push_back(static_cast<char>(0x80 | (u & 0x3F)));
        } else {
            text.push_back(static_cast<char>(0xE0 | (u >> 12)));
            text.push_back(static_cast<char>(0x80 | ((u >> 6) & 0x3F)));
            text.push_back(static_cast<char>(0x80 | (u & 0x3F)));
        }
        ++i;
    }
    *value = text;
    return true;
}

void WriteTvTu(io::BitWriter& w, const std::string& value, bool trailing_nul) {
    std::vector<std::uint16_t> units = ToUtf16Units(value);
    if (trailing_nul) units.push_back(0);
    if (units.empty()) { w.WriteBS(0); return; }
    w.WriteBS(static_cast<std::int16_t>(units.size()));
    for (const auto u : units) w.WriteRS(u);
}

void WriteStringStreamSize(io::BitWriter& w, std::uint32_t data_size) {
    if (data_size < 0x8000) {
        w.WriteRS(static_cast<std::uint16_t>(data_size));
        return;
    }
    w.WriteRS(static_cast<std::uint16_t>((data_size >> 15) & 0x7FFF));
    w.WriteRS(static_cast<std::uint16_t>((data_size & 0x7FFF) | 0x8000));
}

bool ReadAmbientCmc(io::BitReader& br, io::BitReader* strings, ViewportAmbientColor* out) {
    out->index = br.ReadBS();
    out->rgb = static_cast<std::uint32_t>(br.ReadBL());
    out->flag = br.ReadRC();
    out->has_name = out->flag < 4 && (out->flag & 1) != 0;
    out->has_book = out->flag < 4 && (out->flag & 2) != 0;
    if (out->has_name) {
        if (strings != nullptr) {
            if (!ReadTuRaw(*strings, &out->name, &out->name_trailing_nul)) return false;
        } else {
            out->name = br.ReadTV();
            out->name_trailing_nul = br.LastTvTrailingNul();
        }
    }
    if (out->has_book) {
        if (strings != nullptr) {
            if (!ReadTuRaw(*strings, &out->book, &out->book_trailing_nul)) return false;
        } else {
            out->book = br.ReadTV();
            out->book_trailing_nul = br.LastTvTrailingNul();
        }
    }
    return true;
}

void WriteAmbientCmc(io::BitWriter& w, const ViewportAmbientColor& c) {
    w.WriteBS(c.index);
    w.WriteBL(c.rgb);
    const std::uint8_t flag = static_cast<std::uint8_t>((c.has_name ? 1 : 0) | (c.has_book ? 2 : 0));
    w.WriteRC(flag);

}

}

bool TryParseViewportFrame(io::BitReader& br, io::BitReader* strings,
                           DwgVersion version, ViewportGeometry* out) {
    if (out == nullptr) return false;
    try {
        double x = 0.0, y = 0.0, z = 0.0;
        br.Read3BD(x, y, z);
        out->center_x = x; out->center_y = y; out->elevation = z;
        out->width = br.ReadBD();
        out->height = br.ReadBD();
        br.Read3BD(x, y, z);
        out->view_target_x = x; out->view_target_y = y; out->view_target_z = z;
        br.Read3BD(x, y, z);
        out->view_dir_x = x; out->view_dir_y = y; out->view_dir_z = z;
        out->twist = br.ReadBD();
        out->view_size = br.ReadBD();
        out->lens_length = br.ReadBD();
        out->front_clip_z = br.ReadBD();
        out->back_clip_z = br.ReadBD();
        out->snap_angle = br.ReadBD();
        br.Read2RD(x, y); out->view_center_x = x; out->view_center_y = y;
        br.Read2RD(x, y); out->snap_base_x = x; out->snap_base_y = y;
        br.Read2RD(x, y); out->snap_unit_x = x; out->snap_unit_y = y;
        br.Read2RD(x, y); out->grid_unit_x = x; out->grid_unit_y = y;
        out->circle_zoom = br.ReadBS();
        if (IsAc1021Plus(version)) out->grid_major = br.ReadBS();
        out->num_frozen_layers = static_cast<std::int32_t>(br.ReadBL());
        out->status_flag = static_cast<std::int32_t>(br.ReadBL());
        if (strings != nullptr) {
            if (!ReadTuRaw(*strings, &out->style_sheet, &out->style_sheet_trailing_nul)) return false;
        } else {
            out->style_sheet = br.ReadTV();
            out->style_sheet_trailing_nul = br.LastTvTrailingNul();
        }
        out->render_mode = br.ReadRC();
        out->ucs_at_origin = br.ReadB() != 0;
        out->ucs_vp = br.ReadB() != 0;
        br.Read3BD(x, y, z);
        out->ucs_origin_x = x; out->ucs_origin_y = y; out->ucs_origin_z = z;
        br.Read3BD(x, y, z);
        out->ucs_x_dir_x = x; out->ucs_x_dir_y = y; out->ucs_x_dir_z = z;
        br.Read3BD(x, y, z);
        out->ucs_y_dir_x = x; out->ucs_y_dir_y = y; out->ucs_y_dir_z = z;
        out->ucs_elevation = br.ReadBD();
        out->ucs_ortho_view = br.ReadBS();
        if (IsAc1018Plus(version)) out->shade_plot = br.ReadBS();
        out->has_lighting = IsAc1021Plus(version);
        if (out->has_lighting) {
            out->use_default_lights = br.ReadB() != 0;
            out->lighting_type = br.ReadRC();
            out->brightness = br.ReadBD();
            out->contrast = br.ReadBD();
            if (!ReadAmbientCmc(br, strings, &out->ambient)) return false;
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteViewportFrame(io::BitWriter& w, DwgVersion version, const ViewportGeometry& g,
                        Diagnostics* diags) {
    w.Write3BD(g.center_x, g.center_y, g.elevation);
    w.WriteBD(g.width);
    w.WriteBD(g.height);
    w.Write3BD(g.view_target_x, g.view_target_y, g.view_target_z);
    w.Write3BD(g.view_dir_x, g.view_dir_y, g.view_dir_z);
    w.WriteBD(g.twist);
    w.WriteBD(g.view_size);
    w.WriteBD(g.lens_length);
    w.WriteBD(g.front_clip_z);
    w.WriteBD(g.back_clip_z);
    w.WriteBD(g.snap_angle);
    w.WriteRD(g.view_center_x);
    w.WriteRD(g.view_center_y);
    w.WriteRD(g.snap_base_x);
    w.WriteRD(g.snap_base_y);
    w.WriteRD(g.snap_unit_x);
    w.WriteRD(g.snap_unit_y);
    w.WriteRD(g.grid_unit_x);
    w.WriteRD(g.grid_unit_y);
    w.WriteBS(g.circle_zoom);
    if (IsAc1021Plus(version)) w.WriteBS(g.grid_major);
    w.WriteBL(static_cast<std::uint32_t>(g.num_frozen_layers));
    w.WriteBL(static_cast<std::uint32_t>(g.status_flag));
    if (!IsAc1021Plus(version)) {
        WriteTvCodepage(w, g.style_sheet, g.style_sheet_trailing_nul, diags);
    }
    w.WriteRC(g.render_mode);
    w.WriteB(g.ucs_at_origin);
    w.WriteB(g.ucs_vp);
    w.Write3BD(g.ucs_origin_x, g.ucs_origin_y, g.ucs_origin_z);
    w.Write3BD(g.ucs_x_dir_x, g.ucs_x_dir_y, g.ucs_x_dir_z);
    w.Write3BD(g.ucs_y_dir_x, g.ucs_y_dir_y, g.ucs_y_dir_z);
    w.WriteBD(g.ucs_elevation);
    w.WriteBS(g.ucs_ortho_view);
    if (IsAc1018Plus(version)) w.WriteBS(g.shade_plot);
    if (IsAc1021Plus(version)) {
        w.WriteB(g.use_default_lights);
        w.WriteRC(g.lighting_type);
        w.WriteBD(g.brightness);
        w.WriteBD(g.contrast);
        WriteAmbientCmc(w, g.ambient);
    }
    if (IsAc1021Plus(version)) {

        const std::int64_t cs = w.BitPosition();
        WriteTvTu(w, g.style_sheet, g.style_sheet_trailing_nul);
        if (g.ambient.has_name) WriteTvTu(w, g.ambient.name, g.ambient.name_trailing_nul);
        if (g.ambient.has_book) WriteTvTu(w, g.ambient.book, g.ambient.book_trailing_nul);
        WriteStringStreamSize(w, static_cast<std::uint32_t>(w.BitPosition() - cs));
        w.WriteB(true);
    }
}

}
