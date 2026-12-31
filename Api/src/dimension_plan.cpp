#include "dwg/api/dimension_plan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <limits>
#include <sstream>
#include <utility>

#include "dwg/rendering/mtext_parser.hpp"
#include "dwg/rendering/shx_text_shapes.hpp"
#include "dwg/rendering/style_shx_fonts.hpp"
#include "dwg/rendering/style_ttf_fonts.hpp"
#include "dwg/rendering/text_backend.hpp"
#include "dwg/rendering/text_ink_box.hpp"

#include "dim_block_text.hpp"

namespace dwg::api {
namespace {

constexpr double kEps = 1e-9;
constexpr double kPi = 3.14159265358979323846;

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};

double Dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }

Vec2 Sub(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }

double Hypot(Vec2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }

Point ToPoint(Vec2 p, double z) { return Point{p.x, p.y, z}; }

double NormalizeReadable(double a) {
    constexpr double kHalfPi = kPi / 2.0;
    constexpr double kAngleEps = 1e-9;
    while (a > kHalfPi + kAngleEps) a -= kPi;
    while (a <= -kHalfPi + kAngleEps) a += kPi;
    return a;
}

double DimTextGapOf(const EntityInfo& e) {
    return (e.dim_style_resolved || e.dim_gap > 0.0) ? e.dim_gap : kDimTextGapFallback;
}
double DimExtGapOf(const EntityInfo& e) {
    return (e.dim_style_resolved || e.dim_exo > 0.0) ? e.dim_exo : kDimExtGap;
}
double DimExtBeyondOf(const EntityInfo& e) {
    return (e.dim_style_resolved || e.dim_exe > 0.0) ? e.dim_exe : kDimExtBeyond;
}
double DimTextHeightOf(const EntityInfo& e) {
    return e.dim_text_height > 0.0 ? e.dim_text_height : 2.5;
}
double DimArrowOf(const EntityInfo& e) { return e.dim_asz > 0.0 ? e.dim_asz : kDimArrowLen; }

void LiftEmCenterAboveInk(const EntityInfo& e, DimensionPlan& plan) {
    const double th = DimTextHeightOf(e);
    const double lift = 0.5 * (dwg::rendering::ShxTextShapes::kEmFactor - 1.0) * th;
    plan.text_pos.x += -std::sin(plan.text_rotation) * lift;
    plan.text_pos.y += std::cos(plan.text_rotation) * lift;
}

double DistanceToLine(const Vec2& p, const Vec2& origin, const Vec2& dir) {
    return std::abs((p.x - origin.x) * -dir.y + (p.y - origin.y) * dir.x);
}

double AcadDimensionTextWidth(const std::string& text, double height) {
    if (text.empty() || height <= 0.0) return 0.0;
    const std::string clean = dwg::rendering::ShxTextShapes::SanitizeText(text);
    if (clean.empty()) return 0.0;

    static constexpr double kRefH = 2.5;
    static constexpr double kAdvance = 1.787704;
    static constexpr double kBox[95][2] = {
        {0.0,0.0}, {0.684358,1.075420}, {0.251397,1.494410}, {0.125698,1.648040},
        {0.237430,1.494410}, {0.041899,1.703910}, {0.041899,1.731840}, {0.195531,0.684358},
        {0.768156,1.620110}, {0.153631,1.005590}, {0.125698,1.648040}, {0.153631,1.675980},
        {0.195531,0.684358}, {0.111732,1.662010}, {0.237430,0.656425}, {0.125698,1.648040},
        {0.167598,1.606150}, {0.405028,1.424580}, {0.181564,1.564250}, {0.209497,1.564250},
        {0.125698,1.662010}, {0.209497,1.564250}, {0.167598,1.606150}, {0.223464,1.578210},
        {0.153631,1.578210}, {0.153631,1.592180}, {0.670391,1.061450}, {0.712291,1.033520},
        {0.223464,1.550280}, {0.111732,1.662010}, {0.237430,1.564250}, {0.181564,1.606150},
        {0.139665,1.703910}, {0.027933,1.717880}, {0.055866,1.662010}, {0.111732,1.662010},
        {0.069832,1.662010}, {0.097765,1.675980}, {0.083799,1.717880}, {0.097765,1.717880},
        {0.055866,1.717880}, {0.335196,1.452510}, {0.125698,1.703910}, {0.083799,1.717880},
        {0.111732,1.675980}, {0.027933,1.745810}, {0.027933,1.759780}, {0.125698,1.689940},
        {0.083799,1.648040}, {0.111732,1.675980}, {0.111732,1.717880}, {0.153631,1.578210},
        {0.097765,1.662010}, {0.055866,1.703910}, {0.055866,1.689940}, {0.027933,1.759780},
        {0.097765,1.703910}, {0.083799,1.689940}, {0.125698,1.634080}, {0.698324,1.536310},
        {0.265363,1.620110}, {0.237430,1.075420}, {0.418994,1.354750}, {0.000000,1.773740},
        {0.293296,1.005590}, {0.153631,1.717880}, {0.083799,1.592180}, {0.209497,1.564250},
        {0.209497,1.689940}, {0.223464,1.578210}, {0.195531,1.689940}, {0.195531,1.675980},
        {0.097765,1.675980}, {0.377095,1.410610}, {0.279330,1.452510}, {0.111732,1.675980},
        {0.349162,1.438550}, {0.041899,1.773740}, {0.111732,1.675980}, {0.167598,1.620110},
        {0.097765,1.620110}, {0.181564,1.675980}, {0.111732,1.634080}, {0.293296,1.522350},
        {0.223464,1.522350}, {0.083799,1.675980}, {0.125698,1.634080}, {0.013966,1.773740},
        {0.125698,1.634080}, {0.153631,1.662010}, {0.237430,1.536310}, {0.754190,1.522350},
        {0.837989,0.921788}, {0.265363,1.033520}, {0.139665,1.675980},
    };
    const double s = height / kRefH;
    double cursor = 0.0;
    double lo = std::numeric_limits<double>::infinity();
    double hi = -std::numeric_limits<double>::infinity();
    for (const char32_t cp : dwg::rendering::ShxTextShapes::DecodeUtf8(clean)) {
        if (cp == U' ') {
            cursor += kAdvance * s;
            continue;
        }
        double glo = 0.0;
        double ghi = 0.0;
        bool known = false;
        if (cp >= 32 && cp <= 126) {
            glo = kBox[cp - 32][0];
            ghi = kBox[cp - 32][1];
            known = true;
        } else if (cp == 0x00B0) {
            glo = 0.460894;
            ghi = 1.298880;
            known = true;
        } else if (cp == 0x00B1) {
            glo = 0.558659;
            ghi = 3.002790;
            known = true;
        } else if (cp == 0x00D8) {
            glo = 0.111732;
            ghi = 1.689940;
            known = true;
        }
        if (!known) return dwg::rendering::TextBackend::EstimateWidth(text, height);
        lo = std::min(lo, cursor + glo * s);
        hi = std::max(hi, cursor + ghi * s);
        cursor += kAdvance * s;
    }
    if (std::isfinite(lo) && std::isfinite(hi) && hi > lo) return hi - lo;
    return dwg::rendering::TextBackend::EstimateWidth(text, height);
}

