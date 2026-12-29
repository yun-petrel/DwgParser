#include "dwg/core/objects/reader/entity_reader.hpp"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

#include "entity_reader_dispatch.hpp"
#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/object_records.hpp"
#include "dwg/core/objects/material_string_slots.hpp"

namespace dwg::core::objects::families {
namespace {

constexpr std::int32_t kMaxReactorsMls = 64;
constexpr std::int32_t kMaxReactors = 8;
constexpr std::int32_t kMaxCells = 64;
constexpr std::int32_t kMaxBorders = 6;
constexpr std::int32_t kMaxCentralStrings = 24;
constexpr double kMaxReasonable = 1e12;

bool R2013Plus(DwgVersion v) noexcept {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(DwgVersion::kAc1027);
}

void ReadStyleHead(io::BitReader& br, DwgVersion version, std::int32_t max_reactors,
                   const char* what, std::uint64_t* own_out = nullptr,
                   std::int32_t* reactors_out = nullptr, bool* xdic_missing_out = nullptr) {
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing))
        throw io::BitStreamError(std::string(what) + " 公共头解不动");
    if (reactors < 0 || reactors > max_reactors)
        throw io::BitStreamError(std::string(what) + " num_reactors 越界=" +
                                 std::to_string(reactors));
    if (own_out != nullptr) *own_out = own;
    if (reactors_out != nullptr) *reactors_out = reactors;
    if (xdic_missing_out != nullptr) *xdic_missing_out = xdic_missing;
}

CellStyleMapObject::CmcTriple ReadStyleCmcTriple(io::BitReader& br) {
    CellStyleMapObject::CmcTriple t;
    t.index = br.ReadBS();
    t.rgb = static_cast<std::uint32_t>(br.ReadBL());
    t.flag = br.ReadRC();
    if (t.flag < 4) {
        if ((t.flag & 1) != 0) (void)br.ReadTV();
        if ((t.flag & 2) != 0) (void)br.ReadTV();
    }
    return t;
}

std::uint32_t ReadStyleCmc(io::BitReader& br) {
    return ReadStyleCmcTriple(br).rgb;
}

double ReadStyleBd(io::BitReader& br, const char* what) {
    const double v = br.ReadBD();
    if (std::isnan(v) || std::isinf(v) || std::abs(v) > kMaxReasonable)
        throw io::BitStreamError(std::string(what) + " BD 非法值");
    return v;
}

std::vector<std::string> ReadCentralStringPool(const io::BitReader& br, std::int64_t area_start,
                                               std::int64_t area_end, std::int32_t max_count,
                                               const char* what) {
    io::BitReader sr(br.Data());
    sr.SeekBits(area_start);
    sr.SetStringMode(io::StringMode::kTu);
    std::vector<std::string> pool;
    while (sr.BitPosition() < area_end) {
        if (static_cast<std::int32_t>(pool.size()) >= max_count)
            throw io::BitStreamError(std::string(what) + " 集中串枚数越界");
        pool.push_back(sr.ReadTV());
    }
    if (sr.BitPosition() != area_end)
        throw io::BitStreamError(std::string(what) + " 集中串区未按 TU 恰好解释完");
    return pool;
}

void CheckStringAreaStart(std::int64_t walk_end, std::int64_t string_area_start,
                          const char* what) {
    if (string_area_start > 0 && walk_end != string_area_start)
        throw io::BitStreamError(std::string(what) + " 串区起点不符（走查末≠页脚反推）");
}

}

