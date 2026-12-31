#include "dwg/api/database.hpp"

#include "database_impl.hpp"
#include "database_projection.hpp"
#include "dim_block_text.hpp"
#include "dwg/api/svg_export.hpp"
#include "utf8_path.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <type_traits>

#include "dwg/core/document.hpp"
#include "dwg/core/format/summary_info.hpp"
#include "dwg/core/model/entities/mtext.hpp"
#include "dwg/core/model/entities/object_style_records.hpp"
#include "dwg/core/model/entities/object_records.hpp"
#include "dwg/core/model/entities/spline.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"
#include "dwg/core/model/entities/text.hpp"
#include "dwg/rendering/aci_palette.hpp"
#include "dwg/rendering/lineweight.hpp"

#include <unordered_set>
#include <unordered_map>

namespace dwg::api {

std::string_view ResultName(Result r) noexcept {
    switch (r) {
        case Result::kOk: return "Ok";
        case Result::kFileNotFound: return "FileNotFound";
        case Result::kReadFailed: return "ReadFailed";
        case Result::kBadFormat: return "BadFormat";
        case Result::kVersionNotSupported: return "VersionNotSupported";
    }
    return "Unknown";
}

CompanionStyleNames CollectCompanionStyleNames(
    const std::vector<std::unique_ptr<dwg::core::Entity>>& companions) {
    CompanionStyleNames out;
    std::unordered_map<std::uint64_t, const dwg::core::DictionaryObject*> dicts;
    std::unordered_map<std::uint64_t, const dwg::core::DictionaryWdfltObject*> wdflts;
    for (const auto& c : companions) {
        if (!c) continue;
        if (const auto* mat = dynamic_cast<const dwg::core::MaterialObject*>(c.get())) {
            if (!mat->Name().empty()) out.materials.emplace(mat->HandleId(), mat->Name());
        } else if (const auto* ts = dynamic_cast<const dwg::core::TableStyleObject*>(c.get())) {
            if (!ts->Name().empty()) out.table_styles.emplace(ts->HandleId(), ts->Name());
        } else if (const auto* mls =
                       dynamic_cast<const dwg::core::MLeaderStyleObject*>(c.get())) {
            if (!mls->Description().empty())
                out.mleader_styles.emplace(mls->HandleId(), mls->Description());
        } else if (const auto* d = dynamic_cast<const dwg::core::DictionaryObject*>(c.get())) {
            if (!d->EntriesCaptured() || d->Keys().size() != d->ItemHandles().size()) continue;
            dicts.emplace(d->HandleId(), d);
        } else if (const auto* dw =
                       dynamic_cast<const dwg::core::DictionaryWdfltObject*>(c.get())) {

            if (!dw->EntriesCaptured() || dw->EntryNames().size() != dw->ItemHandles().size())
                continue;
            wdflts.emplace(dw->HandleId(), dw);
        }
    }

    const dwg::core::DictionaryObject* root = nullptr;
    for (const auto& entry : dicts) {
        for (const auto& key : entry.second->Keys()) {
            if (key == "ACAD_PLOTSTYLENAME" || key == "ACAD_VISUALSTYLE") {
                root = entry.second;
                break;
            }
        }
        if (root != nullptr) break;
    }
    const auto collect = [&](const char* subkey, StyleNameMap& target, bool overwrite) {
        if (root == nullptr) return;
        for (std::size_t i = 0; i < root->Keys().size(); ++i) {
            if (root->Keys()[i] != subkey) continue;
            const std::uint64_t sub_handle = root->ItemHandles()[i];
            const auto dit = dicts.find(sub_handle);
            const auto wit = wdflts.find(sub_handle);
            const std::vector<std::string>* names = nullptr;
            const std::vector<std::uint64_t>* items = nullptr;
            if (dit != dicts.end()) {
                names = &dit->second->Keys();
                items = &dit->second->ItemHandles();
            } else if (wit != wdflts.end()) {
                names = &wit->second->EntryNames();
                items = &wit->second->ItemHandles();
            } else {
                return;
            }
            for (std::size_t j = 0; j < names->size() && j < items->size(); ++j) {
                const std::uint64_t item = (*items)[j];
                if (item == 0 || (*names)[j].empty()) continue;
                if (overwrite) target[item] = (*names)[j];
                else target.emplace(item, (*names)[j]);
            }
            return;
        }
    };

    collect("ACAD_PLOTSTYLENAME", out.plot_styles, false);
    collect("ACAD_VISUALSTYLE", out.visual_styles, false);
    collect("ACAD_MATERIAL", out.materials, false);
    collect("ACAD_TABLESTYLE", out.table_styles, true);
    collect("ACAD_MLEADERSTYLE", out.mleader_styles, true);
    return out;
}

namespace {

bool ReplaceDictionaryKeyForHandle(dwg::core::Document& document, std::uint64_t handle,
                                   const std::string& new_name) {
    if (handle == 0 || new_name.empty()) return false;
    bool changed = false;
    for (const auto& obj : document.CompanionObjects()) {
        if (!obj) continue;
        if (auto* dict = dynamic_cast<dwg::core::DictionaryObject*>(obj.get())) {
            auto keys = dict->Keys();
            const auto& items = dict->ItemHandles();
            bool hit = false;
            for (std::size_t i = 0; i < keys.size() && i < items.size(); ++i) {
                if (items[i] == handle && !keys[i].empty()) {
                    keys[i] = new_name;
                    hit = true;
                }
            }
            if (hit) {
                dict->SetKeys(std::move(keys));
                dict->MarkModelEdited();
                changed = true;
            }
        } else if (auto* wdflt =
                       dynamic_cast<dwg::core::DictionaryWdfltObject*>(obj.get())) {
            auto names = wdflt->EntryNames();
            const auto& items = wdflt->ItemHandles();
            bool hit = false;
            for (std::size_t i = 0; i < names.size() && i < items.size(); ++i) {
                if (items[i] == handle && !names[i].empty()) {
                    names[i] = new_name;
                    hit = true;
                }
            }
            if (hit) {
                wdflt->SetEntryNames(std::move(names));
                wdflt->MarkModelEdited();
                changed = true;
            }
        }
    }
    return changed;
}

struct ModelDocViewStyleNames {
    StyleNameMap section_view_styles;
    StyleNameMap detail_view_styles;
};

ModelDocViewStyleNames CollectModelDocViewStyleNames(
    const std::vector<std::unique_ptr<dwg::core::Entity>>& companions) {
    ModelDocViewStyleNames out;
    std::unordered_map<std::uint64_t, const dwg::core::DictionaryObject*> dicts;
    for (const auto& c : companions) {
        if (!c) continue;
        if (const auto* d = dynamic_cast<const dwg::core::DictionaryObject*>(c.get())) {
            if (!d->EntriesCaptured() || d->Keys().size() != d->ItemHandles().size()) continue;
            dicts.emplace(d->HandleId(), d);
        }
    }
    const dwg::core::DictionaryObject* root = nullptr;
    for (const auto& entry : dicts) {
        for (const auto& key : entry.second->Keys()) {
            if (key == "ACAD_PLOTSTYLENAME" || key == "ACAD_VISUALSTYLE") {
                root = entry.second;
                break;
            }
        }
        if (root != nullptr) break;
    }
    if (root == nullptr) return out;
    const auto collect = [&](const char* subkey, StyleNameMap& target) {
        for (std::size_t i = 0; i < root->Keys().size(); ++i) {
            if (root->Keys()[i] != subkey) continue;
            const auto dit = dicts.find(root->ItemHandles()[i]);
            if (dit == dicts.end()) return;
            const auto* sub = dit->second;
            for (std::size_t j = 0; j < sub->Keys().size() && j < sub->ItemHandles().size();
                 ++j) {
                const std::uint64_t item = sub->ItemHandles()[j];
                if (item == 0 || sub->Keys()[j].empty()) continue;
                target[item] = sub->Keys()[j];
            }
            return;
        }
    };
    collect("ACAD_SECTIONVIEWSTYLE", out.section_view_styles);
    collect("ACAD_DETAILVIEWSTYLE", out.detail_view_styles);
    return out;
}

}

namespace {

bool SplineNurbsCanEvaluate(int degree, std::size_t ctrl_count, std::size_t knot_count) {
    return degree >= 1 && ctrl_count >= static_cast<std::size_t>(degree + 1) &&
           knot_count == ctrl_count + static_cast<std::size_t>(degree) + 1;
}

Point SplineDeBoor3(const std::vector<Point>& ctrl, const std::vector<double>& weights,
                    bool weighted, const std::vector<double>& knots, int degree, double t) {
    int k = degree;
    for (int i = degree; i < static_cast<int>(knots.size()) - degree - 1; ++i) {
        if (t >= knots[static_cast<std::size_t>(i)] &&
            t < knots[static_cast<std::size_t>(i + 1)]) {
            k = i;
            break;
        }
    }
    if (t >= knots[knots.size() - static_cast<std::size_t>(degree) - 1])
        k = static_cast<int>(knots.size()) - degree - 2;
    const int p = degree;
    std::vector<double> dx(static_cast<std::size_t>(p) + 1);
    std::vector<double> dy(static_cast<std::size_t>(p) + 1);
    std::vector<double> dz(static_cast<std::size_t>(p) + 1);
    std::vector<double> dw(static_cast<std::size_t>(p) + 1);
    for (int j = 0; j <= p; ++j) {
        const int idx = k - p + j;
        const double w = weighted ? weights[static_cast<std::size_t>(idx)] : 1.0;
        const Point& c = ctrl[static_cast<std::size_t>(idx)];
        dx[static_cast<std::size_t>(j)] = c.x * w;
        dy[static_cast<std::size_t>(j)] = c.y * w;
        dz[static_cast<std::size_t>(j)] = c.z * w;
        dw[static_cast<std::size_t>(j)] = w;
    }
    for (int r = 1; r <= p; ++r) {
        for (int j = p; j >= r; --j) {
            const int i = k - p + j;
            const double denom = knots[static_cast<std::size_t>(i + p - r + 1)] -
                                 knots[static_cast<std::size_t>(i)];
            const double alpha =
                denom > 0.0 ? (t - knots[static_cast<std::size_t>(i)]) / denom : 0.0;
            const auto jj = static_cast<std::size_t>(j);
            const auto jm1 = static_cast<std::size_t>(j - 1);
            dx[jj] = (1.0 - alpha) * dx[jm1] + alpha * dx[jj];
            dy[jj] = (1.0 - alpha) * dy[jm1] + alpha * dy[jj];
            dz[jj] = (1.0 - alpha) * dz[jm1] + alpha * dz[jj];
            dw[jj] = (1.0 - alpha) * dw[jm1] + alpha * dw[jj];
        }
    }
    const double w0 = dw[static_cast<std::size_t>(p)];
    if (weighted && std::fabs(w0) > 1e-12) {
        return Point{dx[static_cast<std::size_t>(p)] / w0,
                     dy[static_cast<std::size_t>(p)] / w0,
                     dz[static_cast<std::size_t>(p)] / w0};
    }
    return Point{dx[static_cast<std::size_t>(p)], dy[static_cast<std::size_t>(p)],
                 dz[static_cast<std::size_t>(p)]};
}

bool SplineTightBounds(const EntityInfo& e, Bounds* out) {
    if (out == nullptr || e.type != "Spline" || !e.spline_nurbs) return false;
    const auto& ctrl = e.vertices;
    const int degree = e.spline_degree;
    const auto& knots = e.spline_knots;
    if (!SplineNurbsCanEvaluate(degree, ctrl.size(), knots.size())) return false;
    const int m = static_cast<int>(knots.size()) - 1;
    const double u0 = knots[static_cast<std::size_t>(degree)];
    const double u1 = knots[static_cast<std::size_t>(m - degree)];
    if (!(u1 > u0) || !std::isfinite(u0) || !std::isfinite(u1)) return false;
    bool weighted = e.spline_rational && e.spline_weights.size() == ctrl.size();
    for (const double w : e.spline_weights)
        if (!std::isfinite(w) || w <= 0.0) weighted = false;
    const int spans = m - 2 * degree;
    if (spans < 1) return false;
    constexpr int kStepsPerSpan = 128;
    const int total = spans * kStepsPerSpan;
    Bounds b;
    for (int s = 0; s <= total; ++s) {
        const double t = u0 + (u1 - u0) * static_cast<double>(s) / total;
        const Point p = SplineDeBoor3(ctrl, e.spline_weights, weighted, knots, degree, t);
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) continue;
        if (!b.valid) {
            b.valid = true;
            b.min_x = b.max_x = p.x;
            b.min_y = b.max_y = p.y;
            b.min_z = b.max_z = p.z;
            continue;
        }
        b.min_x = std::min(b.min_x, p.x);
        b.max_x = std::max(b.max_x, p.x);
        b.min_y = std::min(b.min_y, p.y);
        b.max_y = std::max(b.max_y, p.y);
        b.min_z = std::min(b.min_z, p.z);
        b.max_z = std::max(b.max_z, p.z);
    }
    if (!b.valid) return false;
    *out = b;
    return true;
}

bool SplineFitEigen3(double a[3][3], double v[3][3]) {
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) v[i][j] = (i == j) ? 1.0 : 0.0;
    }
    for (int iter = 0; iter < 64; ++iter) {
        const double off = a[0][1] * a[0][1] + a[0][2] * a[0][2] + a[1][2] * a[1][2] +
                           a[1][0] * a[1][0] + a[2][0] * a[2][0] + a[2][1] * a[2][1];
        const double diag = a[0][0] * a[0][0] + a[1][1] * a[1][1] + a[2][2] * a[2][2];
        if (off <= 1e-30 * std::max(1.0, diag)) break;
        for (int p = 0; p < 3; ++p) {
            for (int q = p + 1; q < 3; ++q) {
                if (std::fabs(a[p][q]) <= 1e-300) continue;
                const double tau = (a[q][q] - a[p][p]) / (2.0 * a[p][q]);
                const double t = (tau >= 0.0 ? 1.0 : -1.0) /
                                 (std::fabs(tau) + std::sqrt(1.0 + tau * tau));
                const double c = 1.0 / std::sqrt(1.0 + t * t);
                const double s = t * c;
                for (int k = 0; k < 3; ++k) {
                    const double akp = a[k][p], akq = a[k][q];
                    a[k][p] = c * akp - s * akq;
                    a[k][q] = s * akp + c * akq;
                }
                for (int k = 0; k < 3; ++k) {
                    const double apk = a[p][k], aqk = a[q][k];
                    a[p][k] = c * apk - s * aqk;
                    a[q][k] = s * apk + c * aqk;
                }
                for (int k = 0; k < 3; ++k) {
                    const double vkp = v[k][p], vkq = v[k][q];
                    v[k][p] = c * vkp - s * vkq;
                    v[k][q] = s * vkp + c * vkq;
                }
            }
        }
    }
    return true;
}

