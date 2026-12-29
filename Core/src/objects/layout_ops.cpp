#include "dwg/core/objects/layout_ops.hpp"

#include <cctype>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "dwg/core/compat/gbk.hpp"
#include "dwg/core/document.hpp"
#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"
#include "tv_codepage.hpp"

namespace dwg::core::objects {
namespace {

using io::BitReader;
using io::BitWriter;

std::string Hex64(std::uint64_t v) {
    static const char* kD = "0123456789ABCDEF";
    std::string s;
    do {
        s.insert(s.begin(), kD[v & 0xF]);
        v >>= 4;
    } while (v != 0);
    return s;
}

std::string LowerAscii(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string DecodeNameBytes(std::span<const std::uint8_t> bytes, std::uint16_t codepage) {
    BitReader br(bytes);
    br.SetLegacyCodepage(codepage);
    return br.DecodeCodePageBytes(bytes);
}

}

std::uint64_t ModelSpaceBlockHandle(const Document& doc) {
    for (const auto& t : doc.TableObjects()) {
        const auto* ctrl = dynamic_cast<const SymbolTableControlObject*>(t.get());
        if (ctrl != nullptr && ctrl->Kind() == SymbolTableKind::kBlock &&
            ctrl->ExtraRefs().size() >= 2) {
            return ctrl->ExtraRefs()[0];
        }
    }
    return 0;
}

std::map<std::uint64_t, std::string> LayoutDisplayNames(const Document& doc) {
    std::map<std::uint64_t, std::string> result;
    const std::uint64_t ms = ModelSpaceBlockHandle(doc);
    std::set<std::uint64_t> known;
    std::set<std::uint64_t> seen_block_headers;
    std::set<std::string> used_lower;
    for (const auto& t : doc.TableObjects()) {
        if (t != nullptr) known.insert(t->HandleId());
    }
    for (const auto& e : doc.Entities()) {
        if (e != nullptr) known.insert(e->HandleId());
    }
    for (const auto& m : doc.StructuralMarkers()) {
        if (m != nullptr) known.insert(m->HandleId());
    }
    int ordinal = 0;
    for (const auto& t : doc.TableObjects()) {
        const auto* lay = dynamic_cast<const LayoutRecordObject*>(t.get());
        if (lay == nullptr) continue;
        const std::uint64_t block_header = lay->BlockHeaderRef();
        if (block_header == 0 || known.count(block_header) == 0) continue;
        if (!seen_block_headers.insert(block_header).second) continue;
        const bool model = (block_header == ms);
        const std::string& raw = lay->LayoutName();
        std::string name;
        if (model) {
            name = raw.empty() ? "Model" : raw;
        } else {
            ++ordinal;
            name = raw.empty() ? ("Layout" + std::to_string(ordinal)) : raw;
        }
        if (used_lower.insert(LowerAscii(name)).second) {
            result[lay->HandleId()] = name;
            continue;
        }
        for (int i = 2;; ++i) {
            const std::string candidate = name + " (" + std::to_string(i) + ")";
            if (used_lower.insert(LowerAscii(candidate)).second) {
                result[lay->HandleId()] = candidate;
                break;
            }
        }
    }
    return result;
}

bool PlanViewFit(const Document& doc, double margin, ViewFitPlan* plan, std::string* why) {
    *why = "";
    if (!std::isfinite(margin) || margin <= 0.0) {
        *why = "射程外：fitView 的 margin 须为有限正数（实到 " + std::to_string(margin) +
               "）。1.0 = 恰好装下；Core 不替调用方拟定留白常数。";
        return false;
    }

    const VportRecordObject* hit = nullptr;
    int hits = 0;
    for (const auto& t : doc.TableObjects()) {
        const auto* v = dynamic_cast<const VportRecordObject*>(t.get());
        if (v == nullptr || v->Name() != "*Active") continue;
        ++hits;
        hit = v;
    }
    if (hits == 0) {
        *why = "射程外：本图没有名为 *Active 的 VPORT 表记录（相机只活在 VPORT 里，"
               "头部 EXTMIN/EXTMAX 不是载体，外部读者打开时自己重算）。";
        return false;
    }
    if (hits > 1) {
        *why = "射程外：本图有 " + std::to_string(hits) +
               " 枚 *Active VPORT 记录，活动视口无法唯一指认 ⇒ 一位不改。";
        return false;
    }
    if (hit->ViewSizeBit() < 0 || hit->ViewWidthBit() < 0 || hit->ViewCenterBit() < 0) {
        *why = "射程外：*Active VPORT(h=0x" + Hex64(hit->HandleId()) +
               ") 的相机锚未提交（读侧停点强判据未过）⇒ 写侧没有位窗可改，宁不动。";
        return false;
    }

    const double ar =
        hit->ViewSize() == 0 ? 0.0 : hit->ViewWidth() / hit->ViewSize();
    if (!std::isfinite(ar) || ar <= 0) {
        *why = "射程外：源 VPORT 的宽高比不可用（view_width/VIEWSIZE 派生 = " +
               std::to_string(ar) + "）⇒ 派生不出 view_width。";
        return false;
    }

    const std::uint64_t ms = ModelSpaceBlockHandle(doc);
    if (ms == 0) {
        *why = "射程外：模型空间块头句柄未解出（BLOCK_CONTROL 尾接引用缺席）⇒ 取景无所指。";
        return false;
    }
    Box3 box;
    for (const auto& e : doc.Entities()) {
        if (e == nullptr || e->OwnerHandle() != ms) continue;
        box.Add(e->Bounds());
    }
    if (box.IsEmpty()) {
        *why = "射程外：模型空间取不出几何界（模型空间没有存活实体，或每一族的 Bounds "
               "都出空盒）⇒ 中心与高度都无处可定。";
        return false;
    }
    const double bounds_h = box.Height();
    const double bounds_w = box.Width();
    if (!std::isfinite(bounds_h) || !std::isfinite(bounds_w) || bounds_h < 0 || bounds_w < 0) {
        *why = "射程外：模型空间几何界含非有限值（宽 " + std::to_string(bounds_w) + " / 高 " +
               std::to_string(bounds_h) + "）。";
        return false;
    }

    const double height = std::max(bounds_h, bounds_w / ar) * margin;
    const double width = height * ar;
    const Vec3 center = box.Center();
    if (!std::isfinite(height) || !std::isfinite(width) || !std::isfinite(center.x) ||
        !std::isfinite(center.y) || height <= 0 || width <= 0) {
        *why = "派生不合：视高 " + std::to_string(height) + " / 视宽 " + std::to_string(width) +
               " 须为有限正数。";
        return false;
    }
    plan->vport_handle = hit->HandleId();
    plan->view_size = height;
    plan->view_width = width;
    plan->center_x = center.x;
    plan->center_y = center.y;
    plan->size_bit = hit->ViewSizeBit();
    plan->width_bit = hit->ViewWidthBit();
    plan->center_bit = hit->ViewCenterBit();
    return true;
}

bool BuildFittedVportFrame(std::span<const std::uint8_t> frame, std::int64_t frame_start_bit,
                           const ViewFitPlan& plan, std::vector<std::uint8_t>* out,
                           std::string* why) {
    *why = "";
    if (frame_start_bit < 0 || frame_start_bit % 8 != 0) {
        *why = "帧首绝对位不合（" + std::to_string(frame_start_bit) + "）";
        return false;
    }
    if (frame.size() < 8) {
        *why = "帧短于最小对象帧";
        return false;
    }
    const std::int64_t frame_bits = static_cast<std::int64_t>(frame.size() - 2) * 8;
    const std::int64_t vs = plan.size_bit - frame_start_bit;
    const std::int64_t vw = plan.width_bit - frame_start_bit;
    const std::int64_t vc = plan.center_bit - frame_start_bit;

    if (vs <= 0 || vw != vs + 66 || vc != vw + 66 || vc + 128 > frame_bits) {
        *why = "射程外：VIEWSIZE/view_width 走了 BD 的 0/1 捷径档或相机锚失步"
               "（vs=" + std::to_string(vs) + " vw=" + std::to_string(vw) +
               " vc=" + std::to_string(vc) + "）⇒ 同长改写不成立，整帧一位不改。";
        return false;
    }
    BitReader br(frame);
    br.SeekBits(vs);
    if (br.ReadBits(2) != 0) {
        *why = "射程外：VIEWSIZE 非 BD 一般档（2 位码非 0）⇒ 同长改写不成立。";
        return false;
    }
    br.SeekBits(vw);
    if (br.ReadBits(2) != 0) {
        *why = "射程外：view_width 非 BD 一般档（2 位码非 0）⇒ 同长改写不成立。";
        return false;
    }

    BitWriter w;
    w.CopyBitsFrom(frame, 0, vs);
    w.WriteBits(0, 2);
    w.WriteRD(plan.view_size);
    w.WriteBits(0, 2);
    w.WriteRD(plan.view_width);
    w.WriteRD(plan.center_x);
    w.WriteRD(plan.center_y);
    w.CopyBitsFrom(frame, vc + 128, frame_bits - (vc + 128));
    w.AlignByte();
    std::vector<std::uint8_t> body = w.Take();
    if (body.size() != frame.size() - 2) {
        *why = "自证：帧长变了（同长刀的前提被推翻，出 " + std::to_string(body.size()) +
               " B，源 " + std::to_string(frame.size() - 2) + " B）⇒ 整帧一位不改";
        return false;
    }
    body.resize(body.size() + 2, 0);
    FinalizeFrameCrc(&body);
    *out = std::move(body);
    return true;
}

bool BuildRenamedLayoutFrame(std::span<const std::uint8_t> frame, std::int64_t frame_start_bit,
                             std::int64_t name_bit_abs, const std::string& new_name_utf8,
                             const std::string& expect_current_utf8, std::uint16_t codepage,
                             std::vector<std::uint8_t>* out, std::string* why) {
    *why = "";
    if (frame_start_bit < 0 || frame_start_bit % 8 != 0) {
        *why = "帧首绝对位不合（" + std::to_string(frame_start_bit) + "）";
        return false;
    }
    if (frame.size() < 8) {
        *why = "帧短于最小对象帧";
        return false;
    }
    const std::int64_t frame_bits = static_cast<std::int64_t>(frame.size() - 2) * 8;
    const std::int64_t nb = name_bit_abs - frame_start_bit;
    if (nb <= 0 || nb >= frame_bits) {
        *why = "lname 锚不在本帧窗内（nb=" + std::to_string(nb) + "）";
        return false;
    }

    BitReader br(frame);
    const std::uint32_t ms = br.ReadMS();
    const std::int64_t ms_end = br.BitPosition();
    if (ms == 0 || ms_end != 16) {
        *why = "射程外：MS 帧长为 4 字节转义形或解不出（LAYOUT 帧小，2 字节形必够用）";
        return false;
    }
    br.SeekBits(ms_end);
    (void)br.ReadBS();
    const std::int64_t rl_bit = br.BitPosition();
    const std::uint32_t rl = br.ReadRL();
    if (rl == 0 || rl_bit + 32 > nb) {
        *why = "RL bitsize 形不合（rl=" + std::to_string(rl) + "）或 lname 锚落入帧头";
        return false;
    }

    br.SeekBits(nb);
    const std::int64_t len = br.ReadBS();
    if (len < 0 || len > 100'000) {
        *why = "lname TV 长度形不合（" + std::to_string(len) + "）";
        return false;
    }
    const std::int64_t tv_end = br.BitPosition() + len * 8;
    if (tv_end > frame_bits) {
        *why = "lname 锚不可信：TV 实读止于 " + std::to_string(tv_end) + "，越出帧体 " +
               std::to_string(frame_bits);
        return false;
    }
    std::string raw_bytes;
    raw_bytes.reserve(static_cast<std::size_t>(len));
    for (std::int64_t i = 0; i < len; ++i) raw_bytes.push_back(static_cast<char>(br.ReadRC()));
    const std::string current =
        DecodeNameBytes(std::span(reinterpret_cast<const std::uint8_t*>(raw_bytes.data()),
                                   raw_bytes.size()),
                        codepage);
    if (current != expect_current_utf8) {
        *why = "lname 锚不可信：位窗现值「" + current + "」≠ 模型捕获「" +
               expect_current_utf8 + "」";
        return false;
    }

    bool ascii = true;
    for (const char ch : new_name_utf8) {
        if (static_cast<std::uint8_t>(ch) > 0x7F) { ascii = false; break; }
    }
    std::vector<std::uint8_t> new_bytes;
    if (ascii) {
        new_bytes.assign(new_name_utf8.begin(), new_name_utf8.end());
    } else if (codepage == 31 || codepage == 39) {
        new_bytes = EncodeCodepageBytes(new_name_utf8, nullptr);
        const std::string back = DecodeNameBytes(new_bytes, codepage);
        if (back != new_name_utf8) {
            *why = "射程外：新名「" + new_name_utf8 + "」无法按本图 GBK 系码页编码"
                   "（往返不自洽，宁拒不写）";
            return false;
        }
    } else {
        *why = "射程外：非 ASCII 新名且本图码页非 GBK 系（cp=" + std::to_string(codepage) +
               "）：写侧码页编码未覆盖，宁拒不写";
        return false;
    }

    BitWriter probe;
    probe.WriteBS(static_cast<std::int16_t>(new_bytes.size()));
    for (const auto b : new_bytes) probe.WriteRC(b);
    const std::int64_t new_tv_bits = probe.BitPosition();
    const std::int64_t delta = new_tv_bits - (tv_end - nb);
    const std::int64_t new_rl = static_cast<std::int64_t>(rl) + delta;
    if (new_rl <= 0) {
        *why = "RL 补差后非正（rl " + std::to_string(rl) + " → " + std::to_string(new_rl) +
               "）⇒ 整刀放弃覆写";
        return false;
    }
    const std::int64_t after_ms = frame_bits - 16 + delta;
    const std::int64_t pad = (8 - after_ms % 8) % 8;
    const std::int64_t body_bytes = (after_ms + pad) / 8;
    if (body_bytes <= 0 || body_bytes >= 0x8000) {
        *why = "改名词后帧体 " + std::to_string(body_bytes) + " B 越出 MS 单字节射程";
        return false;
    }

    BitWriter w;
    w.WriteMS(static_cast<std::uint32_t>(body_bytes));
    w.CopyBitsFrom(frame, ms_end, rl_bit - ms_end);
    w.WriteRL(static_cast<std::uint32_t>(new_rl));
    w.CopyBitsFrom(frame, rl_bit + 32, nb - (rl_bit + 32));
    w.WriteBS(static_cast<std::int16_t>(new_bytes.size()));
    for (const auto b : new_bytes) w.WriteRC(b);
    w.CopyBitsFrom(frame, tv_end, frame_bits - tv_end);
    w.AlignByte();
    std::vector<std::uint8_t> body = w.Take();
    if (body.size() != static_cast<std::size_t>(2 + body_bytes)) {
        *why = "位装配自相矛盾（出 " + std::to_string(body.size()) + " B，预算 " +
               std::to_string(2 + body_bytes) + " B）⇒ 整刀放弃覆写";
        return false;
    }
    body.resize(body.size() + 2, 0);
    FinalizeFrameCrc(&body);
    *out = std::move(body);
    return true;
}

bool BuildRenamedLayoutFrameStreamed(
    DwgVersion version, std::span<const std::uint8_t> frame,
    std::int64_t frame_start_bit, std::int64_t string_stream_start_bit,
    const std::string& new_name_utf8, const std::string& expect_current_utf8,
    std::vector<std::uint8_t>* out, std::string* why) {
    *why = "";
    const auto fail = [&why](std::string reason) {
        if (why != nullptr) *why = std::move(reason);
        return false;
    };
    if (frame_start_bit < 0 || frame_start_bit % 8 != 0 || string_stream_start_bit < 0) {
        return fail("帧首/串流起点绝对位不合");
    }
    if (frame.size() < 8) return fail("帧短于最小对象帧");
    const std::int64_t frame_bits = static_cast<std::int64_t>(frame.size() - 2) * 8;

    (void)string_stream_start_bit;
    std::int64_t ss = 0;

    std::int64_t type_start = 0;
    std::int64_t type_bits = 0;
    std::int64_t type_copy_start = 0;
    std::int64_t scalar_start = 0;
    std::int64_t hs = 0;
    try {
        BitReader head(frame);
        (void)head.ReadMS();
        type_start = head.BitPosition();
        if (IsR2010Plus(version)) {
            const std::uint64_t umc = head.ReadUMC();
            const std::int64_t data_start = head.BitPosition();
            (void)head.ReadBOT();
            type_bits = head.BitPosition() - data_start;
            type_copy_start = data_start;
            scalar_start = head.BitPosition();
            hs = data_start + (frame_bits - data_start) - static_cast<std::int64_t>(umc);
        } else {
            (void)head.ReadBS();
            type_bits = head.BitPosition() - type_start;
            type_copy_start = type_start;
            const std::uint32_t rl = head.ReadRL();
            scalar_start = head.BitPosition();
            hs = type_start + static_cast<std::int64_t>(rl);
        }
    } catch (const io::BitStreamError& e) {
        return fail(std::string("LAYOUT 帧头解不动（") + e.what() + "）");
    }
    if (hs <= type_start || hs > frame_bits) {
        return fail("集中串流/句柄流锚失步（帧式不合）");
    }

    int footer_bits = 17;
    std::uint32_t data_size = 0;
    try {
        BitReader foot(frame);
        foot.SeekBits(hs - 1);
        if (!foot.ReadB()) return fail("射程外：LAYOUT 帧无集中串流（has_strings=0）");
        foot.SeekBits(hs - 17);
        data_size = foot.ReadRS();
        if ((data_size & 0x8000) != 0) {
            foot.SeekBits(hs - 33);
            data_size = (data_size & 0x7FFFu) |
                        (static_cast<std::uint32_t>(foot.ReadRS()) << 15);
            footer_bits = 33;
        }
    } catch (const io::BitStreamError& e) {
        return fail(std::string("LAYOUT 串流页脚解不动（") + e.what() + "）");
    }
    ss = hs - footer_bits - static_cast<std::int64_t>(data_size);
    if (ss <= scalar_start || ss >= hs) {
        if (why != nullptr) {
            *why = "串流页脚反推起点不合（帧式不合）[ss=" + std::to_string(ss) +
                   " hs=" + std::to_string(hs) + " footer=" + std::to_string(footer_bits) +
                   " size=" + std::to_string(data_size) + "]";
        }
        return false;
    }

    std::int64_t fifth_start = ss;
    try {
        BitReader sr(frame);
        sr.SeekBits(ss);
        sr.SetStringMode(io::StringMode::kTu);
        for (int i = 0; i < 5; ++i) {
            if (i == 4) fifth_start = sr.BitPosition();
            const std::string value = sr.ReadTU();
            if (i == 4 && value != expect_current_utf8) {
                return fail("lname 锚不可信：串流现值「" + value + "」≠ 模型捕获「" +
                            expect_current_utf8 + "」");
            }
        }
        if (sr.BitPosition() != hs - footer_bits) {
            return fail("集中串流未恰好解释完（TU 数/页脚不合）");
        }
    } catch (const io::BitStreamError& e) {
        return fail(std::string("集中串流 TU 走查越界（") + e.what() + "）");
    }

    std::vector<std::uint16_t> units;
    std::size_t i = 0;
    while (i < new_name_utf8.size()) {
        std::uint32_t cp = 0;
        const auto b0 = static_cast<std::uint8_t>(new_name_utf8[i]);
        std::size_t n = 1;
        if (b0 < 0x80) {
            cp = b0;
        } else if ((b0 & 0xE0) == 0xC0 && i + 1 < new_name_utf8.size()) {
            cp = (static_cast<std::uint32_t>(b0 & 0x1F) << 6) |
                 (static_cast<std::uint8_t>(new_name_utf8[i + 1]) & 0x3F);
            n = 2;
        } else if ((b0 & 0xF0) == 0xE0 && i + 2 < new_name_utf8.size()) {
            cp = (static_cast<std::uint32_t>(b0 & 0x0F) << 12) |
                 (static_cast<std::uint32_t>(static_cast<std::uint8_t>(new_name_utf8[i + 1]) & 0x3F) << 6) |
                 (static_cast<std::uint8_t>(new_name_utf8[i + 2]) & 0x3F);
            n = 3;
        } else if ((b0 & 0xF8) == 0xF0 && i + 3 < new_name_utf8.size()) {
            cp = (static_cast<std::uint32_t>(b0 & 0x07) << 18) |
                 (static_cast<std::uint32_t>(static_cast<std::uint8_t>(new_name_utf8[i + 1]) & 0x3F) << 12) |
                 (static_cast<std::uint32_t>(static_cast<std::uint8_t>(new_name_utf8[i + 2]) & 0x3F) << 6) |
                 (static_cast<std::uint8_t>(new_name_utf8[i + 3]) & 0x3F);
            n = 4;
        } else {
            cp = 0xFFFD;
        }
        i += n;
        if (cp >= 0x10000) {
            units.push_back(static_cast<std::uint16_t>(0xD800 + ((cp - 0x10000) >> 10)));
            units.push_back(static_cast<std::uint16_t>(0xDC00 + ((cp - 0x10000) & 0x3FF)));
        } else {
            units.push_back(static_cast<std::uint16_t>(cp));
        }
    }
    io::BitWriter new_stream;
    new_stream.CopyBitsFrom(frame, ss, fifth_start - ss);
    new_stream.WriteBS(static_cast<std::int16_t>(units.size()));
    for (const auto u : units) new_stream.WriteRS(u);
    const std::int64_t new_data_size = new_stream.BitPosition();
    if (new_data_size < 0x8000) new_stream.WriteRS(static_cast<std::uint16_t>(new_data_size));
    else {
        new_stream.WriteRS(static_cast<std::uint16_t>((new_data_size >> 15) & 0x7FFF));
        new_stream.WriteRS(static_cast<std::uint16_t>((new_data_size & 0x7FFF) | 0x8000));
    }
    new_stream.WriteB(true);
    const std::int64_t new_stream_bits = new_stream.BitPosition();
    const auto stream_bytes = new_stream.Take();

    const std::int64_t scalar_bits = ss - scalar_start;
    const std::int64_t handle_bits = frame_bits - hs;
    const std::int64_t new_data_bits = scalar_bits + new_stream_bits;
    const std::int64_t old_stream_bits = hs - ss;
    const std::int64_t delta = new_stream_bits - old_stream_bits;
    if (IsR2010Plus(version)) {
        const std::int64_t q = type_bits + new_data_bits + handle_bits;
        const int pad = static_cast<int>((8 - (q % 8)) % 8);
        io::BitWriter w;
        w.WriteMS(static_cast<std::uint32_t>((q + pad) / 8));
        w.WriteUMC(static_cast<std::uint32_t>(handle_bits + pad));
        w.CopyBitsFrom(frame, type_copy_start, type_bits);
        w.CopyBitsFrom(frame, scalar_start, scalar_bits);
        w.CopyBitsFrom(stream_bytes, 0, new_stream_bits);
        w.CopyBitsFrom(frame, hs, handle_bits);
        w.AlignByte();
        std::vector<std::uint8_t> body = w.Take();
        body.resize(body.size() + 2, 0);
        FinalizeFrameCrc(&body);
        *out = std::move(body);
        return true;
    }

    const std::int64_t new_rl = type_bits + 32 + new_data_bits;
    if (new_rl <= 0) return fail("RL 补差后非正（串流改名刀放弃覆写）");
    const std::int64_t total_bits = type_bits + 32 + new_data_bits + handle_bits;
    const std::int64_t body_bytes = (total_bits + 7) / 8;
    if (body_bytes <= 0 || body_bytes >= 0x8000) {
        return fail("改名词后帧体越出 MS 单字节射程");
    }
    io::BitWriter w;
    w.WriteMS(static_cast<std::uint32_t>(body_bytes));
    w.CopyBitsFrom(frame, type_copy_start, type_bits);
    w.WriteRL(static_cast<std::uint32_t>(new_rl));
    w.CopyBitsFrom(frame, scalar_start, scalar_bits);
    w.CopyBitsFrom(stream_bytes, 0, new_stream_bits);
    w.CopyBitsFrom(frame, hs, handle_bits);
    w.AlignByte();
    std::vector<std::uint8_t> body = w.Take();
    if (body.size() != static_cast<std::size_t>(2 + body_bytes)) {
        return fail("位装配自相矛盾（串流改名刀放弃覆写）");
    }
    body.resize(body.size() + 2, 0);
    FinalizeFrameCrc(&body);
    *out = std::move(body);
    (void)delta;
    return true;
}

}
