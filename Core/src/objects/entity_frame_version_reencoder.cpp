#include "dwg/core/objects/entity_frame_version_reencoder.hpp"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/compression/crc.hpp"
#include "dwg/core/format/class_table.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/circle_geometry_codec.hpp"
#include "dwg/core/objects/ellipse_geometry_codec.hpp"
#include "dwg/core/objects/entity_frame_reencoder.hpp"
#include "dwg/core/objects/entity_common_section.hpp"
#include "dwg/core/objects/face3d_geometry_codec.hpp"
#include "dwg/core/objects/line_geometry_codec.hpp"
#include "dwg/core/objects/mline_geometry_codec.hpp"
#include "dwg/core/objects/point_geometry_codec.hpp"
#include "dwg/core/objects/solid_geometry_codec.hpp"
#include "reader/entity_type_codes.hpp"

namespace dwg::core::objects {
namespace {

using entity_type_codes_internal::kType3dFace;
using entity_type_codes_internal::kTypeArc;
using entity_type_codes_internal::kTypeAttDef;
using entity_type_codes_internal::kTypeAttrib;
using entity_type_codes_internal::kTypeBody;
using entity_type_codes_internal::kTypeCircle;
using entity_type_codes_internal::kTypeDimensionFirst;
using entity_type_codes_internal::kTypeDimensionLast;
using entity_type_codes_internal::kTypeEllipse;
using entity_type_codes_internal::kTypeHatch;
using entity_type_codes_internal::kTypeInsert;
using entity_type_codes_internal::kTypeLeader;
using entity_type_codes_internal::kTypeLine;
using entity_type_codes_internal::kTypeLwPolyline;
using entity_type_codes_internal::kTypeMInsert;
using entity_type_codes_internal::kTypeMLeader;
using entity_type_codes_internal::kTypeMLine;
using entity_type_codes_internal::kTypeMText;
using entity_type_codes_internal::kTypePoint;
using entity_type_codes_internal::kTypePolyline2d;
using entity_type_codes_internal::kTypeRegion;
using entity_type_codes_internal::kTypeSolid;
using entity_type_codes_internal::kTypeSolid3d;
using entity_type_codes_internal::kTypeSpline;
using entity_type_codes_internal::kTypeTable;
using entity_type_codes_internal::kTypeText;
using entity_type_codes_internal::kTypeTolerance;
using entity_type_codes_internal::kTypeTrace;
using entity_type_codes_internal::kTypeVertex2d;
using entity_type_codes_internal::kTypeViewport;
using entity_type_codes_internal::kTypeWipeout;

enum class HeaderShape { kClassic, kR2010Plus };

HeaderShape HeaderShapeOf(DwgVersion v) noexcept {
    return IsR2010Plus(v) ? HeaderShape::kR2010Plus : HeaderShape::kClassic;
}

enum class StringShape { kInlineTv, kCentralTu };

StringShape StringShapeOf(DwgVersion v) noexcept {
    return IsR2007Plus(v) ? StringShape::kCentralTu : StringShape::kInlineTv;
}

bool FamilyIsVersionInvariant(std::int16_t type_code) noexcept {
    switch (type_code) {
        case kTypeLine:
        case kTypeCircle:
        case kTypeArc:
        case kTypeEllipse:
        case kTypePoint:
        case kTypeSolid:
        case kTypeTrace:
        case kType3dFace:
        case kTypeMLine:
            return true;
        default:
            return false;
    }
}

bool AnyFamilyCodec(std::int16_t t) noexcept {
    switch (t) {
        case kTypeText:
        case kTypeAttrib:
        case kTypeAttDef:
        case kTypeInsert:
        case kTypeMInsert:
        case kTypeVertex2d:
        case kTypePolyline2d:
        case kTypeArc:
        case kTypeCircle:
        case kTypeLine:
        case kType3dFace:
        case kTypePoint:
        case kTypeSolid:
        case kTypeTrace:
        case kTypeViewport:
        case kTypeEllipse:
        case kTypeSpline:
        case kTypeMText:
        case kTypeLeader:
        case kTypeTolerance:
        case kTypeMLine:
        case kTypeLwPolyline:
        case kTypeHatch:
        case kTypeWipeout:
        case kTypeMLeader:
        case kTypeTable:
        case kTypeRegion:
        case kTypeSolid3d:
        case kTypeBody:
            return true;
        default:
            return t >= kTypeDimensionFirst && t <= kTypeDimensionLast;
    }
}

bool TryReadMsField(std::span<const std::uint8_t> data, std::size_t offset,
                    std::size_t& consumed, std::uint32_t& value) noexcept {
    if (offset + 2 > data.size()) return false;
    const std::uint16_t lo = static_cast<std::uint16_t>(data[offset]) |
                             (static_cast<std::uint16_t>(data[offset + 1]) << 8);
    if ((lo & 0x8000u) == 0) {
        consumed = 2;
        value = lo;
        return value != 0;
    }
    if (offset + 4 > data.size()) return false;
    const std::uint16_t hi = static_cast<std::uint16_t>(data[offset + 2]) |
                             (static_cast<std::uint16_t>(data[offset + 3]) << 8);
    consumed = 4;
    value = (static_cast<std::uint32_t>(lo & 0x7FFFu)) |
            (static_cast<std::uint32_t>(hi) << 15);
    return value != 0;
}

std::size_t UmcBytesOf(std::uint64_t v) noexcept {
    std::size_t n = 1;
    while (v >= 0x80) {
        v >>= 7;
        ++n;
    }
    return n;
}

VersionReencodedFrame Reject(CrossVersionReject r, std::string why,
                             std::int16_t type_code = 0, std::uint64_t handle = 0) {
    VersionReencodedFrame out;
    out.in_scope = false;
    out.reject = r;
    out.why = std::move(why);
    out.type_code = type_code;
    out.handle = handle;
    return out;
}

struct ParsedGeometry {
    std::shared_ptr<void> holder;
    std::function<void(io::BitWriter&, const void*)> write;
    [[nodiscard]] bool ok() const noexcept { return holder != nullptr && write != nullptr; }
};

template <typename T, typename ParseFn>
bool ParseInto(io::BitReader& br, ParseFn parse, void (*write_fn)(io::BitWriter&, const T&),
               ParsedGeometry* out) {
    auto value = std::make_shared<T>();
    if (!parse(br, value.get())) return false;
    out->holder = value;
    out->write = [write_fn](io::BitWriter& w, const void* p) {
        write_fn(w, *static_cast<const T*>(p));
    };
    return true;
}

void EmitLine(io::BitWriter& w, const LineGeometry& g) { WriteLineGeometry(w, g); }
void EmitCircle(io::BitWriter& w, const CircleGeometry& g) { WriteCircleGeometry(w, g); }
void EmitArc(io::BitWriter& w, const ArcGeometry& g) { WriteArcGeometry(w, g); }
void EmitEllipse(io::BitWriter& w, const EllipseGeometry& g) { WriteEllipseGeometry(w, g); }
void EmitPoint(io::BitWriter& w, const PointGeometry& g) { WritePointGeometry(w, g); }
void EmitSolid(io::BitWriter& w, const SolidGeometry& g) { WriteSolidGeometry(w, g); }
void EmitFace3d(io::BitWriter& w, const Face3dGeometry& g) { WriteFace3dGeometry(w, g); }
void EmitMline(io::BitWriter& w, const MlineGeometry& g) { WriteMlineFrame(w, g); }

}

const char* CrossVersionRejectName(CrossVersionReject r) noexcept {
    switch (r) {
        case CrossVersionReject::kNone: return "none";
        case CrossVersionReject::kOutOfScope: return "out-of-scope";
        case CrossVersionReject::kFamilyVersionDependent: return "family-version-dependent";
        case CrossVersionReject::kHeaderShapeMismatch: return "header-shape-mismatch";
        case CrossVersionReject::kStringShapeMismatch: return "string-shape-mismatch";
        case CrossVersionReject::kClassTableEntity: return "class-table-entity";
        case CrossVersionReject::kUnexpectedStringRegion: return "unexpected-string-region";
        case CrossVersionReject::kBitUnaligned: return "bit-unaligned";
        case CrossVersionReject::kFrameTooLarge: return "frame-too-large";
        case CrossVersionReject::kParseFailed: return "parse-failed";
    }
    return "unknown";
}

std::optional<VersionReencodedFrame> ReencodeEntityFrameToVersion(
    std::span<const std::uint8_t> data, std::size_t ms_start, DwgVersion src,
    const format::TargetShape& dst, Diagnostics& diags, const format::ClassTable* classes,
    CrossVersionLoss* loss, bool force_cross_path) {

    if (dst.version == src && !force_cross_path) {
        auto same = ReencodeEntityFrame(data, ms_start, src, diags, nullptr, classes, false);
        if (!same) return std::nullopt;
        VersionReencodedFrame out;
        out.bytes = std::move(same->bytes);
        out.in_scope = same->in_scope;
        out.resized = same->resized;
        out.handle = same->handle;
        out.type_code = same->type_code;
        if (!same->in_scope) {
            out.reject = CrossVersionReject::kOutOfScope;
            out.why = "同档重编码射程外（类型码 " + std::to_string(same->type_code) + "）";
        }
        return out;
    }

    std::size_t ms_consumed = 0;
    std::uint32_t ms_size = 0;
    if (!TryReadMsField(data, ms_start, ms_consumed, ms_size)) {
        diags.Warn("跨档重编码: MS 字段不可读");
        return std::nullopt;
    }
    std::size_t src_umc_len = 0;
    if (IsR2010Plus(src)) {
        try {
            io::BitReader ub(data, ms_start + ms_consumed);
            (void)ub.ReadUMC();
            src_umc_len = ub.BytePosition() - (ms_start + ms_consumed);
        } catch (const io::BitStreamError&) {
            diags.Warn("跨档重编码: 源 UMC 探针越界");
            return std::nullopt;
        }
    }
    const std::uint64_t frame_end =
        static_cast<std::uint64_t>(ms_start) + ms_consumed + src_umc_len + ms_size + 2;
    if (frame_end > data.size()) {
        diags.Warn("跨档重编码: 帧界越出对象流");
        return std::nullopt;
    }

    std::int16_t raw_type_code = 0;
    {
        io::BitReader tb(data, ms_start);
        tb.SeekBits(static_cast<std::int64_t>(ms_start + ms_consumed) * 8);
        if (IsR2010Plus(src)) {
            (void)tb.ReadUMC();
            raw_type_code = tb.ReadBOT();
        } else {
            raw_type_code = tb.ReadBS();
        }
    }
    const bool class_routed =
        classes != nullptr && raw_type_code >= 500 && !classes->NameOf(raw_type_code).empty();
    const std::int16_t type_code =
        class_routed ? classes->Normalize(raw_type_code) : raw_type_code;

    if (raw_type_code >= 500) {
        diags.Info("跨档重编码: 类表实体（原始码 " + std::to_string(raw_type_code) +
                   "）依赖类表跨档重编（M5）");
        return Reject(CrossVersionReject::kClassTableEntity,
                      "类表实体（原始码 " + std::to_string(raw_type_code) + "）", type_code);
    }
    if (!AnyFamilyCodec(type_code)) {
        diags.Info("跨档重编码: 不在实体帧射程（t=" + std::to_string(type_code) + "）");
        return Reject(CrossVersionReject::kOutOfScope,
                      "无族 codec（t=" + std::to_string(type_code) + "）", type_code);
    }
    if (HeaderShapeOf(src) != HeaderShapeOf(dst.version)) {
        std::string why = std::string("帧头形制跨组（源 ") +
                          (HeaderShapeOf(src) == HeaderShape::kClassic ? "pre-R2010" : "R2010+") +
                          " → 目标 " +
                          (HeaderShapeOf(dst.version) == HeaderShape::kClassic ? "pre-R2010"
                                                                              : "R2010+") +
                          "）";
        diags.Info("跨档重编码: " + why + "，属 M3c/M4 容器腿");
        return Reject(CrossVersionReject::kHeaderShapeMismatch, std::move(why), type_code);
    }
    if (StringShapeOf(src) != StringShapeOf(dst.version)) {
        std::string why = std::string("字符串形制跨组（源 ") +
                          (StringShapeOf(src) == StringShape::kInlineTv ? "内联 TV" : "集中 TU") +
                          " → 目标 " +
                          (StringShapeOf(dst.version) == StringShape::kInlineTv ? "内联 TV"
                                                                                : "集中 TU") +
                          "）";
        diags.Info("跨档重编码: " + why + "，需逐族拆 codec 的读/写 version（M6）");
        return Reject(CrossVersionReject::kStringShapeMismatch, std::move(why), type_code);
    }
    if (!FamilyIsVersionInvariant(type_code)) {
        std::string why = "族 codec 有版本分支（t=" + std::to_string(type_code) +
                          "），单 version 参数无法读源档/写目标档（M6 拆参数）";
        diags.Info("跨档重编码: " + why);
        return Reject(CrossVersionReject::kFamilyVersionDependent, std::move(why), type_code);
    }

    EntityCommonSection sec;
    std::string why;
    if (!TryParseEntityCommonSection(data, ms_start, src, &sec, &why)) {
        diags.Warn("跨档重编码: 公共段解不动（" + why + "）");
        return Reject(CrossVersionReject::kParseFailed, "公共段: " + why, type_code);
    }
    const std::uint64_t own_handle = sec.own.value;
    const std::int64_t hs = EntityHandleStreamStartBit(data, ms_start, sec, src);
    if (hs <= 0) {
        diags.Warn("跨档重编码: 句柄流起点不可定位");
        return Reject(CrossVersionReject::kParseFailed, "句柄流起点不可定位", type_code,
                      own_handle);
    }
    const std::int64_t tail_end_bit = static_cast<std::int64_t>(frame_end - 2) * 8;

    if (IsR2007Plus(src)) {
        try {
            io::BitReader hb(data);
            hb.SeekBits(hs - 1);
            if (hb.ReadB()) {
                diags.Warn("跨档重编码: 版本无关族竟带集中串区");
                return Reject(CrossVersionReject::kUnexpectedStringRegion,
                              "源帧 has_strings=1", type_code, own_handle);
            }
        } catch (const io::BitStreamError&) {
            return Reject(CrossVersionReject::kParseFailed, "has_strings 位越界", type_code,
                          own_handle);
        }
    }

    EntityHandleStreamCapture cap;
    if (!TryParseEntityHandleStream(data, hs, src, sec.common, tail_end_bit, &cap, &why)) {
        diags.Warn("跨档重编码: 句柄流解不动（" + why + "）");
        return Reject(CrossVersionReject::kParseFailed, "句柄流: " + why, type_code, own_handle);
    }

    ParsedGeometry geom;
    {
        io::BitReader gr(data, 0);
        gr.SeekBits(sec.common_end_bit);
        bool parsed = false;
        switch (type_code) {
            case kTypeLine:
                parsed = ParseInto<LineGeometry>(gr, TryParseLineGeometry, &EmitLine, &geom);
                break;
            case kTypeCircle:
                parsed = ParseInto<CircleGeometry>(gr, TryParseCircleGeometry, &EmitCircle, &geom);
                break;
            case kTypeArc:
                parsed = ParseInto<ArcGeometry>(gr, TryParseArcGeometry, &EmitArc, &geom);
                break;
            case kTypeEllipse:
                parsed =
                    ParseInto<EllipseGeometry>(gr, TryParseEllipseGeometry, &EmitEllipse, &geom);
                break;
            case kTypePoint:
                parsed = ParseInto<PointGeometry>(gr, TryParsePointGeometry, &EmitPoint, &geom);
                break;
            case kTypeSolid:
            case kTypeTrace:
                parsed = ParseInto<SolidGeometry>(gr, TryParseSolidGeometry, &EmitSolid, &geom);
                break;
            case kType3dFace:
                parsed = ParseInto<Face3dGeometry>(gr, TryParseFace3dGeometry, &EmitFace3d, &geom);
                break;
            case kTypeMLine:
                parsed = ParseInto<MlineGeometry>(gr, TryParseMlineFrame, &EmitMline, &geom);
                break;
            default:
                break;
        }
        if (!parsed || !geom.ok()) {
            diags.Warn("跨档重编码: 几何区 codec 解析失败（t=" + std::to_string(type_code) + "）");
            return Reject(CrossVersionReject::kParseFailed, "几何区解析失败", type_code,
                          own_handle);
        }
    }

    const bool dst_r2007_plus = IsR2007Plus(dst.version);
    auto write_body = [&](io::BitWriter& w, CrossVersionLoss* sink) {
        WriteEntityCommonSection(w, data, sec, src, dst, sink != nullptr ? &sink->common : nullptr);
        geom.write(w, geom.holder.get());
        if (dst_r2007_plus) w.WriteB(false);
        WriteEntityHandleStream(w, data, cap, src, dst,
                                sink != nullptr ? &sink->handles : nullptr);
    };

    std::int64_t body_bits = 0;
    std::uint64_t handle_bits = 0;
    std::int64_t type_code_bits = 0;
    {
        io::BitWriter probe;
        CrossVersionLoss scratch;
        write_body(probe, &scratch);
        body_bits = probe.BitPosition();

        io::BitWriter hprobe;
        WriteEntityHandleStream(hprobe, data, cap, src, dst, nullptr);
        handle_bits = static_cast<std::uint64_t>(hprobe.BitPosition());

        io::BitWriter tcprobe;
        if (dst.r2010_plus) {
            tcprobe.WriteBOT(raw_type_code);
        } else {
            tcprobe.WriteBS(raw_type_code);
        }
        type_code_bits = tcprobe.BitPosition();
    }

    const std::int64_t bitsize_bits = dst.r2010_plus ? 0 : 32;
    const std::int64_t payload_bits = type_code_bits + bitsize_bits + body_bits;

    const std::int64_t pad_bits = (8 - (payload_bits % 8)) % 8;
    if (pad_bits != 0 && dst.r2010_plus) {
        std::string notify = "载荷 " + std::to_string(payload_bits) + " 位未落字节边界（余 " +
                             std::to_string(payload_bits % 8) + " 位）";
        diags.Warn("跨档重编码: " + notify + "，R2010+ 的 hs 反推不容忍帧末垫位");
        return Reject(CrossVersionReject::kBitUnaligned, std::move(notify), type_code, own_handle);
    }
    const std::uint64_t payload_bytes = static_cast<std::uint64_t>((payload_bits + pad_bits) / 8);
    if (payload_bits <= 0 || payload_bytes >= 0x40000000ull) {
        diags.Warn("跨档重编码: 载荷长度越出 MS 域");
        return Reject(CrossVersionReject::kFrameTooLarge, "载荷 " + std::to_string(payload_bytes) +
                                                             " 字节",
                      type_code, own_handle);
    }
    const std::uint64_t dst_umc_len = dst.r2010_plus ? UmcBytesOf(handle_bits) : 0;
    const std::uint64_t ms_bytes = payload_bytes < 0x8000ull ? 2 : 4;

    io::BitWriter w;
    if (ms_bytes == 2) {
        w.WriteRS(static_cast<std::uint16_t>(payload_bytes));
    } else {
        w.WriteMS(static_cast<std::uint32_t>(payload_bytes));
    }
    if (dst.r2010_plus) w.WriteUMC(handle_bits);
    if (dst.r2010_plus) {
        w.WriteBOT(raw_type_code);
    } else {
        w.WriteBS(raw_type_code);
    }
    if (!dst.r2010_plus) {

        const std::int64_t bitsize_value =
            type_code_bits + bitsize_bits + (body_bits - static_cast<std::int64_t>(handle_bits));
        w.WriteRL(static_cast<std::uint32_t>(bitsize_value));
    }
    {
        io::BitWriter body;
        write_body(body, loss);
        if (body.BitPosition() != body_bits) {

            diags.Warn("跨档重编码: 两趟帧体长度不一致（测=" + std::to_string(body_bits) +
                       " 写=" + std::to_string(body.BitPosition()) + "）");
            return std::nullopt;
        }
        const std::vector<std::uint8_t> body_bytes_vec = body.Take();
        w.CopyBitsFrom(body_bytes_vec, 0, body_bits);
        for (std::int64_t i = 0; i < pad_bits; ++i) w.WriteB(false);
    }
    w.WriteCrc16DwgFrom(0);

    VersionReencodedFrame out;
    out.bytes = w.Take();
    const std::uint64_t expect_total = ms_bytes + dst_umc_len + payload_bytes + 2;
    if (out.bytes.size() != expect_total) {
        diags.Warn("跨档重编码: 帧长与预算不符（写=" + std::to_string(out.bytes.size()) +
                   " 预算=" + std::to_string(expect_total) + "）");
        return std::nullopt;
    }
    out.in_scope = true;
    out.resized = out.bytes.size() != frame_end - ms_start;
    out.handle = own_handle;
    out.type_code = type_code;
    diags.Info("跨档重编码: t=" + std::to_string(type_code) + " " +
               std::to_string(frame_end - ms_start) + "→" + std::to_string(out.bytes.size()) +
               " 字节（目标档 " + std::to_string(static_cast<int>(dst.version)) + "）");
    return out;
}

}
