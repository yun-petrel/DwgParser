#include "database_impl.hpp"

#include <string>

#include "dwg/core/strings/content_extract.hpp"

namespace dwg::api {

std::vector<Database::StringHit> Database::ExtractStrings(int max_length) const {
    std::vector<Database::StringHit> out;
    for (const auto& s : dwg::core::ExtractStrings(impl_->document, max_length)) {
        StringHit hit;
        hit.offset = s.offset;
        hit.value = s.value;
        switch (s.kind) {
            case dwg::core::StringKind::ClassName: hit.kind = "ClassName"; break;
            case dwg::core::StringKind::FontRef: hit.kind = "FontRef"; break;
            case dwg::core::StringKind::Path: hit.kind = "Path"; break;
            case dwg::core::StringKind::SymbolTable: hit.kind = "SymbolTable"; break;
            default: hit.kind = "Text"; break;
        }
        out.push_back(std::move(hit));
    }
    return out;
}

std::vector<Database::ClassHit> Database::ScanObjectClasses() const {
    std::vector<Database::ClassHit> out;
    for (const auto& c : dwg::core::ScanObjectClasses(impl_->document)) {
        ClassHit hit;
        hit.class_name = c.class_name;
        hit.count = c.count;
        out.push_back(std::move(hit));
    }
    return out;
}

bool Database::HasPreviewBitmap() const {
    return dwg::core::HasPreviewBitmap(impl_->document);
}

std::optional<std::vector<std::uint8_t>> Database::TryExtractPreview() const {
    return dwg::core::TryExtractPreview(impl_->document);
}

}
