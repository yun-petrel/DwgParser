#include "dwg/core/objects/reader/entity_reader.hpp"

#include <cstring>
#include <span>
#include <string_view>

#include "dwg/core/io/bit_reader.hpp"

#include "dwg/core/model/entities/arc.hpp"
#include "dwg/core/model/entities/circle.hpp"
#include "dwg/core/model/entities/dimension.hpp"
#include "dwg/core/model/entities/insert.hpp"
#include "dwg/core/model/entities/leader.hpp"
#include "dwg/core/model/entities/line.hpp"
#include "dwg/core/model/entities/mleader.hpp"
#include "dwg/core/model/entities/mline.hpp"
#include "dwg/core/model/entities/mtext.hpp"
#include "dwg/core/model/entities/point.hpp"
#include "dwg/core/model/entities/polyline_3d.hpp"
#include "dwg/core/model/entities/shape.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/model/entities/text.hpp"
#include "dwg/core/model/entities/tolerance.hpp"
#include "dwg/core/model/entities/viewport.hpp"
#include "entity_reader_dispatch.hpp"
#include "entity_reader_families.hpp"
#include "entity_type_codes.hpp"

namespace dwg::core::objects {
namespace {

class DecodeStyleHandlesVisitor final : public MutableEntityVisitor {
public:
    void Visit(TextBase& v) override {
        if (style_ != 0) v.SetStyleHandle(style_);
    }
    void Visit(MText& v) override {
        if (style_ != 0) v.SetStyleHandle(style_);
    }
    void Visit(DimensionBase& v) override {
        if (style_ != 0) v.SetStyleHandle(style_);
        if (dim_block_ != 0) v.SetDimBlockHandle(dim_block_);
    }

