#include "dwg/core/objects/table_decor_flatten.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/frame_body_splice.hpp"
#include "dwg/core/objects/object_frame_rekey.hpp"

namespace dwg::core::objects {
namespace {

using io::BitReader;
using io::BitWriter;

enum class Kind { kBit, kBl, kBs, kBd };

struct Slot {
    std::int64_t anchor = 0;
    Kind kind = Kind::kBit;
    std::int64_t expect = 0;
    std::int64_t target = 0;
    std::string label;
};

std::int64_t BitsOf(double v) noexcept {
    std::int64_t bits = 0;
    std::memcpy(&bits, &v, 8);
    return bits;
}

std::int64_t DecodeSlot(BitReader& br, Kind k) {
    switch (k) {
        case Kind::kBit: return br.ReadB() ? 1 : 0;
        case Kind::kBs: return br.ReadBS();
        case Kind::kBd: return BitsOf(br.ReadBD());
        default: return br.ReadBL();
    }
}

void EncodeSlotCanonical(Kind k, std::int64_t target, std::vector<std::uint8_t>* enc,
                         int* bits) {
    BitWriter bw;
    switch (k) {
        case Kind::kBit: bw.WriteB(target != 0); break;
        case Kind::kBs: bw.WriteBS(static_cast<std::int16_t>(target)); break;
        case Kind::kBd: {
            double d = 0.0;
            std::memcpy(&d, &target, 8);
            bw.WriteBD(d);
            break;
        }
        default: bw.WriteBL(static_cast<std::uint32_t>(target)); break;
    }
    *bits = static_cast<int>(bw.BitPosition());
    *enc = bw.Take();
}

struct SpliceRecord {
    std::int64_t rel = 0;
    int old_bits = 0;
    std::int64_t delta = 0;
};

std::int64_t RemapRel(std::int64_t rel, const std::vector<SpliceRecord>& splices) {
    std::int64_t out = rel;
    for (const auto& s : splices)
        if (rel >= s.rel + s.old_bits) out += s.delta;
    return out;
}

void PatchBits(std::vector<std::uint8_t>& buf, std::int64_t rel,
               const std::vector<std::uint8_t>& enc, int width) {
    for (int k = 0; k < width; ++k) {
        const int bit = (enc[static_cast<std::size_t>(k >> 3)] >> (7 - (k & 7))) & 1;
        WriteBitsBE(buf, static_cast<int>(rel) + k, static_cast<std::uint64_t>(bit), 1);
    }
}

bool FrameOk(std::span<const std::uint8_t> frame, std::int64_t frame_start_bit,
             std::string* why) {
    if (frame.size() < 4 || frame_start_bit < 0) {
        *why = "帧形不可信（len=" + std::to_string(frame.size()) + " startBit=" +
               std::to_string(frame_start_bit) + "）。";
        return false;
    }
    return true;
}

int RowTier(const TableDecorCapture& cap, int row) {
    std::int32_t a = 0;
    if (row == 0)
        a = cap.title_suppressed ? cap.header_row_alignment : cap.title_row_alignment;
    else if (row == 1)
        a = cap.header_row_alignment;
    else
        a = cap.data_row_alignment;
    return (a >= 1 && a <= 9) ? a : 5;
}

struct ModelSlot {
    std::int64_t anchor = 0;
    Kind kind = Kind::kBit;
    const char* label = "";
    std::int64_t model = 0;
};

std::vector<ModelSlot> CellSlots(const TableDecorCell& c) {
    std::vector<ModelSlot> v;
    if (c.is_merged_bit >= 0)
        v.push_back({c.is_merged_bit, Kind::kBit, "173", c.is_merged_value ? 1 : 0});
    if (c.merged_width_bit >= 0)
        v.push_back({c.merged_width_bit, Kind::kBl, "175", c.merged_width});
    if (c.merged_height_bit >= 0)
        v.push_back({c.merged_height_bit, Kind::kBl, "176", c.merged_height});
    if (c.bg_fill_none_bit >= 0 && c.has_bg_fill_none)
        v.push_back({c.bg_fill_none_bit, Kind::kBit, "283", c.bg_fill_none ? 1 : 0});
    if (c.alignment_bit >= 0) v.push_back({c.alignment_bit, Kind::kBs, "170", c.alignment});
    if (c.text_height_bit >= 0)
        v.push_back({c.text_height_bit, Kind::kBd, "140", BitsOf(c.text_height)});
    return v;
}

bool BuildCellPlan(const TableDecorCapture& cap, const std::set<TableMergeRect>* preserve,
                   bool flatten_cell_text, std::vector<Slot>* plan, std::string* why) {
    plan->clear();
    const auto& cells = cap.cells;
    const int cols = cap.columns > 0 ? cap.columns : 1;

    bool has_height_target = false;
    double height_target = 0.0;
    if (flatten_cell_text) {
        std::map<std::int64_t, int> votes;
        std::map<std::int64_t, double> bits_value;
        for (const auto& c : cells) {
            if (c.text_height_bit < 0 || !std::isfinite(c.text_height)) continue;
            const std::int64_t key = BitsOf(c.text_height);
            ++votes[key];
            bits_value.emplace(key, c.text_height);
        }
        if (!votes.empty()) {
            int best = 0;
            for (const auto& [key, n] : votes) best = n > best ? n : best;
            int top_count = 0;
            std::int64_t top_key = 0;
            for (const auto& [key, n] : votes)
                if (n == best) {
                    ++top_count;
                    top_key = key;
                }
            if (top_count != 1 || best < 2) {
                *why = "逐格字高抹平：本表没有唯一主流档（最高票 " + std::to_string(best) +
                       " 票、并票 " + std::to_string(top_count) + " 档）⇒ 目标档不可定，整枚放弃。";
                return false;
            }
            has_height_target = true;
            height_target = bits_value[top_key];
        }
    }

    std::map<int, std::pair<int, int>> keep_anchor;
    std::set<int> keep_covered;
    if (preserve != nullptr) {
        for (const auto& rect : *preserve) {
            const int t = rect[0], l = rect[1], b = rect[2], r = rect[3];
            if (t < 0 || l < 0 || b < t || r < l) continue;
            for (int rr = t; rr <= b; ++rr)
                for (int cc = l; cc <= r; ++cc) {
                    const int idx = rr * cols + cc;
                    if (idx >= static_cast<int>(cells.size())) continue;
                    if (rr == t && cc == l)
                        keep_anchor[idx] = {r - l + 1, b - t + 1};
                    else
                        keep_covered.insert(idx);
                }
        }
    }

    for (int i = 0; i < static_cast<int>(cells.size()); ++i) {
        const auto& c = cells[i];
        const std::string at =
            "r" + std::to_string(i / cols) + "c" + std::to_string(i % cols);

        const auto anchor_it = keep_anchor.find(i);
        if (anchor_it != keep_anchor.end()) {

            if (c.is_merged_bit < 0 || c.merged_width_bit < 0 || c.merged_height_bit < 0) {
                *why = at + " 是保留合并的锚格，但盘上缺 173/175/176 槽 ⇒ 无法按原生约定写实，"
                       "整枚放弃。";
                return false;
            }
            plan->push_back({c.is_merged_bit, Kind::kBit, c.is_merged_value ? 1 : 0, 0, at + "·173"});
            plan->push_back({c.merged_width_bit, Kind::kBl, c.merged_width,
                             anchor_it->second.first, at + "·175"});
            plan->push_back({c.merged_height_bit, Kind::kBl, c.merged_height,
                             anchor_it->second.second, at + "·176"});
        } else if (keep_covered.count(i) != 0) {

            if (c.is_merged_bit < 0 || c.merged_width_bit < 0 || c.merged_height_bit < 0) {
                *why = at + " 是保留合并的被覆格，但盘上缺 173/175/176 槽 ⇒ 无法按原生约定写实，"
                       "整枚放弃。";
                return false;
            }
            plan->push_back({c.is_merged_bit, Kind::kBit, c.is_merged_value ? 1 : 0, 1, at + "·173"});
            plan->push_back({c.merged_width_bit, Kind::kBl, c.merged_width, 1, at + "·175"});
            plan->push_back({c.merged_height_bit, Kind::kBl, c.merged_height, 1, at + "·176"});
        } else {

            if (c.is_merged_value)
                plan->push_back({c.is_merged_bit, Kind::kBit, 1, 0, at + "·173"});
            if (c.merged_width > 1)
                plan->push_back({c.merged_width_bit, Kind::kBl, c.merged_width, 1, at + "·175"});
            if (c.merged_height > 1)
                plan->push_back({c.merged_height_bit, Kind::kBl, c.merged_height, 1, at + "·176"});
        }

        if (c.has_bg_color && !(c.has_bg_fill_none && c.bg_fill_none)) {
            if (c.bg_fill_none_bit < 0) {
                *why = at + " 带格内底色但盘上无 283 槽 ⇒ 翻不出「填充无」，整枚放弃覆写"
                       "（底色差得另找路）。";
                return false;
            }
            plan->push_back({c.bg_fill_none_bit, Kind::kBit, 0, 1, at + "·283"});
        }

        if (flatten_cell_text && c.alignment_bit >= 0) {
            const int tier = RowTier(cap, i / cols);
            if (c.alignment != tier)
                plan->push_back({c.alignment_bit, Kind::kBs, c.alignment, tier, at + "·170"});
        }

        if (has_height_target && c.text_height_bit >= 0 &&
            BitsOf(c.text_height) != BitsOf(height_target))
            plan->push_back({c.text_height_bit, Kind::kBd, BitsOf(c.text_height),
                             BitsOf(height_target), at + "·140"});
    }
    return true;
}

bool TryPatch(std::span<const std::uint8_t> frame, std::int64_t frame_start_bit,
              const std::vector<Slot>& plan, std::vector<std::uint8_t>* out,
              std::vector<SpliceRecord>* splices, std::string* why) {
    out->assign(frame.begin(), frame.end());
    splices->clear();
    const std::int64_t body_bits = static_cast<std::int64_t>(frame.size() - 2) * 8;
    std::vector<const Slot*> ordered;
    std::set<std::int64_t> seen;
    for (const auto& s : plan) {
        if (s.anchor < frame_start_bit || (s.anchor - frame_start_bit) + 8 > body_bits) {
            *why = s.label + " 的锚 " + std::to_string(s.anchor) + " 不在帧内（帧起 " +
                   std::to_string(frame_start_bit) + "，体 " + std::to_string(body_bits) +
                   " 位）⇒ 锚与帧不同坐标基准，整枚放弃。";
            return false;
        }
        if (!seen.insert(s.anchor).second) continue;
        ordered.push_back(&s);
    }
    std::sort(ordered.begin(), ordered.end(),
              [](const Slot* a, const Slot* b) { return a->anchor > b->anchor; });
    for (const Slot* s : ordered) {
        const std::int64_t rel = s->anchor - frame_start_bit;
        BitReader br(*out);
        br.SeekBits(rel);
        const std::int64_t got = DecodeSlot(br, s->kind);
        const int width = static_cast<int>(br.BitPosition() - rel);
        if (got != s->expect) {
            *why = s->label + " 锚上现读 " + std::to_string(got) + " ≠ 模型 " +
                   std::to_string(s->expect) + "（帧起 " + std::to_string(frame_start_bit) +
                   "）⇒ 坐标或字段序不符，整枚放弃覆写。";
            return false;
        }
        std::vector<std::uint8_t> enc;
        int new_width = 0;
        EncodeSlotCanonical(s->kind, s->target, &enc, &new_width);
        if (new_width == width) {
            PatchBits(*out, rel, enc, width);
            continue;
        }
        std::vector<std::uint8_t> next;
        if (!TryReemitFrameSlot(*out, rel, width, enc, new_width, &next, why)) {
            *why = s->label + " 改成 " + std::to_string(s->target) + " 需整帧重排（原 " +
                   std::to_string(width) + " 位 → 新 " + std::to_string(new_width) + " 位）：" +
                   *why + " ⇒ 整枚放弃。";
            return false;
        }
        *out = std::move(next);
        splices->push_back({rel, width, static_cast<std::int64_t>(new_width) - width});
    }
    return true;
}

void VerifySlot(std::span<const std::uint8_t> buf, std::int64_t frame_start_bit,
                std::int64_t anchor, Kind kind, std::int64_t want, const std::string& label,
                std::vector<std::string>* miss) {
    const std::int64_t body_bits = static_cast<std::int64_t>(buf.size() - 2) * 8;
    if (anchor < frame_start_bit || (anchor - frame_start_bit) + 8 > body_bits) return;
    BitReader br(buf);
    br.SeekBits(anchor - frame_start_bit);
    const std::int64_t got = DecodeSlot(br, kind);
    if (got != want) miss->push_back(label + " 读回 " + std::to_string(got) + " ≠ 期望 " +
                                     std::to_string(want));
}

}

bool TryFlattenTableDecor(std::span<const std::uint8_t> frame, std::int64_t frame_start_bit,
                          const TableDecorCapture& cap,
                          const std::set<TableMergeRect>* preserve_merges,
                          bool flatten_cell_text, std::vector<std::uint8_t>* out,
                          std::string* why) {
    out->assign(frame.begin(), frame.end());
    why->clear();
    if (cap.cells.empty()) {
        *why = "供体表未捕获（cells 段没闭合）⇒ 无位锚可依据，不做覆写。";
        return false;
    }
    if (!FrameOk(frame, frame_start_bit, why)) return false;
    std::vector<Slot> plan;
    if (!BuildCellPlan(cap, preserve_merges, flatten_cell_text, &plan, why)) return false;
    if (plan.empty()) return true;
    std::vector<std::uint8_t> buf;
    std::vector<SpliceRecord> splices;
    if (!TryPatch(frame, frame_start_bit, plan, &buf, &splices, why)) return false;

    std::vector<std::string> miss;
    for (const auto& c : cap.cells) {
        for (const auto& s : CellSlots(c)) {
            std::int64_t want = s.model;
            for (const auto& p : plan)
                if (p.anchor == s.anchor) {
                    want = p.target;
                    break;
                }
            const std::int64_t moved = RemapRel(s.anchor - frame_start_bit, splices);
            VerifySlot(buf, frame_start_bit, frame_start_bit + moved, s.kind, want, s.label,
                       &miss);
        }
    }
    if (!miss.empty()) {
        std::string head;
        for (std::size_t i = 0; i < miss.size() && i < 3; ++i) {
            if (!head.empty()) head += " · ";
            head += miss[i];
        }
        *why = "覆写后复检不合 " + std::to_string(miss.size()) + " 处（前 3 枚：" + head +
               "）⇒ 帧内位流被打断，整枚放弃覆写。";
        return false;
    }
    FinalizeFrameCrc(&buf);
    *out = std::move(buf);
    return true;
}

bool TryFlattenTableContent(std::span<const std::uint8_t> frame, std::int64_t frame_start_bit,
                            const std::vector<TableMergeRect>& merged,
                            std::int64_t block_start_bit, std::int64_t block_end_bit,
                            const std::set<TableMergeRect>* preserve_merges,
                            std::vector<std::uint8_t>* out, std::string* why) {
    out->assign(frame.begin(), frame.end());
    why->clear();
    if (merged.empty()) return true;
    if (block_start_bit < 0 || block_end_bit <= block_start_bit) {
        *why = "该档未捕合并矩形块界（本手只捕薄形 pre-R2007）⇒ 不做覆写，宁留台账。";
        return false;
    }
    if (!FrameOk(frame, frame_start_bit, why)) return false;
    const std::int64_t body_bits = static_cast<std::int64_t>(frame.size() - 2) * 8;
    const std::int64_t block_rel = block_start_bit - frame_start_bit;
    if (block_rel < 0 || block_end_bit - frame_start_bit > body_bits) {
        *why = "矩形块 [" + std::to_string(block_start_bit) + "," +
               std::to_string(block_end_bit) + ") 不在帧内（帧起 " +
               std::to_string(frame_start_bit) + "，体 " + std::to_string(body_bits) + " 位）。";
        return false;
    }

    static const char* kLabels[4] = {"top", "left", "bottom", "right"};
    struct RangeWrite {
        std::int64_t anchor = 0;
        int width = 0;
        std::int64_t expect = 0;
        std::int64_t target = 0;
        std::string label;
    };
    std::vector<RangeWrite> todo;
    BitReader br(frame);
    br.SeekBits(block_rel);
    for (std::size_t i = 0; i < merged.size(); ++i) {
        const auto& m = merged[i];
        const TableMergeRect key{m[0], m[1], m[2], m[3]};
        if (preserve_merges != nullptr && preserve_merges->count(key) != 0) {
            for (int f = 0; f < 4; ++f) (void)br.ReadBL();
            continue;
        }
        const std::int64_t model[4] = {m[0], m[1], m[2], m[3]};
        const std::int64_t want[4] = {m[0], m[1], m[0], m[1]};
        for (int f = 0; f < 4; ++f) {
            const std::int64_t anchor = frame_start_bit + br.BitPosition();
            const std::int64_t got = br.ReadBL();
            const int width = static_cast<int>(br.BitPosition() - (anchor - frame_start_bit));
            if (got != model[f]) {
                *why = std::string("range[") + std::to_string(i) + "]." + kLabels[f] +
                       " 现读 " + std::to_string(got) + " ≠ 模型 " + std::to_string(model[f]) +
                       " ⇒ 块坐标不符，整枚放弃覆写。";
                return false;
            }
            if (want[f] != model[f])
                todo.push_back({anchor, width, model[f], want[f],
                                "range[" + std::to_string(i) + "]." + kLabels[f]});
        }
    }
    if (br.BitPosition() != block_end_bit - frame_start_bit) {
        *why = "矩形块走完落在 " + std::to_string(br.BitPosition()) + " ≠ 读侧登记的块末 " +
               std::to_string(block_end_bit - frame_start_bit) + " ⇒ 块形制不合，整枚放弃覆写。";
        return false;
    }
    if (todo.empty()) return true;

    std::vector<std::uint8_t> buf(frame.begin(), frame.end());
    std::int64_t net_delta = 0;
    for (auto it = todo.rbegin(); it != todo.rend(); ++it) {
        const std::int64_t rel = it->anchor - frame_start_bit;
        std::vector<std::uint8_t> enc;
        int new_width = 0;
        EncodeSlotCanonical(Kind::kBl, it->target, &enc, &new_width);
        if (new_width == it->width) {
            PatchBits(buf, rel, enc, it->width);
            continue;
        }
        std::vector<std::uint8_t> next;
        if (!TryReemitFrameSlot(buf, rel, it->width, enc, new_width, &next, why)) {
            *why = it->label + " 收窄需整帧重排（原 " + std::to_string(it->width) +
                   " 位 → 新 " + std::to_string(new_width) + " 位）：" + *why +
                   " ⇒ 整枚放弃。";
            return false;
        }
        buf = std::move(next);
        net_delta += static_cast<std::int64_t>(new_width) - it->width;
    }

    std::vector<std::string> miss;
    BitReader br2(buf);
    br2.SeekBits(block_rel);
    for (std::size_t i = 0; i < merged.size(); ++i) {
        const auto& m = merged[i];
        const TableMergeRect key{m[0], m[1], m[2], m[3]};
        if (preserve_merges != nullptr && preserve_merges->count(key) != 0) {
            for (int f = 0; f < 4; ++f) (void)br2.ReadBL();
            continue;
        }
        const std::int64_t want[4] = {m[0], m[1], m[0], m[1]};
        for (int f = 0; f < 4; ++f) {
            const std::int64_t got = br2.ReadBL();
            if (got != want[f])
                miss.push_back("range[" + std::to_string(i) + "]." + kLabels[f] + " 读回 " +
                               std::to_string(got) + " ≠ 期望 " + std::to_string(want[f]));
        }
    }

    const std::int64_t expect_end = block_end_bit - frame_start_bit + net_delta;
    if (br2.BitPosition() != expect_end)
        miss.push_back("复检走完 " + std::to_string(br2.BitPosition()) + " ≠ 块末 " +
                       std::to_string(expect_end));
    if (!miss.empty()) {
        std::string head;
        for (std::size_t i = 0; i < miss.size() && i < 3; ++i) {
            if (!head.empty()) head += " · ";
            head += miss[i];
        }
        *why = "矩形覆写后复检不合 " + std::to_string(miss.size()) + " 处（前 3 枚：" + head +
               "）";
        return false;
    }
    FinalizeFrameCrc(&buf);
    *out = std::move(buf);
    return true;
}

}
