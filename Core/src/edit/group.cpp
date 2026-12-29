#include "dwg/core/edit/group.hpp"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace dwg::core::edit {
namespace {

std::string_view Trim(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

}

std::string FormatHandle(EntityHandle handle) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "0x%llX", static_cast<unsigned long long>(handle));
    return buf;
}

bool Group::Contains(EntityHandle handle) const noexcept {
    return std::find(handles_.begin(), handles_.end(), handle) != handles_.end();
}

bool Group::Erase(EntityHandle handle) {
    const auto it = std::find(handles_.begin(), handles_.end(), handle);
    if (it == handles_.end()) return false;
    handles_.erase(it);
    return true;
}

bool GroupTable::Add(std::string name) {
    const std::string_view key = Trim(name);
    if (key.empty()) return false;
    if (Find(key) != nullptr) return false;
    groups_.emplace_back(std::string(key));
    return true;
}

bool GroupTable::Remove(std::string_view name) {
    const std::string_view key = Trim(name);
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        if (groups_[i].Name() != key) continue;
        groups_.erase(groups_.begin() + static_cast<std::ptrdiff_t>(i));

        Reindex();
        return true;
    }
    return false;
}

bool GroupTable::Rename(std::string_view from, std::string to) {
    const std::string_view key = Trim(from);
    const std::string_view target = Trim(to);
    if (target.empty()) return false;
    Group* group = Find(key);
    if (group == nullptr) return false;
    if (target != key && Find(target) != nullptr) return false;
    group->Rename(std::string(target));
    return true;
}

const Group* GroupTable::Find(std::string_view name) const noexcept {
    const std::string_view key = Trim(name);
    for (const auto& g : groups_)
        if (g.Name() == key) return &g;
    return nullptr;
}

Group* GroupTable::Find(std::string_view name) noexcept {
    const std::string_view key = Trim(name);
    for (auto& g : groups_)
        if (g.Name() == key) return &g;
    return nullptr;
}

void GroupTable::Reindex() noexcept {
    group_of_.clear();
    for (std::size_t i = 0; i < groups_.size(); ++i)
        for (auto handle : groups_[i].Handles()) group_of_[handle] = i;
}

bool GroupTable::AddMember(std::string_view group, EntityHandle handle) {
    if (handle == 0) return false;
    std::size_t idx = groups_.size();
    const std::string_view key = Trim(group);
    for (std::size_t i = 0; i < groups_.size(); ++i)
        if (groups_[i].Name() == key) {
            idx = i;
            break;
        }
    if (idx == groups_.size()) return false;
    if (groups_[idx].Contains(handle)) return false;
    if (group_of_.find(handle) != group_of_.end()) return false;
    groups_[idx].MutableHandles().push_back(handle);
    group_of_[handle] = idx;
    return true;
}

bool GroupTable::RemoveMember(std::string_view group, EntityHandle handle) {
    Group* g = Find(group);
    if (g == nullptr) return false;
    if (!g->Erase(handle)) return false;
    group_of_.erase(handle);
    return true;
}

std::span<const EntityHandle> GroupTable::Members(std::string_view group) const noexcept {
    const Group* g = Find(group);
    if (g == nullptr) return {};
    return g->Handles();
}

const std::string* GroupTable::GroupOf(EntityHandle handle) const noexcept {
    const auto it = group_of_.find(handle);
    if (it == group_of_.end() || it->second >= groups_.size()) return nullptr;
    return &groups_[it->second].Name();
}

std::size_t GroupTable::PruneMissing(const Document& doc) {
    std::size_t removed = 0;
    bool touched = false;
    for (auto& g : groups_) {
        auto& handles = g.MutableHandles();
        const auto keep_end = std::remove_if(handles.begin(), handles.end(),
                                             [&](EntityHandle h) {
                                                 return doc.FindEntity(h) == nullptr;
                                             });
        if (keep_end != handles.end()) {
            removed += static_cast<std::size_t>(handles.end() - keep_end);
            handles.erase(keep_end, handles.end());
            touched = true;
        }
    }
    if (touched) Reindex();
    return removed;
}

Box3 GroupTable::Bounds(const Document& doc, std::string_view group) const {
    Box3 box;
    for (auto handle : Members(group))
        if (const auto* e = doc.FindEntity(handle)) box.Add(e->Bounds());
    return box;
}

EditStatus GroupTable::Translate(Document& doc, EditSession& session, std::string_view group,
                                 const Vec3& delta) {
    const Group* g = Find(group);
    if (g == nullptr) return EditStatus::Fail("找不到组: " + std::string(Trim(group)));
    if (g->Size() == 0)
        return EditStatus::Fail("组是空的，没有可平移的实体: " + std::string(g->Name()));

    std::vector<EntityHandle> present;
    present.reserve(g->Size());
    for (auto handle : g->Handles()) {
        if (doc.FindEntity(handle) == nullptr)
            return EditStatus::Fail("组内成员已不存在: " + FormatHandle(handle) +
                                    "（先撤销那次删除，或用 PruneMissing 明确剪枝）");
        present.push_back(handle);
    }

    return session.ApplyToGroup(present, EditCommand::Translate(delta),
                                "整组平移: " + g->Name());
}

}