bool SplineFitExtents(const EntityInfo& e, Bounds* out) {
    if (out == nullptr || e.type != "Spline" || e.spline_nurbs) return false;

    const auto& fit_pts = e.spline_fit_points;
    if (fit_pts.size() < 2 || fit_pts.size() > 256) return false;
    std::vector<dwg::core::Vec3> fit;
    fit.reserve(fit_pts.size());
    for (const auto& p : fit_pts) fit.push_back(dwg::core::Vec3{p.x, p.y, p.z});
    const auto to_vec = [](const Point& p) {
        return dwg::core::Vec3{p.x, p.y, p.z};
    };
    std::vector<dwg::core::Vec3> ctrl;
    std::vector<double> knots;
    if (!dwg::core::FitSplineCubicCurve(fit, to_vec(e.spline_begin_tangent),
                                        to_vec(e.spline_end_tangent), &ctrl, &knots)) {
        return false;
    }
    if (ctrl.size() < 4 || knots.size() != ctrl.size() + 4) return false;
    constexpr int kDegree = 3;
    const double u0 = knots[kDegree];
    const double u1 = knots[ctrl.size()];
    if (!std::isfinite(u0) || !std::isfinite(u1) || !(u1 > u0)) return false;
    std::vector<Point> ctrl_pts;
    ctrl_pts.reserve(ctrl.size());
    for (const auto& p : ctrl) ctrl_pts.push_back(Point{p.x, p.y, p.z});
    std::vector<Point> deriv_ctrl;
    deriv_ctrl.reserve(ctrl.size() - 1);
    for (std::size_t i = 0; i + 1 < ctrl.size(); ++i) {
        const double denom = knots[i + 4] - knots[i + 1];
        const double s = denom > 0.0 ? static_cast<double>(kDegree) / denom : 0.0;
        deriv_ctrl.push_back(Point{s * (ctrl[i + 1].x - ctrl[i].x),
                                   s * (ctrl[i + 1].y - ctrl[i].y),
                                   s * (ctrl[i + 1].z - ctrl[i].z)});
    }
    std::vector<double> deriv_knots(knots.begin() + 1, knots.end() - 1);
    constexpr int kMaxAttempts = 10;
    int sample_count = 9;
    for (int attempt = 0; attempt < kMaxAttempts; ++attempt) {
        std::vector<Point> pts(static_cast<std::size_t>(sample_count));
        std::vector<Point> ders(static_cast<std::size_t>(sample_count));
        double mean[3] = {0.0, 0.0, 0.0};
        for (int i = 0; i < sample_count; ++i) {
            const double t =
                u0 + (u1 - u0) * static_cast<double>(i) /
                         static_cast<double>(sample_count - 1);
            const Point p = SplineDeBoor3(ctrl_pts, {}, false, knots, kDegree, t);
            const Point d = SplineDeBoor3(deriv_ctrl, {}, false, deriv_knots,
                                          kDegree - 1, t);
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
                !std::isfinite(d.x) || !std::isfinite(d.y) || !std::isfinite(d.z)) {
                return false;
            }
            pts[static_cast<std::size_t>(i)] = p;
            ders[static_cast<std::size_t>(i)] = d;
            mean[0] += p.x;
            mean[1] += p.y;
            mean[2] += p.z;
        }
        for (double& m : mean) m /= static_cast<double>(sample_count);
        double cov[3][3] = {};
        for (const auto& p : pts) {
            const double dx = p.x - mean[0], dy = p.y - mean[1], dz = p.z - mean[2];
            cov[0][0] += dx * dx;
            cov[0][1] += dx * dy;
            cov[0][2] += dx * dz;
            cov[1][0] += dy * dx;
            cov[1][1] += dy * dy;
            cov[1][2] += dy * dz;
            cov[2][0] += dz * dx;
            cov[2][1] += dz * dy;
            cov[2][2] += dz * dz;
        }
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                cov[r][c] /= static_cast<double>(sample_count);
        double v[3][3];
        SplineFitEigen3(cov, v);
        int order[3] = {0, 1, 2};
        const double eig[3] = {cov[0][0], cov[1][1], cov[2][2]};
        std::stable_sort(order, order + 3, [&](int lhs, int rhs) {
            return eig[lhs] > eig[rhs];
        });
        double axes[3][3];
        for (int a = 0; a < 3; ++a)
            for (int k = 0; k < 3; ++k) axes[a][k] = v[k][order[a]];
        const double step = (u1 - u0) / static_cast<double>(sample_count - 1);
        double lo[3], hi[3];
        bool accept = true;
        for (int a = 0; a < 3; ++a) {
            const double* q = axes[a];
            int imin = 0, imax = 0;
            double proj_min = (pts[0].x - mean[0]) * q[0] + (pts[0].y - mean[1]) * q[1] +
                              (pts[0].z - mean[2]) * q[2];
            double proj_max = proj_min;
            for (int i = 1; i < sample_count; ++i) {
                const double pr = (pts[i].x - mean[0]) * q[0] +
                                  (pts[i].y - mean[1]) * q[1] +
                                  (pts[i].z - mean[2]) * q[2];
                if (pr < proj_min) {
                    proj_min = pr;
                    imin = i;
                }
                if (pr > proj_max) {
                    proj_max = pr;
                    imax = i;
                }
            }
            double a_lo = proj_min, a_hi = proj_max;
            if (imin != 0 && imin != sample_count - 1) {
                const double dv = ders[imin].x * q[0] + ders[imin].y * q[1] +
                                  ders[imin].z * q[2];
                a_lo -= 2.0 * step * std::fabs(dv);
            }
            if (imax != 0 && imax != sample_count - 1) {
                const double dv = ders[imax].x * q[0] + ders[imax].y * q[1] +
                                  ders[imax].z * q[2];
                a_hi += 2.0 * step * std::fabs(dv);
            }
            const double width = a_hi - a_lo;
            const double exp_lo = a_lo - 0.01 * width;
            const double exp_hi = a_hi + 0.01 * width;
            const double growth = (proj_min - exp_lo) + (exp_hi - proj_max);
            if (growth > 0.125 * (proj_max - proj_min) + 1e-12) accept = false;
            lo[a] = exp_lo;
            hi[a] = exp_hi;
        }
        if (!accept && attempt + 1 < kMaxAttempts) {
            sample_count = sample_count * 2 - 1;
            continue;
        }
        Bounds b;
        for (int mask = 0; mask < 8; ++mask) {
            const double s0 = (mask & 1) ? hi[0] : lo[0];
            const double s1 = (mask & 2) ? hi[1] : lo[1];
            const double s2 = (mask & 4) ? hi[2] : lo[2];
            const double x = mean[0] + s0 * axes[0][0] + s1 * axes[1][0] +
                             s2 * axes[2][0];
            const double y = mean[1] + s0 * axes[0][1] + s1 * axes[1][1] +
                             s2 * axes[2][1];
            const double z = mean[2] + s0 * axes[0][2] + s1 * axes[1][2] +
                             s2 * axes[2][2];
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
            if (!b.valid) {
                b.valid = true;
                b.min_x = b.max_x = x;
                b.min_y = b.max_y = y;
                b.min_z = b.max_z = z;
                continue;
            }
            b.min_x = std::min(b.min_x, x);
            b.max_x = std::max(b.max_x, x);
            b.min_y = std::min(b.min_y, y);
            b.max_y = std::max(b.max_y, y);
            b.min_z = std::min(b.min_z, z);
            b.max_z = std::max(b.max_z, z);
        }
        if (!b.valid) return false;
        *out = b;
        return true;
    }
    return false;
}

}

Bounds EntityInfo::Extents() const {
    Bounds b;
    auto add = [&b](const Point& p) {
        if (!b.valid) {
            b.valid = true;
            b.min_x = b.max_x = p.x;
            b.min_y = b.max_y = p.y;
            b.min_z = b.max_z = p.z;
            return;
        }
        b.min_x = std::min(b.min_x, p.x);
        b.min_y = std::min(b.min_y, p.y);
        b.min_z = std::min(b.min_z, p.z);
        b.max_x = std::max(b.max_x, p.x);
        b.max_y = std::max(b.max_y, p.y);
        b.max_z = std::max(b.max_z, p.z);
    };

    constexpr double kPi = 3.14159265358979323846;
    constexpr double kTwoPi = 6.28318530717958647692;
    if (type == "Ray" || type == "XLine") {

        return Bounds{};
    } else if (type == "Line") {
        add(start);
        add(end);
    } else if (type == "Circle") {

        add(Point{center.x - radius, center.y - radius, center.z});
        add(Point{center.x + radius, center.y + radius, center.z});
    } else if (type == "Arc") {

        if (radius > 0.0 && std::isfinite(radius)) {
            const auto at = [&](double ang) {
                return Point{center.x + radius * std::cos(ang),
                             center.y + radius * std::sin(ang), center.z};
            };
            add(at(start_angle));
            add(at(end_angle));
            double sweep = end_angle - start_angle;
            if (!std::isfinite(sweep)) sweep = 0.0;
            while (sweep < 0.0) sweep += kTwoPi;
            while (sweep >= kTwoPi) sweep -= kTwoPi;
            for (int q = 0; q < 4; ++q) {
                const double ang = q * (kPi * 0.5);
                double delta = ang - start_angle;
                if (!std::isfinite(delta)) continue;
                while (delta < 0.0) delta += kTwoPi;
                if (delta <= sweep) add(at(ang));
            }
        } else {
            add(center);
        }
    } else if (type == "Ellipse") {

        const double ax = start.x;
        const double ay = start.y;
        const double ratio =
            (axis_ratio > 0.0 && std::isfinite(axis_ratio)) ? axis_ratio : 1.0;
        const double bx = -ay * ratio;
        const double by = ax * ratio;
        const double rx = std::hypot(ax, bx);
        const double ry = std::hypot(ay, by);
        if (rx > 0.0 && std::isfinite(rx) && std::isfinite(ry)) {
            double t0 = start_angle;
            double t1 = end_angle;
            if (!std::isfinite(t0) || !std::isfinite(t1) || !(t1 > t0))
                t1 = t0 + kTwoPi;
            const double span = std::min(t1 - t0, kTwoPi * 2.0);
            if (!std::isfinite(span) || span < 0.0) {
                add(center);
            } else if (span >= kTwoPi - 1e-6) {
                add(Point{center.x - rx, center.y - ry, center.z});
                add(Point{center.x + rx, center.y + ry, center.z});
            } else {
                const auto at = [&](double t) {
                    const double ct = std::cos(t), st = std::sin(t);
                    return Point{center.x + ax * ct + bx * st,
                                 center.y + ay * ct + by * st, center.z};
                };
                add(at(t0));
                add(at(t0 + span));
                const auto add_extrema = [&](double alpha) {
                    const double k0 = std::ceil((t0 - alpha) / kPi - 1e-12);
                    const double k1 = std::floor((t0 + span - alpha) / kPi + 1e-12);
                    for (double k = k0; k <= k1 && k - k0 < 4.0; k += 1.0)
                        add(at(alpha + k * kPi));
                };
                add_extrema(std::atan2(bx, ax));
                add_extrema(std::atan2(by, ay));
            }
        } else {
            add(center);
        }
    } else if (type == "Table") {

        double w = 0.0;
        for (const double cw : table_col_widths) w += cw;
        double h = 0.0;
        for (const double rh : table_row_heights) h += rh;
        double ax = std::cos(rotation);
        double ay = std::sin(rotation);
        const double dir_len =
            std::hypot(table_horiz_direction.x, table_horiz_direction.y);
        if (dir_len > 1e-9) {
            ax = table_horiz_direction.x / dir_len;
            ay = table_horiz_direction.y / dir_len;
        }

        add(center);
        add(Point{center.x + w * ax, center.y + w * ay, center.z});
        add(Point{center.x + h * ay, center.y - h * ax, center.z});
        add(Point{center.x + w * ax + h * ay, center.y + w * ay - h * ax, center.z});
    } else if (type == "Tolerance") {

        add(center);
    } else if (type == "Point" || type == "Insert" || type == "MInsert" ||
               type == "Vertex2D" || type == "Vertex3D") {

        add(center);
    } else if (type == "LwPolyline" || type == "Polyline2D") {

        const std::size_t n = vertices.size();
        for (const auto& p : vertices) add(p);
        const std::size_t segments = (closed && n > 1) ? n : (n > 1 ? n - 1 : 0);
        for (std::size_t i = 0; i < segments; ++i) {
            const double bulge = i < bulges.size() ? bulges[i] : 0.0;
            if (!std::isfinite(bulge) || std::fabs(bulge) <= 1e-12) continue;
            const double theta = 4.0 * std::atan(bulge);
            if (!std::isfinite(theta) || std::fabs(theta) >= kTwoPi - 1e-12) continue;
            const Point& a = vertices[i];
            const Point& e = vertices[(i + 1) % n];
            const double dx = e.x - a.x, dy = e.y - a.y;
            const double d = std::hypot(dx, dy);
            if (!(d > 1e-12) || !std::isfinite(d)) continue;
            const double half = theta * 0.5;
            const double sin_half = std::sin(half);
            if (std::fabs(sin_half) <= 1e-15) continue;
            const double rad = std::fabs(d / (2.0 * sin_half));
            if (!(rad > 1e-12) || !std::isfinite(rad)) continue;
            const double nx = -dy / d, ny = dx / d;
            const double offset = d / (2.0 * std::tan(half));
            const double cx = (a.x + e.x) * 0.5 + nx * offset;
            const double cy = (a.y + e.y) * 0.5 + ny * offset;
            if (!std::isfinite(cx) || !std::isfinite(cy)) continue;
            const double start_ang = std::atan2(a.y - cy, a.x - cx);
            const double sweep = std::fabs(theta);
            for (int q = 0; q < 4; ++q) {
                const double ang = q * (kPi * 0.5);
                double delta = (theta > 0.0) ? (ang - start_ang) : (start_ang - ang);
                if (!std::isfinite(delta)) continue;
                delta = std::fmod(delta, kTwoPi);
                if (delta < 0.0) delta += kTwoPi;
                if (delta > kTwoPi - 1e-12) delta = 0.0;
                if (delta <= sweep + 1e-12) {
                    add(Point{cx + rad * std::cos(ang),
                              cy + rad * std::sin(ang), a.z});
                }
            }
        }
    } else if (type == "Spline") {

        if (spline_nurbs) {
            Bounds tight;
            if (SplineTightBounds(*this, &tight)) {
                const double pad_x = (tight.max_x - tight.min_x) * 0.01;
                const double pad_y = (tight.max_y - tight.min_y) * 0.01;
                const double pad_z = (tight.max_z - tight.min_z) * 0.01;
                b = tight;
                b.min_x -= pad_x;
                b.max_x += pad_x;
                b.min_y -= pad_y;
                b.max_y += pad_y;
                b.min_z -= pad_z;
                b.max_z += pad_z;
            } else if (!vertices.empty()) {
                for (const auto& p : vertices) add(p);
            }
        } else {
            Bounds fit_box;
            if (SplineFitExtents(*this, &fit_box)) {
                b = fit_box;
            } else if (!vertices.empty()) {
                for (const auto& p : vertices) add(p);
            } else {
                for (const auto& p : spline_fit_points) add(p);
            }
        }
    } else if (!vertices.empty()) {

        for (const auto& p : vertices) add(p);
        if (type == "Text" || type == "MText" || type == "Attrib" ||
            type == "AttDef" || type == "Viewport") add(center);
    } else if (type == "Shape") {

        add(center);
        if (height > 0.0 && std::isfinite(height)) {
            add(Point{center.x, center.y + height, center.z});
        }
    } else if (type == "Text" || type == "MText" || type == "Attrib" ||
               type == "AttDef" || type == "Viewport") {

        add(center);
        if (type != "Viewport" && height > 0.0 && std::isfinite(height)) {
            add(Point{center.x, center.y + height, center.z});
        }
        if (type == "Viewport" && width > 0.0 && height > 0.0) {
            add(Point{center.x + width / 2.0, center.y + height / 2.0, center.z});
            add(Point{center.x - width / 2.0, center.y - height / 2.0, center.z});
        }
    }
    return b;
}

