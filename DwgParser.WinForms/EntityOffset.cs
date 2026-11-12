// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 偏移（AutoCAD OFFSET 的几何部分），采用「通过点」方式：给定一个点，生成过该点、且与原对象
/// 等距平行的副本。这样不必让用户先输入距离、再点一次方向——一次点击同时给出了距离与侧。
///
/// 只做能精确偏移的族：直线/射线/构造线（沿法向平移）、圆/圆弧（同心、半径改为点到圆心距离）、
/// 多段线（直线段法向平移 + 圆弧段同心改半径，相邻段求交斜接；见 EntityOffset.PolylineArcs.cs）。
/// 圆弧段的等距偏移之所以能做：同心弧的扫角不变，凸度可以原样保留，只需把半径改成
/// r - signed·sign(bulge)；超出这一条（自交拆分、样条）仍明确报「暂不支持」，
/// 与其给出「看起来差不多」的近似，不如把结果的可信边界划清楚。
/// </summary>
internal static partial class EntityOffset
{
    public static bool CanOffset(DwgEntity entity) => entity.Kind is
            DwgEntityType.Line or DwgEntityType.Ray or DwgEntityType.XLine
            or DwgEntityType.Circle or DwgEntityType.Arc
        || (entity.Kind is DwgEntityType.LwPolyline or DwgEntityType.Polyline2D
            && CanOffsetPolyline(entity));

    /// <summary>
    /// 多段线是否可偏移：只要顶点够、凸度是有限数就放行。含圆弧段的合法性（半径是否退化、
    /// 段数是否与凸度对得上）在 BuildPolySegs 里判，失败时 Offset 返回 null 统一报「暂不支持」。
    /// 这里不提前做那套检查，是因为 CanOffset 在主窗体里被用来决定菜单/提示是否可用，
    /// 每帧都可能调用，不宜分配段表。
    /// </summary>
    private static bool CanOffsetPolyline(DwgEntity entity)
    {
        if (entity.Points.Count < 2) return false;
        foreach (double b in entity.Bulges)
        {
            if (!double.IsFinite(b)) return false;
        }
        return true;
    }

    /// <summary>
    /// 生成偏移副本。返回 null 表示无意义结果：通过点正落在原对象上（距离为 0）、
    /// 源对象长度退化、或该族不支持。
    /// </summary>
    public static DwgEntity? Offset(DwgEntity source, Vec2 through)
    {
        if (!CanOffset(source)) return null;

        switch (source.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
            {
                double dx = source.End.X - source.Start.X;
                double dy = source.End.Y - source.Start.Y;
                double len = Math.Sqrt(dx * dx + dy * dy);
                if (!double.IsFinite(len) || len < 1e-12) return null;

                // 有符号距离 = 通过点在左法向 n = (-dy, dx)/len 上的投影。
                // 沿 n 平移这个量，副本才真的过通过点 —— 这是「过点」的客观语义。
                // 此处曾写叉积 (T-A)×d/len 取号，与左法向投影差一个负号：副本会落到通过点的反侧、
                // 偏离 2 倍距离，且与多段线分支的 SignedSideTo（投影）口径不一致。已修正并加实测断言。
                double nx = -dy / len, ny = dx / len;
                double signed = (through.X - source.Start.X) * nx
                                + (through.Y - source.Start.Y) * ny;
                if (!double.IsFinite(signed) || Math.Abs(signed) < 1e-9) return null;

                double ox = signed * nx, oy = signed * ny;

                var line = source.Clone();
                line.Start = new Vec2(source.Start.X + ox, source.Start.Y + oy);
                line.End = new Vec2(source.End.X + ox, source.End.Y + oy);
                return line;
            }

            case DwgEntityType.Circle:
            case DwgEntityType.Arc:
            {
                double r = Distance(source.Center, through);
                if (!double.IsFinite(r) || r < 1e-9) return null;
                if (Math.Abs(r - source.Radius) < 1e-9) return null; // 点就在原对象上，偏移量为 0

                var copy = source.Clone();
                copy.Radius = r; // 角度端点不变：同心偏移不改变弧的起止方向
                return copy;
            }

            case DwgEntityType.LwPolyline:
            case DwgEntityType.Polyline2D:
                return OffsetPolyline(source, through);

            default:
                return null;
        }
    }

    /// <summary>通过点到源对象的最近距离（预览读数用）；不支持的族返回 null。</summary>
    public static double? DistanceTo(DwgEntity entity, Vec2 p)
    {
        switch (entity.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
            {
                double dx = entity.End.X - entity.Start.X;
                double dy = entity.End.Y - entity.Start.Y;
                double len = Math.Sqrt(dx * dx + dy * dy);
                if (!double.IsFinite(len) || len < 1e-12) return null;
                return Math.Abs(((p.X - entity.Start.X) * dy - (p.Y - entity.Start.Y) * dx) / len);
            }

            case DwgEntityType.Circle:
            case DwgEntityType.Arc:
                return Math.Abs(Distance(entity.Center, p) - entity.Radius);

            case DwgEntityType.LwPolyline:
            case DwgEntityType.Polyline2D:
            {
                var segs = BuildPolySegs(entity);
                if (segs is null || segs.Count == 0) return null;
                return MinDistanceTo(segs, p);
            }

            default:
                return null;
        }
    }

    /// <summary>两条线段的所在直线交点（含延长线）；平行时返回 null，由调用方退化为端点。</summary>
    private static Vec2? Intersect((Vec2 A, Vec2 B) s1, (Vec2 A, Vec2 B) s2)
    {
        double x1 = s1.A.X, y1 = s1.A.Y, x2 = s1.B.X, y2 = s1.B.Y;
        double x3 = s2.A.X, y3 = s2.A.Y, x4 = s2.B.X, y4 = s2.B.Y;

        double den = (x1 - x2) * (y3 - y4) - (y1 - y2) * (x3 - x4);
        if (!double.IsFinite(den) || Math.Abs(den) < 1e-12) return null;

        double a = (x1 * y2 - y1 * x2) * (x3 - x4) - (x1 - x2) * (x3 * y4 - y3 * x4);
        double b = (x1 * y2 - y1 * x2) * (y3 - y4) - (y1 - y2) * (x3 * y4 - y3 * x4);
        double px = a / den, py = b / den;
        if (!double.IsFinite(px) || !double.IsFinite(py)) return null;

        // 尖角处可能算出很远的交点，限制在合理倍数内，避免生成夸张的长刺
        double limit = 1000.0 * (Math.Abs(x2 - x1) + Math.Abs(y2 - y1) + 1.0);
        if (Math.Abs(px) > limit || Math.Abs(py) > limit) return null;
        return new Vec2(px, py);
    }

    private static double Distance(Vec2 a, Vec2 b)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        return Math.Sqrt(dx * dx + dy * dy);
    }
}