    EntityHandle style_ = 0;
    EntityHandle dim_block_ = 0;
};

const char* CaptureOnlyReason(std::int16_t canonical) noexcept {
    switch (canonical) {
        case kTypeProxyObject:
            return "ACAD_PROXY_OBJECT：capture-only（对齐 C# TypeProxyObject 案，"
                   "不解码不产实体）";
        case kTypeProxyEntity:
            return "ACAD_PROXY_ENTITY：capture-only（对齐 C# TypeProxyEntity 案，"
                   "不解码不产实体；native SAVEAS 会把手写实体重编为代理）";
        case kTypeAssocNetwork:
            return "ACDBASSOCNETWORK：capture-only（对齐 C# 同名 capture-only 案，"
                   "不解码不产实体）";
        case kTypeAssocAction:
            return "ACDBASSOCACTION：capture-only（对齐 C# 同名 capture-only 案，"
                   "不解码不产实体）";
        case kTypeAssocArrayActionBody:
            return "ACDBASSOCARRAYACTIONBODY：capture-only（对齐 C# 同名 "
                   "capture-only 案，不解码不产实体）";
        case kTypeAssocVertexActionParam:
            return "ACDBASSOCVERTEXACTIONPARAM：capture-only（对齐 C# 同名 "
                   "capture-only 案，不解码不产实体）";
        case kTypeAssocDependency:
            return "ACDBASSOCDEPENDENCY：capture-only（对齐 C# 同名 capture-only 案，"
                   "不解码不产实体）";
        case kTypeAssocGeomDependency:
            return "ACDBASSOCGEOMDEPENDENCY：capture-only（对齐 C# 同名 "
                   "capture-only 案，不解码不产实体）";
        case kTypeAssocPersSubentManager:
            return "ACDBASSOCPERSSUBENTMANAGER：capture-only（对齐 C# 同名 "
                   "capture-only 案，不解码不产实体）";
        case kTypeFieldList:
            return "FIELDLIST：capture-only（对齐 C# 同名 capture-only 案，"
                   "不解码不产实体）";
        case kTypeRasterVariables:
            return "RASTERVARIABLES：capture-only（对齐 C# 同名 capture-only 案，"
                   "不解码不产实体）";
        case kTypeImageDef:
            return "IMAGEDEF：capture-only（对齐 C# 同名 capture-only 案，"
                   "不解码不产实体）";
        case kTypeSun:
            return "SUN：capture-only（对齐 C# 同名 capture-only 案，不解码不产实体）";
        default:
            return nullptr;
    }
}

class EntityReaderR2000 final : public EntityReader {
public:
    EntityReaderR2000() : EntityReader(DwgVersion::kAc1015) {}

protected:
    bool ReadCommonEntityData(io::BitReader& br, CommonEntityData& out,
                              std::uint32_t ) const override {
        out.has_preview = br.ReadB();
        if (out.has_preview) {
            out.preview_size = br.ReadRL();

            if (out.preview_size > 0 && out.preview_size <= br.BytesRemaining())
                br.SetPosition(br.BytePosition() + out.preview_size, br.BitOffset());
        }
        out.ent_mode = br.ReadBB();
        out.num_reactors = static_cast<std::uint32_t>(br.ReadBL());
        out.no_links = br.ReadB();
        const std::int16_t cmc = br.ReadBS();
        out.color_index = static_cast<std::uint16_t>(cmc & 0x1FF);
        out.linetype_scale = br.ReadBD();
        out.ltype_flags = br.ReadBB();
        out.plotstyle_flags = br.ReadBB();
        out.invisible = br.ReadBS();
        out.line_weight = br.ReadRC();
        return true;
    }
};

void AppendUtf16LeUtf8(const std::uint8_t* p, std::size_t units, std::string& out) {
    for (std::size_t i = 0; i < units; ++i) {
        std::uint32_t cp = static_cast<std::uint32_t>(p[2 * i]) |
                           (static_cast<std::uint32_t>(p[2 * i + 1]) << 8);
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < units) {
            const std::uint32_t lo = static_cast<std::uint32_t>(p[2 * (i + 1)]) |
                                     (static_cast<std::uint32_t>(p[2 * (i + 1) + 1]) << 8);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                ++i;
            }
        }
        if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFDu;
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
}

bool ReadEedCode0String(const std::vector<std::uint8_t>& data, std::size_t& pos,
                        bool tu_strings, std::string& out) {
    out.clear();
    if (tu_strings) {
        if (pos + 2 > data.size()) return false;
        const std::size_t units = static_cast<std::size_t>(data[pos]) |
                                  (static_cast<std::size_t>(data[pos + 1]) << 8);
        pos += 2;
        if (pos + units * 2 > data.size()) return false;
        AppendUtf16LeUtf8(data.data() + pos, units, out);
        pos += units * 2;
    } else {
        if (pos + 1 > data.size()) return false;
        const std::size_t len = data[pos++];
        if (pos + 2 > data.size()) return false;
        const std::uint16_t cp = static_cast<std::uint16_t>(
            (static_cast<std::uint16_t>(data[pos]) << 8) | data[pos + 1]);
        pos += 2;
        if (pos + len > data.size()) return false;

        out.assign(reinterpret_cast<const char*>(data.data() + pos), len);
        pos += len;
        (void)cp;
    }
    while (!out.empty() && (out.back() == '\0' || out.back() == ' ')) {
        if (out.back() == '\0') out.pop_back();
        else break;
    }
    return true;
}

std::vector<Hyperlink> ParsePeUrlHyperlinks(const std::vector<EedEntry>& entries,
                                             bool tu_strings) {
    std::vector<Hyperlink> result;
    for (const EedEntry& entry : entries) {
        const auto& data = entry.data;
        if (data.empty()) continue;
        std::size_t pos = 0;

        struct Tok {
            enum Kind { kStr, kOpen, kClose, kOther } kind = kOther;
            std::string str;
        };
        std::vector<Tok> toks;
        bool ok = true;
        while (pos < data.size()) {
            const std::uint8_t code = data[pos++];
            if (code == 0) {
                Tok t;
                t.kind = Tok::kStr;
                if (!ReadEedCode0String(data, pos, tu_strings, t.str)) { ok = false; break; }
                toks.push_back(std::move(t));
            } else if (code == 2) {
                if (pos >= data.size()) { ok = false; break; }
                Tok t;
                t.kind = (data[pos++] == 0) ? Tok::kOpen : Tok::kClose;
                toks.push_back(std::move(t));
            } else if (code == 70 || code == 1) {
                if (pos + 2 > data.size()) { ok = false; break; }
                pos += 2;
            } else if (code == 71 || code == 3 || code == 5) {
                if (pos + 4 > data.size()) { ok = false; break; }
                pos += 4;
            } else if (code == 40 || code == 41 || code == 42) {
                if (pos + 8 > data.size()) { ok = false; break; }
                pos += 8;
            } else if (code == 4) {
                if (pos >= data.size()) { ok = false; break; }
                const std::size_t len = data[pos++];
                if (pos + len > data.size()) { ok = false; break; }
                pos += len;
            } else if (code >= 10 && code <= 15) {
                if (pos + 24 > data.size()) { ok = false; break; }
                pos += 24;
            } else {
                ok = false;
                break;
            }
        }
        if (!ok) continue;

        if (toks.size() < 5 || toks[0].kind != Tok::kStr) continue;
        std::size_t i = 0;
        bool valid = true;
        std::vector<Hyperlink> parsed;
        while (i < toks.size()) {
            if (toks[i].kind != Tok::kStr) { valid = false; break; }
            Hyperlink link;
            link.url = toks[i++].str;
            if (i >= toks.size() || toks[i].kind != Tok::kOpen) { valid = false; break; }
            ++i;
            if (i < toks.size() && toks[i].kind == Tok::kStr) link.description = toks[i++].str;
            if (i >= toks.size() || toks[i].kind != Tok::kOpen) { valid = false; break; }
            int depth = 1;
            ++i;
            while (i < toks.size() && depth > 0) {
                if (toks[i].kind == Tok::kOpen) ++depth;
                else if (toks[i].kind == Tok::kClose) --depth;
                ++i;
            }
            if (depth != 0 || i >= toks.size() || toks[i].kind != Tok::kClose) {
                valid = false;
                break;
            }
            ++i;
            if (!link.url.empty() || !link.description.empty())
                parsed.push_back(std::move(link));
            if (i < toks.size() && toks[i].kind != Tok::kStr) { valid = false; break; }
        }
        if (valid) {
            for (auto& l : parsed) result.push_back(std::move(l));
        }
    }
    return result;
}

}

