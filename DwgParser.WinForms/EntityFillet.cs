// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 圆角（AutoCAD FILLET 的「两条直线」分支）的几何部分。
///
/// 与倒角共用同一套角部基础几何（交点求解、外侧方向），差别只在连接方式：
/// 倒角是两点连线，圆角是与两线相切的圆弧。切点距交点 t = r / tan(θ/2)，
/// 圆心沿两条外侧方向的角平分线、距交点 r / sin(θ/2)——这两个式子由
/// 「圆心到两线距离均为 r」直接解出，不需要迭代求切点。
///
/// 弧的起止角存**弧度**（与 EntityRotate 的旋转角单位一致），按逆时针小弧给出：
/// 圆角弧的扫角是 π - θ，恒小于 π，若解出的起止角构成大弧就交换一次。
/// </summary>
internal static class EntityFillet
{
    private const double MinAngle = 1e-6;
    private const double MaxAngle = Math.PI - 1e-6;

    public static bool CanFillet(DwgEntity a, DwgEntity b) =>
        !ReferenceEquals(a, b)
        && a.Kind == DwgEntityType.Line
        && b.Kind == DwgEntityType.Line;

    /// <summary>
    /// 求解圆角。返回 false 时 reason 说明原因；半径必须为正且小于切点到交点的距离能力
    /// （半径大到切点落在线段起点的另一侧时，AutoCAD 同样会延长线段，这里按延长处理、不拒绝）。
    /// </summary>
    public static bool TryFillet(
        DwgEntity lineA, DwgEntity lineB, double radius,
        out (Vec2 Start, Vec2 End) newA,
        out (Vec2 Start, Vec2 End) newB,
        out (Vec2 Center, double Radius, double StartAngle, double EndAngle) arc,
        out string reason)
    {
        newA = default;
        newB = default;
        arc = default;
        reason = string.Empty;

        if (!CanFillet(lineA, lineB))
        {
            reason = "圆角仅支持两条不同直线";
            return false;
        }
        if (!(radius > 0) || !double.IsFinite(radius))
        {
            reason = "圆角半径必须为正数";
            return false;
        }
        if (!EntityChamfer.TryIntersectLines(lineA, lineB, out var p))
        {
            reason = "两条直线平行或重合，无法求圆角圆心";
            return false;
        }

        var (u1, keep1) = EntityChamfer.OuterDirection(lineA, p);
        var (u2, keep2) = EntityChamfer.OuterDirection(lineB, p);
        if (u1 is null || u2 is null)
        {
            reason = "直线长度退化，无法确定圆角方向";
            return false;
        }

        double dot = Math.Clamp(u1.Value.X * u2.Value.X + u1.Value.Y * u2.Value.Y, -1.0, 1.0);
        double theta = Math.Acos(dot);
        if (!double.IsFinite(theta) || theta < MinAngle || theta > MaxAngle)
        {
            reason = "两条直线夹角过小或接近共线，圆角无意义";
            return false;
        }

        double halfTan = Math.Tan(theta * 0.5);
        double halfSin = Math.Sin(theta * 0.5);
        if (Math.Abs(halfTan) < 1e-12 || Math.Abs(halfSin) < 1e-12)
        {
            reason = "夹角过小，圆角半径会推到极远处";
            return false;
        }

        double t = radius / halfTan;          // 切点距交点
        double od = radius / halfSin;         // 圆心距交点

        // 角平分线方向：两条外侧方向的单位和对角线；两者反向（θ 接近 π）时退化
        double bx = u1.Value.X + u2.Value.X, by = u1.Value.Y + u2.Value.Y;
        double blen = Math.Sqrt(bx * bx + by * by);
        if (!double.IsFinite(blen) || blen < 1e-12)
        {
            reason = "两条直线接近共线，角平分线退化";
            return false;
        }

        var center = new Vec2(p.X + bx / blen * od, p.Y + by / blen * od);
        var t1 = new Vec2(p.X + u1.Value.X * t, p.Y + u1.Value.Y * t);
        var t2 = new Vec2(p.X + u2.Value.X * t, p.Y + u2.Value.Y * t);

        // 切点应落在圆上（数值上检查，防止半角公式在极端角度下失配）
        if (Math.Abs(EntityChamfer.Distance(center, t1) - radius) > Math.Max(radius, 1.0) * 1e-6
            || Math.Abs(EntityChamfer.Distance(center, t2) - radius) > Math.Max(radius, 1.0) * 1e-6)
        {
            reason = "圆角切点与半径不自洽（角度过于极端）";
            return false;
        }

        double a1 = Math.Atan2(t1.Y - center.Y, t1.X - center.X);
        double a2 = Math.Atan2(t2.Y - center.Y, t2.X - center.X);
        // 逆时针小弧：扫角超过 π 说明方向反了，交换起止
        if (NormalizeAngle(a2 - a1) > Math.PI)
        {
            (a1, a2) = (a2, a1);
        }

        newA = (keep1, t1);
        newB = (keep2, t2);
        arc = (center, radius, a1, a2);
        return true;
    }

    /// <summary>
    /// 半径为 0 的「角接」：不生成弧，两条直线各自延伸到交点。
    /// AutoCAD 里 FILLET R=0 是最常用的角接手段（比 TRIM+EXTEND 两步省事），
    /// 几何上就是半径趋近 0 时切点的极限——直接取交点，避免走 tan(θ/2) 的数值放大。
    /// </summary>
    public static bool TryCorner(
        DwgEntity lineA, DwgEntity lineB,
        out (Vec2 Start, Vec2 End) newA,
        out (Vec2 Start, Vec2 End) newB,
        out string reason)
    {
        newA = default;
        newB = default;
        reason = string.Empty;

        if (!CanFillet(lineA, lineB))
        {
            reason = "角接仅支持两条不同直线";
            return false;
        }
        if (!EntityChamfer.TryIntersectLines(lineA, lineB, out var p))
        {
            reason = "两条直线平行或重合，没有可角接的交点";
            return false;
        }

        var (u1, keep1) = EntityChamfer.OuterDirection(lineA, p);
        var (u2, keep2) = EntityChamfer.OuterDirection(lineB, p);
        if (u1 is null || u2 is null)
        {
            reason = "直线长度退化，无法确定角接方向";
            return false;
        }

        // 近端直接落到交点：保留端不变，两条线在 P 汇合
        if (EntityChamfer.Distance(keep1, p) < 1e-12 || EntityChamfer.Distance(keep2, p) < 1e-12)
        {
            reason = "交点在直线端点上，角接无意义";
            return false;
        }

        newA = (keep1, p);
        newB = (keep2, p);
        return true;
    }

    /// <summary>归一到 [0, 2π)，用于判断逆时针扫角是否超过半圈。</summary>
    private static double NormalizeAngle(double a)
    {
        const double twoPi = Math.PI * 2;
        double r = a % twoPi;
        if (r < 0) r += twoPi;
        return r;
    }
}