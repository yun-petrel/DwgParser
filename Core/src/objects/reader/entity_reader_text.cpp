#include "dwg/core/objects/reader/entity_reader.hpp"

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/mtext.hpp"
#include "dwg/core/model/entities/text.hpp"

namespace dwg::core::objects::families {
namespace {

void ReadTextBody(io::BitReader& br, TextBase& text) {
    const std::uint8_t data_flags = br.ReadRC();
    double elevation = 0.0;
    if ((data_flags & 0x01) == 0) elevation = br.ReadRD();
    double ix = 0.0, iy = 0.0;
    br.Read2RD(ix, iy);
    double ax = ix, ay = iy;
    if ((data_flags & 0x02) == 0) br.Read2DD(ix, iy, ax, ay);
    double ex_x = 0.0, ex_y = 0.0, ex_z = 1.0;
    br.ReadBE(ex_x, ex_y, ex_z);
    const double thickness = br.ReadBT();
    double oblique = 0.0;
    if ((data_flags & 0x04) == 0) oblique = br.ReadRD();
    double rotation = 0.0;
    if ((data_flags & 0x08) == 0) rotation = br.ReadRD();
    const double height = br.ReadRD();
    double width_factor = 1.0;
    if ((data_flags & 0x10) == 0) width_factor = br.ReadRD();
    const std::string value = br.ReadTV();
    std::int16_t gen = 0, halign = 0, valign = 0;
    if ((data_flags & 0x20) == 0) gen = br.ReadBS();
    if ((data_flags & 0x40) == 0) halign = br.ReadBS();
    if ((data_flags & 0x80) == 0) valign = br.ReadBS();

    text.SetValue(value);
    text.SetInsertion(Vec2{ix, iy});
    text.SetElevation(elevation);
    text.SetHeight(height);
    text.SetRotation(rotation);
    text.SetWidthFactor(width_factor);
    text.SetObliqueAngle(oblique);
    text.SetAlignmentPoint(Vec2{ax, ay});
    text.SetHorizMode(halign);
    text.SetVertMode(valign);
    text.SetGenerationFlags(gen);
    text.SetThickness(thickness);
    text.SetExtrusionZ(ex_z);
    text.SetDataFlags(data_flags);
}

class MTextLayout {
public:
    virtual ~MTextLayout() = default;
    [[nodiscard]] virtual bool HasRectHeight() const noexcept { return false; }
    [[nodiscard]] virtual bool HasLineSpacing() const noexcept { return false; }
    [[nodiscard]] virtual bool HasBackgroundFill() const noexcept { return false; }
    [[nodiscard]] virtual bool HasAnnotativeData() const noexcept { return false; }

    void Read(io::BitReader& br, MText& m) const {
        double ix = 0.0, iy = 0.0, iz = 0.0;
        br.Read3BD(ix, iy, iz);
        double ex = 0.0, ey = 0.0, ez = 1.0;
        br.Read3BD(ex, ey, ez);
        double xx = 1.0, xy = 0.0, xz = 0.0;
        br.Read3BD(xx, xy, xz);
        const double rect_width = br.ReadBD();
        double rect_height = 0.0;
        if (HasRectHeight()) rect_height = br.ReadBD();
        const double height = br.ReadBD();
        const std::int16_t attachment = br.ReadBS();
        const std::int16_t flow_dir = br.ReadBS();
        const double extents_h = br.ReadBD();
        const double extents_w = br.ReadBD();
        const std::string text = br.ReadTV();

        std::int16_t ls_style = 0;
        double ls_factor = 1.0;
        if (HasLineSpacing()) {
            ls_style = br.ReadBS();
            ls_factor = br.ReadBD();
            (void)br.ReadB();
        }
        if (HasBackgroundFill()) {
            const std::int64_t bg_flag = br.ReadBL0();
            if ((bg_flag & 1) != 0) {
                (void)br.ReadBL();
                (void)ReadEncColor(br);
                (void)br.ReadBL();
            }
        }
        if (HasAnnotativeData()) {
            (void)br.ReadB();

            m.SetHasAnnotativeBlock(br.ReadB());
            if (m.HasAnnotativeBlock()) ReadAnnotativeBlock(br);
        }

        m.SetInsertion(Vec3{ix, iy, iz});
        m.SetExtrusion(Vec3{ex, ey, ez});
        m.SetXAxisDirection(Vec3{xx, xy, xz});
        m.SetRectWidth(rect_width);
        m.SetRectHeight(rect_height);
        m.SetHeight(height);
        m.SetAttachment(attachment);
        m.SetFlowDirection(flow_dir);
        m.SetExtentsHeight(extents_h);
        m.SetExtentsWidth(extents_w);
        m.SetValue(text);
        m.SetLineSpacingStyle(ls_style);
        m.SetLineSpacingFactor(ls_factor);
    }

private:

