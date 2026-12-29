#include "entity_reader_families.hpp"

#include <cstdint>

#include <memory>
#include <string>
#include <vector>

#include "dwg/core/model/entities/object_records.hpp"
#include "dwg/core/objects/xrecord_resbuf_table.hpp"

namespace dwg::core::objects::families {

using ::dwg::core::objects::IsResbufHandleCode;
using ::dwg::core::objects::IsResbufRealCode;
using ::dwg::core::objects::TryClassifyResbuf;

namespace {

constexpr std::int64_t kMaxResbufItems = 1000000;

constexpr std::int64_t kMaxWdfltEntries = 4096;

constexpr std::int64_t kFrameOverrunToleranceBits = 8;

void AppendUtf8CodePoint(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

bool ReadStringItem(io::BitReader& br, std::int64_t end, bool unicode_strings,
                    XRecordObject::Item& item) {
    const std::int64_t len = br.ReadRS();
    if (len < 0) return false;
    if (unicode_strings) {
        if (br.BitPosition() + len * 16 > end) return false;
        std::string utf8;
        for (std::int64_t i = 0; i < len; ++i) {
            const std::uint16_t cu = br.ReadRS();
            if (cu != 0) AppendUtf8CodePoint(utf8, cu);
        }
        item.text = std::move(utf8);
    } else {
        if (br.BitPosition() + 8 + len * 8 > end) return false;
        (void)br.ReadRC();
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(len));
        for (std::int64_t i = 0; i < len; ++i) bytes[static_cast<std::size_t>(i)] = br.ReadRC();
        while (!bytes.empty() && bytes.back() == 0) bytes.pop_back();
        item.text = br.DecodeCodePageBytes(bytes);
    }
    return true;
}

void ReadScalarItem(io::BitReader& br, int code, int val_bytes, XRecordObject::Item& item) {
    if (IsResbufHandleCode(code) && val_bytes == 8) {

        std::uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v = (v << 8) | br.ReadRC();
        item.kind = XRecordObject::Item::Kind::kHandle;
        item.integer = static_cast<std::int64_t>(v);
        return;
    }
    if (val_bytes == 24) {
        item.kind = XRecordObject::Item::Kind::kPoint;
        item.point[0] = br.ReadRD();
        item.point[1] = br.ReadRD();
        item.point[2] = br.ReadRD();
        return;
    }
    if (val_bytes == 8) {
        if (IsResbufRealCode(code)) {
            item.kind = XRecordObject::Item::Kind::kReal;
            item.real = br.ReadRD();
            return;
        }
        item.kind = XRecordObject::Item::Kind::kInteger;
        const std::uint64_t lo = br.ReadRL();
        const std::uint64_t hi = br.ReadRL();
        item.integer = static_cast<std::int64_t>(lo | (hi << 32));
        return;
    }
    item.kind = XRecordObject::Item::Kind::kInteger;
    if (val_bytes == 4) item.integer = static_cast<std::int64_t>(br.ReadRL());
    else if (val_bytes == 2) item.integer = static_cast<std::int16_t>(br.ReadRS());
    else item.integer = static_cast<std::int64_t>(br.ReadRC());
}

bool TryWalkResbuf(io::BitReader& br, std::int64_t start, std::int64_t end,
                   std::int64_t limit, bool frame_bounded, bool unicode_strings,
                   std::vector<XRecordObject::Item>& items, bool& terminated,
                   std::string& fail_reason) {
    terminated = false;
    try {
        br.SeekBits(start);
        std::int64_t guard = 0;
        while (br.BitPosition() < end) {
            if (guard++ > kMaxResbufItems) {
                fail_reason = "resbuf 项数越卫";
                return false;
            }
            const std::int64_t item_start = br.BitPosition();
            const int code = static_cast<int>(br.ReadRS());
            int val_bytes = 0;
            bool is_string = false;
            const bool unmapped = !TryClassifyResbuf(code, val_bytes, is_string);
            if (unmapped) {

                if (frame_bounded && item_start >= limit) {
                    br.SeekBits(item_start);
                    terminated = true;
                    break;
                }
                fail_reason = "unmapped code " + std::to_string(code);
                return false;
            }
            XRecordObject::Item item;
            item.code = code;
            if (is_string) {
                if (!ReadStringItem(br, end, unicode_strings, item)) {
                    fail_reason = "string overrun code " + std::to_string(code);
                    return false;
                }
                item.kind = XRecordObject::Item::Kind::kString;
            } else if (val_bytes == -1) {
                const int lenc = br.ReadRC();
                if (br.BitPosition() + static_cast<std::int64_t>(lenc) * 8 > end) {
                    fail_reason = "binary overrun code " + std::to_string(code);
                    return false;
                }
                item.kind = XRecordObject::Item::Kind::kBinary;
                item.binary.resize(static_cast<std::size_t>(lenc));
                for (int i = 0; i < lenc; ++i)
                    item.binary[static_cast<std::size_t>(i)] = br.ReadRC();
            } else {
                if (br.BitPosition() + static_cast<std::int64_t>(val_bytes) * 8 > end) {
                    fail_reason = "scalar overrun code " + std::to_string(code);
                    return false;
                }
                ReadScalarItem(br, code, val_bytes, item);
            }
            items.push_back(std::move(item));
            if (br.BitPosition() <= item_start) {
                fail_reason = "resbuf 无推进";
                return false;
            }
        }
        if (frame_bounded) {
            if (!terminated) {
                fail_reason = "放宽支未按项终结";
                return false;
            }
            if (br.BitPosition() < limit) {
                fail_reason = "放宽支欠读";
                return false;
            }
        } else if (br.BitPosition() != limit) {
            fail_reason = "resbuf 失步（消费 " + std::to_string(items.size()) + " 项）";
            return false;
        }
        return true;
    } catch (const io::BitStreamError&) {
        fail_reason = "resbuf 越流末";
        return false;
    }
}

}

std::unique_ptr<Entity> ReadXrecord(io::BitReader& br, DwgVersion version,
                                    std::uint64_t handle, std::int64_t handle_stream_start,
                                    std::int64_t frame_end_bits) {
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing)) return nullptr;
    const std::int64_t xdata_size = br.ReadBL();
    if (xdata_size < 0)
        throw io::BitStreamError("XRECORD xdata_size 越界=" + std::to_string(xdata_size));
    const std::int64_t xd_start = br.BitPosition();
    const std::int64_t xd_end = xd_start + xdata_size * 8;
    if (xd_end > frame_end_bits)
        throw io::BitStreamError("XRECORD xdata_size=" + std::to_string(xdata_size) +
                                 " 越帧");

    const bool unicode_strings = IsR2007Plus(version);
    auto rec = std::make_unique<XRecordObject>(handle);
    rec->SetXdataSize(static_cast<std::int32_t>(xdata_size));
    rec->SetCloningBeyondFrame(false);

    std::vector<XRecordObject::Item> items;
    bool terminated = false;
    std::string fail_reason;
    bool strict = TryWalkResbuf(br, xd_start, xd_end, xd_end, false, unicode_strings,
                                items, terminated, fail_reason);
    std::int64_t data_end = xd_end;
    if (strict) {

        br.SeekBits(data_end);
        const std::int16_t cloning = br.ReadBS();

        if (IsR2007Plus(version) && br.BitPosition() == handle_stream_start - 1 &&
            br.ReadB())
            throw io::BitStreamError("XRECORD 帧式不符（cloning 后尾位非 0）");
        if (br.BitPosition() != handle_stream_start)
            throw io::BitStreamError("XRECORD 停点不闭合（cloning 后未落句柄流起点）");
        rec->SetCloning(cloning);
    } else {

        items.clear();
        const std::int64_t relaxed_end = frame_end_bits + kFrameOverrunToleranceBits;
        bool relaxed = TryWalkResbuf(br, xd_start, relaxed_end, xd_end, true,
                                     unicode_strings, items, terminated, fail_reason);
        if (!relaxed)
            throw io::BitStreamError("XRECORD resbuf 走查失败（" + fail_reason + "）");
        data_end = br.BitPosition();
        rec->SetXdataBeyondDeclared(true);
        rec->SetCloningBeyondFrame(data_end + 16 > frame_end_bits);
        const std::int16_t cloning = br.ReadBS();
        rec->SetCloning(cloning);
    }
    rec->MutableItems() = std::move(items);
    rec->SetClosed(true);
    return rec;
}

