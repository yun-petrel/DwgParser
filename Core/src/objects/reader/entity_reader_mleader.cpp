#include "dwg/core/objects/reader/entity_reader.hpp"

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/mleader.hpp"

namespace dwg::core::objects::families {
namespace {

MLeaderColor ReadEntColor(io::BitReader& br, bool cmc) {
    if (cmc) {
        MLeaderColor c;
        c.index = br.ReadBS();
        c.rgb = static_cast<std::uint32_t>(br.ReadBL());
        const auto flag = static_cast<std::uint8_t>(br.ReadRC());
        if (flag < 4) {
            if ((flag & 1) != 0) c.name = br.ReadTV();
            if ((flag & 2) != 0) c.book_name = br.ReadTV();
        }
        return c;
    }
    return MLeaderColor{br.ReadBS(), 0, {}, {}};
}

void ReadLeaders(io::BitReader& br, MLeader& ml, bool r2010_plus) {
    const std::int64_t num_leaders = br.ReadBL();
    if (num_leaders < 0 || num_leaders > 5000) throw io::BitStreamError("MLEADER 引线节点计数越界");
    for (std::int64_t i = 0; i < num_leaders; ++i) {
        MLeaderNode node;
        node.has_last_leader_line_point = br.ReadB();
        node.has_dogleg = br.ReadB();
        if (node.has_last_leader_line_point) {
            double x = 0.0, y = 0.0, z = 0.0;
            br.Read3BD(x, y, z);
            node.last_leader_line_point = Vec3{x, y, z};
        }
        if (node.has_dogleg) {
            double x = 0.0, y = 0.0, z = 0.0;
            br.Read3BD(x, y, z);
            node.dogleg_vector = Vec3{x, y, z};
        }
        const std::int64_t num_breaks = br.ReadBL();
        if (num_breaks < 0 || num_breaks > 5000) throw io::BitStreamError("MLEADER 节点断记计数越界");
        for (std::int64_t k = 0; k < num_breaks; ++k) {
            double x1 = 0.0, y1 = 0.0, z1 = 0.0, x2 = 0.0, y2 = 0.0, z2 = 0.0;
            br.Read3BD(x1, y1, z1);
            br.Read3BD(x2, y2, z2);
        }
        node.branch_index = br.ReadBL();
        node.dogleg_length = br.ReadBD();
        const std::int64_t num_lines = br.ReadBL();
        if (num_lines < 0 || num_lines > 5000) throw io::BitStreamError("MLEADER 引线计数越界");
        for (std::int64_t l = 0; l < num_lines; ++l) {
            MLeaderLine line;
            const std::int64_t num_points = br.ReadBL();
            if (num_points < 0 || num_points > 100000)
                throw io::BitStreamError("MLEADER 折点计数越界");
            line.points.reserve(static_cast<std::size_t>(num_points));
            for (std::int64_t p = 0; p < num_points; ++p) {
                double x = 0.0, y = 0.0, z = 0.0;
                br.Read3BD(x, y, z);
                line.points.push_back(Vec3{x, y, z});
            }
            const std::int64_t line_breaks = br.ReadBL();
            if (line_breaks < 0 || line_breaks > 5000)
                throw io::BitStreamError("MLEADER 引线断记计数越界");
            for (std::int64_t k = 0; k < line_breaks; ++k) {
                double x1 = 0.0, y1 = 0.0, z1 = 0.0, x2 = 0.0, y2 = 0.0, z2 = 0.0;
                br.Read3BD(x1, y1, z1);
                br.Read3BD(x2, y2, z2);
            }
            line.line_index = br.ReadBL();
            if (r2010_plus) {
                line.type = br.ReadBS();
                line.color = ReadEntColor(br, true);
                line.line_weight = br.ReadBL();
                line.arrow_size = br.ReadBD();
                line.has_arrow_size = true;
                line.flags = br.ReadBL();
            }
            node.lines.push_back(std::move(line));
        }
        if (r2010_plus) node.attach_dir = br.ReadBS();
        ml.MutableLeaders().push_back(std::move(node));
    }
}

void ReadContext(io::BitReader& br, MLeader& ml, bool cmc) {
    ml.SetContextScale(br.ReadBD());
    {
        double x = 0.0, y = 0.0, z = 0.0;
        br.Read3BD(x, y, z);
        ml.SetContentBase(Vec3{x, y, z});
    }
    ml.SetMTextHeight(br.ReadBD());
    ml.SetCtxArrowSize(br.ReadBD());
    ml.SetLandingGap(br.ReadBD());
    ml.SetCtxTextLeft(br.ReadBS());
    ml.SetCtxTextRight(br.ReadBS());
    ml.SetCtxTextAngleType(br.ReadBS());
    ml.SetCtxTextAlignment(br.ReadBS());

    ml.SetHasTextContent(br.ReadB());
    if (ml.HasTextContent()) {
        ml.SetContentText(br.ReadTV());
        {
            double x = 0.0, y = 0.0, z = 0.0;
            br.Read3BD(x, y, z);
            ml.SetContentNormal(Vec3{x, y, z});
        }
        {
            double x = 0.0, y = 0.0, z = 0.0;
            br.Read3BD(x, y, z);
            ml.SetContentLocation(Vec3{x, y, z});
        }
        {
            double x = 0.0, y = 0.0, z = 0.0;
            br.Read3BD(x, y, z);
            ml.SetContentDirection(Vec3{x, y, z});
        }
        ml.SetContentRotation(br.ReadBD());
        ml.SetContentWidth(br.ReadBD());
        ml.SetContentHeight(br.ReadBD());
        ml.SetMTextLineSpacingFactor(br.ReadBD());
        ml.SetMTextLineSpacingStyle(br.ReadBS());
        ml.SetContextTextColor(ReadEntColor(br, cmc));
        ml.SetMTextAlignment(br.ReadBS());
        ml.SetMTextFlow(br.ReadBS());
        ml.SetContextBackgroundColor(ReadEntColor(br, cmc));
        ml.SetMTextBgScale(br.ReadBD());
        ml.SetMTextBgTransparency(br.ReadBL());
        ml.SetMTextIsBgFill(br.ReadB());
        ml.SetMTextIsBgMaskFill(br.ReadB());
        ml.SetMTextColType(br.ReadBS());
        ml.SetMTextIsHeightAuto(br.ReadB());
        ml.SetMTextColWidth(br.ReadBD());
        ml.SetMTextColGutter(br.ReadBD());
        ml.SetMTextIsColFlowReversed(br.ReadB());
        const std::int64_t num_col_sizes = br.ReadBL();
        if (num_col_sizes < 0 || num_col_sizes > 100000)
            throw io::BitStreamError("MLEADER 列宽数计数越界");
        for (std::int64_t i = 0; i < num_col_sizes; ++i)
            ml.MutableMTextColSizes().push_back(br.ReadBD());
        ml.SetMTextWordBreak(br.ReadB());

        ml.SetMTextUnknownTailBit(br.ReadB());
    } else {
        ml.SetHasBlockContent(br.ReadB());
        if (ml.HasBlockContent()) {
            double x = 0.0, y = 0.0, z = 0.0;
            br.Read3BD(x, y, z);
            ml.SetContextBlockNormal(Vec3{x, y, z});
            br.Read3BD(x, y, z);
            ml.SetContextBlockLocation(Vec3{x, y, z});
            br.Read3BD(x, y, z);
            ml.SetContextBlockScale(Vec3{x, y, z});
            ml.SetContextBlockRotation(br.ReadBD());
            ml.SetContextBlockColor(ReadEntColor(br, cmc));
            auto& transform = ml.MutableContextBlockTransform();
            transform.clear();
            for (int i = 0; i < 16; ++i) transform.push_back(br.ReadBD());
        }
    }

    {
        double x = 0.0, y = 0.0, z = 0.0;
        br.Read3BD(x, y, z);
        ml.SetBase(Vec3{x, y, z});
        br.Read3BD(x, y, z);
        ml.SetBaseDir(Vec3{x, y, z});
        br.Read3BD(x, y, z);
        ml.SetBaseVert(Vec3{x, y, z});
    }
    ml.SetIsNormalReversed(br.ReadB());
}

void ReadTopCommon(io::BitReader& br, MLeader& ml, bool cmc) {
    ml.SetOverrideFlags(br.ReadBL());
    ml.SetTypeBS(br.ReadBS());
    ml.SetTopLineColor(ReadEntColor(br, cmc));
    ml.SetTopLineWeight(br.ReadBL());
    ml.SetHasLanding(br.ReadB());
    ml.SetHasDogleg(br.ReadB());
    ml.SetDoglegLength(br.ReadBD());
    ml.SetTopArrowSize(br.ReadBD());
    ml.SetStyleContent(br.ReadBS());
    ml.SetTextLeft(br.ReadBS());
    ml.SetTextRight(br.ReadBS());
    ml.SetTextAngleType(br.ReadBS());
    ml.SetTextAlignment(br.ReadBS());
    ml.SetTopTextColor(ReadEntColor(br, cmc));
    ml.SetHasTextFrame(br.ReadB());
    ml.SetTopBlockColor(ReadEntColor(br, cmc));
    {
        double x = 0.0, y = 0.0, z = 0.0;
        br.Read3BD(x, y, z);
        ml.SetBlockScale(Vec3{x, y, z});
    }
    ml.SetBlockRotation(br.ReadBD());
    ml.SetStyleAttachment(br.ReadBS());
    ml.SetIsAnnotative(br.ReadB());
}

void ReadCommonTail(io::BitReader& br, MLeader& ml) {
    const std::int64_t num_block_labels = br.ReadBL();
    if (num_block_labels < 0 || num_block_labels > 5000)
        throw io::BitStreamError("MLEADER 块标签计数越界");
    for (std::int64_t i = 0; i < num_block_labels; ++i) {
        MLeaderBlockLabel label;
        label.text = br.ReadTV();
        label.ui_index = br.ReadBS();
        label.width = br.ReadBD();
        ml.MutableBlockLabels().push_back(std::move(label));
    }
    ml.SetIsNegTextDir(br.ReadB());
    ml.SetIpeAlignment(br.ReadBS());
    ml.SetJustification(br.ReadBS());
    ml.SetScaleFactor(br.ReadBD());
}

}

std::unique_ptr<Entity> ReadMLeader(io::BitReader& br, DwgVersion version,
                                    std::uint64_t handle) {
    auto ml = std::make_unique<MLeader>(handle);

    const bool r2010_plus = IsR2010Plus(version);
    const bool r2013_plus = static_cast<std::uint16_t>(version) >=
                            static_cast<std::uint16_t>(DwgVersion::kAc1027);

    const bool cmc = IsR2004Plus(version);
    ml->SetIsR2013Plus(r2013_plus);

    if (r2010_plus) {
        const std::int64_t class_version = br.ReadBS();
        if (class_version < 1 || class_version > 10)
            throw io::BitStreamError("MLEADER class_version 越界（" +
                                     std::to_string(class_version) + "）");
        ml->SetClassVersion(class_version);
    }

    ReadLeaders(br, *ml, r2010_plus);
    ReadContext(br, *ml, cmc);
    if (r2010_plus) {
        ml->SetCtxTextTop(br.ReadBS());
        ml->SetCtxTextBottom(br.ReadBS());
    }
    ReadTopCommon(br, *ml, cmc);

    if (!r2010_plus) {

        const std::int64_t num_arrowheads = br.ReadBL();
        if (num_arrowheads < 0 || num_arrowheads > 5000)
            throw io::BitStreamError("MLEADER 箭头计数越界");
        for (std::int64_t i = 0; i < num_arrowheads; ++i)
            ml->MutableArrowheadDefaults().push_back(br.ReadB());
    }
    ReadCommonTail(br, *ml);

    if (r2010_plus) {
        ml->SetAttachDir(br.ReadBS());
        ml->SetAttachTop(br.ReadBS());
        ml->SetAttachBottom(br.ReadBS());
        if (r2013_plus) ml->SetIsTextExtended(br.ReadB());

        const std::int64_t string_start = br.StringStreamStartBit();
        if (string_start > 0 && br.BitPosition() != string_start)
            throw io::BitStreamError("MLEADER 数据区走查未闭合（末位 " +
                                     std::to_string(br.BitPosition()) + " ≠ 串区起点 " +
                                     std::to_string(string_start) + "）");
    }

    ml->SetCaptured(true);
    return ml;
}

}