constexpr double kRadialDeltaFullDeg = 15.0;

struct RadialTextAnchor {
    Vec2 pos;
    Vec2 loc;
    bool landing = false;
    bool centered = false;
    double sign = 1.0;
};

RadialTextAnchor ResolveRadialExplicitText(const EntityInfo& e, const Vec2& mt,
                                           const Vec2& lead) {
    RadialTextAnchor out;
    out.pos = mt;
    out.loc = mt;
    const double th = DimTextHeightOf(e);
    const double gap = DimTextGapOf(e);
    const double arrow = DimArrowOf(e);
    const double delta = std::atan2(std::abs(lead.y), std::abs(lead.x));
    if (delta <= 1e-9) {
        out.centered = true;
        out.sign = lead.x >= 0.0 ? 1.0 : -1.0;
        return out;
    }
    double s = 1.0;
    if (std::abs(lead.x) > 1e-12)
        s = lead.x > 0.0 ? 1.0 : -1.0;
    else if (lead.y < 0.0)
        s = -1.0;
    out.sign = s;
    const double w = AcadDimensionTextWidth(DimensionRenderText(e), th);
    const double half_gap = w / 2.0 + gap;
    if (delta * 180.0 / kPi < kRadialDeltaFullDeg) {
        out.loc = Vec2{mt.x - s * half_gap, mt.y};
    } else {
        out.landing = true;
        out.loc = Vec2{mt.x - s * (half_gap + arrow), mt.y};
    }
    return out;
}

double ExplicitRadialBreak(const EntityInfo& e, double th, double gap) {
    const double w = AcadDimensionTextWidth(DimensionRenderText(e), th);
    const double ca = std::abs(std::cos(e.dim_text_rotation));
    const double sa = std::abs(std::sin(e.dim_text_rotation));
    constexpr double kInf = std::numeric_limits<double>::infinity();
    const double bx = ca > 1e-12 ? (w / 2.0 + gap) / ca : kInf;
    const double by = sa > 1e-12 ? (th / 2.0 + gap) / sa : kInf;
    return std::min(bx, by);
}

bool HasExplicitTextRotation(const EntityInfo& e) {
    return std::isfinite(e.dim_text_rotation) && e.dim_text_rotation != 0.0;
}

dwg::rendering::TextRequest DimTextRequestFor(const EntityInfo& e, const DimensionPlan* plan,
                                              const std::string& text) {
    dwg::rendering::TextRequest req;
    req.text = text;
    req.anchor = plan ? dwg::core::Vec2{plan->text_pos.x, plan->text_pos.y}
                      : dwg::core::Vec2{e.center.x, e.center.y};
    if (e.dim_block_handle != 0) {
        req.horizontal_align = e.text_h_align;
        req.vertical_align = e.text_v_align;
    } else if (plan != nullptr) {
        req.horizontal_align = 1;
        req.vertical_align = 2;
    }
    req.height = e.dim_text_height > 0.0 ? e.dim_text_height : 1.0;
    req.rotation = plan ? plan->text_rotation : e.rotation;
    auto [main_font, big_font] =
        dwg::rendering::StyleShxFonts::Pair(e.style_font_file, e.style_bigfont_file);
    req.main_font = std::move(main_font);
    req.big_font = std::move(big_font);
    auto ttf = dwg::rendering::StyleTtfFonts::Resolve(e.style_font_file);
    req.ttf_font = std::move(ttf.primary);
    req.ttf_cjk_font = std::move(ttf.cjk);
    return req;
}

}

