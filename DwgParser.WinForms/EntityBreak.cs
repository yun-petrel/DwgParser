// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 打断（AutoCAD BREAK 的几何部分）：给两个点，删掉这两点之间的部分，其余保留。
///
/// 与「在两点处切开」不同：BREAK 的语义是**挖掉中间那段**，所以结果可能是 2 段（直线、圆弧被中间截断）
/// 或 1 段（圆被打断成弧——圆没有端点，只能留一段）。这与 CAD 一致，也符合用户用 BREAK 的真实目的：
/// 图上要留缺口（管道断开符号、尺寸界线让位、装配间隙）。
///
/// 直线/圆/圆弧的分支在本文件；多段线（含圆弧段）单独放在 EntityBreak.Polyline.cs——
/// 它要按段定位、跨段切分、还把弧段的凸度按扫角比例拆开，几何量级不同，分片更清楚。
///
/// 点会投影到对象上（打断点通常来自对象捕捉，但也不排除用户点偏一点点），
/// 投影后若两点重合、或都落在同一端点，视为无意义并拒绝，而不是生成一个零长度碎片。
/// </summary>
internal static partial class EntityBreak
{
    /// <summary>打断点容差：相对尺度 1e-9 + 绝对 1e-9，只用于判定两点是否重合。</summary>
    private const double Eps = 1e-9;

    public static bool CanBreak(DwgEntity entity) => entity.Kind is
        DwgEntityType.Line or DwgEntityType.Circle or DwgEntityType.Arc
        or DwgEntityType.LwPolyline or DwgEntityType.Polyline2D;

    public static bool TryBreak(
        DwgEntity source, Vec2 p1, Vec2 p2,
        out List<DwgEntity> pieces, out string reason)
    {
        pieces = new List<DwgEntity>(2);
        reason = string.Empty;

        if (!CanBreak(source))
        {
            reason = "打断仅支持直线、圆、圆弧、多段线";
            return false;
        }

        switch (source.Kind)
        {
            case DwgEntityType.Line:
                return BreakLine(source, p1, p2, pieces, out reason);
            case DwgEntityType.Arc:
                return BreakArc(source, p1, p2, pieces, out reason);
            case DwgEntityType.LwPolyline:
            case DwgEntityType.Polyline2D:
                return BreakPolyline(source, p1, p2, pieces, out reason);
            default:
                return BreakCircle(source, p1, p2, pieces, out reason);
        }
    }

    private static bool BreakLine(DwgEntity line, Vec2 p1, Vec2 p2,
        List<DwgEntity> pieces, out string reason)
    {
        reason = string.Empty;
        double dx = line.End.X - line.Start.X, dy = line.End.Y - line.Start.Y;
        double len2 = dx * dx + dy * dy;
        double len = Math.Sqrt(len2);
        if (!double.IsFinite(len) || len < Eps)
        {
            reason = "直线长度退化，无法打断";
            return false;
        }

        double t1 = ((p1.X - line.Start.X) * dx + (p1.Y - line.Start.Y) * dy) / len2;
        double t2 = ((p2.X - line.Start.X) * dx + (p2.Y - line.Start.Y) * dy) / len2;

        // 打断点必须落在线上：纵向参数要在 [0,1]，横向偏离要在容差内。
        // 只看参数不看横向距离的话，线外很远的点（投影落在线段里）也会被当成合法打断点。
        double tol = Math.Max(len * 1e-3, 1e-6);
        if (t1 < -Eps || t1 > 1 + Eps || t2 < -Eps || t2 > 1 + Eps
            || PerpDistance(line.Start, dx, dy, len, p1) > tol
            || PerpDistance(line.Start, dx, dy, len, p2) > tol)
        {
            reason = "打断点不在直线上";
            return false;
        }

        t1 = Math.Clamp(t1, 0, 1);
        t2 = Math.Clamp(t2, 0, 1);
        if (t2 < t1) (t1, t2) = (t2, t1);
        if (Math.Abs(t2 - t1) * len < Eps)
        {
            reason = "两个打断点重合，没有可删除的部分";
            return false;
        }

        var a = new Vec2(line.Start.X + dx * t1, line.Start.Y + dy * t1);
        var b = new Vec2(line.Start.X + dx * t2, line.Start.Y + dy * t2);

        if (Distance(line.Start, a) > Eps)
        {
            var head = line.Clone();
            head.Start = line.Start;
            head.End = a;
            pieces.Add(head);
        }
        if (Distance(b, line.End) > Eps)
        {
            var tail = line.Clone();
            tail.Start = b;
            tail.End = line.End;
            pieces.Add(tail);
        }

        if (pieces.Count == 0)
        {
            reason = "打断后没有剩余部分";
            return false;
        }
        return true;
    }