namespace families {

bool SkipEed(io::BitReader& br) { return SkipEed(br, nullptr); }

bool SkipEed(io::BitReader& br, std::vector<EedEntry>* capture) {
    br.BeginEedTrace();
    int guard = 0;
    while (guard++ < 4096) {
        const std::int16_t size = br.ReadBS();
        if (size < 0) return false;
        if (size == 0) {
            br.EndEedTrace();
            return true;
        }
        EedEntry entry;
        try {
            entry.app_handle = br.ReadHandle().value;
        } catch (const io::BitStreamError& ex) {

            const std::string_view what{ex.what()};
            if (what.find("句柄宽度") == std::string_view::npos) throw;
            return false;
        }
        entry.data.reserve(static_cast<std::size_t>(size));
        for (std::int16_t i = 0; i < size && !br.EndOfStream(); ++i)
            entry.data.push_back(br.ReadRC());
        if (capture != nullptr) capture->push_back(std::move(entry));
    }
    return false;
}

bool LocateStringArea(std::span<const std::uint8_t> data, std::size_t obj_start_byte,
                      std::uint32_t bitsize, io::BitReader* probe) {
    if (bitsize < 34) return false;
    const std::int64_t has_strings_pos =
        static_cast<std::int64_t>(obj_start_byte) * 8 + bitsize - 1;
    if (has_strings_pos < 0 || has_strings_pos >= static_cast<std::int64_t>(data.size()) * 8)
        return false;
    probe->SetPosition(static_cast<std::size_t>(has_strings_pos >> 3),
                       static_cast<int>(has_strings_pos & 7));
    if (!probe->ReadB()) return false;
    const std::int64_t rs_pos =
        static_cast<std::int64_t>(obj_start_byte) * 8 + bitsize - 17;
    probe->SetPosition(static_cast<std::size_t>(rs_pos >> 3), static_cast<int>(rs_pos & 7));
    std::uint32_t data_size = probe->ReadRS();
    int size_field_bits = 17;
    if ((data_size & 0x8000) != 0) {
        const std::int64_t hi_pos =
            static_cast<std::int64_t>(obj_start_byte) * 8 + bitsize - 33;
        probe->SetPosition(static_cast<std::size_t>(hi_pos >> 3),
                            static_cast<int>(hi_pos & 7));
        data_size = (data_size & 0x7FFF) | (static_cast<std::uint32_t>(probe->ReadRS()) << 15);
        size_field_bits = 33;
    }
    const std::int64_t stream_start =
        data_size < bitsize
            ? static_cast<std::int64_t>(obj_start_byte) * 8 + bitsize - size_field_bits -
                  data_size
            : static_cast<std::int64_t>(obj_start_byte) * 8;
    if (stream_start < 0 || stream_start >= static_cast<std::int64_t>(data.size()) * 8)
        return false;
    probe->SetPosition(static_cast<std::size_t>(stream_start >> 3),
                        static_cast<int>(stream_start & 7));
    return true;
}

}

namespace {

using families::IsArcAlignedTextClass;
using families::OpaqueKindByName;
using families::IsKnownNonEntityObject;
using families::NonEntityObjectName;
using families::RenderSettingsKindByName;

class EntityReaderR2004Family : public EntityReader {
public:
    explicit EntityReaderR2004Family(DwgVersion version) : EntityReader(version) {}

protected:
    [[nodiscard]] virtual bool PreviewSizeIsBits64() const noexcept { return false; }
    [[nodiscard]] virtual bool HasDsDataBit() const noexcept { return false; }
    [[nodiscard]] virtual bool HasMaterialShadow() const noexcept { return false; }
    [[nodiscard]] virtual bool HasVisualStyleFlags() const noexcept { return false; }

    bool ReadCommonEntityData(io::BitReader& br, CommonEntityData& out,
                              std::uint32_t ) const override {
        out.has_preview = br.ReadB();
        if (out.has_preview) {

            const std::uint64_t psz =
                PreviewSizeIsBits64() ? br.ReadBLL() : static_cast<std::uint64_t>(br.ReadRL());
            out.preview_size = static_cast<std::uint32_t>(
                psz > 0xFFFFFFFFull ? 0xFFFFFFFFull : psz);

            if (psz > 0 && psz <= br.BytesRemaining())
                br.SetPosition(br.BytePosition() + static_cast<std::size_t>(psz), br.BitOffset());
        }
        out.ent_mode = br.ReadBB();
        out.num_reactors = static_cast<std::uint32_t>(br.ReadBL());
        out.is_xdic_missing = br.ReadB();
        if (HasDsDataBit()) (void)br.ReadB();

        const auto enc = families::ReadEncColorEx(br);
        out.color_index = static_cast<std::uint16_t>(enc.index & 0x1FF);
        out.true_color = enc.true_color;
        out.has_true_color = enc.has_true_color;
        out.linetype_scale = br.ReadBD();
        out.ltype_flags = br.ReadBB();

        if (HasMaterialShadow()) {
            out.material_flags = br.ReadBB();
            out.shadow_flags = br.ReadRC();
        }
        out.plotstyle_flags = br.ReadBB();
        if (HasVisualStyleFlags()) {
            out.has_full_visual_style = br.ReadB();
            out.has_face_visual_style = br.ReadB();
            out.has_edge_visual_style = br.ReadB();
        }
        out.invisible = br.ReadBS();
        out.line_weight = br.ReadRC();
        return true;
    }
};

class EntityReaderR2004 final : public EntityReaderR2004Family {
public:
    EntityReaderR2004() : EntityReaderR2004Family(DwgVersion::kAc1018) {}
};

class EntityReaderR2007 final : public EntityReaderR2004Family {
public:
    EntityReaderR2007() : EntityReaderR2004Family(DwgVersion::kAc1021) {}
    [[nodiscard]] bool HasMaterialShadow() const noexcept override { return true; }
};

class EntityReaderR2010 final : public EntityReaderR2004Family {
public:
    EntityReaderR2010() : EntityReaderR2004Family(DwgVersion::kAc1024) {}
    [[nodiscard]] bool PreviewSizeIsBits64() const noexcept override { return true; }
    [[nodiscard]] bool HasMaterialShadow() const noexcept override { return true; }
    [[nodiscard]] bool HasVisualStyleFlags() const noexcept override { return true; }
};

class EntityReaderR2013 final : public EntityReaderR2004Family {
public:
    explicit EntityReaderR2013(DwgVersion version) : EntityReaderR2004Family(version) {}
    [[nodiscard]] bool PreviewSizeIsBits64() const noexcept override { return true; }
    [[nodiscard]] bool HasDsDataBit() const noexcept override { return true; }
    [[nodiscard]] bool HasMaterialShadow() const noexcept override { return true; }
    [[nodiscard]] bool HasVisualStyleFlags() const noexcept override { return true; }
};

}