std::optional<DimensionPlan> PlanLinearDimension(const EntityInfo& e) {
    if (e.dim_subtype != 0 && e.dim_subtype != 1) return std::nullopt;
    if (e.vertices.size() < 3) return std::nullopt;
    const Vec2 x1{e.vertices[0].x, e.vertices[0].y};
    const Vec2 x2{e.vertices[1].x, e.vertices[1].y};
    const Vec2 def{e.vertices[2].x, e.vertices[2].y};
    const double z = e.center.z;

    const Vec2 d = Sub(x2, x1);
    const double span = Hypot(d);
    if (span < kEps) return std::nullopt;

    Vec2 dir;
    if (e.dim_subtype == 0) {
        dir = {std::cos(e.dim_line_rotation), std::sin(e.dim_line_rotation)};
    } else {
        dir = {d.x / span, d.y / span};
    }
    const Vec2 perp{-dir.y, dir.x};

    const auto foot = [&](Vec2 p) {
        const double t = Dot(Sub(p, def), dir);
        return Vec2{def.x + dir.x * t, def.y + dir.y * t};
    };
    const Vec2 f1 = foot(x1);
    const Vec2 f2 = foot(x2);
    const double len = Hypot(Sub(f2, f1));
    if (len < kEps || !std::isfinite(len)) return std::nullopt;

    DimensionPlan plan;
    const double ext_gap = DimExtGapOf(e);
    const double ext_beyond = DimExtBeyondOf(e);

    const double readable_angle = NormalizeReadable(std::atan2(dir.y, dir.x));
    const Vec2 readable_dir{std::cos(readable_angle), std::sin(readable_angle)};
    const Vec2 degenerate_perp{-readable_dir.y, readable_dir.x};
    for (const auto& pf : {std::pair{x1, f1}, {x2, f2}}) {
        const Vec2 u = Sub(pf.second, pf.first);
        const double ul = Hypot(u);
        const Vec2 un = ul < kEps ? degenerate_perp : Vec2{u.x / ul, u.y / ul};
        const DimensionSegment ext{
            ToPoint({pf.first.x + un.x * ext_gap, pf.first.y + un.y * ext_gap}, z),
            ToPoint({pf.second.x + un.x * ext_beyond, pf.second.y + un.y * ext_beyond}, z),
            true};
        plan.lines.push_back(ext);
    }

    const double style_arrow = DimArrowOf(e);

    double arrow = style_arrow;
    if (!(arrow > 0.0) || !std::isfinite(arrow))
        arrow = (style_arrow > 0.0 && std::isfinite(style_arrow)) ? style_arrow : kDimArrowLen;
    plan.arrow_length = arrow;

    const Vec2 along =
        Dot(Sub(f2, f1), dir) >= 0.0 ? dir : Vec2{-dir.x, -dir.y};

    const double th = DimTextHeightOf(e);
    const std::string render_text = DimensionRenderText(e);
    const double text_width =
        render_text.empty() ? 0.0 : dwg::rendering::TextBackend::EstimateWidth(render_text, th);
    bool text_outside_span = false;
    if (e.center.x != 0.0 || e.center.y != 0.0) {

        const double tp = Dot(Sub(Vec2{e.center.x, e.center.y}, f1), along);
        text_outside_span = tp < -len * 1e-6 || tp > len * (1.0 + 1e-6);
    }

    const double gap = DimTextGapOf(e);
    const Vec2 mid{(f1.x + f2.x) / 2.0, (f1.y + f2.y) / 2.0};

    const bool explicit_text_rotation =
        std::isfinite(e.dim_text_rotation) && e.dim_text_rotation != 0.0;
    if (e.center.x != 0.0 || e.center.y != 0.0) {
        plan.text_pos = e.center;

        const double perp_signed = Dot(Sub(Vec2{e.center.x, e.center.y}, f1), perp);
        const double need = gap + 0.5 * th;
        if (!e.dim_style_resolved && !explicit_text_rotation &&
            std::abs(perp_signed) > 1e-9 && std::abs(perp_signed) < need - 1e-9) {
            const double side = perp_signed < 0.0 ? -1.0 : 1.0;
            const double along_at = Dot(Sub(Vec2{e.center.x, e.center.y}, f1), along);
            plan.text_pos = ToPoint(
                {f1.x + along.x * along_at + perp.x * side * need,
                 f1.y + along.y * along_at + perp.y * side * need},
                z);
        }
    } else {
        const double lift = gap + 0.5 * th;
        plan.text_pos = ToPoint({mid.x + perp.x * lift, mid.y + perp.y * lift}, z);
    }

    const double ink_center_lift =
        0.5 * (dwg::rendering::ShxTextShapes::kEmFactor - 1.0) * th;

    plan.text_rotation =
        explicit_text_rotation
            ? e.dim_text_rotation
            : (e.rotation != 0.0 ? e.rotation : NormalizeReadable(std::atan2(dir.y, dir.x)));
    if (explicit_text_rotation) {

        plan.text_pos.x += -std::sin(plan.text_rotation) * ink_center_lift;
        plan.text_pos.y += std::cos(plan.text_rotation) * ink_center_lift;
    } else {
        plan.text_pos.x += perp.x * ink_center_lift;
        plan.text_pos.y += perp.y * ink_center_lift;
    }

    double ink_lo = 0.0;
    double ink_hi = 0.0;
    bool has_ink_span = false;

    if (!render_text.empty() && !e.style_font_file.empty()) {
        const dwg::rendering::TextRequest treq = DimTextRequestFor(e, &plan, render_text);
        dwg::core::Box3 tbox = dwg::rendering::TextInkBoxWorld(treq);
        if (tbox.IsValid()) {

            const double rot_cs = std::cos(treq.rotation);
            const double rot_sn = std::sin(treq.rotation);
            const bool rotated = std::abs(rot_sn) > 1e-12 || rot_cs < 0.0;
            bool rotate_from_local = false;
            if (rotated) {
                dwg::rendering::TextRequest local_req = treq;
                local_req.rotation = 0.0;
                const dwg::core::Box3 lbox = dwg::rendering::TextInkBoxWorld(local_req);
                if (lbox.IsValid()) {
                    tbox = lbox;
                    rotate_from_local = true;
                }
            }
            ink_lo = std::numeric_limits<double>::infinity();
            ink_hi = -std::numeric_limits<double>::infinity();
            for (const double lx : {tbox.MinX(), tbox.MaxX()}) {
                for (const double ly : {tbox.MinY(), tbox.MaxY()}) {
                    double x = lx;
                    double y = ly;
                    if (rotate_from_local) {
                        const double dx = lx - treq.anchor.x;
                        const double dy = ly - treq.anchor.y;
                        x = treq.anchor.x + rot_cs * dx - rot_sn * dy;
                        y = treq.anchor.y + rot_sn * dx + rot_cs * dy;
                    }
                    const double t = (x - f1.x) * along.x + (y - f1.y) * along.y;
                    ink_lo = std::min(ink_lo, t);
                    ink_hi = std::max(ink_hi, t);
                }
            }
            has_ink_span = std::isfinite(ink_lo) && std::isfinite(ink_hi);
        }
    }

    const bool inner = len >= 2.0 * arrow + 2.0 * gap;
    if (inner) {

        double left_ext = 0.0;
        double right_ext = 0.0;
        if (text_outside_span) {
            if (has_ink_span) {
                if (ink_hi > len) right_ext = ink_hi + gap - len;
                if (ink_lo < 0.0) left_ext = gap - ink_lo;
            } else {
                const double tp = Dot(Sub(Vec2{e.center.x, e.center.y}, f1), along);
                const double half_w = 0.5 * text_width;
                if (tp > len) right_ext = tp + half_w + gap - len;
                else if (tp < 0.0) left_ext = -tp + half_w + gap;
            }
        }
        plan.lines.push_back(
            {ToPoint({f1.x - along.x * left_ext, f1.y - along.y * left_ext}, z),
             ToPoint({f2.x + along.x * right_ext, f2.y + along.y * right_ext}, z)});
        plan.arrows.push_back({ToPoint(f1, z), -along.x, -along.y});
        plan.arrows.push_back({ToPoint(f2, z), along.x, along.y});
    } else {

        double ext_left = arrow;
        double ext_right = arrow;
        if (text_outside_span) {
            if (has_ink_span) {
                if (ink_hi > len)
                    ext_right = std::max(ext_right, ink_hi + gap - len - arrow);
                if (ink_lo < 0.0) ext_left = std::max(ext_left, gap - ink_lo - arrow);
            } else {
                const double tp = Dot(Sub(Vec2{e.center.x, e.center.y}, f1), along);
                const double half_w = 0.5 * text_width;
                if (tp > len) {
                    ext_right = std::max(ext_right, tp + half_w + gap - len - arrow);
                } else if (tp < 0.0) {
                    ext_left = std::max(ext_left, -tp + half_w + gap - arrow);
                }
            }
        }
        plan.lines.push_back(
            {ToPoint({f1.x - along.x * arrow, f1.y - along.y * arrow}, z),
             ToPoint({f1.x - along.x * (arrow + ext_left), f1.y - along.y * (arrow + ext_left)}, z)});
        plan.lines.push_back(
            {ToPoint({f2.x + along.x * arrow, f2.y + along.y * arrow}, z),
             ToPoint({f2.x + along.x * (arrow + ext_right), f2.y + along.y * (arrow + ext_right)}, z)});

        plan.lines.push_back({ToPoint(f1, z), ToPoint(f2, z)});
        plan.arrows.push_back({ToPoint(f1, z), along.x, along.y});
        plan.arrows.push_back({ToPoint(f2, z), -along.x, -along.y});
    }

    if (!render_text.empty() && !plan.lines.empty()) {
        const Vec2 tp{plan.text_pos.x, plan.text_pos.y};
        const double perp_dist = std::abs(Dot(Sub(tp, f1), perp));
        const bool text_clear_of_line = perp_dist >= gap + 0.5 * th - 1e-9;
        if (!text_clear_of_line) {
            plan.lines = NotchAroundTextBox(plan.lines, plan.text_pos, plan.text_rotation,
                                           render_text, th, gap);
        }
    }
    return plan;
}