    private static bool BreakArc(DwgEntity arc, Vec2 p1, Vec2 p2,
        List<DwgEntity> pieces, out string reason)
    {
        reason = string.Empty;
        if (!(arc.Radius > Eps) || !double.IsFinite(arc.Radius))
        {
            reason = "圆弧半径退化，无法打断";
            return false;
        }

        double sweep = SweepOf(arc);
        if (!double.IsFinite(sweep) || sweep < Eps)
        {
            reason = "圆弧扫角为零，无法打断";
            return false;
        }

        double tol = Math.Max(arc.Radius * 1e-3, 1e-6);
        if (Math.Abs(Distance(arc.Center, p1) - arc.Radius) > tol
            || Math.Abs(Distance(arc.Center, p2) - arc.Radius) > tol)
        {
            reason = "打断点不在圆弧上";
            return false;
        }

        double t1 = OffsetOnArc(arc, p1);
        double t2 = OffsetOnArc(arc, p2);
        if (!double.IsFinite(t1) || !double.IsFinite(t2)
            || t1 < -Eps || t1 > sweep + Eps || t2 < -Eps || t2 > sweep + Eps)
        {
            reason = "打断点不在圆弧上";
            return false;
        }

        t1 = Math.Clamp(t1, 0, sweep);
        t2 = Math.Clamp(t2, 0, sweep);
        if (t2 < t1) (t1, t2) = (t2, t1);
        if (Math.Abs(t2 - t1) < Eps)
        {
            reason = "两个打断点重合，没有可删除的部分";
            return false;
        }

        if (t1 > Eps)
        {
            var head = arc.Clone();
            head.StartAngle = arc.StartAngle;
            head.EndAngle = arc.StartAngle + t1;
            pieces.Add(head);
        }
        if (sweep - t2 > Eps)
        {
            var tail = arc.Clone();
            tail.StartAngle = arc.StartAngle + t2;
            tail.EndAngle = arc.EndAngle;
            pieces.Add(tail);
        }

        if (pieces.Count == 0)
        {
            reason = "打断后没有剩余部分";
            return false;
        }
        return true;
    }

    private static bool BreakCircle(DwgEntity circle, Vec2 p1, Vec2 p2,
        List<DwgEntity> pieces, out string reason)
    {
        reason = string.Empty;
        if (!(circle.Radius > Eps) || !double.IsFinite(circle.Radius))
        {
            reason = "圆半径退化，无法打断";
            return false;
        }

        double tol = Math.Max(circle.Radius * 1e-3, 1e-6);
        if (Math.Abs(Distance(circle.Center, p1) - circle.Radius) > tol
            || Math.Abs(Distance(circle.Center, p2) - circle.Radius) > tol)
        {
            reason = "打断点不在圆上";
            return false;
        }

        double a1 = Math.Atan2(p1.Y - circle.Center.Y, p1.X - circle.Center.X);
        double a2 = Math.Atan2(p2.Y - circle.Center.Y, p2.X - circle.Center.X);
        double gap = NormalizeAngle(a2 - a1);
        if (gap < Eps || Math.Abs(gap - Math.PI * 2) < Eps)
        {
            reason = "两个打断点重合，没有可删除的部分";
            return false;
        }

        // 删掉 a1→a2（逆时针）这段，留下 a2→a1：圆没有端点，结果只有一段弧
        var arc = circle.Clone();
        arc.Kind = DwgEntityType.Arc;
        arc.StartAngle = a2;
        arc.EndAngle = a2 + (Math.PI * 2 - gap); // 保持逆时针、扫角为保留部分
        pieces.Add(arc);
        return true;
    }

    /// <summary>圆弧扫角（逆时针正，0..2π）——与渲染层「end &lt; start 时 +2π」的约定一致。</summary>
    private static double SweepOf(DwgEntity arc)
    {
        double sweep = arc.EndAngle - arc.StartAngle;
        while (sweep <= 0) sweep += Math.PI * 2;
        while (sweep > Math.PI * 2) sweep -= Math.PI * 2;
        return sweep;
    }

    /// <summary>点相对弧起点的角度偏移（0..2π）。</summary>
    private static double OffsetOnArc(DwgEntity arc, Vec2 p)
    {
        double a = Math.Atan2(p.Y - arc.Center.Y, p.X - arc.Center.X);
        return NormalizeAngle(a - arc.StartAngle);
    }

    private static double NormalizeAngle(double a)
    {
        const double twoPi = Math.PI * 2;
        double r = a % twoPi;
        if (r < 0) r += twoPi;
        return r;
    }

    /// <summary>点到直线所在直线的垂直距离（dx/dy 为方向、len 为长度）。</summary>
    private static double PerpDistance(Vec2 origin, double dx, double dy, double len, Vec2 p)
    {
        return Math.Abs((p.X - origin.X) * dy - (p.Y - origin.Y) * dx) / len;
    }

    private static double Distance(Vec2 a, Vec2 b)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        return Math.Sqrt(dx * dx + dy * dy);
    }
}