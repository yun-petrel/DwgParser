#include "entity_frame_reencoder_geometry.hpp"

#include <cstdlib>

#include "entity_frame_reencoder_block.hpp"
#include "entity_frame_reencoder_ops.hpp"
#include "entity_frame_reencoder_scope.hpp"
#include "dwg/core/format/target_shape.hpp"
#include "dwg/core/objects/circle_geometry_codec.hpp"
#include "dwg/core/objects/dimension_geometry_codec.hpp"
#include "dwg/core/objects/ellipse_geometry_codec.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/face3d_geometry_codec.hpp"
#include "dwg/core/objects/hatch_geometry_codec.hpp"
#include "dwg/core/objects/insert_geometry_codec.hpp"
#include "dwg/core/objects/leader_geometry_codec.hpp"
#include "dwg/core/objects/line_geometry_codec.hpp"
#include "dwg/core/objects/lw_polyline_geometry_codec.hpp"
#include "dwg/core/objects/mleader_geometry_codec.hpp"
#include "dwg/core/objects/mline_geometry_codec.hpp"
#include "dwg/core/objects/modeler_geometry_codec.hpp"
#include "dwg/core/objects/mtext_geometry_codec.hpp"
#include "dwg/core/objects/point_geometry_codec.hpp"
#include "dwg/core/objects/polyline2d_geometry_codec.hpp"
#include "dwg/core/objects/polyline3d_geometry_codec.hpp"
#include "dwg/core/objects/solid_geometry_codec.hpp"
#include "dwg/core/objects/spline_geometry_codec.hpp"
#include "dwg/core/objects/table_geometry_codec.hpp"
#include "dwg/core/objects/text_geometry_codec.hpp"
#include "dwg/core/objects/tolerance_geometry_codec.hpp"
#include "dwg/core/objects/viewport_geometry_codec.hpp"
#include "dwg/core/objects/wipeout_geometry_codec.hpp"