std::array<Point, 3> DimensionArrowRing(const DimensionArrow& arrow, double len) {
    const double w = len * kDimArrowWidthRatio;
    const double bx = arrow.tip.x - arrow.dir_x * len;
    const double by = arrow.tip.y - arrow.dir_y * len;
    const double px = -arrow.dir_y * w / 2.0;
    const double py = arrow.dir_x * w / 2.0;
    return {arrow.tip, Point{bx + px, by + py, arrow.tip.z},
            Point{bx - px, by - py, arrow.tip.z}};
}

double DimensionTextHalfWidth(const std::string& text, double height) {

    return dwg::rendering::TextBackend::EstimateWidth(text, height) / 2.0;
}

namespace {

std::string FixedDec(double v, int dec) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", dec, v);
    return buf;
}

std::string FormatMeasurementStyle(double v, int dec) {
    std::string s = FixedDec(v, dec);
    if (const auto dot = s.find('.'); dot != std::string::npos) {
        std::size_t end = s.size();
        while (end > dot + 1 && s[end - 1] == '0') --end;
        if (end == dot + 1) end = dot;
        s.resize(end);
    }
    return s;
}

std::string DecimalText(double v, int dec, bool suppress_leading, bool suppress_trailing) {
    std::string s = FixedDec(v, dec);
    if (suppress_trailing && s.find('.') != std::string::npos) {
        std::size_t end = s.size();
        while (end > 0 && s[end - 1] == '0') --end;
        if (end > 0 && s[end - 1] == '.') --end;
        s.resize(end);
    }
    if (suppress_leading) {
        const bool neg = s.rfind("-0.", 0) == 0;
        if (neg || s.rfind("0.", 0) == 0) s.erase(neg ? 1 : 0, 1);
    }
    return s;
}

}

std::string FormatDimensionValue(double value, double dim_rnd, int dim_dec,
                                 int dim_zin, bool style_tail_decoded) {
    if (!std::isfinite(value)) return "";
    double v = value;

    if (std::isfinite(dim_rnd) && dim_rnd > 0.0) v = std::nearbyint(v / dim_rnd) * dim_rnd;
    const int dec = std::clamp(dim_dec, 0, 8);
    if (!style_tail_decoded) return FormatMeasurementStyle(v, dec);

    return DecimalText(v, dec, (dim_zin & 0b0100) != 0, (dim_zin & 0b1000) != 0);
}

std::string FormatAngularDimensionValue(double measurement_rad, int dim_adec, int dim_dec,
                                        int dim_azin, int dim_aunit, bool style_tail_decoded) {
    if (!std::isfinite(measurement_rad)) return "";

    const double deg = measurement_rad * (180.0 / kPi);

    const int dec = std::clamp(style_tail_decoded ? (dim_adec >= 0 ? dim_adec : dim_dec) : 3,
                               0, 8);

    if (!style_tail_decoded || dim_aunit != 0) return FormatMeasurementStyle(deg, dec) + "°";

    return DecimalText(deg, dec, (dim_azin & 0b01) != 0, (dim_azin & 0b10) != 0) + "°";
}

std::string ApplyDimPost(std::string_view main_value, std::string_view dimpost) {
    if (dimpost.empty()) return std::string(main_value);
    const auto pos = dimpost.find("<>");
    if (pos == std::string_view::npos)
        return std::string(main_value) + std::string(dimpost);
    std::string out(dimpost.substr(0, pos));
    out += main_value;
    out += dimpost.substr(pos + 2);
    return out;
}