Database::Database(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Database::~Database() = default;

Result Database::TryOpen(const std::string& path, std::unique_ptr<Database>& out) noexcept {
    out.reset();

    try {
        if (!std::filesystem::exists(path_io::Utf8Path(path))) return Result::kFileNotFound;
    } catch (const std::exception&) {
        return Result::kReadFailed;
    }
    try {
        auto impl = std::make_unique<Impl>();
        impl->document = dwg::core::Document::Load(path);

        const auto& items = impl->document.DiagnosticList().Items();
        if (!items.empty() &&
            items.front().message.find("不可读") != std::string::npos) {
            return Result::kReadFailed;
        }
        if (impl->document.Version() == dwg::core::DwgVersion::kUnknown) {
            return Result::kBadFormat;
        }
        if (!impl->document.IsSupportedVersion()) {

            return Result::kVersionNotSupported;
        }
        out = std::unique_ptr<Database>(new Database(std::move(impl)));
        return Result::kOk;
    } catch (const std::exception&) {

        out.reset();
        return Result::kReadFailed;
    } catch (...) {

        out.reset();
        return Result::kReadFailed;
    }
}

std::unique_ptr<Database> Database::Open(const std::string& path) {
    std::unique_ptr<Database> db;
    const Result rc = TryOpen(path, db);
    if (rc == Result::kFileNotFound) throw std::runtime_error("DWG 文件不存在: " + path);
    if (rc == Result::kReadFailed) throw std::runtime_error("DWG 文件读失败: " + path);

    if (rc == Result::kBadFormat) throw std::runtime_error("DWG 文件格式不可识别: " + path);
    if (rc == Result::kVersionNotSupported)
        throw std::runtime_error("DWG 文件版本不支持: " + path);
    if (db == nullptr) throw std::runtime_error("DWG 文件打开失败（无具名态）: " + path);
    return db;
}

const std::string& Database::FilePath() const noexcept { return impl_->document.Name(); }
std::uint64_t Database::FileSize() const noexcept { return impl_->document.FileSize(); }

DwgVersion Database::Version() const noexcept {
    return static_cast<DwgVersion>(static_cast<std::uint16_t>(impl_->document.Version()));
}

std::string Database::VersionName() const { return std::string(impl_->document.VersionName()); }

bool Database::IsSupportedVersion() const noexcept { return impl_->document.IsSupportedVersion(); }

std::vector<std::string> Database::Diagnostics() const {

    const auto& items = impl_->document.DiagnosticList().Items();
    std::vector<std::string> lines;
    lines.reserve(items.size());
    for (const auto& d : items) {
        std::string line;
        if (d.file_offset) line = "@0x" + std::to_string(*d.file_offset) + " ";
        line += d.message;
        lines.push_back(std::move(line));
    }
    return lines;
}

std::vector<Database::DiagnosticEntry> Database::DiagnosticEntries() const {

    std::vector<DiagnosticEntry> out;
    for (const auto& d : impl_->document.DiagnosticList().Items()) {
        std::string line;
        if (d.file_offset) line = "@0x" + std::to_string(*d.file_offset) + " ";
        line += d.message;
        DiagnosticLevel level = DiagnosticLevel::kError;
        if (d.severity == dwg::core::DiagnosticSeverity::kInfo)
            level = DiagnosticLevel::kInfo;
        else if (d.severity == dwg::core::DiagnosticSeverity::kWarning)
            level = DiagnosticLevel::kWarning;
        out.push_back(DiagnosticEntry{level, std::move(line)});
    }
    return out;
}

Database::DiagnosticCounts Database::DiagnosticSummary() const {
    DiagnosticCounts counts;
    for (const auto& d : impl_->document.DiagnosticList().Items()) {
        if (d.severity == dwg::core::DiagnosticSeverity::kInfo)
            ++counts.infos;
        else if (d.severity == dwg::core::DiagnosticSeverity::kWarning)
            ++counts.warnings;
        else
            ++counts.errors;
    }
    return counts;
}

void AttachVertexFrames(std::vector<EntityInfo>& entities) {
    if (entities.empty()) return;
    std::unordered_map<std::uint64_t, std::vector<Point>> children;
    std::unordered_map<std::uint64_t, std::vector<double>> vertex_bulges;
    for (const auto& e : entities) {
        if (e.type == "Vertex2D" || e.type == "Vertex3D")
            children[e.owner_handle].push_back(e.center);
        if (e.type == "Vertex2D" && !e.bulges.empty())
            vertex_bulges[e.owner_handle].push_back(e.bulges.front());
    }
    if (children.empty()) return;
    for (auto& e : entities) {
        if (e.type != "Polyline2D" && e.type != "Polyline3D") continue;
        if (!e.vertices.empty()) continue;
        const auto it = children.find(e.handle);
        if (it != children.end()) e.vertices = it->second;
        if (e.type == "Polyline2D" && e.bulges.empty()) {
            const auto bit = vertex_bulges.find(e.handle);
            if (bit != vertex_bulges.end() && bit->second.size() == e.vertices.size())
                e.bulges = bit->second;
        }
    }
}

bool CountsForClipFrame(const std::string& t) {
    return t == "Line" || t == "Circle" || t == "Arc" || t == "Point" ||
           t == "LwPolyline" || t == "Polyline2D" || t == "Polyline3D" ||
           t == "Spline" || t == "Leader" || t == "Mline" || t == "Hatch" ||
           t == "Solid" || t == "Trace" || t == "3dFace" || t == "Text" ||
           t == "MText" || t == "Attrib" || t == "Ellipse" || t == "Table" ||
           t == "Insert" || t == "MInsert" || t == "Dimension" ||
           t == "Tolerance" || t == "MLeader" || t == "Shape";
}

bool ClipSlab(double p, double d, double lo, double hi, double& t0, double& t1) {
    if (std::abs(d) < 1e-12) return p >= lo && p <= hi;
    double a = (lo - p) / d;
    double b = (hi - p) / d;
    if (a > b) std::swap(a, b);
    t0 = std::max(t0, a);
    t1 = std::min(t1, b);
    return t0 <= t1;
}

void ClipInfiniteLines(std::vector<EntityInfo>& entities,
                       const std::vector<BlockHeaderInfo>& blocks) {

    std::unordered_set<std::uint64_t> non_model_owners;
    for (const auto& b : blocks) {
        const bool model_root = b.name.rfind("*Model_Space", 0) == 0;
        if (!model_root) non_model_owners.insert(b.handle);
    }
    Bounds frame;
    for (const auto& e : entities) {
        if (e.type == "Ray" || e.type == "XLine") continue;
        if (!CountsForClipFrame(e.type)) continue;
        if (e.is_erased) continue;
        if (e.owner_handle != 0 && non_model_owners.count(e.owner_handle) != 0) continue;
        const Bounds b = e.Extents();
        if (!b.valid) continue;
        if (!frame.valid) {
            frame = b;
            continue;
        }
        frame.min_x = std::min(frame.min_x, b.min_x);
        frame.min_y = std::min(frame.min_y, b.min_y);
        frame.min_z = std::min(frame.min_z, b.min_z);
        frame.max_x = std::max(frame.max_x, b.max_x);
        frame.max_y = std::max(frame.max_y, b.max_y);
        frame.max_z = std::max(frame.max_z, b.max_z);
    }

    bool clip_frame = frame.valid && frame.max_x > frame.min_x && frame.max_y > frame.min_y;

    for (auto& e : entities) {
        if (e.type != "Ray" && e.type != "XLine") continue;
        if (!clip_frame) {
            e.start = e.center;
            e.end = e.center;
            continue;
        }
        double dx = e.end.x - e.start.x;
        double dy = e.end.y - e.start.y;
        const double len = std::sqrt(dx * dx + dy * dy);
        if (!(len > 0.0)) continue;
        dx /= len;
        dy /= len;
        const double inf = std::numeric_limits<double>::infinity();
        double t0 = e.type == "Ray" ? 0.0 : -inf;
        double t1 = inf;
        if (!ClipSlab(e.center.x, dx, frame.min_x, frame.max_x, t0, t1) ||
            !ClipSlab(e.center.y, dy, frame.min_y, frame.max_y, t0, t1) || !(t1 > t0)) {
            e.start = e.center;
            e.end = e.center;
            continue;
        }
        e.start = Point{e.center.x + dx * t0, e.center.y + dy * t0, e.center.z};
        e.end = Point{e.center.x + dx * t1, e.center.y + dy * t1, e.center.z};
    }
}

const std::vector<EntityInfo>& Database::Entities() const {
    if (impl_->entities_projected) return impl_->entities;

    impl_->entities.clear();
    impl_->entities.reserve(impl_->document.EntityCount());

    LayerIndex layers;
    LtypeIndex ltypes;
    StyleIndex styles;
    DimStyleIndex dim_styles;
    MLineStyleIndex mline_styles;
    TableIndexCollector index(layers, ltypes, styles, dim_styles, mline_styles);
    for (const auto& t : impl_->document.TableObjects()) {
        if (t) t->Accept(index);
    }

    const auto& hv = impl_->document.HeaderVars();
    const double global_scale = (hv.ltscale > 0.0 ? hv.ltscale : 1.0) *
                                (hv.celtscale > 0.0 ? hv.celtscale : 1.0);

    std::unordered_map<std::uint64_t, double> mleader_style_arrows;
    for (const auto& c : impl_->document.CompanionObjects()) {
        if (!c) continue;
        if (const auto* style = dynamic_cast<const dwg::core::MLeaderStyleObject*>(c.get()))
            mleader_style_arrows.emplace(style->HandleId(), style->ArrowHeadSize());
    }

    std::unordered_map<std::uint64_t, std::string> block_names;
    std::uint64_t model_space_handle = 0;
    std::uint64_t paper_space_handle = 0;
    const dwg::core::SymbolTableControlObject* block_control = nullptr;
    for (const auto& t : impl_->document.TableObjects()) {
        if (!t) continue;
        if (const auto* header = dynamic_cast<const dwg::core::BlockHeaderObject*>(t.get())) {
            block_names.emplace(header->HandleId(), header->Name());
            continue;
        }
        if (const auto* ctl = dynamic_cast<const dwg::core::SymbolTableControlObject*>(t.get());
            ctl != nullptr && ctl->Kind() == dwg::core::SymbolTableKind::kBlock)
            block_control = ctl;
    }

    if (block_control != nullptr && block_control->ExtraRefs().size() >= 2) {
        model_space_handle = block_control->ExtraRefs()[0];
        paper_space_handle = block_control->ExtraRefs()[1];
    } else {
        for (const auto& [handle, name] : block_names) {
            if (model_space_handle == 0 && name == "*Model_Space") model_space_handle = handle;
            if (paper_space_handle == 0 && name == "*Paper_Space") paper_space_handle = handle;
        }
    }
    const CompanionStyleNames companion_names =
        CollectCompanionStyleNames(impl_->document.CompanionObjects());
    std::uint64_t material_global_handle = 0;
    std::uint64_t material_by_block_handle = 0;
    for (const auto& [handle, name] : companion_names.materials) {
        if (name == "ByBlock") material_by_block_handle = handle;
        if (name == "Global") material_global_handle = handle;
    }
    EntityInfoBuilder builder(layers, ltypes, styles, dim_styles, mline_styles,
                              companion_names, global_scale, mleader_style_arrows, block_names,
                              model_space_handle, paper_space_handle, hv.dimstyle_handle,
                              material_global_handle, material_by_block_handle);
    for (const auto& e : impl_->document.Entities()) {
        if (!e) continue;
        impl_->entities.push_back(builder.Build(*e));
    }

    {
        std::unordered_set<std::uint64_t> live;
        std::unordered_set<std::uint64_t> decoded_headers;
        for (const auto& t : impl_->document.TableObjects()) {
            if (!t) continue;
            if (const auto* header = dynamic_cast<const dwg::core::BlockHeaderObject*>(t.get())) {
                decoded_headers.insert(header->HandleId());
                continue;
            }
            if (const auto* control =
                    dynamic_cast<const dwg::core::SymbolTableControlObject*>(t.get())) {
                if (control->Kind() != dwg::core::SymbolTableKind::kBlock) continue;
                for (const auto h : control->Entries())
                    if (h != 0) live.insert(h);
                for (const auto h : control->ExtraRefs())
                    if (h != 0) live.insert(h);
            }
        }

        std::unordered_set<std::uint64_t> referenced;
        for (const auto& info : impl_->entities) {
            if (info.block_handle != 0 &&
                (info.type == "Insert" || info.type == "MInsert"))
                referenced.insert(info.block_handle);
            if (info.dim_block_handle != 0) referenced.insert(info.dim_block_handle);
        }
        for (const auto h : referenced) live.insert(h);

        for (const auto& t : impl_->document.TableObjects()) {
            if (!t) continue;
            const auto* header = dynamic_cast<const dwg::core::BlockHeaderObject*>(t.get());
            if (!header) continue;
            if (header->Anonymous() && header->Name() == "*D" &&
                referenced.count(header->HandleId()) == 0)
                live.erase(header->HandleId());
        }
        for (auto& info : impl_->entities) {
            info.is_erased = info.ent_mode == 0 && info.owner_handle != 0 &&
                             live.count(info.owner_handle) == 0 &&
                             decoded_headers.count(info.owner_handle) != 0;
        }
    }

    FillAngularDimBlockTexts(impl_->entities, BlockHeaders());

    AttachVertexFrames(impl_->entities);

    ClipInfiniteLines(impl_->entities, BlockHeaders());

    impl_->entities_projected = true;
    return impl_->entities;
}

std::size_t Database::EntityCount() const { return impl_->document.EntityCount(); }

std::optional<EntityInfo> Database::FindEntity(std::uint64_t handle) const {
    for (const auto& e : Entities())
        if (e.handle == handle) return e;
    return std::nullopt;
}

namespace {

[[nodiscard]] bool EntityBelongsToModelSpace(
    const EntityInfo& e,
    const std::unordered_map<std::uint64_t, std::uint64_t>& owner_of,
    const std::unordered_set<std::uint64_t>& model_roots,
    const std::unordered_set<std::uint64_t>& non_model_roots) {
    std::uint64_t cur = e.owner_handle;
    for (int depth = 0; cur != 0 && depth < 64; ++depth) {
        if (model_roots.count(cur) != 0) return true;
        if (non_model_roots.count(cur) != 0) return false;
        const auto it = owner_of.find(cur);
        if (it == owner_of.end() || it->second == cur) return true;
        cur = it->second;
    }
    return true;
}

}

Bounds Database::Extents() const {
    const auto& entities = Entities();
    std::unordered_map<std::uint64_t, std::uint64_t> owner_of;
    owner_of.reserve(entities.size());
    for (const auto& e : entities) owner_of.emplace(e.handle, e.owner_handle);
    std::unordered_set<std::uint64_t> model_roots;
    std::unordered_set<std::uint64_t> non_model_roots;
    for (const auto& b : BlockHeaders()) {
        if (b.handle == 0) continue;
        if (b.name.rfind("*Model_Space", 0) == 0)
            model_roots.insert(b.handle);
        else
            non_model_roots.insert(b.handle);
    }
    Bounds box;
    for (const auto& e : entities) {
        if (e.is_erased) continue;
        if (!EntityBelongsToModelSpace(e, owner_of, model_roots, non_model_roots))
            continue;
        const Bounds b = e.Extents();
        if (!b.valid) continue;
        if (!box.valid) {
            box = b;
            continue;
        }
        box.min_x = std::min(box.min_x, b.min_x);
        box.min_y = std::min(box.min_y, b.min_y);
        box.min_z = std::min(box.min_z, b.min_z);
        box.max_x = std::max(box.max_x, b.max_x);
        box.max_y = std::max(box.max_y, b.max_y);
        box.max_z = std::max(box.max_z, b.max_z);
    }
    return box;
}

const std::vector<Database::FrameInfo>& Database::Frames() const {
    if (impl_->frames_projected) return impl_->frames;
    impl_->frames.clear();
    for (const auto& f : impl_->document.Frames()) {
        impl_->frames.push_back(FrameInfo{f.handle, f.type_code, f.body_start, f.size_bytes,
                                          f.from_rescan, std::string(FrameOutcomeName(f.outcome)),
                                          f.reason});
    }
    impl_->frames_projected = true;
    return impl_->frames;
}

const std::vector<Database::ArcAlignedTextInfo>& Database::ArcAlignedCaptures() const {
    if (impl_->arc_aligned_projected) return impl_->arc_aligned;
    impl_->arc_aligned.clear();
    for (const auto& cap : impl_->document.ArcAlignedCaptures()) {
        const auto ro = ReadArcAlignedTextLayout(cap);
        impl_->arc_aligned.push_back(ArcAlignedTextInfo{cap.handle, ro.text,
                                                        ro.cx, ro.cy, ro.radius,
                                                        ro.height, ro.start_rad,
                                                        cap.font_name, cap.captured});
    }
    impl_->arc_aligned_projected = true;
    return impl_->arc_aligned;
}

const std::vector<TableObjectInfo>& Database::TableObjects() const {
    if (impl_->tables_projected) return impl_->tables;
    impl_->tables.clear();
    TableObjectInfoBuilder builder;
    for (const auto& obj : impl_->document.TableObjects()) {
        if (!obj) continue;
        if (auto info = builder.Build(*obj)) impl_->tables.push_back(std::move(*info));
    }

    {
        LayerIndex layers;
        LtypeIndex ltypes;
        StyleIndex styles;
        DimStyleIndex dim_styles;
        MLineStyleIndex mline_styles;
        TableIndexCollector index(layers, ltypes, styles, dim_styles, mline_styles);
        for (const auto& obj : impl_->document.TableObjects()) {
            if (obj) obj->Accept(index);
        }
        const CompanionStyleNames style_names =
            CollectCompanionStyleNames(impl_->document.CompanionObjects());
        const auto name_of = [](const StyleNameMap& m, std::uint64_t h) -> std::string {
            if (h == 0) return {};
            const auto it = m.find(h);
            return it != m.end() ? it->second : std::string{};
        };
        for (auto& t : impl_->tables) {
            if (t.kind != "Layer") continue;
            const auto lit = layers.find(t.handle);
            if (lit == layers.end()) continue;
            t.layer_ltype_handle = lit->second->LtypeHandle();
            if (t.layer_ltype_handle != 0) {
                const auto lt = ltypes.find(t.layer_ltype_handle);
                if (lt != ltypes.end()) t.layer_linetype_name = lt->second->Name();
            }

            t.layer_plot_style_name = name_of(style_names.plot_styles, t.layer_plot_style_handle);
            t.layer_material_name = name_of(style_names.materials, t.layer_material_handle);
            t.layer_visual_style_name =
                name_of(style_names.visual_styles, t.layer_visual_style_handle);
        }
    }
    impl_->tables_projected = true;
    return impl_->tables;
}

const std::vector<BlockHeaderInfo>& Database::BlockHeaders() const {
    if (impl_->block_headers_projected) return impl_->block_headers;
    impl_->block_headers.clear();
    BlockHeaderInfoBuilder builder;
    for (const auto& obj : impl_->document.TableObjects()) {
        if (!obj) continue;
        if (auto info = builder.Build(*obj)) {
            impl_->block_headers.push_back(std::move(*info));
        }
    }
    impl_->block_headers_projected = true;
    return impl_->block_headers;
}

namespace {

TableStyleColorInfo ProjectTableStyleColor(const dwg::core::TableStyleCmcColor& c) {
    return TableStyleColorInfo{c.index, c.rgb, c.flag};
}

TableStyleRowInfo ProjectTableStyleRow(const dwg::core::TableStyleRow& r) {
    TableStyleRowInfo out;
    out.text_height = r.text_height;
    out.alignment = r.alignment;
    out.data_type = r.data_type;
    out.unit_type = r.unit_type;
    out.text_color = ProjectTableStyleColor(r.text_color);
    out.fill_color = ProjectTableStyleColor(r.fill_color);
    out.has_background = r.has_background;
    for (std::size_t i = 0; i < 6; ++i) {
        out.border_line_weights[i] = r.border_line_weights[i];
        out.border_colors[i] = ProjectTableStyleColor(r.border_colors[i]);
        out.border_visibilities[i] = r.border_visibilities[i];
    }
    return out;
}

TableStyleCellStyleInfo ProjectTableStyleCellStyle(
    const dwg::core::TableStyleCellStyle& s) {
    TableStyleCellStyleInfo out;
    out.type = s.type;
    out.data_flags = s.data_flags;
    out.num_borders = s.num_borders;
    out.property_override_flags = s.property_override_flags;
    out.merge_flags = s.merge_flags;
    out.background_color = ProjectTableStyleColor(s.background_color);
    out.content_layout = s.content_layout;
    out.has_content_format = s.has_content_format;
    out.content_format.property_override_flags =
        s.content_format.property_override_flags;
    out.content_format.property_flags = s.content_format.property_flags;
    out.content_format.value_data_type = s.content_format.value_data_type;
    out.content_format.value_unit_type = s.content_format.value_unit_type;
    out.content_format.value_format_string = s.content_format.value_format_string;
    out.content_format.rotation = s.content_format.rotation;
    out.content_format.block_scale = s.content_format.block_scale;
    out.content_format.cell_alignment = s.content_format.cell_alignment;
    out.content_format.content_color =
        ProjectTableStyleColor(s.content_format.content_color);
    out.content_format.text_height = s.content_format.text_height;
    out.content_format.value_style = s.content_format.value_style;
    out.margin_override_flags = s.margin_override_flags;
    out.margins = s.margins;
    out.borders.reserve(s.borders.size());
    for (const auto& b : s.borders) {
        TableStyleBorderInfo border;
        border.index_mask = b.index_mask;
        border.border_overrides = b.border_overrides;
        border.border_type = b.border_type;
        border.color = ProjectTableStyleColor(b.color);
        border.line_weight = b.line_weight;
        border.border_line_type = b.border_line_type;
        border.visible = b.visible;
        border.double_line_spacing = b.double_line_spacing;
        out.borders.push_back(std::move(border));
    }
    return out;
}

}

const std::vector<TableStyleInfo>& Database::TableStyles() const {
    if (impl_->table_styles_projected) return impl_->table_styles;
    impl_->table_styles.clear();

    for (const auto& obj : impl_->document.CompanionObjects()) {
        if (!obj) continue;
        const auto* ts = dynamic_cast<const dwg::core::TableStyleObject*>(obj.get());
        if (ts == nullptr) continue;
        TableStyleInfo info;
        info.handle = ts->HandleId();
        info.name = ts->Name();
        info.description = ts->Description();
        info.flags = ts->Flags();
        info.flow_direction = ts->FlowDirection();
        info.horizontal_cell_margin = ts->HorizontalCellMargin();
        info.vertical_cell_margin = ts->VerticalCellMargin();
        info.captured_cell_styles = ts->CapturedCellStyles();
        info.closed = ts->Closed();
        info.captured = ts->Captured();
        info.values_committed = ts->ValuesCommitted();
        info.title_suppressed = ts->TitleSuppressed();
        info.header_suppressed = ts->HeaderSuppressed();
        for (std::size_t i = 0; i < info.rows.size(); ++i) {
            info.rows[i] = ProjectTableStyleRow(ts->Rows()[i]);
        }
        info.has_base_cell_style = ts->HasBaseCellStyle();
        if (info.has_base_cell_style) {
            info.base_cell_style = ProjectTableStyleCellStyle(ts->BaseCellStyle());
        }
        info.override_cell_styles.reserve(ts->OverrideCellStyles().size());
        for (const auto& ovr : ts->OverrideCellStyles()) {
            info.override_cell_styles.push_back(
                TableStyleOverrideInfo{ovr.bl3, ProjectTableStyleCellStyle(ovr.style)});
        }
        impl_->table_styles.push_back(std::move(info));
    }
    impl_->table_styles_projected = true;
    return impl_->table_styles;
}

std::vector<CompanionStyleInfo> Database::CompanionStyles() const {
    std::vector<CompanionStyleInfo> out;
    const CompanionStyleNames names =
        CollectCompanionStyleNames(impl_->document.CompanionObjects());
    const ModelDocViewStyleNames view_names =
        CollectModelDocViewStyleNames(impl_->document.CompanionObjects());
    const auto name_of = [](const StyleNameMap& m, std::uint64_t h,
                            const std::string& fallback) -> std::string {
        const auto it = m.find(h);
        return (it != m.end() && !it->second.empty()) ? it->second : fallback;
    };
    for (const auto& obj : impl_->document.CompanionObjects()) {
        if (!obj) continue;
        if (const auto* ts = dynamic_cast<const dwg::core::TableStyleObject*>(obj.get())) {
            CompanionStyleInfo info;
            info.handle = ts->HandleId();
            info.kind = "TableStyle";
            info.name = name_of(names.table_styles, info.handle, ts->Name());
            out.push_back(std::move(info));
        } else if (const auto* mat = dynamic_cast<const dwg::core::MaterialObject*>(obj.get())) {
            CompanionStyleInfo info;
            info.handle = mat->HandleId();
            info.kind = "Material";
            info.name = name_of(names.materials, info.handle, mat->Name());
            out.push_back(std::move(info));
        } else if (const auto* mls =
                       dynamic_cast<const dwg::core::MLeaderStyleObject*>(obj.get())) {
            CompanionStyleInfo info;
            info.handle = mls->HandleId();
            info.kind = "MLeaderStyle";
            info.name = name_of(names.mleader_styles, info.handle, mls->Description());
            out.push_back(std::move(info));
        } else if (const auto* sv =
                       dynamic_cast<const dwg::core::SectionViewStyleObject*>(obj.get())) {
            CompanionStyleInfo info;
            info.handle = sv->HandleId();
            info.kind = "SectionViewStyle";
            const std::string fallback =
                sv->DisplayName().empty() ? sv->Description() : sv->DisplayName();
            info.name = name_of(view_names.section_view_styles, info.handle, fallback);
            out.push_back(std::move(info));
        } else if (const auto* dv =
                       dynamic_cast<const dwg::core::DetailViewStyleObject*>(obj.get())) {
            CompanionStyleInfo info;
            info.handle = dv->HandleId();
            info.kind = "DetailViewStyle";
            const std::string fallback =
                dv->DisplayName().empty() ? dv->Description() : dv->DisplayName();
            info.name = name_of(view_names.detail_view_styles, info.handle, fallback);
            out.push_back(std::move(info));
        }
    }
    return out;
}

namespace {

bool AsciiEqualNoCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

std::size_t Utf8CodePointCount(std::string_view s) noexcept {
    std::size_t n = 0;
    for (const unsigned char b : s) {
        if ((b & 0xC0) != 0x80) ++n;
    }
    return n;
}

bool IsForbiddenLayerNameChar(unsigned char c) noexcept {
    switch (c) {
        case '<': case '>': case '/': case '\\': case '"': case ':': case ';':
        case '?': case '*': case '|': case ',': case '=': case '`':
            return true;
        default:
            return c < 0x20 || c == 0x7F;
    }
}

dwg::core::LayerRecordObject* FindLayerByHandle(dwg::core::Document& doc,
                                                std::uint64_t handle) {
    if (handle == 0) return nullptr;
    for (auto& obj : doc.TableObjects()) {
        if (obj && obj->HandleId() == handle) {
            return dynamic_cast<dwg::core::LayerRecordObject*>(obj.get());
        }
    }
    return nullptr;
}

dwg::core::LayerRecordObject* FindLayerByName(dwg::core::Document& doc, std::string_view name) {
    for (auto& obj : doc.TableObjects()) {
        auto* layer = dynamic_cast<dwg::core::LayerRecordObject*>(obj.get());
        if (layer != nullptr && AsciiEqualNoCase(layer->Name(), name)) return layer;
    }
    return nullptr;
}

dwg::core::LtypeRecordObject* FindLtypeByName(dwg::core::Document& doc, std::string_view name) {
    for (auto& obj : doc.TableObjects()) {
        auto* ltype = dynamic_cast<dwg::core::LtypeRecordObject*>(obj.get());
        if (ltype != nullptr && AsciiEqualNoCase(ltype->Name(), name)) return ltype;
    }
    return nullptr;
}

dwg::core::SymbolTableControlObject* FindTableControl(dwg::core::Document& doc,
                                                      dwg::core::SymbolTableKind kind) {
    for (auto& obj : doc.TableObjects()) {
        auto* control = dynamic_cast<dwg::core::SymbolTableControlObject*>(obj.get());
        if (control != nullptr && control->Kind() == kind) return control;
    }
    return nullptr;
}

dwg::core::StyleRecordObject* FindStyleByHandle(dwg::core::Document& doc,
                                                std::uint64_t handle) {
    if (handle == 0) return nullptr;
    for (auto& obj : doc.TableObjects()) {
        if (obj && obj->HandleId() == handle) {
            return dynamic_cast<dwg::core::StyleRecordObject*>(obj.get());
        }
    }
    return nullptr;
}

std::size_t CountTextStyleReferences(const dwg::core::Document& doc, std::uint64_t handle) {
    if (handle == 0) return 0;
    const auto used = [handle](const std::unique_ptr<dwg::core::Entity>& obj) {
        if (!obj) return false;
        if (auto* t = dynamic_cast<dwg::core::TextBase*>(obj.get()))
            return t->StyleHandle() == handle;
        if (auto* m = dynamic_cast<dwg::core::MText*>(obj.get()))
            return m->StyleHandle() == handle;
        return false;
    };
    const auto count_in = [&used](const std::vector<std::unique_ptr<dwg::core::Entity>>& list) {
        return static_cast<std::size_t>(
            std::count_if(list.begin(), list.end(), used));
    };
    return count_in(doc.Entities()) + count_in(doc.StructuralMarkers()) +
           count_in(doc.CompanionObjects());
}

std::size_t CountLayerReferences(const dwg::core::Document& doc, std::uint64_t handle) {
    if (handle == 0) return 0;
    const auto used = [handle](const std::unique_ptr<dwg::core::Entity>& obj) {
        return obj && obj->LayerHandle() == handle;
    };
    const auto count_in = [&used](const std::vector<std::unique_ptr<dwg::core::Entity>>& list) {
        return static_cast<std::size_t>(
            std::count_if(list.begin(), list.end(), used));
    };
    return count_in(doc.Entities()) + count_in(doc.StructuralMarkers()) +
           count_in(doc.CompanionObjects());
}

bool LayerReferencedByObjects(const dwg::core::Document& doc, std::uint64_t handle) {
    return CountLayerReferences(doc, handle) > 0;
}

dwg::core::LtypeRecordObject* FindLtypeByHandle(dwg::core::Document& doc,
                                                 std::uint64_t handle) {
    if (handle == 0) return nullptr;
    for (auto& obj : doc.TableObjects()) {
        if (obj && obj->HandleId() == handle) {
            return dynamic_cast<dwg::core::LtypeRecordObject*>(obj.get());
        }
    }
    return nullptr;
}

std::size_t CountLtypeReferences(const dwg::core::Document& doc, std::uint64_t handle) {
    if (handle == 0) return 0;
    const auto used = [handle](const std::unique_ptr<dwg::core::Entity>& obj) {
        return obj && obj->LtypeHandle() == handle;
    };
    const auto count_in = [&used](const std::vector<std::unique_ptr<dwg::core::Entity>>& list) {
        return static_cast<std::size_t>(
            std::count_if(list.begin(), list.end(), used));
    };
    std::size_t total = count_in(doc.Entities()) + count_in(doc.StructuralMarkers()) +
                        count_in(doc.CompanionObjects());
    for (const auto& obj : doc.TableObjects()) {
        auto* layer = dynamic_cast<const dwg::core::LayerRecordObject*>(obj.get());
        if (layer != nullptr && layer->LtypeHandle() == handle) ++total;
    }
    return total;
}

}

bool ValidateLayerName(const std::string& name, std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (name.empty()) return fail("图层名不能为空");
    if (Utf8CodePointCount(name) > 255) return fail("图层名不能超过 255 个字符");
    const auto is_ws = [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    if (is_ws(static_cast<unsigned char>(name.front())) ||
        is_ws(static_cast<unsigned char>(name.back()))) {
        return fail("图层名不能以空白开头或结尾");
    }
    for (const unsigned char c : name) {
        if (IsForbiddenLayerNameChar(c)) {
            if (c < 0x20 || c == 0x7F) return fail("图层名含控制字符");
            std::string msg = "图层名含非法字符：";
            msg.push_back(static_cast<char>(c));
            return fail(std::move(msg));
        }
    }
    if (reason != nullptr) reason->clear();
    return true;
}

bool ValidateLinetypeName(const std::string& name, std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (name.empty()) return fail("线型名不能为空");
    if (Utf8CodePointCount(name) > 255) return fail("线型名不能超过 255 个字符");
    const auto is_ws = [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    if (is_ws(static_cast<unsigned char>(name.front())) ||
        is_ws(static_cast<unsigned char>(name.back()))) {
        return fail("线型名不能以空白开头或结尾");
    }
    for (const unsigned char c : name) {
        if (IsForbiddenLayerNameChar(c)) {
            if (c < 0x20 || c == 0x7F) return fail("线型名含控制字符");
            std::string msg = "线型名含非法字符：";
            msg.push_back(static_cast<char>(c));
            return fail(std::move(msg));
        }
    }
    if (reason != nullptr) reason->clear();
    return true;
}

std::size_t Database::AddChangeListener(std::function<void()> listener) {
    const std::size_t key = impl_->next_listener_key++;
    impl_->change_listeners.emplace_back(key, std::move(listener));
    return key;
}

void Database::RemoveChangeListener(std::size_t key) {
    auto& listeners = impl_->change_listeners;
    std::erase_if(listeners, [key](const auto& entry) { return entry.first == key; });
}

std::uint64_t Database::MutationCount() const noexcept { return impl_->mutation_count; }

bool Database::SetLayerFlags(std::uint64_t layer_handle, const LayerFlagsPatch& patch,
                             std::string* reason) {
    auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (layer_handle == 0) return fail("SetLayerFlags：句柄为 0（LAYER 记录句柄必非零）");
    const bool empty_patch = !patch.frozen.has_value() && !patch.off.has_value() &&
                             !patch.frozen_in_new.has_value() && !patch.locked.has_value() &&
                             !patch.plot.has_value();
    if (empty_patch) return true;

    dwg::core::LayerRecordObject* layer = nullptr;
    for (auto& obj : impl_->document.TableObjects()) {
        if (obj && obj->HandleId() == layer_handle) {
            layer = dynamic_cast<dwg::core::LayerRecordObject*>(obj.get());
            break;
        }
    }
    if (layer == nullptr) return fail("SetLayerFlags：靶不是本图 LAYER 表记录");
    if (patch.plot.has_value() && !layer->PlotFlag().has_value())
        return fail("SetLayerFlags：本档 LAYER 记录无 plot 槽（pre-R2000），不能写打印位");
    if (patch.frozen.has_value()) layer->SetFrozen(*patch.frozen);
    if (patch.off.has_value()) layer->SetOff(*patch.off);
    if (patch.frozen_in_new.has_value()) layer->SetFrozenInNew(*patch.frozen_in_new);
    if (patch.locked.has_value()) layer->SetLocked(*patch.locked);
    if (patch.plot.has_value()) layer->SetPlotFlag(*patch.plot);
    layer->RecomputeDxf70();

    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    return true;
}

std::uint64_t Database::CreateLayer(const std::string& name, std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return std::uint64_t{0};
    };
    std::string why;
    if (!ValidateLayerName(name, &why)) return fail("CreateLayer：" + why);
    if (FindLayerByName(impl_->document, name) != nullptr) {
        return fail("CreateLayer：图层“" + name + "”已存在");
    }
    auto* control = FindTableControl(impl_->document, dwg::core::SymbolTableKind::kLayer);
    if (control == nullptr) return fail("CreateLayer：本图缺少 LAYER_CONTROL 表头");
    const auto continuous =
        FindLtypeByName(impl_->document, "Continuous");
    const std::uint64_t ltype_handle =
        continuous != nullptr ? continuous->HandleId() : std::uint64_t{0};
    const dwg::core::EntityHandle handle = impl_->document.AllocateHandle();
    auto layer = std::make_unique<dwg::core::LayerRecordObject>(
        handle, static_cast<std::int16_t>(0x33));
    layer->SetName(name);
    layer->SetColor(7);
    layer->SetTrueColor(0);
    layer->SetFrozen(false);
    layer->SetOff(false);
    layer->SetFrozenInNew(false);
    layer->SetLocked(false);
    layer->SetPlotFlag(true);
    layer->SetLineWeightRaw(31);
    layer->SetXrefRef(false);
    layer->SetXrefResolved(0);
    layer->SetXrefDep(false);
    layer->SetLtypeHandle(ltype_handle);
    layer->RecomputeDxf70();
    impl_->document.AddTableObject(std::move(layer));
    auto entries = control->Entries();
    entries.push_back(handle);
    control->SetEntries(std::move(entries));
    control->SetDeclaredEntries(static_cast<std::int64_t>(control->Entries().size()));
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return handle;
}

std::size_t Database::LayerReferenceCount(std::uint64_t layer_handle) const {
    return CountLayerReferences(impl_->document, layer_handle);
}

bool Database::DeleteLayer(std::uint64_t layer_handle, std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (layer_handle == 0) return fail("DeleteLayer：句柄为 0（LAYER 记录句柄必非零）");
    auto* layer = FindLayerByHandle(impl_->document, layer_handle);
    if (layer == nullptr) return fail("DeleteLayer：靶不是本图 LAYER 表记录");
    if (AsciiEqualNoCase(layer->Name(), "0")) {
        return fail("DeleteLayer：不能删除图层 0");
    }
    if (layer->XrefDep()) return fail("DeleteLayer：不能删除外部参照依赖图层");
    if (LayerReferencedByObjects(impl_->document, layer_handle)) {
        return fail("DeleteLayer：图层“" + layer->Name() + "”仍被图形对象引用，不能删除");
    }
    auto taken = impl_->document.TakeTableObject(layer_handle);
    if (!taken) return fail("DeleteLayer：摘除 LAYER 记录失败");
    if (auto* control =
            FindTableControl(impl_->document, dwg::core::SymbolTableKind::kLayer)) {
        auto entries = control->Entries();
        std::erase(entries, layer_handle);
        control->SetEntries(std::move(entries));
        control->SetDeclaredEntries(static_cast<std::int64_t>(control->Entries().size()));
    }
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return true;
}

bool Database::RenameLayer(std::uint64_t layer_handle, const std::string& new_name,
                           std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (layer_handle == 0) return fail("RenameLayer：句柄为 0（LAYER 记录句柄必非零）");
    auto* layer = FindLayerByHandle(impl_->document, layer_handle);
    if (layer == nullptr) return fail("RenameLayer：靶不是本图 LAYER 表记录");
    if (AsciiEqualNoCase(layer->Name(), "0")) return fail("RenameLayer：不能重命名图层 0");
    if (layer->XrefDep()) return fail("RenameLayer：不能重命名外部参照依赖图层");
    std::string why;
    if (!ValidateLayerName(new_name, &why)) return fail("RenameLayer：" + why);
    if (layer->Name() == new_name) {
        if (reason != nullptr) reason->clear();
        return true;
    }
    for (auto& obj : impl_->document.TableObjects()) {
        auto* other = dynamic_cast<dwg::core::LayerRecordObject*>(obj.get());
        if (other != nullptr && other != layer && AsciiEqualNoCase(other->Name(), new_name)) {
            return fail("RenameLayer：图层“" + new_name + "”已存在");
        }
    }
    layer->SetName(new_name);
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return true;
}

bool Database::RenameTableRecord(std::uint64_t handle, const std::string& new_name,
                                 std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (handle == 0) return fail("RenameTableRecord：句柄为 0（表记录句柄必非零）");
    dwg::core::Entity* target = nullptr;
    bool in_companion = false;
    for (auto& obj : impl_->document.TableObjects()) {
        if (obj && obj->HandleId() == handle) {
            target = obj.get();
            break;
        }
    }
    if (target == nullptr) {
        for (const auto& obj : impl_->document.CompanionObjects()) {
            if (obj && obj->HandleId() == handle) {
                target = obj.get();
                in_companion = true;
                break;
            }
        }
    }
    if (target == nullptr) return fail("RenameTableRecord：靶不是本图符号表记录或伴生样式对象");
    if (dynamic_cast<dwg::core::LayerRecordObject*>(target) != nullptr) {
        return fail("RenameTableRecord：图层请使用 RenameLayer");
    }
    if (dynamic_cast<dwg::core::StyleRecordObject*>(target) != nullptr) {
        return fail("RenameTableRecord：文字样式请使用 SetTextStyleFields");
    }

    enum class RecordKind {
        kNone,
        kDimStyle,
        kBlock,
        kLinetype,
        kViewport,
        kTableStyle,
        kMaterial,
        kMLeaderStyle,
        kSectionViewStyle,
        kDetailViewStyle,
    };
    RecordKind kind = RecordKind::kNone;
    const char* label = "";
    std::string current_name;
    dwg::core::DimStyleRecordObject* dimstyle = nullptr;
    dwg::core::BlockHeaderObject* block = nullptr;
    dwg::core::LtypeRecordObject* ltype = nullptr;
    dwg::core::VportRecordObject* vport = nullptr;
    dwg::core::TableStyleObject* table_style = nullptr;
    dwg::core::MaterialObject* material = nullptr;
    dwg::core::MLeaderStyleObject* mleader = nullptr;
    dwg::core::SectionViewStyleObject* section_style = nullptr;
    dwg::core::DetailViewStyleObject* detail_style = nullptr;
    CompanionStyleNames companion_names;
    ModelDocViewStyleNames view_style_names;
    if (in_companion) {
        companion_names = CollectCompanionStyleNames(impl_->document.CompanionObjects());
        view_style_names = CollectModelDocViewStyleNames(impl_->document.CompanionObjects());
    }
    const auto companion_effective_name = [](const StyleNameMap& map, std::uint64_t h,
                                             const std::string& fallback) -> std::string {
        const auto it = map.find(h);
        return (it != map.end() && !it->second.empty()) ? it->second : fallback;
    };
    if ((dimstyle = dynamic_cast<dwg::core::DimStyleRecordObject*>(target)) != nullptr) {
        kind = RecordKind::kDimStyle;
        label = "标注样式";
        current_name = dimstyle->Data().name;
        if (dimstyle->Data().xref_dep) {
            return fail("RenameTableRecord：不能重命名外部参照依赖的标注样式");
        }
    } else if ((block = dynamic_cast<dwg::core::BlockHeaderObject*>(target)) != nullptr) {
        kind = RecordKind::kBlock;
        label = "块";
        current_name = block->Name();
        if (current_name.empty() || current_name[0] == '*' || block->Anonymous()) {
            return fail("RenameTableRecord：不能重命名匿名或系统块");
        }
        if (block->BlkIsXref() || block->XrefDep()) {
            return fail("RenameTableRecord：不能重命名外部参照块");
        }
    } else if ((ltype = dynamic_cast<dwg::core::LtypeRecordObject*>(target)) != nullptr) {
        kind = RecordKind::kLinetype;
        label = "线型";
        current_name = ltype->Name();
        if (AsciiEqualNoCase(current_name, "ByLayer") ||
            AsciiEqualNoCase(current_name, "ByBlock") ||
            AsciiEqualNoCase(current_name, "Continuous")) {
            return fail("RenameTableRecord：不能重命名系统线型“" + current_name + "”");
        }
        if (ltype->XrefDep()) {
            return fail("RenameTableRecord：不能重命名外部参照依赖的线型");
        }
    } else if ((vport = dynamic_cast<dwg::core::VportRecordObject*>(target)) != nullptr) {
        kind = RecordKind::kViewport;
        label = "视口";
        current_name = vport->Name();
        if (current_name.empty() || current_name[0] == '*') {
            return fail("RenameTableRecord：不能重命名系统视口");
        }
        if (vport->XrefDep()) {
            return fail("RenameTableRecord：不能重命名外部参照依赖的视口");
        }
    } else if ((table_style = dynamic_cast<dwg::core::TableStyleObject*>(target)) != nullptr) {
        kind = RecordKind::kTableStyle;
        label = "表格样式";
        current_name = companion_effective_name(
            companion_names.table_styles, table_style->HandleId(), table_style->Name());
        if (AsciiEqualNoCase(current_name, "Standard")) {
            return fail("RenameTableRecord：不能重命名标准表格样式“" + current_name + "”");
        }
    } else if ((material = dynamic_cast<dwg::core::MaterialObject*>(target)) != nullptr) {
        kind = RecordKind::kMaterial;
        label = "材质";
        current_name = companion_effective_name(
            companion_names.materials, material->HandleId(), material->Name());
        if (AsciiEqualNoCase(current_name, "ByBlock") ||
            AsciiEqualNoCase(current_name, "ByLayer") ||
            AsciiEqualNoCase(current_name, "Global")) {
            return fail("RenameTableRecord：不能重命名系统材质“" + current_name + "”");
        }
    } else if ((mleader = dynamic_cast<dwg::core::MLeaderStyleObject*>(target)) != nullptr) {
        kind = RecordKind::kMLeaderStyle;
        label = "多重引线样式";
        current_name = companion_effective_name(
            companion_names.mleader_styles, mleader->HandleId(), mleader->Description());
        if (AsciiEqualNoCase(current_name, "Standard")) {
            return fail("RenameTableRecord：不能重命名标准多重引线样式“" + current_name + "”");
        }
    } else if ((section_style =
                    dynamic_cast<dwg::core::SectionViewStyleObject*>(target)) != nullptr) {
        kind = RecordKind::kSectionViewStyle;
        label = "截面视图样式";
        const std::string fallback = section_style->DisplayName().empty()
                                         ? section_style->Description()
                                         : section_style->DisplayName();
        current_name = companion_effective_name(
            view_style_names.section_view_styles, section_style->HandleId(), fallback);
        if (AsciiEqualNoCase(current_name, "Metric50")) {
            return fail("RenameTableRecord：不能重命名标准截面视图样式“" + current_name + "”");
        }
    } else if ((detail_style =
                    dynamic_cast<dwg::core::DetailViewStyleObject*>(target)) != nullptr) {
        kind = RecordKind::kDetailViewStyle;
        label = "局部视图样式";
        const std::string fallback = detail_style->DisplayName().empty()
                                         ? detail_style->Description()
                                         : detail_style->DisplayName();
        current_name = companion_effective_name(
            view_style_names.detail_view_styles, detail_style->HandleId(), fallback);
        if (AsciiEqualNoCase(current_name, "Metric50")) {
            return fail("RenameTableRecord：不能重命名标准局部视图样式“" + current_name + "”");
        }
    }
    if (kind == RecordKind::kNone) {
        return fail("RenameTableRecord：靶不是支持重命名的表记录（标注样式/块/线型/视口/表格样式/材质/多重引线样式/截面视图样式/局部视图样式）");
    }

    const std::string prefix = std::string("RenameTableRecord：") + label;
    if (new_name.empty()) return fail(prefix + "名不能为空");
    if (Utf8CodePointCount(new_name) > 255) return fail(prefix + "名不能超过 255 个字符");
    const auto is_ws = [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    if (is_ws(static_cast<unsigned char>(new_name.front())) ||
        is_ws(static_cast<unsigned char>(new_name.back()))) {
        return fail(prefix + "名不能以空白开头或结尾");
    }
    for (const unsigned char c : new_name) {
        if (IsForbiddenLayerNameChar(c)) {
            if (c < 0x20 || c == 0x7F) return fail(prefix + "名含控制字符");
            std::string msg = prefix + "名含非法字符：";
            msg.push_back(static_cast<char>(c));
            return fail(std::move(msg));
        }
    }
    if (current_name == new_name) {
        if (reason != nullptr) reason->clear();
        return true;
    }
    if (in_companion) {

        for (const auto& obj : impl_->document.CompanionObjects()) {
            if (!obj || obj.get() == target) continue;
            std::string other_name;
            if (kind == RecordKind::kTableStyle) {
                const auto* other = dynamic_cast<const dwg::core::TableStyleObject*>(obj.get());
                if (other == nullptr) continue;
                other_name = companion_effective_name(companion_names.table_styles,
                                                      other->HandleId(), other->Name());
            } else if (kind == RecordKind::kMaterial) {
                const auto* other = dynamic_cast<const dwg::core::MaterialObject*>(obj.get());
                if (other == nullptr) continue;
                other_name = companion_effective_name(companion_names.materials,
                                                      other->HandleId(), other->Name());
            } else if (kind == RecordKind::kMLeaderStyle) {
                const auto* other =
                    dynamic_cast<const dwg::core::MLeaderStyleObject*>(obj.get());
                if (other == nullptr) continue;
                other_name = companion_effective_name(companion_names.mleader_styles,
                                                      other->HandleId(), other->Description());
            } else if (kind == RecordKind::kSectionViewStyle) {
                const auto* other =
                    dynamic_cast<const dwg::core::SectionViewStyleObject*>(obj.get());
                if (other == nullptr) continue;
                const std::string fallback = other->DisplayName().empty()
                                                 ? other->Description()
                                                 : other->DisplayName();
                other_name = companion_effective_name(
                    view_style_names.section_view_styles, other->HandleId(), fallback);
            } else if (kind == RecordKind::kDetailViewStyle) {
                const auto* other =
                    dynamic_cast<const dwg::core::DetailViewStyleObject*>(obj.get());
                if (other == nullptr) continue;
                const std::string fallback = other->DisplayName().empty()
                                                 ? other->Description()
                                                 : other->DisplayName();
                other_name = companion_effective_name(
                    view_style_names.detail_view_styles, other->HandleId(), fallback);
            } else {
                continue;
            }
            if (AsciiEqualNoCase(other_name, new_name)) {
                return fail(prefix + "“" + new_name + "”已存在");
            }
        }
    } else {
        for (auto& obj : impl_->document.TableObjects()) {
            if (!obj || obj.get() == target) continue;
            const bool dup = [&] {
                switch (kind) {
                    case RecordKind::kDimStyle: {
                        auto* other = dynamic_cast<dwg::core::DimStyleRecordObject*>(obj.get());
                        return other != nullptr && AsciiEqualNoCase(other->Data().name, new_name);
                    }
                    case RecordKind::kBlock: {
                        auto* other = dynamic_cast<dwg::core::BlockHeaderObject*>(obj.get());
                        return other != nullptr && AsciiEqualNoCase(other->Name(), new_name);
                    }
                    case RecordKind::kLinetype: {
                        auto* other = dynamic_cast<dwg::core::LtypeRecordObject*>(obj.get());
                        return other != nullptr && AsciiEqualNoCase(other->Name(), new_name);
                    }
                    case RecordKind::kViewport: {
                        auto* other = dynamic_cast<dwg::core::VportRecordObject*>(obj.get());
                        return other != nullptr && AsciiEqualNoCase(other->Name(), new_name);
                    }
                    case RecordKind::kTableStyle:
                    case RecordKind::kMaterial:
                    case RecordKind::kMLeaderStyle:
                    case RecordKind::kSectionViewStyle:
                    case RecordKind::kDetailViewStyle:
                    case RecordKind::kNone:
                        return false;
                }
                return false;
            }();
            if (dup) return fail(prefix + "“" + new_name + "”已存在");
        }
    }
    switch (kind) {
        case RecordKind::kDimStyle:
            dimstyle->Data().name = new_name;
            break;
        case RecordKind::kBlock:
            block->SetName(new_name);
            break;
        case RecordKind::kLinetype:
            ltype->SetName(new_name);
            break;
        case RecordKind::kViewport:
            vport->SetName(new_name);
            break;
        case RecordKind::kTableStyle:
            table_style->SetName(new_name);
            ReplaceDictionaryKeyForHandle(impl_->document, handle, new_name);
            break;
        case RecordKind::kMaterial:
            material->SetName(new_name);
            ReplaceDictionaryKeyForHandle(impl_->document, handle, new_name);
            break;
        case RecordKind::kMLeaderStyle:
            mleader->SetDescription(new_name);
            ReplaceDictionaryKeyForHandle(impl_->document, handle, new_name);
            break;
        case RecordKind::kSectionViewStyle:
            section_style->SetDisplayName(new_name);
            ReplaceDictionaryKeyForHandle(impl_->document, handle, new_name);
            break;
        case RecordKind::kDetailViewStyle:
            detail_style->SetDisplayName(new_name);
            ReplaceDictionaryKeyForHandle(impl_->document, handle, new_name);
            break;
        case RecordKind::kNone:
            return fail("RenameTableRecord：内部记录类型缺失");
    }
    target->MarkModelEdited();
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->block_headers_projected = false;
    impl_->table_styles_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return true;
}

bool Database::SetLayerColor(std::uint64_t layer_handle, int aci, std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (layer_handle == 0) return fail("SetLayerColor：句柄为 0（LAYER 记录句柄必非零）");
    auto* layer = FindLayerByHandle(impl_->document, layer_handle);
    if (layer == nullptr) return fail("SetLayerColor：靶不是本图 LAYER 表记录");
    if (aci < 1 || aci > 255) return fail("SetLayerColor：图层颜色索引须在 1..255 之间");
    layer->SetColor(aci);
    layer->SetTrueColor(0);
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return true;
}

bool Database::SetLayerLinetype(std::uint64_t layer_handle, const std::string& linetype_name,
                                std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (layer_handle == 0) return fail("SetLayerLinetype：句柄为 0（LAYER 记录句柄必非零）");
    auto* layer = FindLayerByHandle(impl_->document, layer_handle);
    if (layer == nullptr) return fail("SetLayerLinetype：靶不是本图 LAYER 表记录");
    if (linetype_name.empty()) return fail("SetLayerLinetype：线型名不能为空");
    if (AsciiEqualNoCase(linetype_name, "ByLayer") ||
        AsciiEqualNoCase(linetype_name, "ByBlock")) {
        return fail("SetLayerLinetype：图层的默认线型不能设为 ByLayer/ByBlock");
    }
    std::uint64_t ltype_handle = 0;
    if (auto* ltype = FindLtypeByName(impl_->document, linetype_name)) {
        ltype_handle = ltype->HandleId();
    } else if (!AsciiEqualNoCase(linetype_name, "Continuous")) {
        return fail("SetLayerLinetype：本图未加载线型“" + linetype_name + "”");
    }
    layer->SetLtypeHandle(ltype_handle);
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return true;
}

bool Database::SetLayerLineweight(std::uint64_t layer_handle, int raw_code,
                                  std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (layer_handle == 0) return fail("SetLayerLineweight：句柄为 0（LAYER 记录句柄必非零）");
    auto* layer = FindLayerByHandle(impl_->document, layer_handle);
    if (layer == nullptr) return fail("SetLayerLineweight：靶不是本图 LAYER 表记录");
    if (raw_code == 29 || raw_code == 30) {
        return fail("SetLayerLineweight：图层的默认线宽不能设为 ByLayer/ByBlock");
    }
    if (!((raw_code >= 0 && raw_code <= 23) || raw_code == 31)) {
        return fail("SetLayerLineweight：线宽原码须为 0..23 标准档或 31（Default）");
    }
    layer->SetLineWeightRaw(raw_code);
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return true;
}

bool Database::SetTextStyleFields(std::uint64_t style_handle,
                                  const TextStyleFieldsPatch& patch, std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (style_handle == 0) return fail("SetTextStyleFields：句柄为 0（STYLE 记录句柄必非零）");
    const bool empty_patch = !patch.fixed_height.has_value() && !patch.width_factor.has_value() &&
                             !patch.oblique_angle.has_value() && !patch.backwards.has_value() &&
                             !patch.upside_down.has_value() && !patch.is_vertical.has_value() &&
                             !patch.font_file.has_value() && !patch.bigfont_file.has_value() &&
                             !patch.name.has_value();
    if (empty_patch) return true;
    auto* style = FindStyleByHandle(impl_->document, style_handle);
    if (style == nullptr) return fail("SetTextStyleFields：靶不是本图 STYLE 表记录");

    if (patch.fixed_height.has_value() &&
        (!std::isfinite(*patch.fixed_height) || *patch.fixed_height < 0.0)) {
        return fail("SetTextStyleFields：固定字高须为非负有限数");
    }
    if (patch.width_factor.has_value() &&
        (!std::isfinite(*patch.width_factor) || *patch.width_factor <= 0.0)) {
        return fail("SetTextStyleFields：宽度因子须为正有限数");
    }
    if (patch.oblique_angle.has_value() &&
        (!std::isfinite(*patch.oblique_angle) || *patch.oblique_angle < 0.0)) {
        return fail("SetTextStyleFields：倾斜角度须为非负有限数（弧度）");
    }
    if (patch.name.has_value()) {
        const std::string& name = *patch.name;
        if (name.empty()) return fail("SetTextStyleFields：样式名不能为空");
        if (Utf8CodePointCount(name) > 255) {
            return fail("SetTextStyleFields：样式名不能超过 255 个字符");
        }
        if (name != style->Name()) {
            for (auto& obj : impl_->document.TableObjects()) {
                auto* other = dynamic_cast<dwg::core::StyleRecordObject*>(obj.get());
                if (other != nullptr && other != style && AsciiEqualNoCase(other->Name(), name)) {
                    return fail("SetTextStyleFields：文字样式“" + name + "”已存在");
                }
            }
        }
    }

    if (patch.fixed_height.has_value()) style->SetFixedHeight(*patch.fixed_height);
    if (patch.width_factor.has_value()) style->SetWidthFactor(*patch.width_factor);
    if (patch.oblique_angle.has_value()) style->SetObliqueAngle(*patch.oblique_angle);
    if (patch.backwards.has_value() || patch.upside_down.has_value()) {
        std::int32_t gen = style->Generation();
        if (patch.backwards.has_value()) {
            if (*patch.backwards) gen |= 2; else gen &= ~2;
        }
        if (patch.upside_down.has_value()) {
            if (*patch.upside_down) gen |= 4; else gen &= ~4;
        }
        style->SetGeneration(gen);
    }
    if (patch.is_vertical.has_value()) style->SetIsVertical(*patch.is_vertical);
    if (patch.font_file.has_value()) style->SetFontFile(*patch.font_file);
    if (patch.bigfont_file.has_value()) style->SetBigfontFile(*patch.bigfont_file);
    if (patch.name.has_value()) style->SetName(*patch.name);
    style->MarkModelEdited();
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return true;
}

std::uint64_t Database::CreateTextStyle(const std::string& name, std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return std::uint64_t{0};
    };
    if (name.empty()) return fail("CreateTextStyle：样式名不能为空");
    if (Utf8CodePointCount(name) > 255) return fail("CreateTextStyle：样式名不能超过 255 个字符");
    for (auto& obj : impl_->document.TableObjects()) {
        auto* other = dynamic_cast<dwg::core::StyleRecordObject*>(obj.get());
        if (other != nullptr && AsciiEqualNoCase(other->Name(), name)) {
            return fail("CreateTextStyle：文字样式“" + name + "”已存在");
        }
    }
    auto* control = FindTableControl(impl_->document, dwg::core::SymbolTableKind::kStyle);
    if (control == nullptr) return fail("CreateTextStyle：本图缺少 STYLE_CONTROL 表头");
    const dwg::core::EntityHandle handle = impl_->document.AllocateHandle();
    auto style = std::make_unique<dwg::core::StyleRecordObject>(
        handle, static_cast<std::int16_t>(0x35));
    style->SetName(name);
    style->SetFontFile("txt.shx");
    style->SetBigfontFile("");
    style->SetWidthFactor(1.0);
    style->SetObliqueAngle(0.0);
    style->SetFixedHeight(0.0);
    style->SetGeneration(0);
    style->SetIsVertical(false);
    style->SetIsShape(false);
    style->SetXrefRef(false);
    style->SetXrefResolved(0);
    style->SetXrefDep(false);
    style->MarkModelEdited();
    impl_->document.AddTableObject(std::move(style));
    auto entries = control->Entries();
    entries.push_back(handle);
    control->SetEntries(std::move(entries));
    control->SetDeclaredEntries(static_cast<std::int64_t>(control->Entries().size()));
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return handle;
}

bool Database::DeleteTextStyle(std::uint64_t style_handle, std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (style_handle == 0) return fail("DeleteTextStyle：句柄为 0（STYLE 记录句柄必非零）");
    auto* style = FindStyleByHandle(impl_->document, style_handle);
    if (style == nullptr) return fail("DeleteTextStyle：靶不是本图 STYLE 表记录");
    if (AsciiEqualNoCase(style->Name(), "Standard")) {
        return fail("DeleteTextStyle：不能删除文字样式 Standard");
    }
    if (style->XrefDep()) return fail("DeleteTextStyle：不能删除外部参照依赖文字样式");
    if (CountTextStyleReferences(impl_->document, style_handle) > 0) {
        return fail("DeleteTextStyle：文字样式“" + style->Name() +
                    "”仍被图形对象引用，不能删除");
    }
    auto taken = impl_->document.TakeTableObject(style_handle);
    if (!taken) return fail("DeleteTextStyle：摘除 STYLE 记录失败");
    if (auto* control =
            FindTableControl(impl_->document, dwg::core::SymbolTableKind::kStyle)) {
        auto entries = control->Entries();
        std::erase(entries, style_handle);
        control->SetEntries(std::move(entries));
        control->SetDeclaredEntries(static_cast<std::int64_t>(control->Entries().size()));
    }
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return true;
}

std::size_t Database::TextStyleReferenceCount(std::uint64_t style_handle) const {
    return CountTextStyleReferences(impl_->document, style_handle);
}

std::size_t Database::LinetypeReferenceCount(std::uint64_t ltype_handle) const {
    return CountLtypeReferences(impl_->document, ltype_handle);
}

std::uint64_t Database::CreateLinetype(const std::string& name, const std::string& description,
                                       const std::vector<double>& dashes, std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return std::uint64_t{0};
    };
    std::string why;
    if (!ValidateLinetypeName(name, &why)) return fail("CreateLinetype：" + why);
    if (AsciiEqualNoCase(name, "ByLayer") || AsciiEqualNoCase(name, "ByBlock") ||
        AsciiEqualNoCase(name, "Continuous")) {
        return fail("CreateLinetype：不能新建内置线型“" + name + "”");
    }
    if (FindLtypeByName(impl_->document, name) != nullptr) {
        return fail("CreateLinetype：线型“" + name + "”已存在");
    }

    if (dashes.size() < 2 || dashes.size() > 12) {
        return fail("CreateLinetype：点划定义必须从 2 到 12 段（ACAD 口径）");
    }
    for (const double d : dashes) {
        if (!std::isfinite(d)) return fail("CreateLinetype：划段长度非有限数");
    }
    auto* control = FindTableControl(impl_->document, dwg::core::SymbolTableKind::kLtype);
    if (control == nullptr) return fail("CreateLinetype：本图缺少 LTYPE_CONTROL 表头");
    const dwg::core::EntityHandle handle = impl_->document.AllocateHandle();
    auto ltype = std::make_unique<dwg::core::LtypeRecordObject>(
        handle, static_cast<std::int16_t>(0x39));
    ltype->SetName(name);
    ltype->SetDescription(description);
    ltype->SetXrefRef(false);
    ltype->SetXrefResolved(0);
    ltype->SetXrefDep(false);
    ltype->SetAlignment(65);
    ltype->SetNumDashes(static_cast<int>(dashes.size()));
    double pattern_len = 0.0;
    for (const double d : dashes) {
        dwg::core::LtypeDash dash;
        dash.length = d;
        ltype->AddDash(dash);
        pattern_len += std::fabs(d);
    }
    ltype->SetPatternLen(pattern_len);
    ltype->SetHasText(false);
    ltype->SetClosed(true);
    ltype->MarkModelEdited();
    impl_->document.AddTableObject(std::move(ltype));
    auto entries = control->Entries();
    entries.push_back(handle);
    control->SetEntries(std::move(entries));
    control->SetDeclaredEntries(static_cast<std::int64_t>(control->Entries().size()));
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return handle;
}

bool Database::ReplaceLinetype(std::uint64_t ltype_handle, const std::string& description,
                               const std::vector<double>& dashes, std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (ltype_handle == 0) return fail("ReplaceLinetype：句柄为 0（LTYPE 记录句柄必非零）");
    auto* ltype = FindLtypeByHandle(impl_->document, ltype_handle);
    if (ltype == nullptr) return fail("ReplaceLinetype：靶不是本图 LTYPE 表记录");
    const std::string name = ltype->Name();
    if (AsciiEqualNoCase(name, "ByLayer") || AsciiEqualNoCase(name, "ByBlock") ||
        AsciiEqualNoCase(name, "Continuous")) {
        return fail("ReplaceLinetype：不能重载内置线型“" + name + "”");
    }
    if (ltype->XrefDep()) return fail("ReplaceLinetype：不能重载外部参照依赖线型");
    if (dashes.size() < 2 || dashes.size() > 12) {
        return fail("ReplaceLinetype：点划定义必须从 2 到 12 段（ACAD 口径）");
    }
    for (const double d : dashes) {
        if (!std::isfinite(d)) return fail("ReplaceLinetype：划段长度非有限数");
    }

    auto taken = impl_->document.TakeTableObject(ltype_handle);
    if (!taken) return fail("ReplaceLinetype：摘除 LTYPE 记录失败");
    auto fresh = std::make_unique<dwg::core::LtypeRecordObject>(
        ltype_handle, static_cast<std::int16_t>(0x39));
    fresh->SetName(name);
    fresh->SetDescription(description);
    fresh->SetXrefRef(false);
    fresh->SetXrefResolved(0);
    fresh->SetXrefDep(false);
    fresh->SetAlignment(65);
    fresh->SetNumDashes(static_cast<int>(dashes.size()));
    double pattern_len = 0.0;
    for (const double d : dashes) {
        dwg::core::LtypeDash dash;
        dash.length = d;
        fresh->AddDash(dash);
        pattern_len += std::fabs(d);
    }
    fresh->SetPatternLen(pattern_len);
    fresh->SetHasText(false);
    fresh->SetClosed(true);
    fresh->MarkModelEdited();
    impl_->document.AddTableObject(std::move(fresh));
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return true;
}

bool Database::DeleteLinetype(std::uint64_t ltype_handle, std::string* reason) {
    const auto fail = [reason](std::string msg) {
        if (reason != nullptr) *reason = std::move(msg);
        return false;
    };
    if (ltype_handle == 0) return fail("DeleteLinetype：句柄为 0（LTYPE 记录句柄必非零）");
    auto* ltype = FindLtypeByHandle(impl_->document, ltype_handle);
    if (ltype == nullptr) return fail("DeleteLinetype：靶不是本图 LTYPE 表记录");
    const std::string name = ltype->Name();
    if (AsciiEqualNoCase(name, "ByLayer") || AsciiEqualNoCase(name, "ByBlock") ||
        AsciiEqualNoCase(name, "Continuous")) {
        return fail("DeleteLinetype：不能删除内置线型“" + name + "”");
    }
    if (ltype->XrefDep()) return fail("DeleteLinetype：不能删除外部参照依赖线型");
    if (CountLtypeReferences(impl_->document, ltype_handle) > 0) {
        return fail("DeleteLinetype：线型“" + name + "”仍被图形对象或图层引用，不能删除");
    }
    auto taken = impl_->document.TakeTableObject(ltype_handle);
    if (!taken) return fail("DeleteLinetype：摘除 LTYPE 记录失败");
    if (auto* control =
            FindTableControl(impl_->document, dwg::core::SymbolTableKind::kLtype)) {
        auto entries = control->Entries();
        std::erase(entries, ltype_handle);
        control->SetEntries(std::move(entries));
        control->SetDeclaredEntries(static_cast<std::int64_t>(control->Entries().size()));
    }
    impl_->tables_projected = false;
    impl_->entities_projected = false;
    impl_->NotifyChanged();
    if (reason != nullptr) reason->clear();
    return true;
}

int Database::PointMode() const {

    return impl_->document.HeaderVars().pdmode;
}

double Database::PointSize() const {

    return impl_->document.HeaderVars().pdsize;
}

double Database::LtScale() const {

    const double v = impl_->document.HeaderVars().ltscale;
    return (v > 0.0 && std::isfinite(v)) ? v : 1.0;
}

double Database::Celtscale() const {

    const double v = impl_->document.HeaderVars().celtscale;
    return (v > 0.0 && std::isfinite(v)) ? v : 1.0;
}

bool Database::PsltScale() const {

    return impl_->document.HeaderVars().psltscale;
}

std::vector<std::string> Database::HeaderVarNames() const {

    const auto& bag = impl_->document.HeaderVarBag();
    std::vector<std::string> names;
    names.reserve(bag.size());
    for (const auto& kv : bag) names.push_back(kv.first);
    return names;
}

namespace {

bool IsAcadNamedHandleVar(const std::string& field) {
    static constexpr const char* kFields[] = {
        "CLAYER", "TEXTSTYLE", "CELTYPE", "CMATERIAL", "DIMSTYLE", "CMLSTYLE",
        "PUCSNAME", "PUCSORTHOREF", "PUCSBASE", "UCSNAME", "UCSORTHOREF",
        "UCSBASE", "DIMTXSTY", "DIMLDRBLK", "DIMBLK", "DIMBLK1", "DIMBLK2",
        "DIMLTYPE", "DIMLTEX1", "DIMLTEX2"};
    for (const char* f : kFields) {
        if (field == f) return true;
    }
    return false;
}

bool ResolveAcadHeaderHandleName(const dwg::core::Document& doc,
                                 const std::string& field, std::uint64_t handle,
                                 std::string* out) {
    if (!IsAcadNamedHandleVar(field)) return false;
    if (handle == 0) {
        out->clear();
        return true;
    }
    for (const auto& obj : doc.TableObjects()) {
        if (!obj || obj->HandleId() != handle) continue;
        if (field == "CLAYER") {
            if (auto* r = dynamic_cast<const dwg::core::LayerRecordObject*>(obj.get())) {
                *out = r->Name();
                return true;
            }
        } else if (field == "CELTYPE" || field == "DIMLTYPE" || field == "DIMLTEX1" ||
                   field == "DIMLTEX2") {
            if (auto* r = dynamic_cast<const dwg::core::LtypeRecordObject*>(obj.get())) {
                *out = r->Name();
                return true;
            }
        } else if (field == "TEXTSTYLE" || field == "DIMTXSTY") {
            if (auto* r = dynamic_cast<const dwg::core::StyleRecordObject*>(obj.get())) {
                *out = r->Name();
                return true;
            }
        } else if (field == "DIMSTYLE") {
            if (auto* r = dynamic_cast<const dwg::core::DimStyleRecordObject*>(obj.get())) {
                *out = r->Data().name;
                return true;
            }
        } else if (field == "CMLSTYLE") {
            if (auto* r = dynamic_cast<const dwg::core::MLineStyleRecordObject*>(obj.get())) {
                *out = r->Name();
                return true;
            }
        } else if (field == "DIMLDRBLK" || field == "DIMBLK" || field == "DIMBLK1" ||
                   field == "DIMBLK2") {
            if (auto* r = dynamic_cast<const dwg::core::BlockHeaderObject*>(obj.get())) {
                *out = r->Name();
                return true;
            }
        }
    }
    if (field == "CMATERIAL") {
        for (const auto& obj : doc.CompanionObjects()) {
            if (!obj || obj->HandleId() != handle) continue;
            if (auto* m = dynamic_cast<const dwg::core::MaterialObject*>(obj.get())) {
                *out = m->Name();
                return true;
            }
        }
    }
    return false;
}

}

std::string Database::HeaderVarText(const std::string& name) const {

    const auto& doc = impl_->document;
    const auto& bag = doc.HeaderVarBag();
    auto it = bag.find(name);
    if (it == bag.end()) return {};

    const char* paper_name = nullptr;
    if (name == "EXTMIN") {
        paper_name = "PEXTMIN";
    } else if (name == "EXTMAX") {
        paper_name = "PEXTMAX";
    } else if (name == "LIMMIN") {
        paper_name = "PLIMMIN";
    } else if (name == "LIMMAX") {
        paper_name = "PLIMMAX";
    }
    if (paper_name != nullptr) {
        const auto tile = bag.find("TILEMODE");
        bool paper_space = false;
        if (tile != bag.end()) {
            if (const auto* b = std::get_if<bool>(&tile->second)) {
                paper_space = !*b;
            } else if (const auto* i = std::get_if<std::int64_t>(&tile->second)) {
                paper_space = (*i == 0);
            }
        }
        if (paper_space) {
            const auto paper = bag.find(paper_name);
            if (paper != bag.end()) it = paper;
        }
    }

    if (name == "EXTMIN" || name == "EXTMAX") {
        bool paper_space = false;
        const auto tile = bag.find("TILEMODE");
        if (tile != bag.end()) {
            if (const auto* b = std::get_if<bool>(&tile->second)) {
                paper_space = !*b;
            } else if (const auto* i = std::get_if<std::int64_t>(&tile->second)) {
                paper_space = (*i == 0);
            }
        }
        if (!paper_space) {
            const Bounds ext = Extents();

            bool bag_y_matches = false;
            const auto smin = bag.find("EXTMIN");
            const auto smax = bag.find("EXTMAX");
            if (ext.valid && smin != bag.end() && smax != bag.end()) {
                if (const auto* pmin = std::get_if<dwg::core::format::Hv3Bd>(&smin->second)) {
                    if (const auto* pmax = std::get_if<dwg::core::format::Hv3Bd>(&smax->second)) {
                        const double eps = 1e-9;
                        bag_y_matches = std::fabs(pmin->y - ext.min_y) <= eps &&
                                        std::fabs(pmax->y - ext.max_y) <= eps;
                    }
                }
            }
            if (ext.valid && !bag_y_matches) {
                const bool is_min = name == "EXTMIN";
                double z = 0.0;
                if (const auto* p = std::get_if<dwg::core::format::Hv3Bd>(&it->second)) {
                    z = p->z;
                }
                std::ostringstream out;
                out << std::setprecision(12) << (is_min ? ext.min_x : ext.max_x) << ','
                    << (is_min ? ext.min_y : ext.max_y) << ',' << z;
                return out.str();
            }
        }
    }
    std::ostringstream os;
    std::visit(
        [&os, this, &name, &bag](const auto& v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, bool>) {
                os << (v ? '1' : '0');
            } else if constexpr (std::is_same_v<T, std::int64_t>) {
                os << v;
            } else if constexpr (std::is_same_v<T, double>) {
                os << std::setprecision(12) << v;
            } else if constexpr (std::is_same_v<T, std::string>) {
                os << v;
            } else if constexpr (std::is_same_v<T, dwg::core::format::HvHandle>) {

                const bool user_handle_field =
                    name == "CELTYPE" || name == "CLAYER" || name == "CMATERIAL" ||
                    name == "CMLSTYLE" || name == "DIMBLK" || name == "DIMBLK1" ||
                    name == "DIMBLK2" || name == "DIMLDRBLK" || name == "DIMLTEX1" ||
                    name == "DIMLTEX2" || name == "DIMLTYPE" || name == "DIMSTYLE" ||
                    name == "DIMTXSTY" || name == "DRAGVS" || name == "INTERFEREOBJVS" ||
                    name == "INTERFEREVPVS" || name == "PUCSBASE" || name == "TEXTSTYLE" ||
                    name == "UCSBASE" || name == "UCSNAME";
                auto emit_hex = [&os](std::uint64_t h) { os << "0x" << std::hex << h; };
                if (!user_handle_field) {
                    emit_hex(v.value);
                } else if (v.value == 0) {

                    if (name == "CMATERIAL") {
                        os << "ByLayer";
                    } else if (name == "INTERFEREOBJVS") {
                        os << "Realistic";
                    } else if (name == "INTERFEREVPVS") {
                        os << "Wireframe";
                    } else if (name == "UCSNAME") {

                        const auto ortho = bag.find("UCSORTHOVIEW");
                        bool top = false;
                        if (ortho != bag.end()) {
                            if (const auto* b = std::get_if<bool>(&ortho->second)) {
                                top = *b;
                            } else if (const auto* i =
                                           std::get_if<std::int64_t>(&ortho->second)) {
                                top = (*i == 1);
                            }
                        }
                        if (top) os << "*俯视*";
                    }
                } else {
                    std::string kind;
                    if (name == "CLAYER") {
                        kind = "Layer";
                    } else if (name == "CELTYPE" || name == "DIMLTYPE" ||
                               name == "DIMLTEX1" || name == "DIMLTEX2") {
                        kind = "Ltype";
                    } else if (name == "TEXTSTYLE" || name == "DIMTXSTY") {
                        kind = "Style";
                    } else if (name == "DIMSTYLE") {
                        kind = "Dimstyle";
                    } else if (name == "CMLSTYLE") {
                        kind = "MlineStyle";
                    } else if (name == "DIMBLK" || name == "DIMBLK1" || name == "DIMBLK2" ||
                               name == "DIMLDRBLK") {
                        kind = "BlockHeader";
                    } else if (name == "CMATERIAL") {
                        kind = "Material";
                    } else if (name == "INTERFEREOBJVS" || name == "INTERFEREVPVS" ||
                               name == "DRAGVS") {
                        kind = "VisualStyle";
                    } else if (name == "PUCSBASE" || name == "UCSBASE" ||
                               name == "UCSNAME") {
                        kind = "UCS";
                    }
                    std::string resolved;
                    if (kind == "Material") {
                        for (const auto& s : CompanionStyles()) {
                            if (s.kind == "Material" && s.handle == v.value && !s.name.empty()) {
                                resolved = s.name;
                                break;
                            }
                        }
                    } else if (kind == "VisualStyle") {
                        for (const auto& obj : impl_->document.CompanionObjects()) {
                            const auto* vs = dynamic_cast<const dwg::core::VisualStyleObject*>(
                                obj.get());
                            if (vs != nullptr && vs->HandleId() == v.value) {
                                resolved = vs->Description();
                                break;
                            }
                        }
                    } else if (!kind.empty() && kind != "UCS") {
                        for (const auto& t : TableObjects()) {
                            if (t.handle == v.value && t.kind == kind && !t.name.empty()) {
                                resolved = t.name;
                                break;
                            }
                        }
                    }
                    if (kind == "Ltype" && !resolved.empty()) {

                        std::string up = resolved;
                        for (char& c : up) {
                            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
                        }
                        if (up == "BYLAYER") {
                            resolved = "ByLayer";
                        } else if (up == "BYBLOCK") {
                            resolved = "ByBlock";
                        } else if (up == "CONTINUOUS") {
                            resolved = "Continuous";
                        }
                    }
                    if (resolved.empty()) {
                        emit_hex(v.value);
                    } else {
                        os << resolved;
                    }
                }
            } else if constexpr (std::is_same_v<T, dwg::core::format::HvCmc>) {

                const auto raw = static_cast<std::uint64_t>(v.rgb);
                const auto method = static_cast<unsigned>((raw >> 24) & 0xFFu);
                if (method == 0xC0u) {
                    os << "BYLAYER";
                } else if (method == 0xC1u) {
                    os << "BYBLOCK";
                } else if (method == 0xC2u) {
                    os << "RGB:" << ((raw >> 16) & 0xFFu) << ',' << ((raw >> 8) & 0xFFu) << ','
                       << (raw & 0xFFu);
                } else if (method == 0xC3u) {
                    os << (raw & 0xFFu);
                } else {
                    os << v.index;
                }
            } else if constexpr (std::is_same_v<T, dwg::core::format::HvTime>) {
                os << v.a << ',' << v.b;
            } else if constexpr (std::is_same_v<T, dwg::core::format::Hv3Bd>) {
                os << std::setprecision(12) << v.x << ',' << v.y << ',' << v.z;
            } else if constexpr (std::is_same_v<T, dwg::core::format::Hv2Rd>) {
                os << std::setprecision(12) << v.x << ',' << v.y;
            }
        },
        it->second);
    return os.str();
}

