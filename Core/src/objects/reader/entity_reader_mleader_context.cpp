#include "dwg/core/model/entities/mleader_context_capture.hpp"

#include <exception>
#include <string>

#include "entity_reader_families.hpp"
#include "dwg/core/io/bit_reader.hpp"

namespace dwg::core {
namespace {

constexpr std::int64_t kMlCtxMaxRoots = 4096;
constexpr std::int64_t kMlCtxMaxLines = 4096;
constexpr std::int64_t kMlCtxMaxPoints = 100000;
constexpr std::int64_t kMlCtxMaxBreaks = 100000;

void FailFrame(MLeaderObjectContextDataCapture& cap, const io::BitReader& br,
               std::int64_t data_start, std::string_view why) {
    cap.captured = false;
    cap.fail_reason = std::string("MLCTX@") + std::string(why) + ":";
    cap.fail_bit = br.BitPosition() - data_start;
}

MlCtxVec ReadMlCtxVec(io::BitReader& br) {
    MlCtxVec v;
    br.Read3BD(v.x, v.y, v.z);
    return v;
}

MlCtxColor ReadMlCtxColor(io::BitReader& br) {
    MlCtxColor c;
    c.index = br.ReadBS();
    c.rgb = static_cast<std::uint32_t>(br.ReadBL());
    const auto flag = static_cast<std::uint8_t>(br.ReadRC());
    if (flag < 4) {
        if ((flag & 1) != 0) c.name = br.ReadTV();
        if ((flag & 2) != 0) c.book = br.ReadTV();
    }
    return c;
}

bool TryReadMlCtxCommonHead(std::span<const std::uint8_t> data, DwgVersion version,
                            std::int64_t carry_start_bit,
                            std::int64_t handle_stream_start_bit,
                            std::int64_t body_start_bit, std::int64_t body_end_bit,
                            std::uint16_t legacy_codepage,
                            MLeaderObjectContextDataCapture& cap, io::BitReader& br,
                            io::BitReader& string_stream, std::int64_t& hs,
                            std::int64_t& data_start, std::int64_t& num_reactors,
                            bool& xdic_missing) {
    const bool r2004 = IsR2004Plus(version), r2007 = IsR2007Plus(version),
               r2010 = IsR2010Plus(version), r2013 = static_cast<std::uint16_t>(version) >=
                                                   static_cast<std::uint16_t>(DwgVersion::kAc1027);
    num_reactors = -1;
    xdic_missing = false;

    br.SetStringMode(r2007 ? io::StringMode::kTu : io::StringMode::kTv);
    br.SetLegacyCodepage(legacy_codepage);
    br.SeekBits(carry_start_bit);
    data_start = br.BitPosition();

    if (!r2010) {
        const auto rl = br.ReadRL();
        hs = body_start_bit + static_cast<std::int64_t>(rl);
        cap.source_data_bits = static_cast<std::int64_t>(rl);
    } else {
        hs = handle_stream_start_bit;
        cap.source_data_bits = hs - data_start;
    }
    if (hs <= br.BitPosition() || hs > body_end_bit) {
        FailFrame(cap, br, data_start, "帧界");
        return false;
    }

    (void)br.ReadHandle();
    if (!objects::families::SkipEed(br)) {
        FailFrame(cap, br, data_start, "EED");
        return false;
    }
    num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100000) {
        FailFrame(cap, br, data_start, "num_reactors");
        return false;
    }
    xdic_missing = r2004 && br.ReadB();
    if (r2013) (void)br.ReadB();