    static void ReadAnnotativeBlock(io::BitReader& br) {
        (void)br.ReadBS();
        (void)br.ReadB();
        (void)br.ReadBS();
        double dx = 0.0, dy = 0.0, dz = 0.0;
        br.Read3BD(dx, dy, dz);
        br.Read3BD(dx, dy, dz);
        (void)br.ReadBD();
        (void)br.ReadBD();
        (void)br.ReadBD();
        (void)br.ReadBD();
        const std::int16_t column_type = br.ReadBS();
        if (column_type != 0) {
            const std::int32_t num = br.ReadBL();
            (void)br.ReadBD();
            (void)br.ReadBD();
            const bool auto_height = br.ReadB();
            (void)br.ReadB();
            if (!auto_height && column_type == 2) {
                for (std::int32_t i = 0; i < num && !br.EndOfStream(); ++i) (void)br.ReadBD();
            }
        }
    }
};

class MTextLayoutR2000 final : public MTextLayout {
public:
    [[nodiscard]] bool HasLineSpacing() const noexcept override { return true; }
};

class MTextLayoutR2004 final : public MTextLayout {
public:
    [[nodiscard]] bool HasLineSpacing() const noexcept override { return true; }
    [[nodiscard]] bool HasBackgroundFill() const noexcept override { return true; }
};

class MTextLayoutR2007 final : public MTextLayout {
public:
    [[nodiscard]] bool HasRectHeight() const noexcept override { return true; }
    [[nodiscard]] bool HasLineSpacing() const noexcept override { return true; }
    [[nodiscard]] bool HasBackgroundFill() const noexcept override { return true; }
};

class MTextLayoutR2018 final : public MTextLayout {
public:
    [[nodiscard]] bool HasRectHeight() const noexcept override { return true; }
    [[nodiscard]] bool HasLineSpacing() const noexcept override { return true; }
    [[nodiscard]] bool HasBackgroundFill() const noexcept override { return true; }
    [[nodiscard]] bool HasAnnotativeData() const noexcept override { return true; }
};

}

std::unique_ptr<Entity> ReadText(io::BitReader& br, DwgVersion ,
                                 std::uint64_t handle) {
    auto text = std::make_unique<Text>(handle);
    ReadTextBody(br, *text);
    return text;
}

struct AttTailHooks {
    bool has_lock_position = false;
    bool has_locked_in_block = false;
    bool has_keep_duplicate = false;
    bool has_mtext_type = false;
};

AttTailHooks TailHooksFor(DwgVersion version, bool is_attdef) {
    AttTailHooks h;
    h.has_lock_position = IsR2007Plus(version);
    h.has_locked_in_block = IsR2010Plus(version);
    h.has_keep_duplicate = IsR2010Plus(version) && is_attdef;
    h.has_mtext_type = version >= DwgVersion::kAc1032;
    return h;
}

std::unique_ptr<Entity> ReadAttDef(io::BitReader& br, DwgVersion version, std::uint64_t handle) {
    auto def = std::make_unique<AttDef>(handle);
    ReadTextBody(br, *def);
    const auto hooks = TailHooksFor(version, true);

    def->SetTag(br.ReadTV());

    if (hooks.has_locked_in_block) def->SetLockedInBlock(br.ReadRC());
    if (hooks.has_mtext_type) def->SetMtextType(br.ReadRC());
    def->SetFieldLength(br.ReadBS());
    def->SetFlags(static_cast<std::int16_t>(br.ReadRC()));
    if (hooks.has_lock_position) def->SetLockPosition(br.ReadB() ? 1 : 0);
    if (hooks.has_keep_duplicate) def->SetKeepDuplicate(br.ReadRC());

    def->SetPrompt(br.ReadTV());
    return def;
}

std::unique_ptr<Entity> ReadAttrib(io::BitReader& br, DwgVersion version, std::uint64_t handle) {
    auto at = std::make_unique<Attrib>(handle);
    ReadTextBody(br, *at);
    const auto hooks = TailHooksFor(version, false);
    at->SetTag(br.ReadTV());

    if (hooks.has_locked_in_block) at->SetLockedInBlock(br.ReadRC());
    if (hooks.has_mtext_type) at->SetMtextType(br.ReadRC());
    at->SetFieldLength(br.ReadBS());
    at->SetFlags(static_cast<std::int16_t>(br.ReadRC()));
    if (hooks.has_lock_position) at->SetLockPosition(br.ReadB() ? 1 : 0);

    return at;
}

std::unique_ptr<Entity> ReadMText(io::BitReader& br, DwgVersion version, std::uint64_t handle) {
    auto mtext = std::make_unique<MText>(handle);

    std::unique_ptr<MTextLayout> layout;
    switch (version) {
        case DwgVersion::kAc1015: layout = std::make_unique<MTextLayoutR2000>(); break;
        case DwgVersion::kAc1018: layout = std::make_unique<MTextLayoutR2004>(); break;
        case DwgVersion::kAc1032: layout = std::make_unique<MTextLayoutR2018>(); break;
        default: layout = std::make_unique<MTextLayoutR2007>(); break;
    }
    layout->Read(br, *mtext);
    return mtext;
}

}
