#include "dwg/core/objects/reader/entity_reader.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "entity_reader_dispatch.hpp"
#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/object_records.hpp"

namespace dwg::core::objects::families {
namespace {

constexpr std::int32_t kMaxReactorsVs = 8;
constexpr std::int32_t kMaxHatchAngles = 1024;
constexpr std::size_t kMaxCentralStrings = 16;
constexpr double kMaxReasonable = 1e12;

bool R2018Plus(DwgVersion v) noexcept {
    return static_cast<std::uint16_t>(v) >= static_cast<std::uint16_t>(DwgVersion::kAc1032);
}

void ReadViewStyleHead(io::BitReader& br, DwgVersion version, const char* what) {
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing))
        throw io::BitStreamError(std::string(what) + " 公共头解不动");
    if (reactors < 0 || reactors > kMaxReactorsVs)
        throw io::BitStreamError(std::string(what) + " num_reactors 越界=" +
                                 std::to_string(reactors));
}

ViewStyleColor ReadViewStyleColor(io::BitReader& br, DwgVersion version, const char* what,
                                  const char* field) {
    const std::int16_t idx = br.ReadBS();
    std::uint32_t rgb = 0;
    if (version != DwgVersion::kAc1015) {
        rgb = static_cast<std::uint32_t>(br.ReadBL());
        const std::uint8_t flag = br.ReadRC();
        if (flag != 0)
            throw io::BitStreamError(std::string(what) + " " + field + " CMC flag≠0");
    }
    if (idx < 0 || idx > 257)
        throw io::BitStreamError(std::string(what) + " " + field + " 色索引越界=" +
                                 std::to_string(idx));
    return ViewStyleColor{idx, rgb};
}

double ReadViewStyleBd(io::BitReader& br, const char* what) {
    const double v = br.ReadBD();
    if (std::isnan(v) || std::isinf(v) || std::abs(v) > kMaxReasonable)
        throw io::BitStreamError(std::string(what) + " BD 非法值");
    return v;
}

std::vector<std::string> ReadViewStyleStringPool(const io::BitReader& br,
                                                 std::int64_t area_start,
                                                 std::int64_t area_end, const char* what) {
    io::BitReader sr(br.Data());
    sr.SeekBits(area_start);
    sr.SetStringMode(io::StringMode::kTu);
    std::vector<std::string> pool;
    while (sr.BitPosition() < area_end) {
        if (pool.size() >= kMaxCentralStrings)
            throw io::BitStreamError(std::string(what) + " 集中串枚数越界");
        pool.push_back(sr.ReadTV());
    }
    if (sr.BitPosition() != area_end)
        throw io::BitStreamError(std::string(what) + " 集中串区未按 TU 恰好解释完");
    return pool;
}

struct ViewStyleCommon {
    std::string description;
    bool is_modified = false;
    std::int32_t viewstyle_flags = -1;
    std::uint32_t flags = 0;
    ViewStyleColor identifier_color;
    double identifier_height = 0.0;
};

ViewStyleCommon ReadViewStyleCommon(io::BitReader& br, DwgVersion version, bool central_strings,
                                    const char* what) {
    ViewStyleCommon c;
    const std::int32_t mdoc = br.ReadBS();
    if (mdoc != 0)
        throw io::BitStreamError(std::string(what) + " mdoc_class_version≠0=" +
                                 std::to_string(mdoc));
    if (!central_strings) c.description = br.ReadTV();
    c.is_modified = br.ReadB();
    if (R2018Plus(version)) c.viewstyle_flags = br.ReadBL();
    const std::int32_t cv = br.ReadBS();
    if (cv != 0)
        throw io::BitStreamError(std::string(what) + " class_version≠0=" + std::to_string(cv));
    c.flags = static_cast<std::uint32_t>(br.ReadBL());
    c.identifier_color = ReadViewStyleColor(br, version, what, "identifier_color");
    c.identifier_height = ReadViewStyleBd(br, "identifier_height");
    return c;
}

