#include "version_conversion_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/document.hpp"
#include "dwg/core/model/entities/object_records.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"

namespace dwg::core::version_conversion_detail {

namespace {

constexpr const char* kRoundTripKey = "ACAD_XREC_ROUNDTRIP";

constexpr const char* kRemovedAppidName = "ACAD_OBJECT_CHANGE_GUID";

constexpr const char* kRemovedThumbnailKey = "ADSK_XREC_LAYOUTTHUMBNAIL";

std::string HexOf(std::uint64_t v) {
    if (v == 0) return "0";
    std::string s;
    for (; v != 0; v >>= 4) s.push_back("0123456789abcdef"[v & 0xF]);
    std::reverse(s.begin(), s.end());
    return s;
}

}

bool BuildR2013PruneSet(std::span<const std::uint8_t> source, DwgVersion target,
                        std::set<std::uint64_t>* out, std::vector<std::string>* notes,
                        R2013PruneCounts* counts) {
    if (out == nullptr) return false;
    out->clear();
    if (counts != nullptr) *counts = R2013PruneCounts{};
    if (target != DwgVersion::kAc1027 && target != DwgVersion::kAc1032) return false;
    if (source.size() < 6) return false;
    const std::string sig(reinterpret_cast<const char*>(source.data()), 6);

    if (sig != "AC1024" && sig != "AC1032") return false;

    std::vector<std::uint8_t> bytes(source.begin(), source.end());
    const Document doc = Document::LoadFromBytes(std::string("prune-probe"), std::move(bytes));

    std::map<std::uint64_t, std::int16_t> type_of;
    for (const auto& f : doc.Frames()) {
        if (f.handle != 0) type_of.emplace(f.handle, f.type_code);
    }
    const auto type_of_handle = [&type_of](std::uint64_t h) -> std::int16_t {
        const auto it = type_of.find(h);
        return it == type_of.end() ? 0 : it->second;
    };

    if (sig == "AC1024")
    for (const auto& t : doc.TableObjects()) {
        if (t == nullptr) continue;
        const auto* appid = dynamic_cast<const AppidRecordObject*>(t.get());
        if (appid != nullptr && appid->Name() == kRemovedAppidName) {
            out->insert(appid->HandleId());
            if (counts != nullptr) ++counts->appid;
            if (notes != nullptr)
                notes->push_back(std::string("R2013+ 裁剪：APPID ") + kRemovedAppidName +
                                 "（h=0x" + HexOf(appid->HandleId()) + "）");
        }
    }

    if (sig == "AC1024")
    for (const auto& c : doc.CompanionObjects()) {
        if (c == nullptr) continue;
        const auto* dict = dynamic_cast<const DictionaryObject*>(c.get());
        if (dict == nullptr || !dict->EntriesCaptured()) continue;
        const auto& keys = dict->Keys();
        const auto& vals = dict->ItemHandles();
        std::uint64_t target_xrec = 0;
        bool is_roundtrip = false;
        bool is_thumbnail = false;
        for (std::size_t i = 0; i < keys.size() && i < vals.size(); ++i) {
            if (keys[i] == kRoundTripKey) {
                is_roundtrip = true;
                target_xrec = vals[i];
                break;
            }
            if (keys[i] == kRemovedThumbnailKey) {
                is_thumbnail = true;
                target_xrec = vals[i];
                break;
            }
        }
        if (!is_roundtrip && !is_thumbnail) continue;

        const bool drop =
            is_thumbnail || (is_roundtrip && type_of_handle(dict->OwnerHandle()) == 509);
        if (!drop) continue;
        out->insert(dict->HandleId());
        if (counts != nullptr) ++counts->dict;
        if (target_xrec != 0) {
            out->insert(target_xrec);
            if (counts != nullptr) ++counts->xrecord;
        }
    }

    {
        std::set<std::uint64_t> acad_tables;
        for (const auto& f : doc.Frames()) {
            if (f.type_code == 520) acad_tables.insert(f.handle);
        }
        if (!acad_tables.empty()) {

            for (const auto& c : doc.CompanionObjects()) {
                if (c == nullptr) continue;
                const auto* d = dynamic_cast<const DictionaryObject*>(c.get());
                if (d == nullptr || !d->EntriesCaptured()) continue;
                if (acad_tables.count(d->OwnerHandle()) == 0) continue;
                const auto& keys = d->Keys();
                const auto& vals = d->ItemHandles();
                for (std::size_t i = 0; i < keys.size() && i < vals.size(); ++i) {
                    if (keys[i] != kRoundTripKey) continue;
                    if (out->insert(d->HandleId()).second && counts != nullptr) ++counts->dict;
                    if (vals[i] != 0 && out->insert(vals[i]).second && counts != nullptr) {
                        ++counts->xrecord;
                    }
                    break;
                }
            }

        }
    }

    if (notes != nullptr && !out->empty())
        notes->push_back("R2013+ 裁剪：剔除 " + std::to_string(out->size()) +
                         " 个对象（VISUALSTYLE 回环字典对 / 布局缩略图字典对 / APPID）");
    return !out->empty();
}

void AddR2013PruneToDropSet(const Canonical& doc, DwgVersion target,
                           std::set<std::uint64_t>* drop, Diagnostics& diags,
                           R2013PruneCounts* counts) {
    if (drop == nullptr) return;

    if (std::getenv("DWG_R2013_NO_PRUNE") != nullptr) return;
    std::vector<std::string> notes;
    if (BuildR2013PruneSet(std::span<const std::uint8_t>(doc.source_bytes), target, drop,
                           &notes, counts)) {
        for (const auto& n : notes) diags.Info(n);
    }
}

}