std::string ComposeDimensionDisplayText(const DimensionDisplayParams& p) {

    const bool linear_or_aligned = p.subtype == 0 || p.subtype == 1;
    const bool angular = p.subtype == 4 || p.subtype == 5;
    const bool radial_or_diametric = p.subtype == 2 || p.subtype == 3;
    const bool ordinate = p.subtype == 6;
    const std::string& raw = p.user_text;

    const auto resolve = [&](const std::string& main_value) {
        if (raw.empty()) return ApplyDimPost(main_value, p.dim_post);
        if (const auto ph = raw.find("<>"); ph != std::string::npos)
            return raw.substr(0, ph) + main_value + raw.substr(ph + 2);
        return raw;
    };
    if (linear_or_aligned) {
        return resolve(FormatDimensionValue(p.measurement, p.dim_rnd, p.dim_dec, p.dim_zin,
                                            p.tail_decoded));
    }
    if (angular) {
        return resolve(FormatAngularDimensionValue(p.measurement, p.dim_adec, p.dim_dec,
                                                   p.dim_azin, p.dim_aunit, p.tail_decoded));
    }
    if (radial_or_diametric) {

        return resolve(std::string(p.subtype == 2 ? "R" : "Ø") +
                       FormatDimensionValue(p.measurement, p.dim_rnd, p.dim_dec, p.dim_zin,
                                            p.tail_decoded));
    }
    if (ordinate) {

        return resolve(FormatDimensionValue(p.measurement, 0.0, p.dim_dec, p.dim_zin,
                                            p.tail_decoded));
    }
    if (!raw.empty()) return raw;
    std::ostringstream os;
    os << std::setprecision(12) << p.measurement;
    return os.str();
}

EntityInfo DimRenderInfo(const Database& db, const EntityInfo& dim) {
    if (dim.type != "Dimension" || dim.dim_block_handle == 0) return dim;
    const auto& entities = db.Entities();
    const auto& blocks = db.BlockHeaders();
    if (const auto* m = FindDimBlockText(dim.dim_block_handle, entities, blocks)) {
        EntityInfo out = dim;
        ApplyDimBlockText(out, *m);
        return out;
    }
    return dim;
}

std::string DimensionRenderText(const EntityInfo& e) {

    if (!e.text.empty()) return e.text;

    DimensionDisplayParams p;
    p.subtype = e.dim_subtype;
    p.measurement = e.measurement;
    p.user_text = e.dim_user_text;
    return ComposeDimensionDisplayText(p);
}

std::string DimensionTextRendered(const EntityInfo& e) {

    std::string rendered = DimensionRenderText(e);
    if (rendered.empty()) return rendered;
    try {
        rendered = dwg::rendering::MTextParser::InlineStacks(rendered);
    } catch (...) {

    }
    for (char& c : rendered)
        if (c == '\n') c = ' ';
    const auto not_space = [](unsigned char c) { return c != ' ' && c != '\t' && c != '\r' && c != '\n'; };
    std::size_t b = 0;
    while (b < rendered.size() && !not_space(static_cast<unsigned char>(rendered[b]))) ++b;
    std::size_t epos = rendered.size();
    while (epos > b && !not_space(static_cast<unsigned char>(rendered[epos - 1]))) --epos;
    return rendered.substr(b, epos - b);
}