std::unique_ptr<Entity> ReadMLeaderStyle(io::BitReader& br, DwgVersion version,
                                         std::uint64_t handle, std::int64_t string_area_start,
                                         std::int64_t handle_stream_start,
                                         std::int64_t frame_end_bits) {
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    ReadStyleHead(br, version, kMaxReactorsMls, "MLEADERSTYLE", &own, &reactors, &xdic_missing);
    const bool r2010_plus = IsR2010Plus(version);
    const bool central = IsR2007Plus(version);
    const bool bare_color = version == DwgVersion::kAc1015;

    auto style = std::make_unique<MLeaderStyleObject>(handle);
    if (r2010_plus)
        style->SetClassVersion(static_cast<std::uint32_t>(br.ReadBS()));

    auto cmc = [&]() -> std::uint32_t {
        if (bare_color) {
            const std::int16_t idx = br.ReadBS();
            if (idx < 0 || idx > 257)
                throw io::BitStreamError("MLEADERSTYLE 色索引越界=" + std::to_string(idx));
            return static_cast<std::uint32_t>(idx);
        }
        return ReadStyleCmc(br);
    };

    style->SetContentType(static_cast<std::uint32_t>(br.ReadBS()));
    style->SetMLeaderOrder(static_cast<std::uint32_t>(br.ReadBS()));
    style->SetLeaderOrder(static_cast<std::uint32_t>(br.ReadBS()));
    style->SetMaxPoints(static_cast<std::uint32_t>(br.ReadBL()));
    style->SetFirstSegAngle(ReadStyleBd(br, "first_seg_angle"));
    style->SetSecondSegAngle(ReadStyleBd(br, "second_seg_angle"));
    style->SetLeaderType(static_cast<std::uint32_t>(br.ReadBS()));
    style->SetLineColor(cmc());
    style->SetLineweight(br.ReadBL());
    style->SetHasLanding(br.ReadB());
    style->SetLandingGap(ReadStyleBd(br, "landing_gap"));
    style->SetHasDogleg(br.ReadB());
    style->SetLandingDist(ReadStyleBd(br, "landing_dist"));
    if (!central) style->SetDescription(br.ReadTV());
    style->SetArrowHeadSize(ReadStyleBd(br, "arrow_head_size"));
    if (!central) style->SetTextDefault(br.ReadTV());
    style->SetAttachLeft(static_cast<std::uint32_t>(br.ReadBS()));
    style->SetAttachRight(static_cast<std::uint32_t>(br.ReadBS()));
    style->SetTextAngleType(static_cast<std::uint32_t>(br.ReadBS()));
    style->SetTextAlignType(static_cast<std::uint32_t>(br.ReadBS()));
    style->SetTextColor(cmc());
    style->SetTextHeight(ReadStyleBd(br, "text_height"));
    style->SetHasTextFrame(br.ReadB());
    style->SetTextAlwaysLeft(br.ReadB());
    style->SetAlignSpace(ReadStyleBd(br, "align_space"));
    style->SetBlockColor(cmc());
    style->SetBlockScaleX(ReadStyleBd(br, "block_scale_x"));
    style->SetBlockScaleY(ReadStyleBd(br, "block_scale_y"));
    style->SetBlockScaleZ(ReadStyleBd(br, "block_scale_z"));
    style->SetUseBlockScale(br.ReadB());
    style->SetBlockRotation(ReadStyleBd(br, "block_rotation"));
    style->SetUseBlockRotation(br.ReadB());
    style->SetBlockConnection(static_cast<std::uint32_t>(br.ReadBS()));
    style->SetScale(ReadStyleBd(br, "scale"));
    style->SetIsChanged(br.ReadB());
    style->SetIsAnnotative(br.ReadB());
    style->SetBreakSize(ReadStyleBd(br, "break_size"));

    if (r2010_plus) {
        style->SetAttachDir(static_cast<std::uint32_t>(br.ReadBS()));
        style->SetAttachTop(static_cast<std::uint32_t>(br.ReadBS()));
        style->SetAttachBottom(static_cast<std::uint32_t>(br.ReadBS()));
        if (R2013Plus(version)) style->SetTextExtended(br.ReadB());
    }

    if (central) {

        const std::int64_t ss_start = br.BitPosition();
        CheckStringAreaStart(ss_start, string_area_start, "MLEADERSTYLE");
        io::BitReader* saved = br.DetachStringStream();
        try {
            style->SetDescription(br.ReadTV());
            style->SetTextDefault(br.ReadTV());
        } catch (...) {
            br.AttachStringStream(saved);
            throw;
        }
        br.AttachStringStream(saved);
        const std::uint16_t ss_size = br.ReadRS();
        const bool has_strings = br.ReadB();
        if (!has_strings || br.BitPosition() != ss_start + ss_size + 17 ||
            br.BitPosition() != handle_stream_start)
            throw io::BitStreamError("MLEADERSTYLE 串页脚不闭合（末位未落句柄流起点）");
    } else {
        if (handle_stream_start <= 0 || br.BitPosition() != handle_stream_start)
            throw io::BitStreamError("MLEADERSTYLE 停点不闭合（末位未落句柄流起点）");
    }

    if (handle_stream_start > 0) {
        try {
            io::BitReader hb(br.Data());
            hb.SeekBits(handle_stream_start);
            const auto owner_ref = hb.ReadHandle();
            std::vector<std::uint64_t> reactor_hs;
            reactor_hs.reserve(static_cast<std::size_t>(reactors));
            for (std::int32_t i = 0; i < reactors; ++i) reactor_hs.push_back(hb.ReadHandle().value);
            std::uint64_t xdic_h = 0;
            if (!xdic_missing) xdic_h = hb.ReadHandle().value;
            const std::uint64_t owner_base = owner_ref.value != 0 ? owner_ref.value : handle;
            std::vector<std::uint64_t> refs;
            refs.reserve(4);
            for (int i = 0; i < 4; ++i) refs.push_back(hb.ReadHandle().Resolve(owner_base));
            if (frame_end_bits > 0 && hb.BitPosition() > frame_end_bits)
                throw io::BitStreamError("MLEADERSTYLE 尾段越过帧界");
            style->SetTail(owner_ref.value, std::move(reactor_hs), xdic_h, std::move(refs));
        } catch (const io::BitStreamError&) {

        }
    }
    style->SetClosed(true);
    return style;
}

