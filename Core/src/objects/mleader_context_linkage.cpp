#include "dwg/core/objects/mleader_context_linkage.hpp"

#include <string>
#include <utility>
#include <vector>

#include "dwg/core/document.hpp"
#include "dwg/core/model/entities/mleader.hpp"
#include "dwg/core/model/entities/mleader_context_capture.hpp"
#include "dwg/core/model/entities/object_records.hpp"
#include "dwg/core/model/entity.hpp"

namespace dwg::core {
namespace {

using EntityHandle = std::uint64_t;

[[nodiscard]] std::string ToHex(std::uint64_t v) {
    if (v == 0) return "0";
    static const char* kDigits = "0123456789ABCDEF";
    std::string s;
    while (v != 0) {
        s.push_back(kDigits[v & 0xF]);
        v >>= 4;
    }
    return std::string(s.rbegin(), s.rend());
}

[[nodiscard]] const Entity* FindEntityAnywhere(const Document& doc, EntityHandle handle) {
    if (handle == 0) return nullptr;
    if (const Entity* e = doc.FindEntity(handle)) return e;
    for (const auto& c : doc.CompanionObjects()) {
        if (c->HandleId() == handle) return c.get();
    }
    for (const auto& t : doc.TableObjects()) {
        if (t->HandleId() == handle) return t.get();
    }
    for (const auto& m : doc.StructuralMarkers()) {
        if (m->HandleId() == handle) return m.get();
    }
    return nullptr;
}

[[nodiscard]] std::vector<std::pair<std::string, std::uint64_t>> DictionaryEntriesOf(
    const Entity* e) {
    std::vector<std::pair<std::string, std::uint64_t>> out;
    if (e == nullptr) return out;
    if (e->Type() == EntityType::kDictionary) {
        const auto& dict = static_cast<const DictionaryObject&>(*e);
        const auto& keys = dict.Keys();
        const auto& items = dict.ItemHandles();
        if (keys.size() != items.size()) return out;
        out.reserve(keys.size());
        for (std::size_t i = 0; i < keys.size(); ++i) out.emplace_back(keys[i], items[i]);
        return out;
    }
    if (e->Type() == EntityType::kDictionaryWdflt) {
        const auto& dict = static_cast<const DictionaryWdfltObject&>(*e);
        const auto& names = dict.EntryNames();
        const auto& items = dict.ItemHandles();

        if (names.size() != items.size()) return out;
        out.reserve(names.size());
        for (std::size_t i = 0; i < names.size(); ++i) out.emplace_back(names[i], items[i]);
        return out;
    }
    return out;
}

[[nodiscard]] bool TryEntry(const Document& doc, EntityHandle dict_handle,
                            const std::string& key, std::uint64_t& value, std::string& why) {
    const Entity* rec = FindEntityAnywhere(doc, dict_handle);
    if (rec == nullptr) {
        why = "字典 h=" + ToHex(dict_handle) + " 不在册";
        return false;
    }
    for (const auto& [k, h] : DictionaryEntriesOf(rec)) {
        if (k == key) {
            value = h;
            return true;
        }
    }
    why = "字典 h=" + ToHex(dict_handle) + " 缺条目「" + key + "」";
    return false;
}

}

MLeaderContextResolution ResolveMLeaderContextData(const Document& doc,
                                                   std::uint64_t mleader_handle) {
    MLeaderContextResolution r;
    const Entity* ml = FindEntityAnywhere(doc, mleader_handle);
    if (ml == nullptr) {
        r.why = "MLEADER h=" + ToHex(mleader_handle) + " 的记录不在册";
        return r;
    }

    const std::uint64_t xdic_handle =
        ml->Type() == EntityType::kMLeader ? static_cast<const MLeader&>(*ml).XdicHandle() : 0;
    if (xdic_handle == 0) {
        r.why = "MLEADER h=" + ToHex(mleader_handle) + " 无扩展字典（xdic 槽空）";
        return r;
    }

    std::uint64_t mgmt = 0;
    if (!TryEntry(doc, xdic_handle, "AcDbContextDataManager", mgmt, r.why)) return r;
    std::uint64_t scales = 0;
    if (!TryEntry(doc, mgmt, "ACDB_ANNOTATIONSCALES", scales, r.why)) return r;

    const Entity* scales_rec = FindEntityAnywhere(doc, scales);
    if (scales_rec == nullptr) {
        r.why = "上下文字典 h=" + ToHex(scales) + " 不在册";
        return r;
    }
    for (const auto& [name, handle] : DictionaryEntriesOf(scales_rec)) {
        (void)name;
        for (const auto& cap : doc.MLeaderContextCaptures()) {
            if (cap.handle == handle) {

                r.context = const_cast<MLeaderObjectContextDataCapture*>(&cap);
                r.context_handle = handle;
                r.why.clear();
                return r;
            }
        }
    }
    r.why = "上下文字典 h=" + ToHex(scales) + " 的条目均非 MLEADER 上下文数据（567）";
    return r;
}

MLeaderContextResolution ResolveMLeaderContextData(Document& doc,
                                                   std::uint64_t mleader_handle) {
    auto r = ResolveMLeaderContextData(static_cast<const Document&>(doc), mleader_handle);
    if (r.context != nullptr) {
        r.context = const_cast<MLeaderObjectContextDataCapture*>(r.context);
    }
    return r;
}

bool ApplyMLeaderTransformWithExternalContext(Document& doc, std::uint64_t mleader_handle,
                                              const Matrix2d& m, std::string* why) {
    auto r = ResolveMLeaderContextData(doc, mleader_handle);
    if (r.context == nullptr) {
        if (why != nullptr) *why = r.why;
        return false;
    }
    r.context->ApplyTransform(m);
    if (why != nullptr) why->clear();
    return true;
}

}
