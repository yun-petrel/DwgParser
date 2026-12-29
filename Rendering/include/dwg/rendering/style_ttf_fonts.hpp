#pragma once

#include <memory>
#include <string>

#include "dwg/rendering/ttf_font.hpp"

namespace dwg::rendering {

struct StyleTtfFonts {

    struct Pair {
        std::shared_ptr<const TtfFont> primary;
        std::shared_ptr<const TtfFont> cjk;
    };

    [[nodiscard]] static Pair Resolve(const std::string& font_file);

    [[nodiscard]] static Pair ResolveFamily(const std::string& family, bool bold = false,
                                            bool italic = false, int charset = -1);

    [[nodiscard]] static std::string FamilyFileName(const std::string& family,
                                                    bool bold = false, bool italic = false,
                                                    int charset = -1);

    [[nodiscard]] static std::string DisplayFamily(const std::string& font_file);

    [[nodiscard]] static bool IsTtfName(const std::string& name);
};

}
