#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dwg/core/diagnostics.hpp"
#include "dwg/core/format/section.hpp"
#include "dwg/core/version.hpp"

namespace dwg::core::format {

struct Page {
    int number = 0;
    std::uint32_t compressed_size = 0;
    std::uint32_t start_offset = 0;
};

struct SectionDescriptor {
    std::string name;
    int type_id = 0;
    int compression_flag = 0;
    std::int64_t total_decompressed_size = 0;
    std::uint32_t max_decompressed_page_size = 0;
    std::uint32_t unknown = 1;
    std::uint32_t encrypted = 0;
    std::vector<Page> pages;
};

struct PageMapEntry {
    int number = 0;
    std::uint32_t size = 0;
    std::uint64_t address = 0;
};

struct SecondHeader {
    std::string id_string;
    std::uint32_t last_section_id = 0;
    std::uint64_t last_section_address = 0;
    std::uint64_t second_header_address = 0;
    std::uint32_t num_sections = 0;
    std::uint32_t section_map_id = 0;
    std::uint64_t section_map_address = 0;
    std::uint32_t section_info_id = 0;
    std::uint32_t section_array_size = 0;
    bool valid = false;
};

class ContainerR2004 {
public:
    [[nodiscard]] static std::optional<ContainerR2004> TryParse(
        std::span<const std::uint8_t> file, DwgVersion version, Diagnostics& diags);

    [[nodiscard]] DwgVersion Version() const noexcept { return version_; }
    [[nodiscard]] const SecondHeader& Header() const noexcept { return header_; }
    [[nodiscard]] const std::vector<PageMapEntry>& PageMap() const noexcept { return page_map_; }
    [[nodiscard]] const std::vector<SectionDescriptor>& Descriptors() const noexcept {
        return descriptors_;
    }
    [[nodiscard]] const std::vector<Section>& Sections() const noexcept { return sections_; }

    [[nodiscard]] const Section* FindSection(std::string_view name) const noexcept;

private:
    ContainerR2004() = default;

    bool DecryptHeader(std::span<const std::uint8_t> file, Diagnostics& diags);
    bool ReadSectionPageMap(std::span<const std::uint8_t> file, Diagnostics& diags);
    bool ReadSectionInfo(std::span<const std::uint8_t> file, Diagnostics& diags);
    void AssembleSections(std::span<const std::uint8_t> file, Diagnostics& diags);

    DwgVersion version_ = DwgVersion::kAc1018;
    SecondHeader header_;
    std::vector<PageMapEntry> page_map_;
    std::vector<SectionDescriptor> descriptors_;
    std::vector<Section> sections_;
};

}