namespace {

bool HasCjkCode(const std::string& text) {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto b = static_cast<unsigned char>(text[i]);
        char32_t cp = 0;
        int extra = 0;
        if (b < 0x80) {
            cp = b;
        } else if ((b & 0xE0) == 0xC0 && i + 1 < text.size()) {
            cp = static_cast<char32_t>((b & 0x1Fu) << 6) |
                 (static_cast<unsigned char>(text[i + 1]) & 0x3Fu);
            extra = 1;
        } else if ((b & 0xF0) == 0xE0 && i + 2 < text.size()) {
            cp = static_cast<char32_t>((b & 0x0Fu) << 12) |
                 (static_cast<char32_t>(static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(text[i + 2]) & 0x3Fu);
            extra = 2;
        } else if ((b & 0xF8) == 0xF0 && i + 3 < text.size()) {
            cp = static_cast<char32_t>((b & 0x07u) << 18) |
                 (static_cast<char32_t>(static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 12) |
                 (static_cast<char32_t>(static_cast<unsigned char>(text[i + 2]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(text[i + 3]) & 0x3Fu);
            extra = 3;
        } else {
            cp = 0xFFFD;
        }
        if ((cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0xA4CF) ||
            (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF) ||
            (cp >= 0xFF00 && cp <= 0xFF60))
            return true;
        i += extra + 1;
    }
    return false;
}

double TextPerpHalf(const std::string& text, double height) {
    constexpr double kLatinEmFactor = 1.3960631;
    constexpr double kCjkEmFactor = 1.4483;
    return kDimTextBoxHalfInEm * (HasCjkCode(text) ? kCjkEmFactor : kLatinEmFactor) * height;
}

Point AtAlong(const Point& a, double dx, double dy, double t) {
    return Point{a.x + dx * t, a.y + dy * t, a.z};
}

}

std::vector<DimensionSegment> NotchAroundTextBox(const std::vector<DimensionSegment>& segs,
                                                 const Point& center, double rotation,
                                                 const std::string& text, double text_height,
                                                 double gap) {
    const double hx = DimensionTextHalfWidth(text, text_height);
    std::vector<DimensionSegment> kept;
    kept.reserve(segs.size() + 2);

    if (text.empty() || hx <= 0.0 || text_height <= 0.0) return segs;

    const double hy = TextPerpHalf(text, text_height) * (1.0 - 1e-3);

    const double ux = std::cos(rotation), uy = std::sin(rotation);
    const double vx = -uy, vy = ux;
    for (std::size_t idx = 0; idx < segs.size(); ++idx) {
        const auto& seg = segs[idx];
        const double dx = seg.b.x - seg.a.x, dy = seg.b.y - seg.a.y;
        const double len = std::sqrt(dx * dx + dy * dy);
        if (len <= 1e-9) {
            kept.push_back(seg);
            continue;
        }

        const double ax = (seg.a.x - center.x) * ux + (seg.a.y - center.y) * uy;
        const double ay = (seg.a.x - center.x) * vx + (seg.a.y - center.y) * vy;
        const double bx = (seg.b.x - center.x) * ux + (seg.b.y - center.y) * uy;
        const double by = (seg.b.x - center.x) * vx + (seg.b.y - center.y) * vy;

        const double pp[4] = {-(bx - ax), bx - ax, -(by - ay), by - ay};
        const double qq[4] = {ax + hx, hx - ax, ay + hy, hy - ay};
        double tE = 0.0, tL = 1.0;
        bool hit = true;
        for (int i = 0; i < 4; ++i) {
            if (std::abs(pp[i]) < 1e-12) {
                if (qq[i] < 0) { hit = false; break; }
                continue;
            }
            const double r = qq[i] / pp[i];
            if (pp[i] < 0) {
                if (r > tL) { hit = false; break; }
                if (r > tE) tE = r;
            } else {
                if (r < tE) { hit = false; break; }
                if (r < tL) tL = r;
            }
        }

        if (!hit || tL - tE <= 1e-12) {
            kept.push_back(seg);
            continue;
        }

        const double g = gap / len;
        const double c0 = tE - g, c1 = tL + g;
        bool any_kept = false;
        if (c0 > 1e-9) {
            kept.push_back({seg.a, AtAlong(seg.a, dx, dy, c0)});
            any_kept = true;
        }
        if (c1 < 1.0 - 1e-9) {
            kept.push_back({AtAlong(seg.a, dx, dy, c1), seg.b});
            any_kept = true;
        }

        (void)any_kept;
    }
    return kept;
}

namespace {

std::optional<Vec2> LineIntersect(const Vec2& a, const Vec2& b, const Vec2& c,
                                  const Vec2& d) {
    const double d1x = b.x - a.x, d1y = b.y - a.y;
    const double d2x = d.x - c.x, d2y = d.y - c.y;
    const double den = d1x * d2y - d1y * d2x;
    if (std::abs(den) < 1e-12) return std::nullopt;
    const double t = ((c.x - a.x) * d2y - (c.y - a.y) * d2x) / den;
    return Vec2{a.x + d1x * t, a.y + d1y * t};
}

std::pair<Vec2, Vec2> PickRaysByMeasurement(const Vec2& a, const Vec2& b, const Vec2& c,
                                            const Vec2& d, const Vec2& v,
                                            double measurement_rad) {
    const auto Far = [&](const Vec2& p, const Vec2& q) {
        return Hypot(Sub(p, v)) > Hypot(Sub(q, v)) ? p : q;
    };
    const std::pair<Vec2, Vec2> fallback{Far(a, b), Far(c, d)};
    double target = std::abs(measurement_rad) * (180.0 / kPi);
    while (target > 180.0) target = 360.0 - target;
    if (!std::isfinite(target) || target <= 1e-9) return fallback;

    const auto Ang = [&](const Vec2& p) {
        return std::atan2(p.y - v.y, p.x - v.x) * (180.0 / kPi);
    };
    const std::pair<Vec2, Vec2> candidates[4] = {{a, c}, {a, d}, {b, c}, {b, d}};
    std::pair<Vec2, Vec2> best = fallback;
    double best_err = std::numeric_limits<double>::max();
    for (const auto& [p, q] : candidates) {
        if (Hypot(Sub(p, v)) < 1e-9 || Hypot(Sub(q, v)) < 1e-9) continue;
        double diff = Ang(q) - Ang(p);
        while (diff > 180.0) diff -= 360.0;
        while (diff <= -180.0) diff += 360.0;
        const double err = std::abs(std::abs(diff) - target);
        if (err < best_err) {
            best_err = err;
            best = {p, q};
        }
    }
    return best_err <= 0.5 ? best : fallback;
}

std::optional<DimensionPlan> FillAngular(const EntityInfo& e, const Vec2& v, const Vec2& x1,
                                         const Vec2& x2, double a1, double a2, double ad,
                                         double r) {
    double sweep = a2 - a1;
    while (sweep > kPi) sweep -= 2 * kPi;
    while (sweep <= -kPi) sweep += 2 * kPi;
    if (e.dim_subtype == 4 && e.measurement > kPi + 1e-9) {

        sweep = sweep > 0 ? sweep - 2 * kPi : sweep + 2 * kPi;
    }

    const double lo = sweep >= 0 ? a1 : a2;
    const double hi = lo + std::abs(sweep);
    if (hi - lo < 1e-9) return std::nullopt;

    DimensionPlan plan;
    const double z = e.center.z;
    const double ext_gap = DimExtGapOf(e);
    const double ext_beyond = DimExtBeyondOf(e);

    plan.arrow_length = DimArrowOf(e);

    const auto P = [&](double ang) {
        return Vec2{v.x + r * std::cos(ang), v.y + r * std::sin(ang)};
    };
    constexpr int kSeg = 48;
    Vec2 prev = P(lo);
    for (int i = 1; i <= kSeg; ++i) {
        const Vec2 p = P(lo + (hi - lo) * i / kSeg);
        plan.lines.push_back({ToPoint(prev, z), ToPoint(p, z)});
        prev = p;
    }

    for (const auto& [p, ep] : {std::pair<Vec2, Vec2>{x1, P(a1)}, {x2, P(a2)}}) {
        Vec2 u = Sub(ep, p);
        double ul = Hypot(u);
        if (ul < 1e-9) {

            u = Sub(ep, v);
            ul = Hypot(u);
        }
        if (ul < 1e-9) continue;
        u = {u.x / ul, u.y / ul};
        const DimensionSegment ext{
            ToPoint({p.x + u.x * ext_gap, p.y + u.y * ext_gap}, z),
            ToPoint({ep.x + u.x * ext_beyond, ep.y + u.y * ext_beyond}, z), true};
        plan.lines.push_back(ext);
    }

    plan.arrows.push_back({ToPoint(P(lo), z), std::sin(lo), -std::cos(lo)});
    plan.arrows.push_back({ToPoint(P(hi), z), -std::sin(hi), std::cos(hi)});

    const double mid_ang = lo + 0.5 * (hi - lo);
    (void)ad;
    const bool explicit_text_rotation = HasExplicitTextRotation(e);
    plan.text_pos = (e.center.x != 0.0 || e.center.y != 0.0)
                        ? e.center
                        : ToPoint(P(mid_ang), z);
    plan.text_rotation =
        explicit_text_rotation ? e.dim_text_rotation : NormalizeReadable(mid_ang + kPi / 2.0);
    LiftEmCenterAboveInk(e, plan);

    const double th = DimTextHeightOf(e);
    const std::string render_text = DimensionRenderText(e);
    if (!render_text.empty() && !plan.lines.empty()) {
        plan.lines = NotchAroundTextBox(plan.lines, plan.text_pos, plan.text_rotation,
                                       render_text, th, DimTextGapOf(e));
    }
    return plan;
}

}

std::optional<DimensionPlan> PlanAngularDimension(const EntityInfo& e) {
    if (e.dim_subtype != 4 && e.dim_subtype != 5) return std::nullopt;
    if (e.vertices.size() < 4) return std::nullopt;
    const auto P = [&](std::size_t i) { return Vec2{e.vertices[i].x, e.vertices[i].y}; };

    Vec2 v;
    Vec2 x1, x2;
    Vec2 def;
    if (e.dim_subtype == 4) {

        def = P(0);
        x1 = P(1);
        x2 = P(2);
        v = P(3);
    } else {

        if (e.vertices.size() < 5) return std::nullopt;
        def = P(0);
        const Vec2 a = P(1), b = P(2), c = P(3), d = P(4);
        const auto inter = LineIntersect(a, b, c, d);
        if (!inter) return std::nullopt;
        v = *inter;
        const auto rays = PickRaysByMeasurement(a, b, c, d, v, e.measurement);
        x1 = rays.first;
        x2 = rays.second;
    }

    const double r = Hypot(Sub(def, v));
    if (r < 1e-9 || !std::isfinite(r)) return std::nullopt;

    double ad;
    if (e.dim_subtype == 4) {
        ad = std::atan2(def.y - v.y, def.x - v.x);
    } else {
        const Vec2 adir = (e.center.x != 0.0 || e.center.y != 0.0)
                              ? Vec2{e.center.x, e.center.y}
                              : Vec2{(x1.x + x2.x) / 2.0, (x1.y + x2.y) / 2.0};
        ad = std::atan2(adir.y - v.y, adir.x - v.x);
    }
    return FillAngular(e, v, x1, x2, std::atan2(x1.y - v.y, x1.x - v.x),
                       std::atan2(x2.y - v.y, x2.x - v.x), ad, r);
}

std::optional<DimensionPlan> PlanRadialDimension(const EntityInfo& e) {
    if (e.dim_subtype != 2) return std::nullopt;
    if (e.vertices.size() < 2) return std::nullopt;
    const Vec2 center{e.vertices[0].x, e.vertices[0].y};
    const Vec2 arc{e.vertices[1].x, e.vertices[1].y};
    const double z = e.center.z;
    const Vec2 in0 = Sub(center, arc);
    const double il = Hypot(in0);
    if (il < 1e-9) return std::nullopt;
    const Vec2 inward{in0.x / il, in0.y / il};
    const Vec2 outward{-inward.x, -inward.y};

    const Vec2 anchor = (e.center.x != 0.0 || e.center.y != 0.0)
                            ? Vec2{e.center.x, e.center.y}
                            : Vec2{(center.x + arc.x) / 2.0, (center.y + arc.y) / 2.0};
    const double arrow = DimArrowOf(e);
    const bool explicit_rot = HasExplicitTextRotation(e);

    const bool session_explicit = explicit_rot && !e.dim_style_resolved;
    RadialTextAnchor explicit_anchor;
    Vec2 geom = anchor;
    if (session_explicit) {

        const double along_mt = Dot(Sub(anchor, arc), inward);
        const Vec2 lead_mt = along_mt >= 0.0 ? inward : outward;
        explicit_anchor = ResolveRadialExplicitText(e, anchor, lead_mt);
        geom = explicit_anchor.loc;
    }
    const double along = Dot(Sub(geom, arc), inward);
    const Vec2 lead = along >= 0.0 ? inward : Vec2{-inward.x, -inward.y};
    const double dist = std::abs(along);
    const bool outside = Dot(lead, outward) > 0.5;

    DimensionPlan plan;
    plan.arrow_length = arrow;
    plan.arrows.push_back({ToPoint(arc, z), -lead.x, -lead.y});

    if (outside) plan.lines.push_back({ToPoint(center, z), ToPoint(arc, z)});
    if (dist > arrow) {
        const Vec2 base{arc.x + lead.x * arrow, arc.y + lead.y * arrow};
        Vec2 end{arc.x + lead.x * dist, arc.y + lead.y * dist};
        if (session_explicit && explicit_anchor.centered) {
            const double brk = ExplicitRadialBreak(e, DimTextHeightOf(e), DimTextGapOf(e));
            end = Vec2{explicit_anchor.pos.x - explicit_anchor.sign * brk,
                       explicit_anchor.pos.y};
        }
        if (Hypot(Sub(end, base)) > 1e-9)
            plan.lines.push_back({ToPoint(base, z), ToPoint(end, z)});
    }
    plan.text_pos = ToPoint(anchor, z);

    plan.text_rotation = explicit_rot ? e.dim_text_rotation
                                      : NormalizeReadable(std::atan2(lead.y, lead.x));
    if (session_explicit && explicit_anchor.landing) {

        plan.lines.push_back(
            {ToPoint(geom, z),
             ToPoint({geom.x + explicit_anchor.sign * arrow, geom.y}, z)});
    }
    LiftEmCenterAboveInk(e, plan);
    if (!session_explicit) {
        const double th = DimTextHeightOf(e);
        const double gap = DimTextGapOf(e);
        const std::string render_text = DimensionRenderText(e);
        if (!render_text.empty() && !plan.lines.empty()) {
            const Vec2 tp{plan.text_pos.x, plan.text_pos.y};
            if (DistanceToLine(tp, arc, lead) < gap + 0.5 * th - 1e-9) {
                plan.lines = NotchAroundTextBox(plan.lines, plan.text_pos, plan.text_rotation,
                                               render_text, th, gap);
            }
        }
    }
    return plan;
}

std::optional<DimensionPlan> PlanDiametricDimension(const EntityInfo& e) {
    if (e.dim_subtype != 3) return std::nullopt;
    if (e.vertices.size() < 2) return std::nullopt;
    const Vec2 p1{e.vertices[0].x, e.vertices[0].y};
    const Vec2 p2{e.vertices[1].x, e.vertices[1].y};
    const double z = e.center.z;
    const double len = Hypot(Sub(p2, p1));
    if (len < 1e-9) return std::nullopt;
    const Vec2 dir{(p2.x - p1.x) / len, (p2.y - p1.y) / len};

    const Vec2 mid{(p1.x + p2.x) / 2.0, (p1.y + p2.y) / 2.0};
    const Vec2 anchor = (e.center.x != 0.0 || e.center.y != 0.0)
                            ? Vec2{e.center.x, e.center.y}
                            : mid;
    const double arrow = DimArrowOf(e);
    const bool explicit_rot = HasExplicitTextRotation(e);
    const bool session_explicit = explicit_rot && !e.dim_style_resolved;

    const Vec2 outward{p1.x - mid.x, p1.y - mid.y};
    const double half = Hypot(outward);
    Vec2 u = half > 1e-12 ? Vec2{outward.x / half, outward.y / half} : Vec2{-dir.x, -dir.y};

    const bool inside = session_explicit && Hypot(Sub(anchor, mid)) < half - 1e-9;
    const Vec2 lead = inside ? Vec2{-u.x, -u.y} : u;

    RadialTextAnchor explicit_anchor;
    Vec2 geom = anchor;
    if (session_explicit) {
        explicit_anchor = ResolveRadialExplicitText(e, anchor, lead);
        geom = explicit_anchor.loc;
    }
    const double along = Dot(Sub(geom, p1), dir);

    DimensionPlan plan;
    plan.arrow_length = arrow;
    plan.text_pos = ToPoint(anchor, z);
    plan.text_rotation = explicit_rot ? e.dim_text_rotation
                                      : NormalizeReadable(std::atan2(dir.y, dir.x));
    const auto centered_end = [&](Vec2 end) -> Vec2 {
        if (session_explicit && explicit_anchor.centered) {
            const double brk = ExplicitRadialBreak(e, DimTextHeightOf(e), DimTextGapOf(e));
            return Vec2{explicit_anchor.pos.x - explicit_anchor.sign * brk,
                        explicit_anchor.pos.y};
        }
        return end;
    };

    if (along > len * (1.0 + 1e-9) || along < -len * 1e-9) {

        const bool text_at_p2 = along > len / 2.0;
        const Vec2 tip = text_at_p2 ? p2 : p1;
        const Vec2 far = text_at_p2 ? p1 : p2;
        const Vec2 outward_dir = text_at_p2 ? dir : Vec2{-dir.x, -dir.y};
        const Vec2 inward_dir = Vec2{-outward_dir.x, -outward_dir.y};
        plan.arrows.push_back({ToPoint(tip, z), inward_dir.x, inward_dir.y});
        plan.arrows.push_back({ToPoint(far, z), outward_dir.x, outward_dir.y});
        plan.lines.push_back({ToPoint(p1, z), ToPoint(p2, z)});
        const double anchor_out = text_at_p2 ? along - len : -along;
        if (anchor_out > arrow) {
            Vec2 end = centered_end(
                Vec2{tip.x + outward_dir.x * anchor_out, tip.y + outward_dir.y * anchor_out});
            Vec2 base{tip.x + outward_dir.x * arrow, tip.y + outward_dir.y * arrow};
            if (Hypot(Sub(end, base)) > 1e-9)
                plan.lines.push_back({ToPoint(base, z), ToPoint(end, z)});
        }
        plan.lines.push_back(
            {ToPoint({far.x + inward_dir.x * arrow, far.y + inward_dir.y * arrow}, z),
             ToPoint({far.x + inward_dir.x * arrow * 2.0, far.y + inward_dir.y * arrow * 2.0},
                     z)});
    } else if (inside) {

        plan.arrows.push_back({ToPoint(p1, z), -dir.x, -dir.y});
        const Vec2 base{p1.x + lead.x * arrow, p1.y + lead.y * arrow};
        Vec2 end = centered_end(geom);
        if (Hypot(Sub(base, end)) > 1e-9)
            plan.lines.push_back({ToPoint(base, z), ToPoint(end, z)});
    } else {

        plan.lines.push_back({ToPoint(p1, z), ToPoint(p2, z)});
        plan.arrows.push_back({ToPoint(p1, z), -dir.x, -dir.y});
        plan.arrows.push_back({ToPoint(p2, z), dir.x, dir.y});
    }
    if (session_explicit && explicit_anchor.landing) {
        plan.lines.push_back(
            {ToPoint(geom, z),
             ToPoint({geom.x + explicit_anchor.sign * arrow, geom.y}, z)});
    }

    LiftEmCenterAboveInk(e, plan);
    if (!session_explicit) {
        const double th = DimTextHeightOf(e);
        const double gap = DimTextGapOf(e);
        const std::string render_text = DimensionRenderText(e);
        if (!render_text.empty() && !plan.lines.empty()) {
            const Vec2 tp{plan.text_pos.x, plan.text_pos.y};
            if (DistanceToLine(tp, p1, dir) < gap + 0.5 * th - 1e-9) {
                plan.lines = NotchAroundTextBox(plan.lines, plan.text_pos, plan.text_rotation,
                                               render_text, th, gap);
            }
        }
    }
    return plan;
}

std::optional<DimensionPlan> PlanOrdinateDimension(const EntityInfo& e) {
    if (e.dim_subtype != 6) return std::nullopt;
    if (e.vertices.size() < 3) return std::nullopt;
    const Vec2 origin{e.vertices[0].x, e.vertices[0].y};
    const Vec2 feat{e.vertices[1].x, e.vertices[1].y};
    const Vec2 lead{e.vertices[2].x, e.vertices[2].y};
    const double z = e.center.z;
    if (Hypot(Sub(feat, origin)) < kEps) return std::nullopt;

    DimensionPlan plan;
    plan.lines.push_back({ToPoint(origin, z), ToPoint(feat, z)});
    plan.lines.push_back({ToPoint(feat, z), ToPoint(lead, z)});
    plan.arrow_length = 0.0;

    plan.text_pos = (e.center.x != 0.0 || e.center.y != 0.0)
                        ? e.center
                        : Point{lead.x, lead.y, z};

    plan.text_rotation = NormalizeReadable(
        std::atan2(lead.y - feat.y, lead.x - feat.x));
    return plan;
}

std::optional<DimensionPlan> PlanDimension(const EntityInfo& e) {
    if (e.dim_subtype == 0 || e.dim_subtype == 1) return PlanLinearDimension(e);
    if (e.dim_subtype == 2) return PlanRadialDimension(e);
    if (e.dim_subtype == 3) return PlanDiametricDimension(e);
    if (e.dim_subtype == 4 || e.dim_subtype == 5) return PlanAngularDimension(e);
    if (e.dim_subtype == 6) return PlanOrdinateDimension(e);
    return std::nullopt;
}

}