bool AttachStringStream(std::span<const std::uint8_t> data,
                        std::size_t obj_start_byte, std::uint32_t bitsize,
                        io::BitReader* stream) {
    if (bitsize < 34) return false;
    const std::int64_t start_bit =
        static_cast<std::int64_t>(obj_start_byte) * 8 + bitsize - 1;
    if (start_bit < 0 || start_bit >= static_cast<std::int64_t>(data.size()) * 8) return false;
    stream->SetPosition(static_cast<std::size_t>(start_bit >> 3),
                        static_cast<int>(start_bit & 7));
    if (!stream->ReadB()) return false;

    const std::int64_t rs_pos =
        static_cast<std::int64_t>(obj_start_byte) * 8 + bitsize - 17;
    stream->SetPosition(static_cast<std::size_t>(rs_pos >> 3), static_cast<int>(rs_pos & 7));
    std::uint32_t data_size = stream->ReadRS();
    int size_field_bits = 17;
    if ((data_size & 0x8000) != 0) {
        const std::int64_t hi_pos =
            static_cast<std::int64_t>(obj_start_byte) * 8 + bitsize - 33;
        stream->SetPosition(static_cast<std::size_t>(hi_pos >> 3),
                            static_cast<int>(hi_pos & 7));
        data_size = (data_size & 0x7FFF) | (static_cast<std::uint32_t>(stream->ReadRS()) << 15);
        size_field_bits = 33;
    }
    const std::int64_t stream_start =
        data_size < bitsize
            ? static_cast<std::int64_t>(obj_start_byte) * 8 + bitsize - size_field_bits -
                  data_size
            : static_cast<std::int64_t>(obj_start_byte) * 8;
    if (stream_start < 0 || stream_start >= static_cast<std::int64_t>(data.size()) * 8)
        return false;
    stream->SetPosition(static_cast<std::size_t>(stream_start >> 3),
                        static_cast<int>(stream_start & 7));
    return true;
}

