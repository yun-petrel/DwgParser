#include "dwg/core/objects/mleader_geometry_codec.hpp"

#include <utility>

#include "dwg/core/model/aci_palette.hpp"
#include "tv_codepage.hpp"

namespace dwg::core::objects {
namespace {

std::size_t DecodeUtf8Cp(const std::string& s, std::size_t i, std::uint32_t* cp) {
    const auto b0 = static_cast<std::uint8_t>(s[i]);
    auto need = [&](std::size_t n) {
        if (i + n > s.size()) return false;
        for (std::size_t k = 1; k <= n; ++k) {
            if ((static_cast<std::uint8_t>(s[i + k]) & 0xC0) != 0x80) return false;
        }
        return true;
    };
    if (b0 < 0x80) { *cp = b0; return 1; }
    if ((b0 & 0xE0) == 0xC0 && need(1)) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x1F) << 6) |
              (static_cast<std::uint8_t>(s[i + 1]) & 0x3F);
        return 2;
    }
    if ((b0 & 0xF0) == 0xE0 && need(2)) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x0F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 6) |
              static_cast<std::uint8_t>(s[i + 2]) & 0x3F;
        return 3;
    }
    if ((b0 & 0xF8) == 0xF0 && need(3)) {
        *cp = (static_cast<std::uint32_t>(b0 & 0x07) << 18) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 1]) & 0x3F) << 12) |
              (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[i + 2]) & 0x3F) << 6) |
              static_cast<std::uint8_t>(s[i + 3]) & 0x3F;
        return 4;
    }
    *cp = 0xFFFD;
    return 1;
}

void AppendUtf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::vector<std::uint16_t> ToUtf16Units(const std::string& utf8) {
    std::vector<std::uint16_t> units;
    std::size_t i = 0;
    while (i < utf8.size()) {
        std::uint32_t cp = 0;
        i += DecodeUtf8Cp(utf8, i, &cp);
        if (cp >= 0x10000) {
            units.push_back(static_cast<std::uint16_t>(0xD800 + ((cp - 0x10000) >> 10)));
            units.push_back(static_cast<std::uint16_t>(0xDC00 + ((cp - 0x10000) & 0x3FF)));
        } else {
            units.push_back(static_cast<std::uint16_t>(cp));
        }
    }
    return units;
}

std::string Utf16UnitsToUtf8(const std::vector<std::uint16_t>& units) {
    std::string out;
    for (std::size_t i = 0; i < units.size(); ++i) {
        const std::uint16_t c = units[i];
        if (c == 0) continue;
        if (c >= 0xD800 && c <= 0xDBFF) {
            if (i + 1 < units.size()) {
                const std::uint16_t c2 = units[++i];
                if (c2 >= 0xDC00 && c2 <= 0xDFFF) {
                    AppendUtf8(out, 0x10000u + ((static_cast<std::uint32_t>(c) - 0xD800u) << 10) +
                                        (static_cast<std::uint32_t>(c2) - 0xDC00u));
                } else {
                    AppendUtf8(out, 0xFFFD);
                    if (c2 != 0 && !(c2 >= 0xD800 && c2 <= 0xDFFF)) AppendUtf8(out, c2);
                }
            } else {
                AppendUtf8(out, 0xFFFD);
            }
            continue;
        }
        if (c >= 0xDC00 && c <= 0xDFFF) {
            AppendUtf8(out, 0xFFFD);
            continue;
        }
        AppendUtf8(out, c);
    }
    return out;
}

bool TryReadTuString(io::BitReader& s, std::string* value, bool* trailing_nul) {
    const std::int16_t len = s.ReadBS();
    if (len < 0) return false;
    if (len == 0) {
        value->clear();
        *trailing_nul = false;
        return true;
    }
    if (static_cast<std::size_t>(len) > s.BytesRemaining() / 2) return false;
    std::vector<std::uint16_t> units(static_cast<std::size_t>(len));
    for (std::int16_t i = 0; i < len; ++i) units[static_cast<std::size_t>(i)] = s.ReadRS();
    *trailing_nul = units.back() == 0;
    *value = Utf16UnitsToUtf8(units);
    return true;
}

