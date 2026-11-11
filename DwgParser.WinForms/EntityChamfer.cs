// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 倒角（AutoCAD CHAMFER 的「两条直线」分支）的几何部分。
///
/// 只做直线对直线：这是倒角命令最常用的形态（图框角、型材端头、块边）。圆角（FILLET）
/// 要另算圆心与相切弧，多段线倒角还要改顶点序列与凸度，都不在这一层做——
/// 与其给出「看着差不多」的结果，不如先只覆盖能精确求解的这一族。
///
/// 几何：两线所在直线求交点 P，各自朝「远离 P 的一侧」取单位方向 u1/u2，
/// 距离 d 的倒角点在 P + u·(d / tan(θ/2))，θ 为两方向夹角。两个倒角点连线就是倒角线。
/// 用「远离 P」而不是「用户点选的那一侧」：本项目倒角先选中两条直线再输距离，
/// 没有点选侧的输入，取远端是唯一稳定且可预期的解释（AutoCAD 在无点选侧时同样按延线外侧处理）。
///
/// 交点求解、外侧方向、距离三个工具方法对 FILLET 同样适用，故开放为 internal：
/// 圆角与倒角在「两线角部处理」上共享同一套基础几何，各写一份迟早会走偏。
/// </summary>
internal static class EntityChamfer
{
    /// <summary>两线夹角过小时 tan(θ/2) 趋近 0，倒角点会被推到极远处；超出该角度范围直接拒绝。</summary>
    private const double MinAngle = 1e-6;
    private const double MaxAngle = Math.PI - 1e-6;

    public static bool CanChamfer(DwgEntity a, DwgEntity b) =>
        !ReferenceEquals(a, b)
        && a.Kind == DwgEntityType.Line
        && b.Kind == DwgEntityType.Line;

    /// <summary>
    /// 求解倒角。返回 false 时 reason 说明原因（平行/共线/夹角退化/距离非正）。
    /// 输出的新端点按「保留远端、把近端挪到倒角点」给出，调用方直接写回即可。
    /// </summary>
    public static bool TryChamfer(
        DwgEntity lineA, DwgEntity lineB, double d1, double d2,
        out (Vec2 Start, Vec2 End) newA,
        out (Vec2 Start, Vec2 End) newB,
        out (Vec2 Start, Vec2 End) chamfer,
        out string reason)
    {
        newA = default;
        newB = default;
        chamfer = default;
        reason = string.Empty;

        if (!CanChamfer(lineA, lineB))
        {
            reason = "倒角仅支持两条不同直线";
            return false;
        }
        if (!(d1 > 0) || !(d2 > 0) || !double.IsFinite(d1) || !double.IsFinite(d2))
        {
            reason = "倒角距离必须为正数";
            return false;
        }
        if (!TryIntersectLines(lineA, lineB, out var p))
        {
            reason = "两条直线平行或重合，无法求倒角交点";
            return false;
        }

        // 各自取「离交点更远」的端点方向，倒角点在远端保留、近端截断
        var (u1, keep1) = OuterDirection(lineA, p);
        var (u2, keep2) = OuterDirection(lineB, p);
        if (u1 is null || u2 is null)
        {
            reason = "直线长度退化，无法确定倒角方向";
            return false;
        }

        double dot = Math.Clamp(u1.Value.X * u2.Value.X + u1.Value.Y * u2.Value.Y, -1.0, 1.0);
        double theta = Math.Acos(dot);
        if (!double.IsFinite(theta) || theta < MinAngle || theta > MaxAngle)
        {
            reason = "两条直线夹角过小或接近共线，倒角无意义";
            return false;
        }

        double half = Math.Tan(theta * 0.5);
        if (!double.IsFinite(half) || Math.Abs(half) < 1e-12)
        {
            reason = "夹角过小，倒角点落在极远处";
            return false;
        }

        double t1 = d1 / half, t2 = d2 / half;
        if (!double.IsFinite(t1) || !double.IsFinite(t2)) return Fail(out reason, "倒角距离过大");

        var c1 = new Vec2(p.X + u1.Value.X * t1, p.Y + u1.Value.Y * t1);
        var c2 = new Vec2(p.X + u2.Value.X * t2, p.Y + u2.Value.Y * t2);

        double chamferLen = Distance(c1, c2);
        if (!double.IsFinite(chamferLen) || chamferLen < 1e-9)
            return Fail(out reason, "两个倒角点重合，距离太小");

        newA = (keep1, c1);
        newB = (keep2, c2);
        chamfer = (c1, c2);
        return true;
    }

    private static bool Fail(out string reason, string message)
    {
        reason = message;
        return false;
    }

    /// <summary>
    /// 朝远离交点的一侧取单位方向，同时返回应保留的远端端点。
    /// 端点恰与交点重合时退化到用另一端点——那说明该直线正好从交点出发。
    /// </summary>
    internal static (Vec2? Direction, Vec2 KeepEnd) OuterDirection(DwgEntity line, Vec2 p)
    {
        double dStart = Distance(line.Start, p);
        double dEnd = Distance(line.End, p);

        if (dEnd >= dStart)
        {
            double len = dEnd;
            if (len < 1e-12) return (null, line.End);
            return (new Vec2((line.End.X - p.X) / len, (line.End.Y - p.Y) / len), line.End);
        }

        // 远端是 Start：方向指向 Start，保留端也是 Start
        double l = dStart;
        if (l < 1e-12) return (null, line.Start);
        return (new Vec2((line.Start.X - p.X) / l, (line.Start.Y - p.Y) / l), line.Start);
    }

    /// <summary>两线所在直线的交点（无限延长）；平行或重合返回 false。</summary>
    internal static bool TryIntersectLines(DwgEntity a, DwgEntity b, out Vec2 p)
    {
        p = default;
        double x1 = a.Start.X, y1 = a.Start.Y, x2 = a.End.X, y2 = a.End.Y;
        double x3 = b.Start.X, y3 = b.Start.Y, x4 = b.End.X, y4 = b.End.Y;

        double den = (x1 - x2) * (y3 - y4) - (y1 - y2) * (x3 - x4);
        if (!double.IsFinite(den) || Math.Abs(den) < 1e-12) return false;

        double n1 = x1 * y2 - y1 * x2;
        double n2 = x3 * y4 - y3 * x4;
        double px = (n1 * (x3 - x4) - (x1 - x2) * n2) / den;
        double py = (n1 * (y3 - y4) - (y1 - y2) * n2) / den;
        if (!double.IsFinite(px) || !double.IsFinite(py)) return false;

        p = new Vec2(px, py);
        return true;
    }

    internal static double Distance(Vec2 a, Vec2 b)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        return Math.Sqrt(dx * dx + dy * dy);
    }
}