    std::int64_t stop_bit = hs;
    if (r2007) {
        const auto bitsize = static_cast<std::uint32_t>(hs - body_start_bit);
        if (objects::families::LocateStringArea(data, static_cast<std::size_t>(body_start_bit / 8),
                                                bitsize, &string_stream)) {
            stop_bit = string_stream.BitPosition();
            string_stream.SetStringMode(io::StringMode::kTu);
            string_stream.SetLegacyCodepage(legacy_codepage);
            br.AttachStringStream(&string_stream);
        } else {
            stop_bit = hs - 1;
        }
    }
    cap.stop_bit = stop_bit;
    return true;
}

void ReadMlCtxHandleStream(std::span<const std::uint8_t> data, DwgVersion version,
                           std::int64_t handle_stream_start_bit, std::int64_t body_end_bit,
                           std::uint64_t mapped_handle, MLeaderObjectContextDataCapture& cap,
                           const std::vector<MlCtxLineCapture*>& line_slots,
                           std::int64_t num_reactors, bool xdic_missing, bool r2004,
                           bool has_text, bool has_block) {
    try {
        io::BitReader hb(data, 0);
        hb.SetStringMode(IsR2007Plus(version) ? io::StringMode::kTu : io::StringMode::kTv);
        hb.SeekBits(handle_stream_start_bit);
        cap.owner_handle = hb.ReadHandle().Resolve(mapped_handle);
        cap.reactor_handles.reserve(static_cast<std::size_t>(num_reactors));
        for (std::int64_t i = 0; i < num_reactors; ++i) {
            cap.reactor_handles.push_back(hb.ReadHandle().Resolve(mapped_handle));
        }
        if (!r2004 || !xdic_missing) cap.xdic_handle = hb.ReadHandle().Resolve(mapped_handle);
        cap.scale_handle = hb.ReadHandle().Resolve(mapped_handle);
        for (auto* line : line_slots) {
            line->ltype_handle = hb.ReadHandle().Resolve(mapped_handle);
            line->arrow_handle = hb.ReadHandle().Resolve(mapped_handle);
        }
        if (has_text) cap.text_style_handle = hb.ReadHandle().Resolve(mapped_handle);
        else if (has_block) cap.block_record_handle = hb.ReadHandle().Resolve(mapped_handle);

        const std::int64_t pad = body_end_bit - hb.BitPosition();
        if (pad < 0 || pad > 7) {
            cap.entries_captured = false;
            cap.entries_fail_reason = "句柄流余 " + std::to_string(pad) + "（根 " +
                                      std::to_string(cap.roots.size()) + " / 线 " +
                                      std::to_string(line_slots.size()) + "）";
            return;
        }
        cap.handle_stream_pad_bits = pad;
        cap.entries_captured = true;
        cap.entries_fail_reason.clear();
    } catch (const io::BitStreamError& e) {

        cap.entries_captured = false;
        cap.entries_fail_reason = e.what();
    }
}

}