void WriteTvTu(io::BitWriter& w, const std::string& value, bool trailing_nul) {
    std::vector<std::uint16_t> units = ToUtf16Units(value);
    if (trailing_nul) units.push_back(0);
    if (units.empty()) {
        w.WriteBS(0);
        return;
    }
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

MLeaderColorValue ReadColor(io::BitReader& br, bool cmc) {
    MLeaderColorValue c;
    if (cmc) {
        c.index = br.ReadBS();
        c.rgb = static_cast<std::uint32_t>(br.ReadBL());
        c.flag = static_cast<std::uint8_t>(br.ReadRC());
        if (c.flag < 4) {
            if ((c.flag & 1) != 0) {
                c.name = br.ReadTV();
                c.name_trailing_nul = br.LastTvTrailingNul();
            }
            if ((c.flag & 2) != 0) {
                c.book_name = br.ReadTV();
                c.book_name_trailing_nul = br.LastTvTrailingNul();
            }
        }
        return c;
    }
    c.index = br.ReadBS();
    return c;
}

void ReadBreakPairs(io::BitReader& br, std::int64_t n, std::vector<MLeaderBreakPair>* out) {
    for (std::int64_t k = 0; k < n; ++k) {
        MLeaderBreakPair bp;
        br.Read3BD(bp.from.x, bp.from.y, bp.from.z);
        br.Read3BD(bp.to.x, bp.to.y, bp.to.z);
        out->push_back(std::move(bp));
    }
}

bool ParseLeaders(io::BitReader& br, bool r2010_plus, bool cmc, MLeaderGeometry* out) {
    const std::int64_t num_leaders = br.ReadBL();
    if (num_leaders < 0 || num_leaders > 5000) return false;
    out->leaders.reserve(static_cast<std::size_t>(num_leaders));
    for (std::int64_t i = 0; i < num_leaders; ++i) {
        MLeaderNodeValue node;
        node.has_last_leader_line_point = br.ReadB();
        node.has_dogleg = br.ReadB();
        if (node.has_last_leader_line_point)
            br.Read3BD(node.last_leader_line_point.x, node.last_leader_line_point.y,
                       node.last_leader_line_point.z);
        if (node.has_dogleg)
            br.Read3BD(node.dogleg_vector.x, node.dogleg_vector.y, node.dogleg_vector.z);
        const std::int64_t num_breaks = br.ReadBL();
        if (num_breaks < 0 || num_breaks > 5000) return false;
        ReadBreakPairs(br, num_breaks, &node.breaks);
        node.branch_index = br.ReadBL();
        node.dogleg_length = br.ReadBD();
        const std::int64_t num_lines = br.ReadBL();
        if (num_lines < 0 || num_lines > 5000) return false;
        node.lines.reserve(static_cast<std::size_t>(num_lines));
        for (std::int64_t l = 0; l < num_lines; ++l) {
            MLeaderLineValue line;
            const std::int64_t num_points = br.ReadBL();
            if (num_points < 0 || num_points > 100000) return false;
            line.points.reserve(static_cast<std::size_t>(num_points));
            for (std::int64_t p = 0; p < num_points; ++p) {
                Vec3 v{};
                br.Read3BD(v.x, v.y, v.z);
                line.points.push_back(v);
            }
            const std::int64_t line_breaks = br.ReadBL();
            if (line_breaks < 0 || line_breaks > 5000) return false;
            ReadBreakPairs(br, line_breaks, &line.breaks);
            line.line_index = br.ReadBL();
            if (r2010_plus) {
                line.type = br.ReadBS();
                line.color = ReadColor(br, cmc);
                line.line_weight = br.ReadBL();
                line.arrow_size = br.ReadBD();
                line.flags = br.ReadBL();
            }
            node.lines.push_back(std::move(line));
        }
        if (r2010_plus) node.attach_dir = br.ReadBS();
        out->leaders.push_back(std::move(node));
    }
    return true;
}

bool ParseContext(io::BitReader& br, bool cmc, MLeaderGeometry* out) {
    out->context_scale = br.ReadBD();
    br.Read3BD(out->content_base.x, out->content_base.y, out->content_base.z);
    out->mtext_height = br.ReadBD();
    out->ctx_arrow_size = br.ReadBD();
    out->landing_gap = br.ReadBD();
    out->ctx_text_left = br.ReadBS();
    out->ctx_text_right = br.ReadBS();
    out->ctx_text_angle_type = br.ReadBS();
    out->ctx_text_alignment = br.ReadBS();

    out->has_text_content = br.ReadB();
    if (out->has_text_content) {
        out->content_text = br.ReadTV();
        out->content_text_trailing_nul = br.LastTvTrailingNul();
        br.Read3BD(out->content_normal.x, out->content_normal.y, out->content_normal.z);
        br.Read3BD(out->content_location.x, out->content_location.y, out->content_location.z);
        br.Read3BD(out->content_direction.x, out->content_direction.y, out->content_direction.z);
        out->content_rotation = br.ReadBD();
        out->content_width = br.ReadBD();
        out->content_height = br.ReadBD();
        out->mtext_line_spacing_factor = br.ReadBD();
        out->mtext_line_spacing_style = br.ReadBS();
        out->context_text_color = ReadColor(br, cmc);
        out->mtext_alignment = br.ReadBS();
        out->mtext_flow = br.ReadBS();
        out->context_background_color = ReadColor(br, cmc);
        out->mtext_bg_scale = br.ReadBD();
        out->mtext_bg_transparency = br.ReadBL();
        out->mtext_is_bg_fill = br.ReadB();
        out->mtext_is_bg_mask_fill = br.ReadB();
        out->mtext_col_type = br.ReadBS();
        out->mtext_is_height_auto = br.ReadB();
        out->mtext_col_width = br.ReadBD();
        out->mtext_col_gutter = br.ReadBD();
        out->mtext_is_col_flow_reversed = br.ReadB();
        const std::int64_t num_col_sizes = br.ReadBL();
        if (num_col_sizes < 0 || num_col_sizes > 100000) return false;
        out->mtext_col_sizes.reserve(static_cast<std::size_t>(num_col_sizes));
        for (std::int64_t i = 0; i < num_col_sizes; ++i) out->mtext_col_sizes.push_back(br.ReadBD());
        out->mtext_word_break = br.ReadB();

        out->mtext_unknown_tail_bit = br.ReadB();
    } else {
        out->has_block_content = br.ReadB();
        if (out->has_block_content) {
            br.Read3BD(out->context_block_normal.x, out->context_block_normal.y,
                       out->context_block_normal.z);
            br.Read3BD(out->context_block_location.x, out->context_block_location.y,
                       out->context_block_location.z);
            br.Read3BD(out->context_block_scale.x, out->context_block_scale.y,
                       out->context_block_scale.z);
            out->context_block_rotation = br.ReadBD();
            out->context_block_color = ReadColor(br, cmc);
            for (int i = 0; i < 16; ++i) out->context_block_transform[i] = br.ReadBD();
        }
    }

    br.Read3BD(out->base.x, out->base.y, out->base.z);
    br.Read3BD(out->base_dir.x, out->base_dir.y, out->base_dir.z);
    br.Read3BD(out->base_vert.x, out->base_vert.y, out->base_vert.z);
    out->is_normal_reversed = br.ReadB();
    return true;
}

void ParseTopCommon(io::BitReader& br, bool cmc, MLeaderGeometry* out) {
    out->override_flags = br.ReadBL();
    out->type_bs = br.ReadBS();
    out->top_line_color = ReadColor(br, cmc);
    out->top_line_weight = br.ReadBL();
    out->has_landing = br.ReadB();
    out->has_dogleg = br.ReadB();
    out->dogleg_length = br.ReadBD();
    out->top_arrow_size = br.ReadBD();
    out->style_content = br.ReadBS();
    out->text_left = br.ReadBS();
    out->text_right = br.ReadBS();
    out->text_angle_type = br.ReadBS();
    out->text_alignment = br.ReadBS();
    out->top_text_color = ReadColor(br, cmc);
    out->has_text_frame = br.ReadB();
    out->top_block_color = ReadColor(br, cmc);
    br.Read3BD(out->block_scale.x, out->block_scale.y, out->block_scale.z);
    out->block_rotation = br.ReadBD();
    out->style_attachment = br.ReadBS();
    out->is_annotative = br.ReadB();
}

bool ParseCommonTail(io::BitReader& br, MLeaderGeometry* out) {
    const std::int64_t num_block_labels = br.ReadBL();
    if (num_block_labels < 0 || num_block_labels > 5000) return false;
    out->block_labels.reserve(static_cast<std::size_t>(num_block_labels));
    for (std::int64_t i = 0; i < num_block_labels; ++i) {
        MLeaderBlockLabelValue label;
        label.text = br.ReadTV();
        label.text_trailing_nul = br.LastTvTrailingNul();
        label.ui_index = br.ReadBS();
        label.width = br.ReadBD();
        out->block_labels.push_back(std::move(label));
    }
    out->is_neg_text_dir = br.ReadB();
    out->ipe_alignment = br.ReadBS();
    out->justification = br.ReadBS();
    out->scale_factor = br.ReadBD();
    return true;
}

}

