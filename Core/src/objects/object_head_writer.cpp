#include "dwg/core/objects/object_head_writer.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

#include "dwg/core/objects/object_head_eed_down.hpp"
#include "dwg/core/objects/object_head_eed_up.hpp"

#include "reader/entity_reader_families.hpp"

namespace dwg::core::objects {
namespace {

constexpr std::int32_t kMaxObjectReactors = 100000;

void TraceEedUpFallback(const ObjectHead& head, const std::string& why) {
    if (std::getenv("DWG_TRACE_EED_UP") == nullptr) return;
    std::fprintf(stderr, "EEDUP fallback h=%llx why=%s\n",
                 static_cast<unsigned long long>(head.own.value),
                 why.empty() ? "(no reason)" : why.c_str());
}

void TraceEedFallback(const ObjectHead& head, const std::string& why) {
    if (std::getenv("DWG_TRACE_EED_DOWN") == nullptr) return;
    std::fprintf(stderr, "EEDDN fallback h=%llx why=%s\n",
                 static_cast<unsigned long long>(head.own.value),
                 why.empty() ? "(no reason)" : why.c_str());
}

}

bool TryParseObjectHead(std::span<const std::uint8_t> data, std::int64_t start_bit,
                        DwgVersion version, ObjectHead* out, std::string* why) {
    const auto fail = [why](const char* reason) {
        if (why != nullptr) *why = reason;
        return false;
    };
    if (out == nullptr) return fail("输出结构为空");
    if (start_bit < 0 || start_bit >= static_cast<std::int64_t>(data.size()) * 8)
        return fail("公共头起点越界");
    try {
        io::BitReader br(data);
        br.SeekBits(start_bit);
        *out = ObjectHead{};
        out->own = br.ReadHandle();
        out->eed_start_bit = br.BitPosition();
        if (!families::SkipEed(br)) return fail("EED 链解不动");
        out->eed_end_bit = br.BitPosition();
        out->num_reactors = br.ReadBL();
        if (out->num_reactors < 0 || out->num_reactors > kMaxObjectReactors)
            return fail("num_reactors 越界");

        if (IsR2004Plus(version)) out->is_xdic_missing = br.ReadB();
        if (version == DwgVersion::kAc1027 || version == DwgVersion::kAc1032)
            out->has_ds_data = br.ReadB();
        out->body_start_bit = br.BitPosition();
    } catch (const io::BitStreamError& ex) {
        return fail(ex.what());
    }
    if (why != nullptr) why->clear();
    return true;
}

void WriteObjectHead(io::BitWriter& w, std::span<const std::uint8_t> source,
                     const ObjectHead& head, DwgVersion src_version,
                     const format::TargetShape& dst) {

    w.WriteHandleRef(head.own.code, head.own.value);

    const bool eed_window = head.eed_end_bit > head.eed_start_bit;
    bool eed_written = false;
    if (eed_window && IsR2007Plus(src_version) && !dst.r2007_plus) {
        std::string why;
        if (eed_down::TryWrite(w, source, head.eed_start_bit, head.eed_end_bit, &why)) {
            eed_written = true;
        } else {

            eed_down::NoteFallback(why);
            TraceEedFallback(head, why);
        }
    } else if (eed_window && !IsR2007Plus(src_version) && dst.r2007_plus) {

        std::string why;
        if (eed_up::TryWrite(w, source, head.eed_start_bit, head.eed_end_bit, &why)) {
            eed_written = true;
        } else {

            eed_up::NoteFallback(why);
            TraceEedUpFallback(head, why);
        }
    }
    if (!eed_written) {
        w.CopyBitsFrom(source, head.eed_start_bit, head.eed_end_bit - head.eed_start_bit);
    }

    w.WriteBL(static_cast<std::uint32_t>(head.num_reactors));

    if (dst.r2004_plus) w.WriteB(head.is_xdic_missing);
    if (dst.r2013_plus) w.WriteB(head.has_ds_data);

    (void)src_version;
}

}