MLeaderObjectContextDataCapture TryDecodeMLeaderObjectContextData(
    std::span<const std::uint8_t> data, DwgVersion version,
    std::int64_t carry_start_bit, std::int64_t handle_stream_start_bit,
    std::int64_t body_start_bit, std::int64_t body_end_bit, std::uint64_t mapped_handle,
    std::uint16_t legacy_codepage) {
    MLeaderObjectContextDataCapture cap;
    cap.handle = mapped_handle;
    const bool r2004 = IsR2004Plus(version), r2010 = IsR2010Plus(version);

    try {
        io::BitReader br(data, 0);
        io::BitReader string_stream(data, 0);
        std::int64_t hs = 0, data_start = 0, num_reactors = 0;
        bool xdic_missing = false;
        if (!TryReadMlCtxCommonHead(data, version, carry_start_bit, handle_stream_start_bit,
                                    body_start_bit, body_end_bit, legacy_codepage, cap, br,
                                    string_stream, hs, data_start, num_reactors,
                                    xdic_missing)) {
            return cap;
        }
        const std::int64_t stop_bit = cap.stop_bit;

        std::vector<MlCtxLineCapture*> line_slots;

        cap.class_version = br.ReadBS();
        cap.is_default = br.ReadB();

        const std::int64_t num_roots = br.ReadBL();
        if (num_roots < 0 || num_roots > kMlCtxMaxRoots) {
            FailFrame(cap, br, data_start, "num_leader_roots");
            return cap;
        }
        cap.roots.reserve(static_cast<std::size_t>(num_roots));
        for (std::int64_t i = 0; i < num_roots; ++i) {
            MlCtxRootCapture root;
            root.has_last_leader_line_point = br.ReadB();
            root.has_dogleg = br.ReadB();

            if (root.has_last_leader_line_point) {
                const auto s = br.BitPosition();
                root.last_leader_line_point = ReadMlCtxVec(br);
                root.last_pt_anchor = {s, br.BitPosition()};
            }
            if (root.has_dogleg) {
                const auto s = br.BitPosition();
                root.dogleg_vector = ReadMlCtxVec(br);
                root.dogleg_vec_anchor = {s, br.BitPosition()};
            }
            const std::int64_t root_breaks = br.ReadBL();
            if (root_breaks < 0 || root_breaks > kMlCtxMaxBreaks) {
                FailFrame(cap, br, data_start, "root.num_breaks");
                return cap;
            }
            root.breaks.reserve(static_cast<std::size_t>(root_breaks));
            for (std::int64_t k = 0; k < root_breaks; ++k) {
                const auto s = br.BitPosition();
                MlCtxBreak b;
                b.start = ReadMlCtxVec(br);
                b.end = ReadMlCtxVec(br);
                root.breaks.push_back(b);
                root.break_vec_anchors.push_back({s, br.BitPosition()});
            }
            root.branch_index = br.ReadBL();
            const auto dl_s = br.BitPosition();
            root.dogleg_length = br.ReadBD();
            root.dogleg_length_anchor = {dl_s, br.BitPosition()};

            const std::int64_t num_lines = br.ReadBL();
            if (num_lines < 0 || num_lines > kMlCtxMaxLines) {
                FailFrame(cap, br, data_start, "root.num_lines");
                return cap;
            }
            root.lines.reserve(static_cast<std::size_t>(num_lines));
            for (std::int64_t l = 0; l < num_lines; ++l) {
                MlCtxLineCapture line;
                const std::int64_t num_points = br.ReadBL();
                if (num_points < 0 || num_points > kMlCtxMaxPoints) {
                    FailFrame(cap, br, data_start, "line.num_points");
                    return cap;
                }
                line.points.reserve(static_cast<std::size_t>(num_points));
                for (std::int64_t p = 0; p < num_points; ++p) {
                    const auto s = br.BitPosition();
                    line.points.push_back(ReadMlCtxVec(br));
                    line.point_anchors.push_back({s, br.BitPosition()});
                }
                const std::int64_t line_breaks = br.ReadBL();
                if (line_breaks < 0 || line_breaks > kMlCtxMaxBreaks) {
                    FailFrame(cap, br, data_start, "line.num_breaks");
                    return cap;
                }
                line.breaks.reserve(static_cast<std::size_t>(line_breaks));
                for (std::int64_t k = 0; k < line_breaks; ++k) {
                    const auto s = br.BitPosition();
                    MlCtxBreak b;
                    b.start = ReadMlCtxVec(br);
                    b.end = ReadMlCtxVec(br);
                    line.breaks.push_back(b);
                    line.break_anchors.push_back({s, br.BitPosition()});
                }
                line.line_index = br.ReadBL();
                if (r2010) {
                    line.type = br.ReadBS();
                    line.color = ReadMlCtxColor(br);
                    line.line_weight = br.ReadBL();
                    const auto as_s = br.BitPosition();
                    line.arrow_size = br.ReadBD();
                    line.arrow_size_anchor = {as_s, br.BitPosition()};
                    line.flags = br.ReadBL();
                }
                root.lines.push_back(std::move(line));
            }
            if (r2010) {
                const auto ad_s = br.BitPosition();
                root.attach_dir = br.ReadBS();
                root.attach_dir_anchor = {ad_s, br.BitPosition()};
            }
            cap.roots.push_back(std::move(root));
        }

        if (r2010) {
            for (auto& root : cap.roots) {
                for (auto& line : root.lines) line_slots.push_back(&line);
            }
        }

        const auto cs_s = br.BitPosition();
        cap.context_scale_value = br.ReadBD();
        cap.context_scale = {cs_s, br.BitPosition()};
        cap.content_base = ReadMlCtxVec(br);
        const auto b0 = br.BitPosition();
        cap.text_height = br.ReadBD();
        const auto b1 = br.BitPosition();
        cap.arrow_size = br.ReadBD();
        const auto b2 = br.BitPosition();
        cap.landing_gap = br.ReadBD();
        const auto b3 = br.BitPosition();
        cap.scalar_block = {b0, b3};
        cap.text_height_bits = static_cast<int>(b1 - b0);
        cap.arrow_size_bits = static_cast<int>(b2 - b1);
        cap.landing_gap_bits = static_cast<int>(b3 - b2);

        const auto tl_s = br.BitPosition();
        cap.text_left_value = br.ReadBS();
        cap.text_left = {tl_s, br.BitPosition()};
        const auto tr_s = br.BitPosition();
        cap.text_right_value = br.ReadBS();
        cap.text_right = {tr_s, br.BitPosition()};
        const auto ta_s = br.BitPosition();
        cap.text_angle_type_value = br.ReadBS();
        cap.text_angle_type = {ta_s, br.BitPosition()};
        const auto tal_s = br.BitPosition();
        cap.text_alignment_value = br.ReadBS();
        cap.text_alignment = {tal_s, br.BitPosition()};

        cap.has_text_content = br.ReadB();
        if (cap.has_text_content) {
            const auto lbl_s = br.BitPosition();
            cap.text_label = br.ReadTV();
            const auto lbl_e = br.BitPosition();
            cap.text_label_source = cap.text_label;

            (void)lbl_s;
            (void)lbl_e;
            const auto tn_s = br.BitPosition();
            cap.text_normal_value = ReadMlCtxVec(br);
            cap.text_normal = {tn_s, br.BitPosition()};
            const auto tloc_s = br.BitPosition();
            cap.text_location_value = ReadMlCtxVec(br);
            cap.text_location = {tloc_s, br.BitPosition()};
            const auto tdir_s = br.BitPosition();
            cap.text_direction_value = ReadMlCtxVec(br);
            cap.text_direction = {tdir_s, br.BitPosition()};
            const auto trot_s = br.BitPosition();
            cap.text_rotation = br.ReadBD();
            cap.text_rotation_range = {trot_s, br.BitPosition()};
            const auto tw_s = br.BitPosition();
            cap.text_boundary_width = br.ReadBD();
            cap.text_boundary_width_range = {tw_s, br.BitPosition()};
            const auto th_s = br.BitPosition();
            cap.text_boundary_height = br.ReadBD();
            cap.text_boundary_height_range = {th_s, br.BitPosition()};
            const auto tls_s = br.BitPosition();
            cap.line_spacing_factor = br.ReadBD();
            cap.line_spacing_factor_range = {tls_s, br.BitPosition()};
            const auto lss_s = br.BitPosition();
            cap.line_spacing_style = br.ReadBS();
            cap.line_spacing_style_range = {lss_s, br.BitPosition()};
            cap.text_color = ReadMlCtxColor(br);
            const auto ap_s = br.BitPosition();
            cap.text_alignment_point = br.ReadBS();
            cap.text_alignment_point_range = {ap_s, br.BitPosition()};
            const auto fd_s = br.BitPosition();
            cap.flow_direction = br.ReadBS();
            cap.flow_direction_range = {fd_s, br.BitPosition()};
            cap.background_color = ReadMlCtxColor(br);
            const auto bgs_s = br.BitPosition();
            cap.background_scale = br.ReadBD();
            cap.background_scale_range = {bgs_s, br.BitPosition()};
            const auto bgt_s = br.BitPosition();
            cap.background_transparency = br.ReadBL();
            cap.background_transparency_range = {bgt_s, br.BitPosition()};
            const auto bf_s = br.BitPosition();
            cap.background_fill_enabled = br.ReadB();
            cap.background_fill = {bf_s, br.BitPosition()};
            const auto bm_s = br.BitPosition();
            cap.background_mask_fill_on = br.ReadB();
            cap.background_mask_fill = {bm_s, br.BitPosition()};
            const auto ct_s = br.BitPosition();
            cap.column_type = br.ReadBS();
            cap.column_type_range = {ct_s, br.BitPosition()};
            const auto iha_s = br.BitPosition();
            cap.text_height_automatic = br.ReadB();
            cap.text_height_auto = {iha_s, br.BitPosition()};
            const auto cw_s = br.BitPosition();
            cap.column_width = br.ReadBD();
            cap.column_width_range = {cw_s, br.BitPosition()};
            const auto cg_s = br.BitPosition();
            cap.column_gutter = br.ReadBD();
            cap.column_gutter_range = {cg_s, br.BitPosition()};
            const auto cfr_s = br.BitPosition();
            cap.column_flow_reversed = br.ReadB();
            cap.column_flow_reversed_range = {cfr_s, br.BitPosition()};
            const auto csz_s = br.BitPosition();
            const std::int64_t num_col_sizes = br.ReadBL();
            if (num_col_sizes < 0 || num_col_sizes > kMlCtxMaxPoints) {
                FailFrame(cap, br, data_start, "num_column_sizes");
                return cap;
            }
            cap.column_sizes.reserve(static_cast<std::size_t>(num_col_sizes));
            for (std::int64_t i = 0; i < num_col_sizes; ++i) cap.column_sizes.push_back(br.ReadBD());
            cap.column_sizes_range = {csz_s, br.BitPosition()};
            const auto wb_s = br.BitPosition();
            cap.word_break = br.ReadB();
            cap.word_break_range = {wb_s, br.BitPosition()};
            const auto ut_s = br.BitPosition();
            cap.unknown_tail_bit = br.ReadB();
            cap.unknown_tail = {ut_s, br.BitPosition()};
        } else {
            cap.has_block_content = br.ReadB();
            if (cap.has_block_content) {
                cap.block_normal = ReadMlCtxVec(br);
                cap.block_location = ReadMlCtxVec(br);
                cap.block_scale = ReadMlCtxVec(br);
                cap.block_rotation = br.ReadBD();
                cap.block_color = ReadMlCtxColor(br);
                cap.block_transform.reserve(16);
                for (int i = 0; i < 16; ++i) cap.block_transform.push_back(br.ReadBD());
            }
        }

        const auto bp_s = br.BitPosition();
        cap.base_point_value = ReadMlCtxVec(br);
        cap.base_point = {bp_s, br.BitPosition()};
        const auto bd_s = br.BitPosition();
        cap.base_direction_value = ReadMlCtxVec(br);
        cap.base_direction = {bd_s, br.BitPosition()};
        const auto bv_s = br.BitPosition();
        cap.base_vertical_value = ReadMlCtxVec(br);
        cap.base_vertical = {bv_s, br.BitPosition()};
        cap.normal_reversed = br.ReadB();
        if (r2010) {
            const auto tta_s = br.BitPosition();
            cap.text_top_attachment_value = br.ReadBS();
            cap.text_top_attachment = {tta_s, br.BitPosition()};
            const auto ttb_s = br.BitPosition();
            cap.text_bottom_attachment_value = br.ReadBS();
            cap.text_bottom_attachment = {ttb_s, br.BitPosition()};
        }

        if (br.BitPosition() != stop_bit) {
            FailFrame(cap, br, data_start,
                      "停点 " + std::to_string(br.BitPosition() - stop_bit));
            return cap;
        }
        cap.num_reactors = num_reactors;
        cap.xdic_missing = xdic_missing;
        cap.walk_end_bit = br.BitPosition();
        cap.fail_reason.clear();
        cap.captured = true;

        ReadMlCtxHandleStream(data, version, handle_stream_start_bit, body_end_bit,
                              mapped_handle, cap, line_slots, num_reactors, xdic_missing,
                              r2004, cap.has_text_content, cap.has_block_content);
        return cap;
    } catch (const io::BitStreamError& e) {

        cap.captured = false;
        cap.fail_reason = std::string("MLCTX@位流错误:") + e.what();
        return cap;
    }
}

}