void WalkSectionFields(io::BitReader& br, DwgVersion version, SectionViewStyleObject& s,
                       bool central_strings) {
    const char* what = "SECTIONVIEWSTYLE";
    s.SetArrowSymbolColor(ReadViewStyleColor(br, version, what, "arrow_symbol_color"));
    s.SetArrowSymbolSize(ReadViewStyleBd(br, "arrow_symbol_size"));
    if (!central_strings) s.SetExcludeCharacters(br.ReadTV());
    s.SetArrowSymbolExtensionLength(ReadViewStyleBd(br, "arrow_symbol_extension_length"));
    s.SetPlaneLinewt(br.ReadBL());
    s.SetPlaneLineColor(ReadViewStyleColor(br, version, what, "plane_line_color"));
    s.SetBendLinewt(br.ReadBL());
    s.SetBendLineColor(ReadViewStyleColor(br, version, what, "bend_line_color"));
    s.SetBendLineLength(ReadViewStyleBd(br, "bend_line_length"));
    s.SetEndLineLength(ReadViewStyleBd(br, "end_line_length"));
    s.SetViewlabelTextColor(ReadViewStyleColor(br, version, what, "viewlabel_text_color"));
    s.SetViewlabelTextHeight(ReadViewStyleBd(br, "viewlabel_text_height"));
    s.SetViewlabelAttachment(br.ReadBL());
    s.SetViewlabelOffset(ReadViewStyleBd(br, "viewlabel_offset"));
    s.SetViewlabelAlignment(br.ReadBL());
    if (!central_strings) s.SetViewlabelPattern(br.ReadTV());
    s.SetHatchColor(ReadViewStyleColor(br, version, what, "hatch_color"));
    s.SetHatchBgColor(ReadViewStyleColor(br, version, what, "hatch_bg_color"));
    if (!central_strings) s.SetHatchPattern(br.ReadTV());
}

struct SectionHatchTail {
    double hatch_scale = 0.0;
    std::int32_t hatch_transparency = 0;
    std::int32_t identifier_position = 0;
    double identifier_offset = 0.0;
    std::int32_t arrow_position = 0;
    double end_line_overshoot = 0.0;
    std::int32_t num_hatch_angles = 0;
    std::vector<double> hatch_angles;
};

SectionHatchTail ReadSectionHatchTail(io::BitReader& br) {
    SectionHatchTail t;
    t.hatch_scale = ReadViewStyleBd(br, "hatch_scale");
    t.hatch_transparency = br.ReadBL();
    (void)br.ReadB();
    (void)br.ReadB();
    t.identifier_position = br.ReadBL();
    t.identifier_offset = ReadViewStyleBd(br, "identifier_offset");
    t.arrow_position = br.ReadBL();
    t.end_line_overshoot = ReadViewStyleBd(br, "end_line_overshoot");
    const std::int32_t n = br.ReadBL();
    if (n < 0 || n > kMaxHatchAngles)
        throw io::BitStreamError("SECTIONVIEWSTYLE num_hatch_angles 越界=" + std::to_string(n));
    t.num_hatch_angles = n;
    t.hatch_angles.reserve(static_cast<std::size_t>(n));
    for (std::int32_t i = 0; i < n; ++i) t.hatch_angles.push_back(ReadViewStyleBd(br, "hatch_angles"));
    return t;
}

void ApplySectionHatchTail(SectionViewStyleObject& s, const SectionHatchTail& t) {
    s.SetHatchScale(t.hatch_scale);
    s.SetHatchTransparency(t.hatch_transparency);
    s.SetIdentifierPosition(t.identifier_position);
    s.SetIdentifierOffset(t.identifier_offset);
    s.SetArrowPosition(t.arrow_position);
    s.SetEndLineOvershoot(t.end_line_overshoot);
    s.SetNumHatchAngles(t.num_hatch_angles);
    for (const double a : t.hatch_angles) s.AddHatchAngle(a);
}

void WalkSectionTailApplyHatch(io::BitReader& br, SectionViewStyleObject& s) {
    ApplySectionHatchTail(s, ReadSectionHatchTail(br));
}

}

