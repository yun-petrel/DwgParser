#include "entity_reader_families.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "dwg/core/model/entities/object_records.hpp"

namespace dwg::core::objects::families {
namespace {

constexpr std::int64_t kMaxDictionaryItems = 1000000;

}

std::unique_ptr<Entity> ReadDictionaryVar(io::BitReader& br, DwgVersion version,
                                          std::uint64_t handle,
                                          std::int64_t string_area_start,
                                          std::int64_t handle_stream_start) {
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing)) return nullptr;
    const std::int32_t schema = br.ReadRC();

    const bool central = IsR2007Plus(version);
    std::string value;
    if (central) {

        if (string_area_start < 0) return nullptr;
        if (br.BitPosition() != string_area_start)
            throw io::BitStreamError("DICTIONARYVAR 停点不闭合（末位未落串区起点）");
        value = br.ReadTV();
    } else {
        value = br.ReadTV();
        if (br.BitPosition() != handle_stream_start)
            throw io::BitStreamError("DICTIONARYVAR 停点不闭合（内联串末位未落句柄流起点）");
    }

    auto rec = std::make_unique<DictionaryVarObject>(handle);
    rec->SetSchema(schema);
    rec->SetStringValue(std::move(value));
    rec->SetValueFromStringStream(central);
    rec->SetClosed(true);
    return rec;
}

std::unique_ptr<Entity> ReadDictionary(io::BitReader& br, DwgVersion version,
                                       std::uint64_t handle, std::int64_t string_area_start,
                                       std::int64_t handle_stream_start,
                                       std::int64_t frame_end_bits) {
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing)) return nullptr;
    const std::int64_t num_items = br.ReadBL();
    const std::int16_t cloning = br.ReadBS();
    const std::uint8_t hard_owner = br.ReadRC();
    if (num_items < 0 || num_items > kMaxDictionaryItems)
        throw io::BitStreamError("DICTIONARY num_items 越界=" + std::to_string(num_items));

    const bool central = IsR2007Plus(version);

    if (central && num_items > 0 && string_area_start < 0) return nullptr;
    std::vector<std::string> keys;
    keys.reserve(static_cast<std::size_t>(num_items));
    for (std::int64_t i = 0; i < num_items; ++i) keys.push_back(br.ReadTV());

    const std::int64_t stop =
        (central && string_area_start >= 0) ? string_area_start : handle_stream_start;
    if (central && string_area_start < 0)
        ConsumeTrailingNoStringsBit(br, version, handle_stream_start);
    if (br.BitPosition() != stop)
        throw io::BitStreamError("DICTIONARY 停点不闭合（末位未落串区起点/句柄流起点）");

    auto rec = std::make_unique<DictionaryObject>(handle);
    rec->SetNumItems(static_cast<std::int32_t>(num_items));
    rec->SetCloning(cloning);
    rec->SetIsHardOwner(hard_owner);
    rec->SetKeys(std::move(keys));
    rec->SetClosed(true);

    try {
        const std::uint64_t owner = own != 0 ? own : handle;
        rec->SetItemHandles(ReadItemHandles(br, version, owner, reactors, xdic_missing,
                                            static_cast<std::int32_t>(num_items),
                                            handle_stream_start, frame_end_bits));
        rec->SetEntriesCaptured(true);
    } catch (const io::BitStreamError&) {
        rec->SetEntriesCaptured(false);
    }
    return rec;
}

std::unique_ptr<Entity> ReadPlaceholder(io::BitReader& br, DwgVersion version,
                                        std::uint64_t handle,
                                        std::int64_t handle_stream_start) {
    std::uint64_t own = 0;
    std::int32_t reactors = 0;
    bool xdic_missing = false;
    if (!ReadObjectHead(br, version, own, reactors, xdic_missing)) return nullptr;
    (void)handle;
    ConsumeTrailingNoStringsBit(br, version, handle_stream_start);
    if (br.BitPosition() != handle_stream_start)
        throw io::BitStreamError("PLACEHOLDER 停点不闭合（公共头后仍有自有字段）");

    auto rec = std::make_unique<PlaceholderObject>(handle);
    rec->SetClosed(true);
    return rec;
}

}
