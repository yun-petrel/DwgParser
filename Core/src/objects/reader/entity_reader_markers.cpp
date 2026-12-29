#include "dwg/core/objects/reader/entity_reader.hpp"

#include "entity_reader_families.hpp"
#include "dwg/core/model/entities/block_markers.hpp"

namespace dwg::core::objects::families {

std::unique_ptr<Entity> ReadBlock(io::BitReader& , DwgVersion ,
                                  std::uint64_t handle) {
    return std::make_unique<BlockMarker>(handle);
}

std::unique_ptr<Entity> ReadEndBlk(io::BitReader& , DwgVersion ,
                                   std::uint64_t handle) {
    return std::make_unique<EndBlk>(handle);
}

std::unique_ptr<Entity> ReadSeqEnd(io::BitReader& , DwgVersion ,
                                   std::uint64_t handle) {
    return std::make_unique<SeqEnd>(handle);
}

EncColor ReadEncColorEx(io::BitReader& br) {

    EncColor out;
    const std::int16_t raw = br.ReadBS();
    out.index = static_cast<std::int16_t>(raw & 0x1FF);
    out.flags = static_cast<std::uint8_t>((raw >> 8) & 0xFF);
    const bool has_direct_color_handle = (out.flags & 0x40) != 0;
    if ((out.flags & 0x20) != 0) (void)br.ReadBL();
    if (has_direct_color_handle) {
        (void)br.ReadHandle();
    } else if ((out.flags & 0x80) != 0) {
        out.true_color = static_cast<std::uint32_t>(br.ReadBL());
        out.has_true_color = true;
    }
    if ((out.flags & 0x41) == 0x41) (void)br.ReadTV();
    if ((out.flags & 0x42) == 0x42) (void)br.ReadTV();
    return out;
}

std::int16_t ReadEncColor(io::BitReader& br) { return ReadEncColorEx(br).index; }

}
