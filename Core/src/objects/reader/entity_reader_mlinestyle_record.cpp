#include "dwg/core/objects/reader/entity_reader.hpp"

#include <cmath>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/version.hpp"

#include "entity_reader_families.hpp"

namespace dwg::core::objects {
namespace {

std::unique_ptr<Entity> WalkMLineStyleRecord(io::BitReader& br, const DwgVersion version,
                                             const std::uint64_t handle,
                                             const std::int64_t data_anchor_bits,
                                             const std::int64_t frame_end_bits,
                                             const std::int64_t string_stream_start) {
    auto obj = std::make_unique<MLineStyleRecordObject>(handle, kMLineStyleRecordTypeCode);
    const bool r2004_plus = IsR2004Plus(version);

    (void)br.ReadHandle();
    if (!families::SkipEed(br)) return nullptr;
    const std::int64_t num_reactors = br.ReadBL();
    if (num_reactors < 0 || num_reactors > 100'000) return nullptr;
    const bool xdic_missing = r2004_plus ? br.ReadB() : false;
    if (version >= DwgVersion::kAc1027) (void)br.ReadB();

    obj->SetName(br.ReadTV());
    obj->SetDescription(br.ReadTV());

    const auto read_cmc = [&](MLineStyleColor& c) {
        c.index = br.ReadBS();
        if (!r2004_plus) return;
        c.rgb = static_cast<std::uint32_t>(br.ReadBL());
        c.flag = br.ReadRC();
        if (c.flag < 4) {
            if ((c.flag & 1) != 0) (void)br.ReadTV();
            if ((c.flag & 2) != 0) (void)br.ReadTV();
        }
    };

    obj->SetFlag(br.ReadBS());
    MLineStyleColor fill;
    read_cmc(fill);
    obj->SetFillColor(fill);

    bool ok = true;
    const double start_angle = br.ReadBD();
    const double end_angle = br.ReadBD();
    obj->SetStartAngle(start_angle);
    obj->SetEndAngle(end_angle);
    if (!std::isfinite(start_angle) || !std::isfinite(end_angle)) ok = false;

    const int num_lines = br.ReadRC();
    if (num_lines < 0 || num_lines > 256) ok = false;
    std::vector<MLineStyleLine> lines;
    if (ok) lines.reserve(static_cast<std::size_t>(num_lines));

    const std::int64_t scalar_end =
        (IsR2007Plus(version) && string_stream_start >= 0) ? string_stream_start
                                                           : data_anchor_bits;
    for (int i = 0; ok && i < num_lines; ++i) {
        if (br.BitPosition() + 8 > scalar_end) { ok = false; break; }
        MLineStyleLine line;
        line.offset = br.ReadBD();
        read_cmc(line.color);
        if (version < DwgVersion::kAc1032) line.lt_index = br.ReadBS();
        if (!std::isfinite(line.offset)) { ok = false; break; }
        lines.push_back(std::move(line));
    }

    bool closed = IsR2007Plus(version)
                      ? (string_stream_start >= 0 && br.BitPosition() == string_stream_start)
                      : br.BitPosition() == data_anchor_bits;
    if (!ok) closed = false;

    if (version >= DwgVersion::kAc1032 && closed) {
        io::BitReader hb(br);
        hb.SeekBits(data_anchor_bits);
        bool tail_ok = hb.BitPosition() + 8 <= frame_end_bits;
        if (tail_ok) (void)hb.ReadHandle();
        for (std::int64_t i = 0; tail_ok && i < num_reactors; ++i) {
            if (hb.BitPosition() + 8 > frame_end_bits) { tail_ok = false; break; }
            (void)hb.ReadHandle();
        }
        if (tail_ok && !xdic_missing) {
            if (hb.BitPosition() + 8 > frame_end_bits) tail_ok = false;
            else (void)hb.ReadHandle();
        }
        for (int i = 0; tail_ok && i < num_lines; ++i) {
            if (hb.BitPosition() + 8 > frame_end_bits) { tail_ok = false; break; }
            const io::HandleReference h = hb.ReadHandle();
            if (h.code != 5) { tail_ok = false; break; }
            lines[static_cast<std::size_t>(i)].lt_handle = h.Resolve(handle);
        }
        const std::int64_t pad = frame_end_bits - hb.BitPosition();
        if (!tail_ok || pad < 0 || pad >= 8) closed = false;
    }

    if (ok) obj->SetLines(std::move(lines));
    obj->SetClosed(closed);
    return obj;
}

}

std::unique_ptr<Entity> families::ReadMLineStyleRecord(io::BitReader& br, DwgVersion version,
                                                       std::uint64_t handle,
                                                       std::int64_t data_anchor_bits,
                                                       std::int64_t frame_end_bits,
                                                       std::int64_t string_stream_start) {
    return WalkMLineStyleRecord(br, version, handle, data_anchor_bits, frame_end_bits,
                                string_stream_start);
}

}
