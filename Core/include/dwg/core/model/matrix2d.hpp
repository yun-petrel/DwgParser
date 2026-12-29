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

#include <cmath>
#include <optional>

#include "dwg/core/model/geometry.hpp"

namespace dwg::core {

class Matrix2d {
public:
    constexpr Matrix2d() = default;
    constexpr Matrix2d(double m11, double m12, double m21, double m22, double tx, double ty)
        : m11_(m11), m12_(m12), m21_(m21), m22_(m22), tx_(tx), ty_(ty) {}

    [[nodiscard]] static constexpr Matrix2d Identity() { return Matrix2d{}; }

    [[nodiscard]] static constexpr Matrix2d Translation(double tx, double ty) {
        return Matrix2d(1.0, 0.0, 0.0, 1.0, tx, ty);
    }

    [[nodiscard]] static Matrix2d Rotation(double radians) {
        const double c = std::cos(radians);
        const double s = std::sin(radians);
        return Matrix2d(c, -s, s, c, 0.0, 0.0);
    }

    [[nodiscard]] static constexpr Matrix2d Scale(double sx, double sy) {
        return Matrix2d(sx, 0.0, 0.0, sy, 0.0, 0.0);
    }

    [[nodiscard]] constexpr double M11() const noexcept { return m11_; }
    [[nodiscard]] constexpr double M12() const noexcept { return m12_; }
    [[nodiscard]] constexpr double M21() const noexcept { return m21_; }
    [[nodiscard]] constexpr double M22() const noexcept { return m22_; }
    [[nodiscard]] constexpr double Tx() const noexcept { return tx_; }
    [[nodiscard]] constexpr double Ty() const noexcept { return ty_; }

    [[nodiscard]] Vec2 Apply(const Vec2& p) const noexcept {
        return Vec2{Combine(Combine(m11_ * p.x, m12_ * p.y), tx_),
                    Combine(Combine(m21_ * p.x, m22_ * p.y), ty_)};
    }

    [[nodiscard]] Vec2 ApplyVector(const Vec2& v) const noexcept {
        return Vec2{m11_ * v.x + m12_ * v.y, m21_ * v.x + m22_ * v.y};
    }

    [[nodiscard]] Vec3 Apply(const Vec3& p) const noexcept {
        const Vec2 out = Apply(Vec2{p.x, p.y});
        return Vec3{out.x, out.y, p.z};
    }

    [[nodiscard]] Vec3 ApplyVector(const Vec3& v) const noexcept {
        const Vec2 out = ApplyVector(Vec2{v.x, v.y});
        return Vec3{out.x, out.y, v.z};
    }

    [[nodiscard]] double AverageScale() const noexcept {
        return (XAxisScale() + YAxisScale()) * 0.5;
    }

    [[nodiscard]] double XAxisScale() const noexcept { return std::hypot(m11_, m21_); }

    [[nodiscard]] double YAxisScale() const noexcept { return std::hypot(m12_, m22_); }

    [[nodiscard]] double RotationAngle() const noexcept { return std::atan2(m21_, m11_); }

    [[nodiscard]] bool IsMirrored() const noexcept { return m11_ * m22_ - m12_ * m21_ < 0.0; }

    [[nodiscard]] double Determinant() const noexcept { return m11_ * m22_ - m12_ * m21_; }

    [[nodiscard]] bool IsInvertible() const noexcept {
        const double det = Determinant();
        return std::isfinite(det) && det != 0.0;
    }

    [[nodiscard]] std::optional<Matrix2d> Inverse() const noexcept {
        if (!IsInvertible()) return std::nullopt;
        const double det = Determinant();
        if (!std::isfinite(det)) return std::nullopt;
        const double i11 = m22_ / det;
        const double i12 = -m12_ / det;
        const double i21 = -m21_ / det;
        const double i22 = m11_ / det;

        const double itx = -(i11 * tx_ + i12 * ty_);
        const double ity = -(i21 * tx_ + i22 * ty_);
        Matrix2d out(i11, i12, i21, i22, itx, ity);

        if (!std::isfinite(out.M11()) || !std::isfinite(out.M12()) ||
            !std::isfinite(out.M21()) || !std::isfinite(out.M22()) ||
            !std::isfinite(out.Tx()) || !std::isfinite(out.Ty()))
            return std::nullopt;
        return out;
    }

    [[nodiscard]] friend Matrix2d operator*(const Matrix2d& a, const Matrix2d& b) noexcept {
        return Matrix2d(a.m11_ * b.m11_ + a.m12_ * b.m21_,
                        a.m11_ * b.m12_ + a.m12_ * b.m22_,
                        a.m21_ * b.m11_ + a.m22_ * b.m21_,
                        a.m21_ * b.m12_ + a.m22_ * b.m22_,
                        a.m11_ * b.tx_ + a.m12_ * b.ty_ + a.tx_,
                        a.m21_ * b.tx_ + a.m22_ * b.ty_ + a.ty_);
    }

    friend bool operator==(const Matrix2d&, const Matrix2d&) = default;

private:

    [[nodiscard]] static double Combine(double a, double b) noexcept {
        const bool a_zero = (a == 0.0) && !std::signbit(a);
        const bool b_zero = (b == 0.0) && !std::signbit(b);
        if (a_zero) return b;
        if (b_zero) return a;
        return a + b;
    }

    double m11_ = 1.0;
    double m12_ = 0.0;
    double m21_ = 0.0;
    double m22_ = 1.0;
    double tx_ = 0.0;
    double ty_ = 0.0;
};

}