std::unique_ptr<Entity> ReadSectionViewStyle(io::BitReader& br, DwgVersion version,
                                             std::uint64_t handle,
                                             std::int64_t string_area_start,
                                             std::int64_t handle_stream_start) {
    const char* what = "SECTIONVIEWSTYLE";
    ReadViewStyleHead(br, version, what);
    const bool central = IsR2007Plus(version);
    auto s = std::make_unique<SectionViewStyleObject>(handle);

    std::vector<std::string> pool;
    if (central) {
        if (string_area_start <= 0) return nullptr;
        const std::int64_t footer = CentralFooterStart(br.Data(), handle_stream_start);
        if (footer <= string_area_start) return nullptr;
        pool = ReadViewStyleStringPool(br, string_area_start, footer, what);
    }

    const ViewStyleCommon head = ReadViewStyleCommon(br, version, central, what);
    s->SetIsModified(head.is_modified);
    s->SetFlags(head.flags);
    s->SetViewstyleFlags(head.viewstyle_flags);
    s->SetIdentifierColor(head.identifier_color);
    s->SetIdentifierHeight(head.identifier_height);

    WalkSectionFields(br, version, *s, central);
    if (central) {
        WalkSectionTailApplyHatch(br, *s);
        if (br.BitPosition() != string_area_start)
            throw io::BitStreamError(std::string(what) + " 停点不闭合（数值区末未落串区起点）");
    } else if (version == DwgVersion::kAc1015) {

        WalkSectionTailApplyHatch(br, *s);
        if (handle_stream_start <= 0 || br.BitPosition() != handle_stream_start)
            throw io::BitStreamError(std::string(what) + " 停点不闭合（末位未落句柄流起点）");
    } else {

        const std::int64_t keep = br.BitPosition();
        try {
            const SectionHatchTail t = ReadSectionHatchTail(br);
            if (handle_stream_start > 0 && br.BitPosition() == handle_stream_start)
                ApplySectionHatchTail(*s, t);
            else
                br.SeekBits(keep);
        } catch (const io::BitStreamError&) {
            br.SeekBits(keep);
        }
    }

    if (central) {

        const std::size_t need = 4 + (head.viewstyle_flags >= 0 ? 1u : 0u);
        if (pool.size() < need)
            throw io::BitStreamError(std::string(what) + " 集中串枚数不足：池 " +
                                     std::to_string(pool.size()) + " < 需 " +
                                     std::to_string(need));
        std::size_t i = 0;
        s->SetDescription(std::move(pool[i++]));
        if (head.viewstyle_flags >= 0) s->SetDisplayName(std::move(pool[i++]));
        s->SetExcludeCharacters(std::move(pool[i++]));
        s->SetViewlabelPattern(std::move(pool[i++]));
        s->SetHatchPattern(std::move(pool[i++]));

    } else {
        s->SetDescription(std::move(head.description));
    }
    s->SetClosed(true);
    return s;
}

namespace {

void WalkDetailFields(io::BitReader& br, DwgVersion version, DetailViewStyleObject& d,
                      bool central_strings) {
    const char* what = "DETAILVIEWSTYLE";
    if (!central_strings) d.SetExcludeCharacters(br.ReadTV());
    d.SetIdentifierOffset(ReadViewStyleBd(br, "identifier_offset"));
    d.SetIdentifierPlacement(br.ReadRC());
    d.SetArrowSymbolColor(ReadViewStyleColor(br, version, what, "arrow_symbol_color"));
    d.SetArrowSymbolSize(ReadViewStyleBd(br, "arrow_symbol_size"));
    d.SetBoundaryLinewt(br.ReadBL());
    d.SetBoundaryLineColor(ReadViewStyleColor(br, version, what, "boundary_line_color"));
    d.SetViewlabelTextColor(ReadViewStyleColor(br, version, what, "viewlabel_text_color"));
    d.SetViewlabelTextHeight(ReadViewStyleBd(br, "viewlabel_text_height"));
    d.SetViewlabelAttachment(br.ReadBL());
    d.SetViewlabelOffset(ReadViewStyleBd(br, "viewlabel_offset"));
    d.SetViewlabelAlignment(br.ReadBL());
    if (!central_strings) d.SetViewlabelPattern(br.ReadTV());
}

struct DetailEdgeTail {
    std::int32_t connection_linewt = 0;
    ViewStyleColor connection_line_color;
    std::int32_t borderline_linewt = 0;
    ViewStyleColor borderline_color;
    std::uint8_t model_edge = 0;
};

DetailEdgeTail ReadDetailEdgeTail(io::BitReader& br, DwgVersion version) {
    DetailEdgeTail t;
    const char* what = "DETAILVIEWSTYLE";
    t.connection_linewt = br.ReadBL();
    t.connection_line_color = ReadViewStyleColor(br, version, what, "connection_line_color");
    t.borderline_linewt = br.ReadBL();
    t.borderline_color = ReadViewStyleColor(br, version, what, "borderline_color");
    t.model_edge = br.ReadRC();
    return t;
}

void ApplyDetailEdgeTail(DetailViewStyleObject& d, const DetailEdgeTail& t) {
    d.SetConnectionLinewt(t.connection_linewt);
    d.SetConnectionLineColor(t.connection_line_color);
    d.SetBorderlineLinewt(t.borderline_linewt);
    d.SetBorderlineColor(t.borderline_color);
    d.SetModelEdge(t.model_edge);
}

}