std::string Database::ObjectTypeName(std::int16_t type_code) const {

    auto unknown = [](std::int16_t code) {
        std::ostringstream os;
        os << "Unknown(0x" << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
           << static_cast<unsigned int>(static_cast<std::uint16_t>(code)) << ")";
        return os.str();
    };
    if (type_code < 500) {
        const std::string_view fixed = TypeNameOf(type_code);
        if (fixed != "Unknown") return std::string(fixed);
        return unknown(type_code);
    }

    const auto& classes = impl_->document.ClassTable();
    if (!classes.Empty()) {
        const std::string_view name = classes.NameOf(type_code);
        if (!name.empty()) return std::string(name);
    }

    if (type_code == 0x212) return "Table";
    if (type_code == 0x216) return "MLeader";
    if (type_code == 513) return "Wipeout";
    return unknown(type_code);
}

int Database::ObjectsSeen() const noexcept { return impl_->document.ObjectsSeen(); }
int Database::ObjectsDecoded() const noexcept { return impl_->document.ObjectsDecoded(); }
int Database::ObjectErrors() const noexcept { return impl_->document.ObjectErrors(); }

const std::vector<Database::SectionInfo>& Database::Sections() const {
    if (impl_->sections_projected) return impl_->sections;
    impl_->sections.clear();
    for (const auto& s : impl_->document.Sections()) {
        impl_->sections.push_back(SectionInfo{s.Name(), s.CompressedSize(), s.DecompressedSize(),
                                              s.IsCompressed()});
    }
    impl_->sections_projected = true;
    return impl_->sections;
}