DecodeOutcome EntityReader::Decode(std::span<const std::uint8_t> data,
                                                 const ObjectFrame& frame,
                                                 Diagnostics& diags) const {
    DecodeOutcome out;

    io::BitReader br(data, static_cast<std::size_t>(frame.TypeEndBit() / 8));
    br.SeekBits(frame.TypeEndBit());
    br.SetStringMode(IsR2007Plus(version_) ? io::StringMode::kTu : io::StringMode::kTv);

    auto snap_eed = [&br](DecodeOutcome& target) {
        target.eed_start_bit = br.EedStartBit();
        target.eed_end_bit = br.EedEndBit();
    };
    try {
        br.SetLegacyCodepage(legacy_codepage_);

        const std::uint32_t bitsize = IsR2010Plus(version_) ? 0 : [&] {
            return static_cast<std::uint32_t>(br.ReadRL());
        }();

        const std::int16_t canonical = CanonicalType(frame.TypeCode());

        if (const auto kind = RenderSettingsKindByName(class_table_, frame.TypeCode());
            !kind.empty()) {
            out.non_entity_object = true;
            out.non_entity_name = kind;
            snap_eed(out);
            return out;
        }

        if (IsArcAlignedTextClass(class_table_, frame.TypeCode())) {
            out.non_entity_object = true;
            out.non_entity_name = "ARCALIGNEDTEXT";
            auto cap = TryDecodeArcAlignedText(
                data, frame.TypeEndBit(),
                HandleStreamStartBit(data, frame, IsR2010Plus(version_), bitsize),
                version_, class_table_, frame.TypeCode());
            if (cap.captured) {
                cap.handle = frame.Handle();
                out.arc_aligned_capture = std::move(cap);
            }
            snap_eed(out);
            return out;
        }

        if (canonical >= 1000) {
            out.non_entity_object = true;
            std::string name(class_table_ != nullptr
                                 ? class_table_->NameOf(frame.TypeCode())
                                 : std::string_view{});
            if (name.empty())
                name = "OPAQUE(" + std::to_string(frame.TypeCode()) + ")";
            out.non_entity_name = name;
            snap_eed(out);
            return out;
        }

        if (canonical == kTypeField) {
            out.non_entity_object = true;
            out.non_entity_name = "FIELD";
            std::uint32_t bitsize_local = bitsize;
            std::size_t obj_start = frame.BodyStart();
            const std::int64_t hs_start = HandleStreamStartBit(
                data, frame, IsR2010Plus(version_), bitsize, &obj_start, &bitsize_local);
            out.field_capture =
                TryDecodeField(data, frame.Handle(), frame.TypeEndBit(), obj_start,
                               bitsize_local, hs_start,
                               static_cast<std::int64_t>(frame.BodyEnd()) * 8, version_);
            snap_eed(out);
            return out;
        }

        if (canonical == kTypeTableContent || canonical == kTypeTableGeometry ||
            canonical == kTypeScale || canonical == kTypeVisualStyle ||
            canonical == kTypeSortentsTable || canonical == kTypeDictionaryVar ||
            canonical == kTypeDimAssoc || canonical == kTypeTableStyle ||
            canonical == kTypeMLeaderStyle || canonical == kTypeMaterial ||
            canonical == kTypeCellStyleMap || canonical == kTypeSectionViewStyle ||
            canonical == kTypeDetailViewStyle || canonical == kTypeMLeaderObjectContextData ||
            canonical == kTypeDictionary || canonical == kTypePlaceholder ||
            canonical == kTypeXrecord || canonical == kTypeDictionaryWdflt) {
            auto companion = DispatchCompanion(canonical, br, frame.Handle(), frame, data,
                                               bitsize, diags);
            snap_eed(companion);
            return companion;
        }

        if (IsSymbolTableControlCode(canonical) || canonical == kLayerRecordTypeCode ||
            canonical == kBlockHeaderTypeCode || canonical == kLtypeRecordTypeCode ||
            canonical == kStyleRecordTypeCode || canonical == kDimStyleRecordTypeCode ||
            canonical == kAppidRecordTypeCode || canonical == kMLineStyleRecordTypeCode ||
            canonical == kLayoutTypeCode || canonical == kVportTypeCode) {
            auto symbol_table =
                DispatchSymbolTable(canonical, br, frame.Handle(), frame, data, bitsize, diags);
            snap_eed(symbol_table);
            return symbol_table;
        }

        if (const char* capture = CaptureOnlyReason(canonical)) {
            out.non_entity_object = true;
            out.non_entity_name = capture;
            snap_eed(out);
            return out;
        }

        io::BitReader string_stream{data};
        if (IsR2007Plus(version_)) {
            bool attached = false;
            if (version_ == DwgVersion::kAc1021) {
                attached = AttachStringStream(data, frame.BodyStart(), bitsize, &string_stream);
            } else if (IsR2010Plus(version_)) {
                io::BitReader hb(data, frame.BodyStart());
                const std::uint64_t handlestream = hb.ReadUMC();
                const std::size_t obj_start = hb.BytePosition();
                const std::uint64_t declared_bits =
                    static_cast<std::uint64_t>(frame.BodyEnd() > obj_start
                                                   ? frame.BodyEnd() - obj_start
                                                   : 0) * 8;
                const std::uint64_t bits =
                    handlestream <= declared_bits ? declared_bits - handlestream : 0;
                const std::uint32_t bitsize_r2010 =
                    static_cast<std::uint32_t>(
                        bits < declared_bits ? bits : declared_bits);
                attached = AttachStringStream(data, obj_start, bitsize_r2010, &string_stream);
            }
            if (attached) {
                string_stream.SetStringMode(io::StringMode::kTu);
                string_stream.SetLegacyCodepage(legacy_codepage_);
                br.AttachStringStream(&string_stream);
            }
        }

        const auto own = br.ReadHandle();
        EntityHandle effective_handle = frame.Handle();
        if (own.value != 0) {

            constexpr EntityHandle kMaxPlausibleHandle = 0xFFFFFF;
            if (frame.Handle() == 0 && own.value > kMaxPlausibleHandle) {
                out.reject_reason = "补扫帧 own handle 超量级（位偏移错误，判为假帧）";
                return out;
            }
            effective_handle = own.value;
        } else if (effective_handle == 0) {

            out.reject_reason = "补扫帧无 own handle（无身份，按死对象拒收）";
            return out;
        }
        std::vector<dwg::core::objects::EedEntry> eed_entries;
        if (!families::SkipEed(br, &eed_entries)) {
            out.reject_reason = "EED 链解不动";
            snap_eed(out);
            return out;
        }
        CommonEntityData common;
        common.eed_entries = std::move(eed_entries);
        common.bitsize = bitsize;
        if (!ReadCommonEntityData(br, common, bitsize)) {
            out.reject_reason = "公共实体数据段解不动";
            return out;
        }

        const std::int64_t handle_stream_start =
            HandleStreamStartBit(data, frame, IsR2010Plus(version_), bitsize);
        auto decoded = DispatchByType(canonical, br, effective_handle, handle_stream_start, common,
                                      frame, diags);
        if (decoded.entity) {
            auto links = ParsePeUrlHyperlinks(common.eed_entries, IsR2007Plus(version_));
            if (!links.empty()) decoded.entity->SetHyperlinks(std::move(links));
            auto& props = decoded.entity->Properties();
            props.SetColorIndex(common.color_index);
            props.SetTrueColor(common.true_color);
            props.SetHasTrueColor(common.has_true_color);
            props.SetLinetypeScale(common.linetype_scale);
            props.SetInvisible(common.invisible != 0);
            props.SetEntMode(common.ent_mode);
            props.SetLineWeightRaw(static_cast<std::int16_t>(common.line_weight));
            props.SetLtypeFlags(common.ltype_flags);

            try {
                bool owner_present = false;
                const EntityHandle owner = families::ReadEntityOwnerHandle(
                    data, handle_stream_start, version_, common, effective_handle,
                    &owner_present);
                if (owner_present && owner != 0) decoded.entity->SetOwnerHandle(owner);
                EntityHandle ltype = 0;
                const EntityHandle layer = families::ReadEntityLayerHandle(
                    data, handle_stream_start, version_, common, effective_handle, nullptr,
                    &ltype);
                if (layer != 0) decoded.entity->SetLayerHandle(layer);
                if (ltype != 0) decoded.entity->SetLtypeHandle(ltype);
            } catch (const io::BitStreamError&) {

            }

            decoded.entity->SetMaterialFlags(common.material_flags);

            try {
                const auto style_handles = families::ReadEntityCommonStyleHandles(
                    data, handle_stream_start, version_, common, effective_handle);
                if (style_handles.material != 0)
                    decoded.entity->SetMaterialHandle(style_handles.material);
                if (style_handles.plotstyle != 0)
                    decoded.entity->SetPlotStyleHandle(style_handles.plotstyle);
                if (style_handles.visual_style != 0)
                    decoded.entity->SetVisualStyleHandle(style_handles.visual_style);
            } catch (const io::BitStreamError&) {

            }

            if (decoded.entity->Type() == EntityType::kMLine) {
                try {
                    const EntityHandle style = families::ReadMLineStyleHandle(
                        data, handle_stream_start, version_, common, effective_handle);
                    if (style != 0)
                        static_cast<MLine&>(*decoded.entity).SetMLineStyleHandle(style);
                } catch (const io::BitStreamError&) {

                }
            }

            if (decoded.entity->Type() == EntityType::kMLeader) {
                const EntityHandle xdic = families::ReadEntityXdicHandle(
                    data, handle_stream_start, version_, common, effective_handle);
                if (xdic != 0) static_cast<MLeader&>(*decoded.entity).SetXdicHandle(xdic);
            }

            switch (decoded.entity->Type()) {
                case EntityType::kText:
                case EntityType::kMText:
                case EntityType::kAttrib:
                case EntityType::kAttDef: {
                    try {
                        const bool skip_appid =
                            decoded.entity->Type() == EntityType::kMText &&
                            static_cast<const MText&>(*decoded.entity).HasAnnotativeBlock();
                        const EntityHandle style = families::ReadTextStyleHandle(
                            data, handle_stream_start, version_, common, effective_handle,
                            skip_appid);
                        if (style != 0) {
                            DecodeStyleHandlesVisitor fixup;
                            fixup.style_ = style;
                            decoded.entity->Accept(fixup);
                        }
                    } catch (const io::BitStreamError&) {

                    }
                    break;
                }
                case EntityType::kShape: {

                    try {
                        const EntityHandle style = families::ReadTextStyleHandle(
                            data, handle_stream_start, version_, common, effective_handle);
                        if (style != 0)
                            static_cast<Shape&>(*decoded.entity).SetStyleHandle(style);
                    } catch (const io::BitStreamError&) {

                    }
                    break;
                }
                case EntityType::kViewport: {

                    try {
                        const auto& vp = static_cast<const Viewport&>(*decoded.entity);
                        const EntityHandle vs = families::ReadViewportVisualStyleHandle(
                            data, handle_stream_start, version_, common, effective_handle,
                            vp.NumFrozenLayers());
                        if (vs != 0) decoded.entity->SetVisualStyleHandle(vs);
                    } catch (const io::BitStreamError&) {

                    }
                    break;
                }
                default:
                    break;
            }

            if (decoded.entity->Type() == EntityType::kDimension) {
                try {
                    const auto handles = families::ReadDimensionStyleHandles(
                        data, handle_stream_start, version_, common, effective_handle);
                    DecodeStyleHandlesVisitor fixup;
                    fixup.style_ = handles.style;
                    fixup.dim_block_ = handles.dim_block;
                    decoded.entity->Accept(fixup);
                } catch (const io::BitStreamError&) {

                }
            }

            if (decoded.entity->Type() == EntityType::kTolerance) {
                try {
                    const EntityHandle style = families::ReadToleranceDimStyleHandle(
                        data, handle_stream_start, version_, common, effective_handle);
                    if (style != 0)
                        static_cast<Tolerance&>(*decoded.entity).SetStyleHandle(style);
                } catch (const io::BitStreamError&) {

                }
            }

            if (decoded.entity->Type() == EntityType::kLeader) {
                try {
                    const std::int64_t axis_start = families::LeaderAxisStartBit(
                        data, handle_stream_start, version_, common, effective_handle);
                    const EntityHandle style = families::ReadLeaderDimStyleHandle(
                        data, axis_start, static_cast<std::int64_t>(frame.BodyEnd()) * 8);
                    if (style != 0)
                        static_cast<Leader&>(*decoded.entity).SetStyleHandle(style);
                } catch (const io::BitStreamError&) {

                }
            }

            if (decoded.entity->Type() == EntityType::kMLeader) {
                const auto& mleader = static_cast<const MLeader&>(*decoded.entity);
                std::uint64_t node_lines = 0;
                for (const auto& node : mleader.Leaders())
                    node_lines += node.lines.size();
                try {
                    const auto handles = families::ReadMLeaderStyleHandles(
                        data, handle_stream_start, version_, common, effective_handle,
                        IsR2010Plus(version_), node_lines, mleader.HasTextContent(),
                        mleader.HasBlockContent(), !IsR2010Plus(version_),
                        mleader.ArrowheadDefaults().size(), mleader.BlockLabels().size());
                    auto& ml = static_cast<MLeader&>(*decoded.entity);
                    if (handles.mleader_style != 0)
                        ml.SetMLeaderStyleHandle(handles.mleader_style);
                    if (handles.content_style != 0)
                        ml.SetContentStyleHandle(handles.content_style);
                    if (handles.text_style != 0) ml.SetStyleHandle(handles.text_style);
                    if (handles.line_ltype != 0) ml.SetLineLtypeHandle(handles.line_ltype);
                    if (handles.arrow_handle != 0) ml.SetArrowHandle(handles.arrow_handle);

                    std::size_t line_idx = 0;
                    for (auto& node : ml.MutableLeaders()) {
                        for (auto& line : node.lines) {
                            if (line_idx < handles.node_line_ltypes.size())
                                line.ltype_handle = handles.node_line_ltypes[line_idx];
                            ++line_idx;
                        }
                    }
                } catch (const io::BitStreamError&) {

                }
            }

            if (decoded.entity->Type() == EntityType::kInsert) {
                try {
                    const EntityHandle blk = families::ReadInsertBlockHandle(
                        data, handle_stream_start, version_, common, effective_handle);
                    if (blk != 0)
                        static_cast<Insert&>(*decoded.entity).SetBlockHandle(blk);
                } catch (const io::BitStreamError&) {

                }
            }
        }
        snap_eed(decoded);
        return decoded;
    } catch (const families::DimAssocRefError& ex) {

        out.non_entity_object = true;
        out.non_entity_name = "ACDBDIMASSOC：ref 捕获失败（" + std::string(ex.what()) +
                              "；对齐 C# capture-only 案：保持 Opaque、一位不提交）";
        diags.Info("h=0x" + std::to_string(frame.Handle()) + " DIMASSOC ref 捕获失败: " +
                       std::string(ex.what()) + " type=" + std::to_string(frame.TypeCode()),
                   frame.BodyStart());
        snap_eed(out);
        return out;
    } catch (const io::BitStreamError& ex) {

        out.reject_reason = std::string("位流错误: ") + ex.what();
        const std::string detail =
            "h=0x" + std::to_string(frame.Handle()) + " " + out.reject_reason +
            " type=" + std::to_string(frame.TypeCode());

        const bool handle_width_noise =
            std::string_view(ex.what()).find("句柄宽度") != std::string_view::npos;
        if (handle_width_noise) {
            diags.Info(detail, frame.BodyStart());
        } else if (diags.CountOf(DiagnosticSeverity::kError) < 5) {
            diags.Error(detail, frame.BodyStart());
        }
        snap_eed(out);
        return out;
    }
}