std::unique_ptr<Entity> ReadDetailViewStyle(io::BitReader& br, DwgVersion version,
                                            std::uint64_t handle,
                                            std::int64_t string_area_start,
                                            std::int64_t handle_stream_start) {
    const char* what = "DETAILVIEWSTYLE";
    ReadViewStyleHead(br, version, what);
    const bool central = IsR2007Plus(version);
    auto d = std::make_unique<DetailViewStyleObject>(handle);

    std::vector<std::string> pool;
    if (central) {
        if (string_area_start <= 0) return nullptr;
        const std::int64_t footer = CentralFooterStart(br.Data(), handle_stream_start);
        if (footer <= string_area_start) return nullptr;
        pool = ReadViewStyleStringPool(br, string_area_start, footer, what);
    }

    const ViewStyleCommon head = ReadViewStyleCommon(br, version, central, what);
    d->SetIsModified(head.is_modified);
    d->SetFlags(head.flags);
    d->SetViewstyleFlags(head.viewstyle_flags);
    d->SetIdentifierColor(head.identifier_color);
    d->SetIdentifierHeight(head.identifier_height);

    WalkDetailFields(br, version, *d, central);
    if (central) {
        ApplyDetailEdgeTail(*d, ReadDetailEdgeTail(br, version));
        if (br.BitPosition() != string_area_start)
            throw io::BitStreamError(std::string(what) + " 停点不闭合（数值区末未落串区起点）");
    } else if (version == DwgVersion::kAc1015) {

        ApplyDetailEdgeTail(*d, ReadDetailEdgeTail(br, version));
        if (handle_stream_start <= 0 || br.BitPosition() != handle_stream_start)
            throw io::BitStreamError(std::string(what) + " 停点不闭合（末位未落句柄流起点）");
    } else {

        const std::int64_t keep = br.BitPosition();
        try {
            const DetailEdgeTail t = ReadDetailEdgeTail(br, version);
            if (handle_stream_start > 0 && br.BitPosition() == handle_stream_start)
                ApplyDetailEdgeTail(*d, t);
            else
                br.SeekBits(keep);
        } catch (const io::BitStreamError&) {
            br.SeekBits(keep);
        }
    }

    if (central) {

        const std::size_t need = 3 + (head.viewstyle_flags >= 0 ? 1u : 0u);
        if (pool.size() < need)
            throw io::BitStreamError(std::string(what) + " 集中串枚数不足：池 " +
                                     std::to_string(pool.size()) + " < 需 " +
                                     std::to_string(need));
        std::size_t i = 0;
        d->SetDescription(std::move(pool[i++]));
        if (head.viewstyle_flags >= 0) d->SetDisplayName(std::move(pool[i++]));
        d->SetExcludeCharacters(std::move(pool[i++]));
        d->SetViewlabelPattern(std::move(pool[i++]));
    } else {
        d->SetDescription(std::move(head.description));
    }
    d->SetClosed(true);
    return d;
}

}