Database::DrawingSummaryInfo Database::SummaryInfo() const {
    DrawingSummaryInfo out;
    for (const auto& s : impl_->document.Sections()) {
        if (s.Name() != "AcDb:SummaryInfo") continue;
        const auto parsed =
            dwg::core::format::ParseSummaryInfo(s.Data(), impl_->document.Version());
        if (!parsed.has_value()) return out;
        out.valid = true;
        out.title = parsed->title;
        out.subject = parsed->subject;
        out.author = parsed->author;
        out.keywords = parsed->keywords;
        out.comments = parsed->comments;
        out.last_saved_by = parsed->last_saved_by;
        out.revision_number = parsed->revision_number;
        out.hyperlink_base = parsed->hyperlink_base;
        out.revision = parsed->revision;
        out.total_editing_time_ms = parsed->total_editing_time_ms;
        out.created_julian_day = parsed->created_julian_day;
        out.created_ms = parsed->created_ms;
        out.modified_julian_day = parsed->modified_julian_day;
        out.modified_ms = parsed->modified_ms;
        out.custom_properties = parsed->custom_properties;
        return out;
    }
    return out;
}

int EffectiveAciOf(const EntityInfo& info) noexcept {

    if (info.has_true_color) {
        const std::uint32_t method = (info.true_color >> 24) & 0xFFu;
        if (method == 0xC2u) return 0;
        if (method == 0xC3u) {
            const std::uint32_t aci = info.true_color & 0xFFu;
            return (aci >= 1 && aci <= 255) ? static_cast<int>(aci) : 0;
        }
    }
    std::uint16_t aci = info.color_index;
    if (aci == 0) {

        if (info.inherited_color_index >= 1 && info.inherited_color_index <= 255)
            return static_cast<int>(info.inherited_color_index);
        return 0;
    }
    if (aci == 256) aci = info.layer_color_index;
    return (aci >= 1 && aci <= 255) ? static_cast<int>(aci) : 0;
}

