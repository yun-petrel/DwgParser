#include "dwg/core/format/acis_sab.hpp"

#include <cmath>
#include <cstring>

namespace dwg::core::format {
namespace {

constexpr std::uint8_t kTagGeom = 0x13;
constexpr std::uint8_t kTagName = 0x0D;
constexpr std::uint8_t kTagEnd = 0x11;
constexpr std::uint8_t kTagTransform = 0x0D;

double ReadLittleDouble(const std::uint8_t* p) noexcept {
    std::uint64_t bits = 0;
    for (int i = 0; i < 8; ++i) bits |= static_cast<std::uint64_t>(p[i]) << (8 * i);
    double v = 0.0;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

struct SabXform {
    double m[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    double t[3] = {0, 0, 0};
    bool valid = false;
};

bool TryReadTransformAt(const std::span<const std::uint8_t>& d, std::size_t body_start,
                        SabXform& xf) {
    std::size_t end = body_start;
    while (end < d.size() && d[end] != kTagEnd) ++end;
    if (end >= d.size()) return false;

    std::vector<double> vals;
    std::size_t k = body_start;

    while (k < end && d[k] != 0x14 && d[k] != kTagGeom) ++k;
    while (k < end) {
        if ((d[k] == 0x14 || d[k] == kTagGeom) && k + 1 + 24 <= end) {
            vals.push_back(ReadLittleDouble(&d[k + 1]));
            vals.push_back(ReadLittleDouble(&d[k + 9]));
            vals.push_back(ReadLittleDouble(&d[k + 17]));
            k += 1 + 24;
        } else {
            break;
        }
    }
    if (vals.size() == 12) {
        for (int i = 0; i < 9; ++i) xf.m[i] = vals[static_cast<std::size_t>(i)];
        for (int i = 0; i < 3; ++i) xf.t[i] = vals[static_cast<std::size_t>(9 + i)];
    } else if (vals.size() == 16) {
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) xf.m[r * 3 + c] = vals[static_cast<std::size_t>(r * 4 + c)];
        for (int r = 0; r < 3; ++r) xf.t[r] = vals[static_cast<std::size_t>(r * 4 + 3)];
    } else {
        return false;
    }
    for (double v : vals)
        if (!std::isfinite(v)) return false;
    xf.valid = true;
    return true;
}

bool TryReadPointAt(const std::span<const std::uint8_t>& d, const std::size_t body_start,
                    Vec3& v) {
    std::size_t end = body_start;
    while (end < d.size() && d[end] != kTagEnd) ++end;
    if (end >= d.size()) return false;

    std::ptrdiff_t g = -1;
    for (std::size_t k = body_start; k < end; ++k) {
        if (d[k] == kTagGeom) {
            if (g >= 0) return false;
            g = static_cast<std::ptrdiff_t>(k);
        }
    }
    if (g < 0) return false;
    if (static_cast<std::size_t>(g) + 1 + 24 != end) return false;

    const double x = ReadLittleDouble(&d[static_cast<std::size_t>(g) + 1]);
    const double y = ReadLittleDouble(&d[static_cast<std::size_t>(g) + 9]);
    const double z = ReadLittleDouble(&d[static_cast<std::size_t>(g) + 17]);
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;

    v = Vec3{x, y, z};
    return true;
}

}

bool AcisSab::TryReadVertices(const std::span<const std::uint8_t> d,
                              std::vector<Vec3>& vertices, bool* wcs) {
    vertices.clear();
    if (wcs != nullptr) *wcs = false;
    if (d.size() < 15 + 16) return false;

    try {
        std::vector<Vec3> list;
        SabXform xf;

        {
            static constexpr char kName[] = "transform";
            for (std::size_t k = 0; k + sizeof(kName) - 1 + 2 <= d.size(); ++k) {
                if (d[k] != 0x0D || d[k + 1] != sizeof(kName) - 1) continue;
                bool same = true;
                for (std::size_t j = 0; j + 1 < sizeof(kName); ++j)
                    if (d[k + 2 + j] != static_cast<std::uint8_t>(kName[j])) { same = false; break; }
                if (!same) continue;
                if (TryReadTransformAt(d, k + 2 + sizeof(kName) - 1, xf)) break;
            }
        }
        std::size_t i = 0;
        while (i + 2 < d.size()) {
            if (d[i] != kTagName) {
                ++i;
                continue;
            }
            const std::size_t len = d[i + 1];
            const std::size_t name_start = i + 2;
            if (name_start + len > d.size()) break;
            const bool is_point =
                len == 5 && d[name_start] == 'p' && d[name_start + 1] == 'o' &&
                d[name_start + 2] == 'i' && d[name_start + 3] == 'n' && d[name_start + 4] == 't';
            const bool is_transform =
                len == 9 && d[name_start] == 't' && d[name_start + 1] == 'r' &&
                d[name_start + 2] == 'a' && d[name_start + 3] == 'n' &&
                d[name_start + 4] == 's' && d[name_start + 5] == 'f' &&
                d[name_start + 6] == 'o' && d[name_start + 7] == 'r' &&
                d[name_start + 8] == 'm';
            if (is_point) {
                Vec3 v;
                if (TryReadPointAt(d, name_start + len, v)) list.push_back(v);

            } else if (is_transform && !xf.valid) {
                (void)TryReadTransformAt(d, name_start + len, xf);
            }
            i = name_start + len;
        }

        if (list.empty()) return false;
        if (xf.valid) {

            for (auto& p : list) {
                const double x = xf.m[0] * p.x + xf.m[1] * p.y + xf.m[2] * p.z + xf.t[0];
                const double y = xf.m[3] * p.x + xf.m[4] * p.y + xf.m[5] * p.z + xf.t[1];
                const double z = xf.m[6] * p.x + xf.m[7] * p.y + xf.m[8] * p.z + xf.t[2];
                if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
                p = Vec3{x, y, z};
            }
        }

        if (wcs != nullptr) *wcs = true;
        vertices = std::move(list);
        return true;
    } catch (const std::exception&) {
        vertices.clear();
        return false;
    }
}

}
