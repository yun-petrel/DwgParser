// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "dwg/core/model/entity.hpp"

namespace dwg::core {

class DimAssocRef {
public:

    [[nodiscard]] int Bit() const noexcept { return bit_; }
    void SetBit(int v) noexcept { bit_ = v; }

    [[nodiscard]] bool Phantom() const noexcept { return phantom_; }
    void SetPhantom(bool v) noexcept { phantom_ = v; }

    [[nodiscard]] const std::string& ClassName() const noexcept { return class_name_; }
    void SetClassName(std::string v) { class_name_ = std::move(v); }

    [[nodiscard]] int OsnapType() const noexcept { return osnap_type_; }
    void SetOsnapType(int v) noexcept { osnap_type_ = v; }

    [[nodiscard]] std::int64_t NumXrefs() const noexcept { return num_xrefs_; }
    void SetNumXrefs(std::int64_t v) noexcept { num_xrefs_ = v; }

    [[nodiscard]] int MainSubentType() const noexcept { return main_subent_type_; }
    void SetMainSubentType(int v) noexcept { main_subent_type_ = v; }
    [[nodiscard]] int MainGsMarker() const noexcept { return main_gs_marker_; }
    void SetMainGsMarker(int v) noexcept { main_gs_marker_ = v; }
    [[nodiscard]] std::int64_t NumXrefPaths() const noexcept { return num_xref_paths_; }
    void SetNumXrefPaths(std::int64_t v) noexcept { num_xref_paths_ = v; }

    [[nodiscard]] const std::vector<std::string>& XrefPaths() const noexcept { return xref_paths_; }
    void AddXrefPath(std::string v) { xref_paths_.push_back(std::move(v)); }

    [[nodiscard]] double OsnapDistance() const noexcept { return osnap_distance_; }
    void SetOsnapDistance(double v) noexcept { osnap_distance_ = v; }
    [[nodiscard]] const Vec3& OsnapPoint() const noexcept { return osnap_point_; }
    void SetOsnapPoint(const Vec3& v) noexcept { osnap_point_ = v; }

    [[nodiscard]] int NumIntersectObj() const noexcept { return num_intersect_obj_; }
    void SetNumIntersectObj(int v) noexcept { num_intersect_obj_ = v; }
    [[nodiscard]] int IntersectSubentType() const noexcept { return intersect_subent_type_; }
    void SetIntersectSubentType(int v) noexcept { intersect_subent_type_ = v; }
    [[nodiscard]] int IntersectGsMarker() const noexcept { return intersect_gs_marker_; }
    void SetIntersectGsMarker(int v) noexcept { intersect_gs_marker_ = v; }
    [[nodiscard]] std::int64_t NumIntersecPaths() const noexcept { return num_intersec_paths_; }
    void SetNumIntersecPaths(std::int64_t v) noexcept { num_intersec_paths_ = v; }
    [[nodiscard]] const std::vector<std::string>& IntersecPaths() const noexcept {
        return intersec_paths_;
    }
    void AddIntersecPath(std::string v) { intersec_paths_.push_back(std::move(v)); }

    [[nodiscard]] bool HasLastPtRef() const noexcept { return has_last_pt_ref_; }
    void SetHasLastPtRef(bool v) noexcept { has_last_pt_ref_ = v; }

private:
    int bit_ = 0;
    bool phantom_ = false;
    std::string class_name_;
    int osnap_type_ = 0;
    std::int64_t num_xrefs_ = 0;
    int main_subent_type_ = 0;
    int main_gs_marker_ = 0;
    std::int64_t num_xref_paths_ = 0;
    std::vector<std::string> xref_paths_;
    double osnap_distance_ = 0.0;
    Vec3 osnap_point_;
    int num_intersect_obj_ = 0;
    int intersect_subent_type_ = 0;
    int intersect_gs_marker_ = 0;
    std::int64_t num_intersec_paths_ = 0;
    std::vector<std::string> intersec_paths_;
    bool has_last_pt_ref_ = false;
};

class DimAssocObject final : public Entity {
public:
    explicit DimAssocObject(std::uint64_t handle = 0) noexcept
        : Entity(handle, EntityType::kDimAssoc) {}

    [[nodiscard]] Box3 Bounds() const override { return Box3{}; }
    [[nodiscard]] bool HitTest(const Vec3& , double ) const override {
        return false;
    }
    EditStatus Translate(const Vec3& ) override {
        return EditStatus::Fail("DimAssocObject 是对象侧记录，无几何可平移");
    }

    [[nodiscard]] std::int64_t Associativity() const noexcept { return associativity_; }
    void SetAssociativity(std::int64_t v) noexcept { associativity_ = v; }

    [[nodiscard]] bool TransSpaceFlag() const noexcept { return trans_space_flag_; }
    void SetTransSpaceFlag(bool v) noexcept { trans_space_flag_ = v; }

    [[nodiscard]] int RotatedType() const noexcept { return rotated_type_; }
    void SetRotatedType(int v) noexcept { rotated_type_ = v; }

    [[nodiscard]] const std::vector<DimAssocRef>& Refs() const noexcept { return refs_; }
    void AddRef(DimAssocRef v) { refs_.push_back(std::move(v)); }

    [[nodiscard]] bool CentralStrings() const noexcept { return central_strings_; }
    void SetCentralStrings(bool v) noexcept { central_strings_ = v; }

    [[nodiscard]] bool Closed() const noexcept { return closed_; }
    void SetClosed(bool v) noexcept { closed_ = v; }

private:
    std::int64_t associativity_ = 0;
    bool trans_space_flag_ = false;
    int rotated_type_ = 0;
    std::vector<DimAssocRef> refs_;
    bool central_strings_ = false;
    bool closed_ = false;
};

}