std::uint32_t InkRgbOf(const EntityInfo& info, bool dark) noexcept {

    if (info.has_true_color && ((info.true_color >> 24) & 0xFFu) == 0xC2u)
        return info.true_color & 0x00FFFFFFu;

    const int aci = EffectiveAciOf(info);
    if (aci < 1) {

        if (info.has_inherited_true_color) return info.inherited_true_color & 0x00FFFFFFu;
        return 0;
    }
    return dwg::rendering::AdaptInkForBackground(
        dwg::rendering::AciRgb(static_cast<std::uint16_t>(aci)), dark);
}

int StrokeWidthPxOf(const EntityInfo& info) noexcept {
    using dwg::rendering::Lineweight;
    const double px_per_mm = Lineweight::kDefaultPixelsPerMillimetre;

    const int mm = Lineweight::HundredthsMm(info.line_weight_raw);
    if (!Lineweight::IsInherited(mm)) return Lineweight::Pixels(mm, px_per_mm);

    if (mm == Lineweight::kByLayer && info.layer_line_weight_raw >= 0) {
        const int layer_mm = Lineweight::HundredthsMm(info.layer_line_weight_raw);
        if (!Lineweight::IsInherited(layer_mm))
            return Lineweight::Pixels(layer_mm, px_per_mm);
    }

    if (mm == Lineweight::kByBlock && info.inherited_line_weight_raw >= 0)
        return Lineweight::Pixels(Lineweight::HundredthsMm(info.inherited_line_weight_raw),
                                  px_per_mm);

    return 0;
}

const std::vector<double>& DashPatternOf(const EntityInfo& info) noexcept {

    if (info.ltype_flags == 1) return info.inherited_dash_pattern;
    return info.dash_pattern;
}

}