std::unique_ptr<Entity> ReadMaterial(io::BitReader& br, DwgVersion version,
                                     std::uint64_t handle, std::int64_t string_area_start,
                                     std::int64_t handle_stream_start) {
    ReadStyleHead(br, version, kMaxReactors, "MATERIAL");
    const bool central = IsR2007Plus(version);

    std::vector<std::string> pool;
    if (central) {
        if (string_area_start <= 0) return nullptr;
        const std::int64_t footer = CentralFooterStart(br.Data(), handle_stream_start);
        if (footer <= string_area_start) return nullptr;
        pool = ReadCentralStringPool(br, string_area_start, footer, kMaxCentralStrings,
                                     "MATERIAL");
        if (pool.size() < 2 || pool[0].empty()) return nullptr;
    }

    auto mat = std::make_unique<MaterialObject>(handle);
    if (central) {
        mat->SetName(std::move(pool[0]));
        mat->SetDescription(std::move(pool[1]));
    } else {
        mat->SetName(br.ReadTV());
        mat->SetDescription(br.ReadTV());
    }

    auto mat_color = [&](std::uint32_t* rgb, double* factor) {
        const std::uint8_t flag = br.ReadRC();
        const double f = ReadStyleBd(br, "MAT_COLOR factor");
        std::uint32_t v = 0;
        if (flag == 1) v = static_cast<std::uint32_t>(br.ReadBL());
        if (rgb != nullptr) *rgb = v;
        if (factor != nullptr) *factor = f;
    };
    auto mat_map = [&](MaterialObject::Map* out) {
        MaterialObject::Map m;
        m.blend_factor = ReadStyleBd(br, "MAT_MAP blend");
        (void)br.ReadRC();
        (void)br.ReadRC();
        (void)br.ReadRC();
        for (int i = 0; i < 16; ++i)
            m.transmatrix[static_cast<std::size_t>(i)] =
                ReadStyleBd(br, "MAT_MAP transmatrix");
        m.source = br.ReadRC();
        if (m.source == 1 && !central) m.filename = br.ReadTV();
        if (out != nullptr) *out = std::move(m);
    };

    std::uint32_t rgb = 0;
    double factor = 0.0;
    MaterialObject::Map map;
    mat_color(&rgb, &factor);
    mat->SetAmbient(rgb, factor);
    mat_color(&rgb, &factor);
    mat->SetDiffuse(rgb, factor);
    mat_map(&map);
    mat->SetMap(0, std::move(map));
    mat_color(&rgb, &factor);
    mat->SetSpecular(rgb, factor);
    mat_map(&map);
    mat->SetMap(1, std::move(map));
    mat->SetSpecularGlossFactor(ReadStyleBd(br, "specular_gloss_factor"));
    mat_map(&map);
    mat->SetMap(2, std::move(map));
    mat->SetOpacityPercent(ReadStyleBd(br, "opacity_percent"));
    mat_map(&map);
    mat->SetMap(3, std::move(map));
    mat_map(&map);
    mat->SetMap(4, std::move(map));
    mat->SetRefractionIndex(ReadStyleBd(br, "refraction_index"));
    mat_map(&map);
    mat->SetMap(5, std::move(map));

    if (central) {
        mat->SetTranslucence(ReadStyleBd(br, "translucence"));
        mat->SetSelfIllumination(ReadStyleBd(br, "self_illumination"));
        mat->SetReflectivity(ReadStyleBd(br, "reflectivity"));
        mat->SetIlluminationModel(static_cast<std::uint32_t>(br.ReadBL()));
        mat->SetChannelFlags(static_cast<std::uint32_t>(br.ReadBL()));
        mat->SetMode(static_cast<std::uint32_t>(br.ReadBL()));
        if (br.BitPosition() != string_area_start)
            throw io::BitStreamError("MATERIAL 停点不闭合（数值区末未落串区起点）");

        material_slots::SourceTable sources{};
        for (std::size_t i = 0; i < material_slots::kMapCount; ++i)
            sources[i] = mat->MapAt(i).source;
        const std::size_t expected = material_slots::ExpectedStringCount(sources);
        if (pool.size() != expected) return nullptr;
        std::size_t at = material_slots::kHeaderStrings;
        for (std::size_t i = 0; i < material_slots::kMapCount; ++i) {
            if (sources[i] != 1) continue;
            MaterialObject::Map m = mat->MapAt(i);
            m.filename = std::move(pool[at++]);
            mat->SetMap(i, std::move(m));
        }
    } else {
        if (handle_stream_start <= 0 || br.BitPosition() != handle_stream_start)
            throw io::BitStreamError("MATERIAL 停点不闭合（末位未落句柄流起点）");
    }
    mat->SetClosed(true);
    return mat;
}