namespace dwg::core::objects {

bool ReencodeEntityGeometryFrame(const GeometryFrameInput& in, GeometryFrameOutcome* out) {
    if (out == nullptr) return false;
    const std::span<const std::uint8_t>& data = in.data;
    io::BitReader& gr = *in.gr;
    io::BitReader* strings = in.strings;
    io::BitWriter& bw = *in.bw;
    io::BitWriter& w = *in.w;
    const std::int16_t type_code = in.type_code;
    const DwgVersion version = in.version;
    const DwgVersion dst_version = in.dst_version;
    const bool dst_r2010 = IsR2010Plus(dst_version);
    const std::uint64_t own_handle = in.own_handle;
    const std::int64_t hs = in.hs;
    const std::int64_t string_stream_start = in.string_stream_start;
    const EntityCommonSection& sec = *in.sec;
    const GeometryEditMap* edits = in.edits;
    Diagnostics& diags = *in.diags;
    std::string why;
    bool geometry_reencoded = false;
    bool wrote_string_region = false;
    bool edited = false;

    bool src_geom_ends_at_hs = false;
    bool table_down = false;
    bool table_up = false;
    std::vector<bool> table_cell_has_content;
    std::int32_t table_cols = 0;
    std::int32_t table_rows = 0;
    std::int32_t viewport_frozen_layers = 0;
    const auto* acis_payloads = in.acis_payloads;

    switch (type_code) {
        case kTypeLine: {
            LineGeometry g;
            if (!TryParseLineGeometry(gr, &g)) break;
            GeometryEditView view;
            view.line = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=Line）：" + why); return false;
            }
            WriteLineGeometry(bw, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeCircle: {
            CircleGeometry g;
            if (!TryParseCircleGeometry(gr, &g)) break;
            GeometryEditView view;
            view.circle = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=Circle）：" + why); return false;
            }
            WriteCircleGeometry(bw, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeArc: {
            ArcGeometry g;
            if (!TryParseArcGeometry(gr, &g)) break;
            GeometryEditView view;
            view.arc = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=Arc）：" + why); return false;
            }
            WriteArcGeometry(bw, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeEllipse: {
            EllipseGeometry g;
            if (!TryParseEllipseGeometry(gr, &g)) break;
            GeometryEditView view;
            view.ellipse = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=Ellipse）：" + why); return false;
            }
            WriteEllipseGeometry(bw, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypePoint: {
            PointGeometry g;
            if (!TryParsePointGeometry(gr, &g)) break;
            GeometryEditView view;
            view.point = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=Point）：" + why);
                return false;
            }
            WritePointGeometry(bw, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeLwPolyline: {
            LwPolylineGeometry g;
            if (!TryParseLwPolylineGeometry(gr, version, &g)) break;
            GeometryEditView view;
            view.lw_polyline = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) +
                           "，t=LwPolyline）：" + why);
                return false;
            }
            WriteLwPolylineGeometry(bw, dst_version, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypePolyline3d: {
            Polyline3dGeometry g;
            if (!TryParsePolyline3dGeometry(gr, version, &g)) break;
            GeometryEditView view;
            view.polyline3d = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) +
                           "，t=Polyline3d）：" + why);
                return false;
            }
            WritePolyline3dGeometry(bw, dst_version, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeVertex3d: {
            const std::uint8_t flag = gr.ReadRC();
            double px = 0.0, py = 0.0, pz = 0.0;
            gr.Read3BD(px, py, pz);
            bw.WriteRC(flag);
            bw.Write3BD(px, py, pz);
            geometry_reencoded = true;
            edited = false;
            break;
        }
        case kTypePolyline2d: {
            Polyline2dGeometry g;
            if (!TryParsePolyline2dGeometry(gr, version, &g)) break;
            GeometryEditView view;
            view.polyline2d = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) +
                           "，t=Polyline2d）：" + why);
                return false;
            }
            WritePolyline2dGeometry(bw, dst_version, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeVertex2d: {
            Vertex2dGeometry g;
            if (!TryParseVertex2dGeometry(gr, &g)) break;
            GeometryEditView view;
            view.vertex2d = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) +
                           "，t=Vertex2d）：" + why);
                return false;
            }
            WriteVertex2dGeometry(bw, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeSolid:
        case kTypeTrace: {
            SolidGeometry g;
            if (!TryParseSolidGeometry(gr, &g)) break;
            GeometryEditView view;
            view.solid = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }
            WriteSolidGeometry(bw, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeFace3d: {
            Face3dGeometry g;
            if (!TryParseFace3dGeometry(gr, &g)) break;
            const auto st = ApplyEditUnviewed(edits, own_handle, type_code, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }
            WriteFace3dGeometry(bw, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeSpline: {
            SplineGeometry g;
            if (!TryParseSplineGeometry(gr, version, &g)) break;
            const auto st = ApplyEditUnviewed(edits, own_handle, type_code, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }

            NormalizeSplineHeaderForUplift(version, dst_version, &g);
            WriteSplineGeometry(bw, dst_version, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeLeader: {
            LeaderGeometry g;
            if (!TryParseLeaderGeometry(gr, version, &g)) break;
            const auto st = ApplyEditUnviewed(edits, own_handle, type_code, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }
            WriteLeaderGeometry(bw, dst_version, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeInsert:
        case kTypeMInsert: {
            InsertGeometry g;
            if (!TryParseInsertGeometry(gr, version, type_code == kTypeMInsert, &g)) break;
            GeometryEditView view;
            view.insert = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }
            WriteInsertGeometry(bw, dst_version, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeHatch: {

            HatchGeometryBits g;
            const std::int64_t window_end =
                string_stream_start >= 0 ? string_stream_start
                                         : (IsR2007Plus(version) ? hs - 1 : hs);
            const std::int64_t region_end = string_stream_start >= 0 ? hs - 1 : -1;
            if (!TryParseHatchGeometry(gr, strings, version, window_end, region_end, &g)) break;
            const auto st = ApplyEditUnviewed(edits, own_handle, type_code, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }
            WriteHatchGeometry(bw, dst_version, g, &diags);
            geometry_reencoded = true;

            wrote_string_region = IsR2007Plus(dst_version) || g.had_string_region;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeTolerance: {

            ToleranceGeometry g;
            const bool src_r2007 = IsR2007Plus(version);
            const bool src_has_region = src_r2007 && strings != nullptr;
            const bool crossing =
                version != dst_version && src_r2007 != IsR2007Plus(dst_version);

            const std::int64_t window_end =
                (crossing && src_has_region) ? string_stream_start
                                             : (src_r2007 ? hs - 1 : hs);
            if (!TryParseToleranceGeometry(gr, version, window_end, &g)) break;
            const auto st = ApplyEditUnviewed(edits, own_handle, type_code, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }
            if (!crossing) {
                WriteToleranceGeometry(bw, dst_version, g);
            } else {

                std::string text;
                try {
                    if (src_has_region) {
                        text = strings->ReadTV();
                    } else if (src_r2007) {
                        io::BitReader tail_reader(g.tail_bytes);
                        tail_reader.SetStringMode(io::StringMode::kTv);
                        text = tail_reader.ReadTV();
                    } else {
                        text = gr.DecodeCodePageBytes(g.content_bytes);
                    }
                } catch (const io::BitStreamError&) {
                    diags.Warn("帧重编码: TOLERANCE 文本读取失败（h=0x" + Hex64(own_handle) +
                               "，t=Tolerance）");
                    return false;
                }
                if (!WriteToleranceGeometryCrossVersion(bw, dst_version, g, text, &diags)) {
                    diags.Warn("帧重编码: TOLERANCE 文本跨档承载失败（h=0x" +
                               Hex64(own_handle) + "，t=Tolerance）");
                    return false;
                }

                wrote_string_region = IsR2007Plus(dst_version);
                src_geom_ends_at_hs = src_r2007;
            }
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeMLine: {
            MlineGeometry g;
            if (!TryParseMlineFrame(gr, &g)) break;
            const auto st = ApplyEditUnviewed(edits, own_handle, type_code, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }
            WriteMlineFrame(bw, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }

        case kTypeBlock:
        case kTypeEndBlk: {
            bool block_wrote_string_region = false;
            if (!TryEmitBlockMarkerFrame(gr, strings, version, dst_version, type_code,
                                         own_handle, edits, diags, bw, &edited,
                                         &block_wrote_string_region))
                return false;
            geometry_reencoded = true;
            wrote_string_region = block_wrote_string_region;
            break;
        }

        case kTypeShape:
            bw.CopyBitsFrom(data, sec.common_end_bit, hs - sec.common_end_bit);
            geometry_reencoded = wrote_string_region = true;
            break;

        case kTypeSeqEnd:
            EmitSeqEndSameShape(bw, data, sec.common_end_bit, hs);
            geometry_reencoded = wrote_string_region = true;
            break;
        case kTypeDimensionFirst:
        case kTypeDimensionFirst + 1:
        case kTypeDimensionFirst + 2:
        case kTypeDimensionFirst + 3:
        case kTypeDimensionFirst + 4:
        case kTypeDimensionFirst + 5:
        case kTypeDimensionLast: {

            DimensionGeometry g;
            if (!TryParseDimensionFrame(gr, strings, version, type_code, &g)) break;
            GeometryEditView view;
            view.dimension = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }

            if (!IsR2007Plus(version) && IsR2007Plus(dst_version)) {
                g.has_string_region = true;

                if (std::getenv("DWG_DIM_TV_NUL_LEGACY") == nullptr)
                    g.user_text_trailing_nul = false;
            }
            WriteDimensionFrame(bw, dst_version, type_code, g, &diags);
            geometry_reencoded = true;
            wrote_string_region = strings != nullptr || IsR2007Plus(dst_version);
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeText: {
            TextGeometry g;
            if (!TryParseTextFrame(gr, strings, &g)) break;
            GeometryEditView view;
            view.text = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }
            WriteTextFrame(bw, dst_version, g, &diags);
            geometry_reencoded = true;
            src_geom_ends_at_hs = strings != nullptr, wrote_string_region = IsR2007Plus(dst_version);
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeAttrib:
        case kTypeAttDef: {
            TextGeometry g;
            AttribTailGeometry tail;
            const bool is_attdef = type_code == kTypeAttDef;
            if (!TryParseAttribFrame(gr, strings, version, is_attdef, &g, &tail)) break;
            GeometryEditView view;
            view.text = &g;
            view.attrib_tail = &tail;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }
            WriteAttribFrame(bw, dst_version, is_attdef, g, tail, &diags);
            geometry_reencoded = true;
            src_geom_ends_at_hs = strings != nullptr, wrote_string_region = IsR2007Plus(dst_version);
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeMText: {
            MTextGeometry g;

            const std::int64_t tail_end = string_stream_start >= 0 ? string_stream_start : hs;
            if (!TryParseMTextFrame(gr, strings, version, &g, tail_end)) break;
            GeometryEditView view;
            view.mtext = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }
            WriteMTextFrame(bw, version, dst_version, g, &diags);
            geometry_reencoded = true;

            wrote_string_region = strings != nullptr || IsR2007Plus(dst_version);

            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeViewport: {
            ViewportGeometry g;
            if (!TryParseViewportFrame(gr, strings, version, &g)) break;

            viewport_frozen_layers = g.num_frozen_layers;

            GeometryEditView view;
            view.viewport = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=" +
                           std::to_string(type_code) + "）：" + why);
                return false;
            }
            WriteViewportFrame(bw, dst_version, g, &diags);
            geometry_reencoded = true;
            wrote_string_region = strings != nullptr || IsR2007Plus(dst_version);
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeWipeout: {

            WipeoutGeometry g;
            if (!TryParseWipeoutGeometry(gr, version, &g)) break;

            GeometryEditView view;
            view.wipeout = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=WIPEOUT）：" +
                           why);
                return false;
            }
            WriteWipeoutGeometry(bw, dst_version, g);
            geometry_reencoded = true;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }
        case kTypeMLeader: {

            MLeaderGeometry g;
            io::BitReader mstring{data};
            if (IsR2007Plus(version)) {
                StringFooterInfo footer;
                if (TryLocateStringFooter(data, hs, &footer)) {
                    mstring.SeekBits(footer.stream_start);
                    mstring.SetStringMode(io::StringMode::kTu);
                    gr.AttachStringStream(&mstring);
                }
            }
            if (!TryParseMLeaderFrame(gr, version, &g)) break;

            if (!IsR2007Plus(version) && IsR2007Plus(dst_version)) g.has_string_region = true;

            GeometryEditView view;
            view.mleader = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=MULTILEADER）：" +
                           why);
                return false;
            }
            WriteMLeaderFrame(bw, dst_version, g, &diags);
            geometry_reencoded = true;
            wrote_string_region = g.has_string_region;
            edited = st == GeometryEditStatus::kApplied;

            std::int32_t lines = 0;
            for (const auto& node : g.leaders)
                lines += static_cast<std::int32_t>(node.lines.size());
            out->mleader_line_count = lines;
            break;
        }
        case kTypeTable: {

            TableGeometryValue g;
            io::BitReader tstring{data};
            if (IsR2007Plus(version)) {
                StringFooterInfo footer;
                if (TryLocateStringFooter(data, hs, &footer)) {
                    tstring.SeekBits(footer.stream_start);
                    tstring.SetStringMode(io::StringMode::kTu);
                    gr.AttachStringStream(&tstring);
                }
            }
            if (!TryParseTableFrame(gr, version, &g)) break;
            GeometryEditView view;
            view.table = &g;
            const auto st = ApplyEdit(edits, own_handle, type_code, view, &why);
            if (st == GeometryEditStatus::kRejected) {
                diags.Warn("帧重编码: 改值被拒（h=0x" + Hex64(own_handle) + "，t=TABLE）：" +
                           why);
                return false;
            }

            const TableGeometryValue* write_g = &g;
            TableGeometryValue down_g;
            if (g.thick_form != dst_r2010) {
                std::string down_why;
                if (g.thick_form && !dst_r2010) {

                    if (!ConvertTableThickToThin(g, dst_version, &down_g, &down_why)) {
                        diags.Warn("帧重编码: TABLE 厚→薄降版被拒（h=0x" + Hex64(own_handle) +
                                   "）：" + (down_why.empty() ? std::string("形制不符") : down_why));
                        break;
                    }
                    write_g = &down_g;
                    table_down = true;
                    table_cols = down_g.thin.cols;
                    table_rows = down_g.thin.rows;
                } else if (!g.thick_form && dst_r2010) {

                    if (!ConvertTableThinToThick(g, dst_version, &down_g, &down_why)) {
                        diags.Warn("帧重编码: TABLE 薄→厚升档被拒（h=0x" + Hex64(own_handle) +
                                   "）：" + (down_why.empty() ? std::string("形制不符") : down_why));
                        break;
                    }
                    write_g = &down_g;
                    table_up = true;
                    table_cols = g.thin.cols;
                    table_rows = g.thin.rows;

                    table_cell_has_content.assign(
                        static_cast<std::size_t>(g.thin.cols) * g.thin.rows, false);
                    for (std::int32_t rr = 0; rr < g.thin.rows; ++rr) {
                        for (std::int32_t cc = 0; cc < g.thin.cols; ++cc) {
                            const std::int64_t ii = static_cast<std::int64_t>(rr) * g.thin.cols + cc;
                            if (ii >= static_cast<std::int64_t>(g.thin.cells.size())) break;
                            const auto& tc = g.thin.cells[static_cast<std::size_t>(ii)];
                            table_cell_has_content[static_cast<std::size_t>(ii)] =
                                tc.type == 1 || !tc.text.empty() || !tc.value.value_300.empty();
                        }
                    }
                } else {
                    diags.Warn("帧重编码: TABLE 形制不符（h=0x" + Hex64(own_handle) + "）");
                    break;
                }
            }
            if (!WriteTableFrame(bw, dst_version, *write_g, &diags)) break;
            geometry_reencoded = true;
            wrote_string_region = write_g->has_string_region;
            edited = st == GeometryEditStatus::kApplied;
            break;
        }

        case kTypeRegion: case kTypeSolid3d: case kTypeBody: {

            if (!ReencodeModelerGeometryCase(acis_payloads, data, own_handle, type_code, version,
                                             dst_version, gr, hs, edits, bw, diags,
                                             &geometry_reencoded, &edited)) return false;
            break;
        }
        default:
            break;
    }

    if (!geometry_reencoded) {

        diags.Warn("帧重编码: 几何区 codec 解析失败（t=" + std::to_string(type_code) + "）");
        return false;
    }
    out->geometry_reencoded = geometry_reencoded;
    out->wrote_string_region = wrote_string_region;
    out->edited = edited;
    out->src_geom_ends_at_hs = src_geom_ends_at_hs;
    out->table_down = table_down;
    out->table_cols = table_cols;
    out->table_rows = table_rows;
    out->table_up = table_up;
    out->table_cell_has_content = std::move(table_cell_has_content);
    out->viewport_frozen_layers = viewport_frozen_layers;
    return true;
}

}