std::unique_ptr<Entity> ReadDictionaryWdflt(io::BitReader& br, DwgVersion version,
                                            std::uint64_t handle,
                                            std::int64_t string_area_start,
                                            std::int64_t handle_stream_start,
                                            std::int64_t frame_end_bits) {
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing)) return nullptr;
    const std::int64_t num_entries = br.ReadBL();
    const std::int16_t dup_cloning = br.ReadBS();
    const std::uint8_t hard_owner = br.ReadRC();
    if (num_entries < 1 || num_entries > kMaxWdfltEntries)
        throw io::BitStreamError("DICTIONARYWDFLT num_entries 越界=" +
                                 std::to_string(num_entries));

    const bool central = IsR2007Plus(version);

    if (central && string_area_start < 0) return nullptr;

    std::vector<std::string> names;
    names.reserve(static_cast<std::size_t>(num_entries));
    for (std::int64_t i = 0; i < num_entries; ++i) {
        std::string name = br.ReadTV();
        if (name.empty())
            throw io::BitStreamError("DICTIONARYWDFLT 条目[" + std::to_string(i) +
                                     "] 空名");
        names.push_back(std::move(name));
    }

    const std::int64_t stop =
        (central && string_area_start >= 0) ? string_area_start : handle_stream_start;
    if (br.BitPosition() != stop)
        throw io::BitStreamError("DICTIONARYWDFLT 停点不闭合（末位未落串区起点/句柄流起点）");

    auto rec = std::make_unique<DictionaryWdfltObject>(handle);
    rec->SetNumEntries(static_cast<std::int32_t>(num_entries));
    rec->SetDupCloning(dup_cloning);
    rec->SetHardOwner(hard_owner);
    rec->SetEntryNames(std::move(names));
    rec->SetDefaultEntryName(rec->EntryNames().back());
    rec->SetClosed(true);

    try {
        const std::uint64_t owner = own != 0 ? own : handle;
        rec->SetItemHandles(ReadItemHandles(br, version, owner, reactors, xdic_missing,
                                            static_cast<std::int32_t>(num_entries),
                                            handle_stream_start, frame_end_bits));
        rec->SetEntriesCaptured(true);
    } catch (const io::BitStreamError&) {
        rec->SetEntriesCaptured(false);
    }
    return rec;
}

}