std::unique_ptr<Entity> ReadCellStyleMap(io::BitReader& br, DwgVersion version,
                                         std::uint64_t handle, std::int64_t string_area_start,
                                         std::int64_t handle_stream_start,
                                         std::int64_t frame_end_bits) {
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    ReadStyleHead(br, version, kMaxReactors, "CELLSTYLEMAP", nullptr, &reactors, &xdic_missing);
    const bool central = IsR2007Plus(version);

    std::vector<std::string> pool;
    std::size_t pool_pos = 0;
    if (central) {
        if (string_area_start <= 0) return nullptr;
        const std::int64_t footer = CentralFooterStart(br.Data(), handle_stream_start);
        if (footer <= string_area_start) return nullptr;
        pool = ReadCentralStringPool(br, string_area_start, footer, kMaxCells * 2 + 8,
                                     "CELLSTYLEMAP");
    }
    auto take_string = [&](const char* what) -> std::string {
        if (pool_pos >= pool.size())
            throw io::BitStreamError(std::string(what) + "：集中串池提前耗尽");
        return std::move(pool[pool_pos++]);
    };

    auto csm = std::make_unique<CellStyleMapObject>(handle);
    const std::int32_t num_cells = br.ReadBL();
    if (num_cells < 0 || num_cells > kMaxCells)
        throw io::BitStreamError("CELLSTYLEMAP num_cells 越界=" + std::to_string(num_cells));
    csm->SetNumCells(num_cells);

    for (std::int32_t c = 0; c < num_cells; ++c) {
        CellStyleMapObject::Cell cell;
        cell.cell_type = static_cast<std::uint32_t>(br.ReadBL());
        const std::int32_t data_flags = br.ReadBS();
        if (data_flags < 0)
            throw io::BitStreamError("CELLSTYLEMAP data_flags 负值=" +
                                     std::to_string(data_flags));
        cell.data_flags = static_cast<std::uint32_t>(data_flags);
        if (data_flags != 0) {

            cell.has_style_body = true;
            cell.property_override_flags = static_cast<std::uint32_t>(br.ReadBL());
            cell.merge_flags = static_cast<std::uint32_t>(br.ReadBL());
            cell.bg_color = ReadStyleCmcTriple(br);
            cell.content_layout = static_cast<std::uint32_t>(br.ReadBL());
            CellStyleMapObject::ContentFormat& cf = cell.content_format;
            cf.property_override_flags = static_cast<std::uint32_t>(br.ReadBL());
            cf.property_flags = static_cast<std::uint32_t>(br.ReadBL());
            cf.value_data_type = static_cast<std::uint32_t>(br.ReadBL());
            cf.value_unit_type = static_cast<std::uint32_t>(br.ReadBL());
            if (central)
                cf.value_format_string = take_string("cf.value_format_string");
            else
                cf.value_format_string = br.ReadTV();
            cf.rotation = ReadStyleBd(br, "cf.rotation");
            cf.block_scale = ReadStyleBd(br, "cf.block_scale");
            cf.cell_alignment = static_cast<std::uint32_t>(br.ReadBL());
            cf.content_color = ReadStyleCmcTriple(br);
            cf.text_height = ReadStyleBd(br, "cf.text_height");
            const std::int32_t margin_flags = br.ReadBS();
            if (margin_flags < 0)
                throw io::BitStreamError("CELLSTYLEMAP margin_flags 负值");
            cell.margin_override_flags = static_cast<std::uint32_t>(margin_flags);
            if (margin_flags != 0)
                for (int m = 0; m < 6; ++m)
                    cell.margins[static_cast<std::size_t>(m)] = ReadStyleBd(br, "cell margin");
            const std::int32_t num_borders = br.ReadBL();
            if (num_borders < 0 || num_borders > kMaxBorders)
                throw io::BitStreamError("CELLSTYLEMAP num_borders 越界=" +
                                         std::to_string(num_borders));
            cell.num_borders = static_cast<std::uint32_t>(num_borders);
            for (std::int32_t b = 0; b < num_borders; ++b) {
                const std::int32_t mask = br.ReadBL();
                if (mask < 0) throw io::BitStreamError("CELLSTYLEMAP border mask 负值");
                if (mask == 0) continue;
                CellStyleMapObject::Border bd;
                bd.index_mask = static_cast<std::uint32_t>(mask);
                bd.border_overrides = static_cast<std::uint32_t>(br.ReadBL());
                bd.border_type = static_cast<std::uint32_t>(br.ReadBL());
                bd.color = ReadStyleCmcTriple(br);
                bd.lineweight = static_cast<std::uint32_t>(br.ReadBL());
                bd.visible = static_cast<std::uint32_t>(br.ReadBL());
                bd.double_line_spacing = ReadStyleBd(br, "double_line_spacing");
                cell.borders.push_back(std::move(bd));
            }
        }
        cell.id = static_cast<std::uint32_t>(br.ReadBL());
        cell.entry_type = static_cast<std::uint32_t>(br.ReadBL());
        if (central) {
            cell.name = take_string("cell name");
        } else {
            cell.name = br.ReadTV();
            if (cell.name.empty()) return nullptr;
        }
        csm->AddCell(std::move(cell));
    }

    if (central) {
        if (pool_pos != pool.size())
            throw io::BitStreamError("CELLSTYLEMAP 集中串池有剩余（" +
                                     std::to_string(pool.size() - pool_pos) + " 枚未消费）");
        if (br.BitPosition() != string_area_start)
            throw io::BitStreamError("CELLSTYLEMAP 停点不闭合（数值区末未落串区起点）");
    } else {
        if (handle_stream_start <= 0 || br.BitPosition() != handle_stream_start)
            throw io::BitStreamError("CELLSTYLEMAP 停点不闭合（末位未落句柄流起点）");
    }

    if (handle_stream_start > 0) {
        try {
            io::BitReader hb(br.Data());
            hb.SeekBits(handle_stream_start);
            const auto owner_ref = hb.ReadHandle();
            std::vector<std::uint64_t> reactor_hs;
            reactor_hs.reserve(static_cast<std::size_t>(reactors));
            for (std::int32_t i = 0; i < reactors; ++i)
                reactor_hs.push_back(hb.ReadHandle().value);
            std::uint64_t xdic_h = 0;
            if (!xdic_missing) xdic_h = hb.ReadHandle().value;
            const std::uint64_t owner_base = owner_ref.value != 0 ? owner_ref.value : handle;
            for (std::int32_t ci = 0; ci < num_cells; ++ci) {
                auto& cell = csm->CellAt(static_cast<std::size_t>(ci));
                if (cell.data_flags == 0) continue;
                cell.text_style = hb.ReadHandle().Resolve(owner_base);
                cell.border_ltypes.reserve(cell.num_borders);
                for (std::uint32_t b = 0; b < cell.num_borders; ++b)
                    cell.border_ltypes.push_back(hb.ReadHandle().Resolve(owner_base));
            }
            if (frame_end_bits > 0 && hb.BitPosition() > frame_end_bits)
                throw io::BitStreamError("CELLSTYLEMAP 尾段越过帧界");
            csm->SetTail(owner_ref.value, std::move(reactor_hs), xdic_h);
        } catch (const io::BitStreamError&) {

        }
    }
    csm->SetClosed(true);
    return csm;
}

}
