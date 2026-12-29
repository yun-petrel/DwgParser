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

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace dwg::core {

struct Vec2 {
    double x = 0.0;
    double y = 0.0;

    friend bool operator==(const Vec2&, const Vec2&) = default;
};

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    friend bool operator==(const Vec3&, const Vec3&) = default;

    [[nodiscard]] Vec2 Xy() const noexcept { return Vec2{x, y}; }
};

class Box3 {
public:
    [[nodiscard]] bool IsValid() const noexcept { return valid_; }
    [[nodiscard]] bool IsEmpty() const noexcept { return !valid_; }

    [[nodiscard]] double MinX() const noexcept { return min_.x; }
    [[nodiscard]] double MinY() const noexcept { return min_.y; }
    [[nodiscard]] double MinZ() const noexcept { return min_.z; }
    [[nodiscard]] double MaxX() const noexcept { return max_.x; }
    [[nodiscard]] double MaxY() const noexcept { return max_.y; }
    [[nodiscard]] double MaxZ() const noexcept { return max_.z; }
    [[nodiscard]] Vec3 Min() const noexcept { return min_; }
    [[nodiscard]] Vec3 Max() const noexcept { return max_; }

    [[nodiscard]] double Width() const noexcept { return valid_ ? max_.x - min_.x : 0.0; }
    [[nodiscard]] double Height() const noexcept { return valid_ ? max_.y - min_.y : 0.0; }

    Box3& Add(const Vec3& p) noexcept {
        if (!valid_) {
            min_ = p;
            max_ = p;
            valid_ = true;
        } else {
            min_.x = std::min(min_.x, p.x);
            min_.y = std::min(min_.y, p.y);
            min_.z = std::min(min_.z, p.z);
            max_.x = std::max(max_.x, p.x);
            max_.y = std::max(max_.y, p.y);
            max_.z = std::max(max_.z, p.z);
        }
        return *this;
    }

    Box3& Add(const Vec2& p) noexcept { return Add(Vec3{p.x, p.y, 0.0}); }

    Box3& Add(const Box3& other) noexcept {
        if (!other.valid_) return *this;
        Add(other.min_);
        Add(other.max_);
        return *this;
    }

    [[nodiscard]] bool Contains(const Vec3& p, double tolerance = 0.0) const noexcept {
        if (!valid_) return false;
        return p.x >= min_.x - tolerance && p.x <= max_.x + tolerance &&
               p.y >= min_.y - tolerance && p.y <= max_.y + tolerance &&
               p.z >= min_.z - tolerance && p.z <= max_.z + tolerance;
    }

    [[nodiscard]] Vec3 Center() const noexcept {
        if (!valid_) return {};
        return Vec3{(min_.x + max_.x) * 0.5, (min_.y + max_.y) * 0.5, (min_.z + max_.z) * 0.5};
    }

    [[nodiscard]] bool Intersects(const Box3& other, double tolerance = 0.0) const noexcept {
        if (!valid_ || !other.valid_) return false;
        return min_.x - tolerance <= other.max_.x && max_.x + tolerance >= other.min_.x &&
               min_.y - tolerance <= other.max_.y && max_.y + tolerance >= other.min_.y &&
               min_.z - tolerance <= other.max_.z && max_.z + tolerance >= other.min_.z;
    }

private:
    Vec3 min_{};
    Vec3 max_{};
    bool valid_ = false;
};

[[nodiscard]] double DistancePointToSegment(const Vec2& p, const Vec2& a, const Vec2& b) noexcept;

[[nodiscard]] double NormalizeAngle(double radians) noexcept;

}