bool TryParseMLeaderFrame(io::BitReader& br, DwgVersion version, MLeaderGeometry* out) {
    if (out == nullptr) return false;

    const bool r2010_plus = IsR2010Plus(version);
    const bool r2013_plus = static_cast<std::uint16_t>(version) >=
                            static_cast<std::uint16_t>(DwgVersion::kAc1027);
    const bool cmc = IsR2004Plus(version);
    try {
        if (r2010_plus) {
            const std::int64_t class_version = br.ReadBS();
            if (class_version < 1 || class_version > 10) return false;
            out->class_version = static_cast<std::int16_t>(class_version);
        }

        out->has_string_region = br.StringStreamStartBit() > 0;

        if (!ParseLeaders(br, r2010_plus, cmc, out)) return false;
        if (!ParseContext(br, cmc, out)) return false;
        if (r2010_plus) {
            out->ctx_text_top = br.ReadBS();
            out->ctx_text_bottom = br.ReadBS();
        }
        ParseTopCommon(br, cmc, out);

        if (!r2010_plus) {

            const std::int64_t num_arrowheads = br.ReadBL();
            if (num_arrowheads < 0 || num_arrowheads > 5000) return false;
            out->arrowhead_defaults.reserve(static_cast<std::size_t>(num_arrowheads));
            for (std::int64_t i = 0; i < num_arrowheads; ++i)
                out->arrowhead_defaults.push_back(br.ReadB() ? 1 : 0);
        }
        if (!ParseCommonTail(br, out)) return false;

        if (r2010_plus) {
            out->attach_dir = br.ReadBS();
            out->attach_top = br.ReadBS();
            out->attach_bottom = br.ReadBS();
            if (r2013_plus) out->is_text_extended = br.ReadB();

            const std::int64_t string_start = br.StringStreamStartBit();
            if (string_start > 0 && br.BitPosition() != string_start) return false;
        }
    } catch (const io::BitStreamError&) {
        return false;
    }
    return true;
}

