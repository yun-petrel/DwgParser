#include "dwg/core/model/table_companion_binder.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "dwg/core/model/entities/object_records.hpp"
#include "dwg/core/model/entities/table.hpp"
#include "dwg/core/model/entities/table_content.hpp"

namespace dwg::core {
namespace {

constexpr std::int16_t kTableContent = 531;
constexpr std::int16_t kTableGeometry = 532;
constexpr std::int16_t kAcadTable = 0x212;
constexpr std::int16_t kDictionary = 0x2A;
constexpr std::int16_t kXrecord = 0x4F;
constexpr const char* kRoundTripEntry = "ACAD_XREC_ROUNDTRIP";

void Fail(TableCompanionLink& b, const char* reason, std::string detail) {
    b.bound = false;
    b.fail_reason = reason;
    b.fail_detail = std::move(detail);
}

struct Group {
    std::uint64_t owner = 0;
    const Entity* content = nullptr;
    const Entity* geometry = nullptr;
    int content_count = 0;
    int geometry_count = 0;
    TableCompanionLink judge;
};

}

void BindTableCompanions(Document& doc) {

    std::unordered_map<std::uint64_t, const Entity*> by_handle;
    const auto index = [&by_handle](const std::vector<std::unique_ptr<Entity>>& list) {
        for (const auto& e : list)
            if (e && e->HandleId() != 0) by_handle.emplace(e->HandleId(), e.get());
    };
    index(doc.Entities());
    index(doc.CompanionObjects());
    index(doc.TableObjects());

    std::map<std::uint64_t, Group> groups;
    for (const auto& e : doc.CompanionObjects()) {
        if (e == nullptr) continue;
        std::int16_t t = 0;
        if (e->Type() == EntityType::kTableContent)
            t = kTableContent;
        else if (e->Type() == EntityType::kTableGeometry)
            t = kTableGeometry;
        else
            continue;
        const std::uint64_t owner = e->OwnerHandle();
        Group& g = groups[owner];
        g.owner = owner;
        if (t == kTableContent) {
            ++g.content_count;
            if (g.content == nullptr) g.content = e.get();
        } else {
            ++g.geometry_count;
            if (g.geometry == nullptr) g.geometry = e.get();
        }
    }

    for (auto& [owner, g] : groups) {
        TableCompanionLink& j = g.judge;
        if (g.content_count == 1) j.content_handle = g.content->HandleId();
        if (g.geometry_count == 1) j.geometry_handle = g.geometry->HandleId();
        if (g.owner == 0) {
            Fail(j, "owner-record-missing", "531/532 的 owner 槽解析为 0");
        } else if (by_handle.find(g.owner) == by_handle.end()) {
            Fail(j, "owner-record-missing",
                 "XRECORD owner h=" + std::to_string(g.owner) + " 不在对象图");
        } else if (by_handle[g.owner]->Type() != EntityType::kXRecord) {
            Fail(j, "owner-class-not-xrecord",
                 "owner h=" + std::to_string(g.owner) + " 类别非 XRECORD(0x4F)");
        } else if (g.content_count != 1 || g.geometry_count != 1) {
            Fail(j, "incomplete-pair", "组 kids 531×" + std::to_string(g.content_count) +
                                           " 532×" + std::to_string(g.geometry_count) +
                                           "（要求各 1）");
        }
    }

    std::unordered_set<std::uint64_t> claimed;
    for (const auto& e : doc.Entities()) {
        if (e == nullptr || e->Type() != EntityType::kTable) continue;
        auto* table = dynamic_cast<Table*>(e.get());
        if (table == nullptr) continue;
        TableCompanionLink b;

        const EntityHandle dict_handle = table->XdicHandle();
        if (!table->HasXdicSlot() || dict_handle == 0) {
            Fail(b, "owner-record-missing", "530 无 xdic 槽或解析为 0");
            table->SetCompanion(std::move(b));
            continue;
        }
        const auto dict_it = by_handle.find(dict_handle);
        if (dict_it == by_handle.end()) {
            Fail(b, "owner-record-missing",
                 "xdic 指向的 DICTIONARY h=" + std::to_string(dict_handle) + " 不在对象图");
            table->SetCompanion(std::move(b));
            continue;
        }
        const Entity* dict = dict_it->second;
        if (dict->Type() != EntityType::kDictionary) {
            Fail(b, "owner-class-not-xrecord",
                 "xdic 指向 h=" + std::to_string(dict_handle) + " 类别非 DICTIONARY(0x2A)");
            table->SetCompanion(std::move(b));
            continue;
        }
        const auto* dict_obj = dynamic_cast<const DictionaryObject*>(dict);
        if (dict_obj == nullptr || dict_obj->OwnerHandle() != table->HandleId()) {
            Fail(b, "dictionary-owner-mismatch",
                 "DICTIONARY h=" + std::to_string(dict_handle) + " owner ≠ 530 h=" +
                     std::to_string(table->HandleId()) + "（防共享字典）");
            table->SetCompanion(std::move(b));
            continue;
        }

        std::uint64_t xrecord_handle = 0;
        if (dict_obj->EntriesCaptured()) {
            const auto& keys = dict_obj->Keys();
            const auto& vals = dict_obj->ItemHandles();
            for (std::size_t i = 0; i < keys.size() && i < vals.size(); ++i)
                if (keys[i] == kRoundTripEntry) {
                    xrecord_handle = vals[i];
                    break;
                }
        }
        if (xrecord_handle == 0) {
            Fail(b, "owner-record-missing",
                 std::string("DICTIONARY 无 ") + kRoundTripEntry + " 项或该项值为 0");
            table->SetCompanion(std::move(b));
            continue;
        }
        const auto xr_it = by_handle.find(xrecord_handle);
        if (xr_it == by_handle.end()) {
            Fail(b, "owner-record-missing",
                 std::string(kRoundTripEntry) + " 指向 h=" + std::to_string(xrecord_handle) +
                     " 不在对象图");
            table->SetCompanion(std::move(b));
            continue;
        }
        if (xr_it->second->Type() != EntityType::kXRecord) {
            Fail(b, "owner-class-not-xrecord",
                 "h=" + std::to_string(xrecord_handle) + " 类别非 XRECORD(0x4F)");
            table->SetCompanion(std::move(b));
            continue;
        }
        b.xrecord_handle = xrecord_handle;
        const auto g_it = groups.find(xrecord_handle);
        if (g_it == groups.end()) {
            Fail(b, "incomplete-pair",
                 "XRECORD h=" + std::to_string(xrecord_handle) + " 无 531/532 子项");
            table->SetCompanion(std::move(b));
            continue;
        }
        const Group& g = g_it->second;
        if (!g.judge.fail_reason.empty()) {
            Fail(b, g.judge.fail_reason.c_str(), g.judge.fail_detail);
            table->SetCompanion(std::move(b));
            continue;
        }
        if (claimed.count(xrecord_handle) != 0) {
            Fail(b, "already-claimed",
                 "组 h=" + std::to_string(xrecord_handle) + " 已被其他 530 认领");
            table->SetCompanion(std::move(b));
            continue;
        }
        claimed.insert(xrecord_handle);
        b.bound = true;
        b.content_handle = g.judge.content_handle;
        b.geometry_handle = g.judge.geometry_handle;
        table->SetCompanion(std::move(b));
    }
}

}