DecodeOutcome EntityReader::DispatchByType(std::int16_t type_code, io::BitReader& br,
                                                         std::uint64_t handle,
                                                        const std::int64_t handle_stream_start,
                                                        const CommonEntityData& common,
                                                        const ObjectFrame& frame,
                                                        Diagnostics& diags) const {
    DecodeOutcome out;
    switch (type_code) {
        case kTypeLine: {
            auto line = std::make_unique<Line>(handle);

            const bool z_is_zero = br.ReadB();
            const double sx = br.ReadRD();
            const double ex = br.ReadDD(sx);
            const double sy = br.ReadRD();
            const double ey = br.ReadDD(sy);
            double sz = 0.0;
            double ez = 0.0;
            if (!z_is_zero) {
                sz = br.ReadRD();
                ez = br.ReadDD(sz);
            }
            const double thickness = br.ReadBT();
            double ex_x = 0.0, ex_y = 0.0, ex_z = 1.0;
            br.ReadBE(ex_x, ex_y, ex_z);
            line->SetEndpoints(Vec3{sx, sy, sz}, Vec3{ex, ey, ez});
            line->SetThickness(thickness);
            line->SetExtrusion(Vec3{ex_x, ex_y, ex_z});

            line->ClearModelEdited();
            out.entity = std::move(line);
            return out;
        }
        case kTypeCircle: {
            auto circle = std::make_unique<Circle>(handle);

            double cx = 0.0, cy = 0.0, cz = 0.0;
            br.Read3BD(cx, cy, cz);
            const double radius = br.ReadBD();
            const double thickness = br.ReadBT();
            double ex = 0.0, ey = 0.0, ez = 1.0;
            br.ReadBE(ex, ey, ez);
            circle->SetCenterRadius(Vec3{cx, cy, cz}, radius);
            circle->SetThickness(thickness);
            circle->SetExtrusion(Vec3{ex, ey, ez});
            circle->ClearModelEdited();
            out.entity = std::move(circle);
            return out;
        }
        case kTypeArc: {
            auto arc = std::make_unique<Arc>(handle);

            double cx = 0.0, cy = 0.0, cz = 0.0;
            br.Read3BD(cx, cy, cz);
            const double radius = br.ReadBD();
            const double thickness = br.ReadBT();
            double ex = 0.0, ey = 0.0, ez = 1.0;
            br.ReadBE(ex, ey, ez);
            const double start_angle = br.ReadBD();
            const double end_angle = br.ReadBD();
            arc->SetCenter(Vec3{cx, cy, cz});
            arc->SetRadius(radius);
            arc->SetAngles(start_angle, end_angle);
            arc->SetThickness(thickness);
            arc->SetExtrusion(Vec3{ex, ey, ez});
            arc->ClearModelEdited();
            out.entity = std::move(arc);
            return out;
        }
        case kTypePoint: {
            auto point = std::make_unique<Point>(handle);

            double x = 0.0, y = 0.0, z = 0.0;
            br.Read3BD(x, y, z);
            const double thickness = br.ReadBT();

            point->SetPosition(Vec3{x, y, z});
            point->SetThickness(thickness);
            point->ClearModelEdited();
            out.entity = std::move(point);
            return out;
        }

        case kTypeText:
            return TakeFamily(families::ReadText(br, version_, handle), type_code, handle, diags);
        case kTypeShape:
            return TakeFamily(families::ReadShape(br, version_, handle), type_code, handle, diags);
        case kTypeMText:
            return TakeFamily(families::ReadMText(br, version_, handle), type_code, handle, diags);
        case kTypeAttrib:
            return TakeFamily(families::ReadAttrib(br, version_, handle), type_code, handle, diags);
        case kTypeAttDef:
            return TakeFamily(families::ReadAttDef(br, version_, handle), type_code, handle, diags);
        case kTypeLwPolyline:
            return TakeFamily(families::ReadLwPolyline(br, version_, handle), type_code, handle, diags);
        case kTypePolyline2d:
            return TakeFamily(families::ReadPolyline2d(br, version_, handle), type_code, handle, diags);
        case kTypePolyline3d:
            return TakeFamily(families::ReadPolyline3d(br, version_, handle), type_code, handle, diags);
        case kTypeVertex3d:
            return TakeFamily(families::ReadVertex3d(br, version_, handle), type_code, handle, diags);
        case kTypeVertex2d:
            return TakeFamily(families::ReadVertex2d(br, version_, handle), type_code, handle, diags);
        case kTypeInsert:
            return TakeFamily(families::ReadInsert(br, version_, handle, false), type_code, handle, diags);
        case kTypeMInsert:
            return TakeFamily(families::ReadInsert(br, version_, handle, true), type_code, handle, diags);
        case kTypeEllipse:
            return TakeFamily(families::ReadEllipse(br, version_, handle), type_code, handle, diags);
        case kTypeSpline:
            return TakeFamily(families::ReadSpline(br, version_, handle), type_code, handle, diags);
        case kTypeSolid:
            return TakeFamily(families::ReadSolid(br, version_, handle), type_code, handle, diags);
        case kTypeTrace:
            return TakeFamily(families::ReadTrace(br, version_, handle), type_code, handle, diags);
        case kType3dFace:
            return TakeFamily(families::ReadFace3d(br, version_, handle), type_code, handle, diags);
        case kTypeRay:
            return TakeFamily(families::ReadRay(br, version_, handle), type_code, handle, diags);
        case kTypeXLine:
            return TakeFamily(families::ReadXLine(br, version_, handle), type_code, handle, diags);
        case kTypeLeader:
            return TakeFamily(families::ReadLeader(br, version_, handle), type_code, handle, diags);
        case kTypeViewport:
            return TakeFamily(families::ReadViewport(br, version_, handle), type_code, handle, diags);
        case kTypeBlock:
            return TakeFamily(families::ReadBlock(br, version_, handle), type_code, handle, diags);
        case kTypeEndBlk:
            return TakeFamily(families::ReadEndBlk(br, version_, handle), type_code, handle, diags);
        case kTypeSeqEnd:
            return TakeFamily(families::ReadSeqEnd(br, version_, handle), type_code, handle, diags);
        case kTypeTolerance:
            return TakeFamily(families::ReadTolerance(br, version_, handle), type_code, handle, diags);
        case kTypeHatch:
            return TakeFamily(families::ReadHatch(br, version_, handle), type_code, handle, diags);
        case kTypeMLeader:
            return TakeFamily(families::ReadMLeader(br, version_, handle), type_code, handle,
                              diags);
        case kTypeMLine:

            return TakeFamily(families::ReadMLine(br, version_, handle), type_code, handle, diags);
        case kTypeWipeout:

            return TakeFamily(families::ReadWipeout(br, version_, handle), type_code, handle,
                              diags);
        case kTypeMesh:

            return TakeFamily(families::ReadMesh(br, version_, handle), type_code, handle,
                              diags);
        case kTypeRegion:

            return TakeFamily(
                families::ReadRegion(br, version_, handle, handle_stream_start), type_code,
                handle, diags);
        case kTypeSolid3d:
        case kTypeBody:

            return TakeFamily(
                type_code == kTypeSolid3d
                    ? families::ReadSolid3d(br, version_, handle, handle_stream_start)
                    : families::ReadBody(br, version_, handle, handle_stream_start),
                type_code, handle, diags);
        case kTypeTable:
            return TakeFamily(families::ReadTable(br, version_, handle, handle_stream_start,
                                                  common,
                                                  static_cast<std::int64_t>(frame.BodyEnd()) * 8),
                              type_code, handle, diags);
        case kTypeTableContent:
        case kTypeTableGeometry:

            out.reject_reason = "531/532 应由 DispatchCompanion 处理";
            return out;
        case kTypeDimOrdinate:
        case kTypeDimLinear:
        case kTypeDimAligned:
        case kTypeDimAng3pt:
        case kTypeDimAng2ln:
        case kTypeDimRadius:
        case kTypeDimDiameter:
            return TakeFamily(families::ReadDimension(br, version_, handle, type_code,
                                                      common.eed_entries), type_code,
                              handle, diags);
        default:

            if (IsKnownNonEntityObject(type_code)) {
                out.non_entity_object = true;
                const auto name = NonEntityObjectName(type_code);
                out.non_entity_name = name.empty() ? std::to_string(type_code)
                                                   : std::string(name);
                return out;
            }

            out.reject_reason = "实体族尚未移植（type_code=" + std::to_string(type_code) + "）";
            return out;
    }
}

std::int16_t EntityReader::CanonicalType(std::int16_t type_code) const noexcept {

    if (class_table_ == nullptr || type_code < 500) return type_code;
    return class_table_->Normalize(type_code);
}

std::unique_ptr<EntityReader> EntityReader::ForVersion(DwgVersion version) {

    switch (version) {
        case DwgVersion::kAc1015: return std::make_unique<EntityReaderR2000>();
        case DwgVersion::kAc1018: return std::make_unique<EntityReaderR2004>();
        case DwgVersion::kAc1021: return std::make_unique<EntityReaderR2007>();
        case DwgVersion::kAc1024: return std::make_unique<EntityReaderR2010>();
        case DwgVersion::kAc1027:
        case DwgVersion::kAc1032: return std::make_unique<EntityReaderR2013>(version);
        default: return std::make_unique<EntityReaderR2000>();
    }
}

}