void WriteMLeaderFrame(io::BitWriter& w, DwgVersion version, const MLeaderGeometry& g,
                       Diagnostics* diags) {
    const bool r2007 = IsR2007Plus(version);
    const bool r2010_plus = IsR2010Plus(version);
    const bool r2013_plus = static_cast<std::uint16_t>(version) >=
                            static_cast<std::uint16_t>(DwgVersion::kAc1027);
    const bool cmc = IsR2004Plus(version);
    const bool central = r2007 && g.has_string_region;

    std::vector<std::pair<std::string, bool>> strings;
    auto tv = [&](const std::string& v, bool trailing_nul) {
        if (central) {
            strings.emplace_back(v, trailing_nul);
        } else if (r2007) {
            WriteTvTu(w, v, trailing_nul);
        } else {
            WriteTvCodepage(w, v, trailing_nul, diags);
        }
    };
    auto color = [&](const MLeaderColorValue& c) {
        if (cmc) {
            w.WriteBS(c.index);
            w.WriteBL(c.rgb);
            w.WriteRC(c.flag);
            if (c.flag < 4) {
                if ((c.flag & 1) != 0) tv(c.name, c.name_trailing_nul);
                if ((c.flag & 2) != 0) tv(c.book_name, c.book_name_trailing_nul);
            }
        } else {

            std::int16_t aci = c.index;
            if (c.flag == 0) {
                const std::uint32_t method = (c.rgb >> 24) & 0xFFu;
                const std::uint32_t payload = c.rgb & 0xFFFFFFu;
                if (method == 0xC0) {
                    aci = 256;
                } else if (method == 0xC1) {
                    aci = 0;
                } else if (method == 0xC3 && payload >= 1 && payload <= 255) {
                    aci = static_cast<std::int16_t>(payload);
                } else if (method == 0xC8) {
                    aci = 257;
                } else if (method == 0xC2) {
                    const int found = aci_palette::FromPackedRgb(payload);
                    if (found > 0 && found < aci_palette::kCount)
                        aci = static_cast<std::int16_t>(found);
                }
            }
            w.WriteBS(aci);
        }
    };
    auto breaks = [&](const std::vector<MLeaderBreakPair>& v) {
        w.WriteBL(static_cast<std::uint32_t>(v.size()));
        for (const auto& bp : v) {
            w.Write3BD(bp.from.x, bp.from.y, bp.from.z);
            w.Write3BD(bp.to.x, bp.to.y, bp.to.z);
        }
    };

    if (r2010_plus) w.WriteBS(g.class_version > 0 ? g.class_version : 2);
    w.WriteBL(static_cast<std::uint32_t>(g.leaders.size()));
    for (const auto& node : g.leaders) {
        w.WriteB(node.has_last_leader_line_point);
        w.WriteB(node.has_dogleg);
        if (node.has_last_leader_line_point)
            w.Write3BD(node.last_leader_line_point.x, node.last_leader_line_point.y,
                       node.last_leader_line_point.z);
        if (node.has_dogleg)
            w.Write3BD(node.dogleg_vector.x, node.dogleg_vector.y, node.dogleg_vector.z);
        breaks(node.breaks);
        w.WriteBL(static_cast<std::uint32_t>(node.branch_index));
        w.WriteBD(node.dogleg_length);
        w.WriteBL(static_cast<std::uint32_t>(node.lines.size()));
        for (const auto& line : node.lines) {
            w.WriteBL(static_cast<std::uint32_t>(line.points.size()));
            for (const auto& p : line.points) w.Write3BD(p.x, p.y, p.z);
            breaks(line.breaks);
            w.WriteBL(static_cast<std::uint32_t>(line.line_index));
            if (r2010_plus) {
                w.WriteBS(line.type);
                color(line.color);
                w.WriteBL(static_cast<std::uint32_t>(line.line_weight));
                w.WriteBD(line.arrow_size);
                w.WriteBL(static_cast<std::uint32_t>(line.flags));
            }
        }
        if (r2010_plus) w.WriteBS(node.attach_dir);
    }

    w.WriteBD(g.context_scale);
    w.Write3BD(g.content_base.x, g.content_base.y, g.content_base.z);
    w.WriteBD(g.mtext_height);
    w.WriteBD(g.ctx_arrow_size);
    w.WriteBD(g.landing_gap);
    w.WriteBS(g.ctx_text_left);
    w.WriteBS(g.ctx_text_right);
    w.WriteBS(g.ctx_text_angle_type);
    w.WriteBS(g.ctx_text_alignment);
    w.WriteB(g.has_text_content);
    if (g.has_text_content) {
        tv(g.content_text, g.content_text_trailing_nul);
        w.Write3BD(g.content_normal.x, g.content_normal.y, g.content_normal.z);
        w.Write3BD(g.content_location.x, g.content_location.y, g.content_location.z);
        w.Write3BD(g.content_direction.x, g.content_direction.y, g.content_direction.z);
        w.WriteBD(g.content_rotation);
        w.WriteBD(g.content_width);
        w.WriteBD(g.content_height);
        w.WriteBD(g.mtext_line_spacing_factor);
        w.WriteBS(g.mtext_line_spacing_style);
        color(g.context_text_color);
        w.WriteBS(g.mtext_alignment);
        w.WriteBS(g.mtext_flow);
        color(g.context_background_color);
        w.WriteBD(g.mtext_bg_scale);
        w.WriteBL(static_cast<std::uint32_t>(g.mtext_bg_transparency));
        w.WriteB(g.mtext_is_bg_fill);
        w.WriteB(g.mtext_is_bg_mask_fill);
        w.WriteBS(g.mtext_col_type);
        w.WriteB(g.mtext_is_height_auto);
        w.WriteBD(g.mtext_col_width);
        w.WriteBD(g.mtext_col_gutter);
        w.WriteB(g.mtext_is_col_flow_reversed);
        w.WriteBL(static_cast<std::uint32_t>(g.mtext_col_sizes.size()));
        for (const auto v : g.mtext_col_sizes) w.WriteBD(v);
        w.WriteB(g.mtext_word_break);
        w.WriteB(g.mtext_unknown_tail_bit);
    } else {
        w.WriteB(g.has_block_content);
        if (g.has_block_content) {
            w.Write3BD(g.context_block_normal.x, g.context_block_normal.y,
                       g.context_block_normal.z);
            w.Write3BD(g.context_block_location.x, g.context_block_location.y,
                       g.context_block_location.z);
            w.Write3BD(g.context_block_scale.x, g.context_block_scale.y,
                       g.context_block_scale.z);
            w.WriteBD(g.context_block_rotation);
            color(g.context_block_color);
            for (const auto v : g.context_block_transform) w.WriteBD(v);
        }
    }
    w.Write3BD(g.base.x, g.base.y, g.base.z);
    w.Write3BD(g.base_dir.x, g.base_dir.y, g.base_dir.z);
    w.Write3BD(g.base_vert.x, g.base_vert.y, g.base_vert.z);
    w.WriteB(g.is_normal_reversed);
    if (r2010_plus) {
        w.WriteBS(g.ctx_text_top);
        w.WriteBS(g.ctx_text_bottom);
    }

    w.WriteBL(static_cast<std::uint32_t>(g.override_flags));
    w.WriteBS(g.type_bs);
    color(g.top_line_color);
    w.WriteBL(static_cast<std::uint32_t>(g.top_line_weight));
    w.WriteB(g.has_landing);
    w.WriteB(g.has_dogleg);
    w.WriteBD(g.dogleg_length);
    w.WriteBD(g.top_arrow_size);
    w.WriteBS(g.style_content);
    w.WriteBS(g.text_left);
    w.WriteBS(g.text_right);
    w.WriteBS(g.text_angle_type);
    w.WriteBS(g.text_alignment);
    color(g.top_text_color);
    w.WriteB(g.has_text_frame);
    color(g.top_block_color);
    w.Write3BD(g.block_scale.x, g.block_scale.y, g.block_scale.z);
    w.WriteBD(g.block_rotation);
    w.WriteBS(g.style_attachment);
    w.WriteB(g.is_annotative);

    if (!r2010_plus) {
        w.WriteBL(static_cast<std::uint32_t>(g.arrowhead_defaults.size()));
        for (const auto v : g.arrowhead_defaults) w.WriteB(v != 0);
    }

    w.WriteBL(static_cast<std::uint32_t>(g.block_labels.size()));
    for (const auto& label : g.block_labels) {
        tv(label.text, label.text_trailing_nul);
        w.WriteBS(label.ui_index);
        w.WriteBD(label.width);
    }
    w.WriteB(g.is_neg_text_dir);
    w.WriteBS(g.ipe_alignment);
    w.WriteBS(g.justification);
    w.WriteBD(g.scale_factor);

    if (r2010_plus) {
        w.WriteBS(g.attach_dir);
        w.WriteBS(g.attach_top);
        w.WriteBS(g.attach_bottom);
        if (r2013_plus) w.WriteB(g.is_text_extended);
    }

    if (central) {
        const std::int64_t cs = w.BitPosition();
        for (const auto& [v, nul] : strings) WriteTvTu(w, v, nul);
        WriteStringStreamSize(w, static_cast<std::uint32_t>(w.BitPosition() - cs));
        w.WriteB(true);
    }
}

}
