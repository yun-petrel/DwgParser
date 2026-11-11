// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 偏移（AutoCAD OFFSET 的几何部分），采用「通过点」方式：给定一个点，生成过该点、且与原对象
/// 等距平行的副本。这样不必让用户先输入距离、再点一次方向——一次点击同时给出了距离与侧。
///
/// 只做能精确偏移的族：直线/射线/构造线（沿法向平移）、圆/圆弧（同心、半径改为点到圆心距离）、
/// 多段线（仅当全部为直线段时按「各段法向平移 + 相邻段求交斜接」）。多段线里的圆弧段不在这里做：
/// 圆弧段的等距偏移需要在端点处按切线求交，且凸度变化会让新弧的起止角与半径同时改变，
/// 一旦自交还要拆分——与其给出「看起来差不多」的近似，不如明确报「暂不支持」，
/// 那批类型交给专用工具更稳妥。样条同理（B 样条等距偏移不是简单的控制点平移）。
/// </summary>
internal static class EntityOffset
{
    public static bool CanOffset(DwgEntity entity) => entity.Kind is
            DwgEntityType.Line or DwgEntityType.Ray or DwgEntityType.XLine
            or DwgEntityType.Circle or DwgEntityType.Arc
        || (entity.Kind is DwgEntityType.LwPolyline or DwgEntityType.Polyline2D
            && IsStraightPolyline(entity));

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

                // 有符号距离（叉积 / 长度）：符号即决定偏到哪一侧，平移 signed 刚好过通过点
                double signed = ((through.X - source.Start.X) * dy
                                 - (through.Y - source.Start.Y) * dx) / len;
                if (!double.IsFinite(signed) || Math.Abs(signed) < 1e-9) return null;

                double nx = -dy / len, ny = dx / len;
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
                if (!IsStraightPolyline(entity)) return null;
                var segs = SegmentsOf(entity);
                return segs.Count > 0 ? MinDistance(segs, p) : null;
            }

            default:
                return null;
        }
    }

    /// <summary>
    /// 多段线偏移：先由通过点确定「偏哪一侧」（取最近线段的有符号距离），
    /// 再把每一段按同一侧平移，相邻两段求交得到新顶点——斜接（miter）而不是圆角/斜切，
    /// 因为斜接是唯一在不改变顶点数、不引入新弧段的前提下能得到平行线的做法。
    /// 开放多段线的首末顶点直接取首段/末段平移后的端点（与 AutoCAD 端点垂直偏移一致）；
    /// 闭合多段线首尾两段也求交，保持闭合。相邻段平行（求交无解）时退化为前一段的端点，
    /// 此时两条平行线本来就没有唯一交点，取端点让形状保持连续。
    /// </summary>
    private static DwgEntity? OffsetPolyline(DwgEntity source, Vec2 through)
    {
        var segs = SegmentsOf(source);
        if (segs.Count == 0) return null;

        double signed = SignedDistanceTo(segs, through);
        if (!double.IsFinite(signed) || Math.Abs(signed) < 1e-9) return null;

        var shifted = new List<(Vec2 A, Vec2 B)>(segs.Count);
        foreach (var seg in segs)
        {
            var s = ShiftSegment(seg, signed);
            if (s is { } v) shifted.Add(v);
        }
        if (shifted.Count != segs.Count) return null;

        var points = new List<Vec2>(shifted.Count + 1);
        if (source.Closed)
        {
            for (int i = 0; i < shifted.Count; i++)
            {
                var next = shifted[(i + 1) % shifted.Count];
                points.Add(Intersect(shifted[i], next) ?? shifted[i].B);
            }
        }
        else
        {
            points.Add(shifted[0].A);
            for (int i = 0; i + 1 < shifted.Count; i++)
                points.Add(Intersect(shifted[i], shifted[i + 1]) ?? shifted[i].B);
            points.Add(shifted[^1].B);
        }

        if (points.Count < 2) return null;

        var copy = source.Clone();
        copy.Points.Clear();
        copy.Points.AddRange(points);
        // Bulges 全为 0（CanOffset 已保证源对象无凸度），保持一致地清空到与边数相同长度
        copy.Bulges.Clear();
        for (int i = 0; i < (source.Closed ? points.Count : points.Count - 1); i++)
            copy.Bulges.Add(0.0);

        return copy;
    }

    /// <summary>多段线是否全为直线段：任一凸度非零即含圆弧段，偏移结果需要改弧参数，本实现不做。</summary>
    private static bool IsStraightPolyline(DwgEntity entity)
    {
        if (entity.Points.Count < 2) return false;
        foreach (double b in entity.Bulges)
        {
            if (!double.IsFinite(b) || Math.Abs(b) > 1e-9) return false;
        }
        return true;
    }

    /// <summary>
    /// 拆出多段线的直线段序列。闭合多段线额外补一条「末点 → 首点」，
    /// 这样顶点数与边数一一对应，斜接时不必对首尾特判。
    /// </summary>
    private static List<(Vec2 A, Vec2 B)> SegmentsOf(DwgEntity entity)
    {
        var points = entity.Points;
        var segs = new List<(Vec2 A, Vec2 B)>(points.Count);
        for (int i = 0; i + 1 < points.Count; i++)
        {
            if (Distance(points[i], points[i + 1]) < 1e-12) continue; // 重合点不构成边
            segs.Add((points[i], points[i + 1]));
        }
        if (entity.Closed && points.Count > 2 && Distance(points[^1], points[0]) >= 1e-12)
            segs.Add((points[^1], points[0]));
        return segs;
    }

    /// <summary>通过点到最近线段的有符号距离：符号决定偏移方向，绝对值不参与距离计算。</summary>
    private static double SignedDistanceTo(List<(Vec2 A, Vec2 B)> segs, Vec2 p)
    {
        double best = double.MaxValue, signed = 0;
        foreach (var (a, b) in segs)
        {
            double dx = b.X - a.X, dy = b.Y - a.Y;
            double len = Math.Sqrt(dx * dx + dy * dy);
            if (len < 1e-12) continue;

            double t = ((p.X - a.X) * dx + (p.Y - a.Y) * dy) / (len * len);
            t = Math.Clamp(t, 0.0, 1.0);
            double cx = a.X + dx * t, cy = a.Y + dy * t;
            double d = Math.Sqrt((p.X - cx) * (p.X - cx) + (p.Y - cy) * (p.Y - cy));
            if (d < best)
            {
                best = d;
                signed = ((p.X - a.X) * dy - (p.Y - a.Y) * dx) / len;
            }
        }
        return signed;
    }

    private static double MinDistance(List<(Vec2 A, Vec2 B)> segs, Vec2 p)
    {
        double best = double.MaxValue;
        foreach (var (a, b) in segs)
        {
            double dx = b.X - a.X, dy = b.Y - a.Y;
            double len = Math.Sqrt(dx * dx + dy * dy);
            if (len < 1e-12) continue;
            double t = ((p.X - a.X) * dx + (p.Y - a.Y) * dy) / (len * len);
            t = Math.Clamp(t, 0.0, 1.0);
            double cx = a.X + dx * t, cy = a.Y + dy * t;
            best = Math.Min(best, Math.Sqrt((p.X - cx) * (p.X - cx) + (p.Y - cy) * (p.Y - cy)));
        }
        return best;
    }

    /// <summary>把一条线段沿其法向平移固定有符号距离；长度退化时返回 null（该段不参与斜接）。</summary>
    private static (Vec2 A, Vec2 B)? ShiftSegment((Vec2 A, Vec2 B) seg, double signed)
    {
        double dx = seg.B.X - seg.A.X, dy = seg.B.Y - seg.A.Y;
        double len = Math.Sqrt(dx * dx + dy * dy);
        if (!double.IsFinite(len) || len < 1e-12) return null;

        double ox = -dy / len * signed, oy = dx / len * signed;
        return (new Vec2(seg.A.X + ox, seg.A.Y + oy), new Vec2(seg.B.X + ox, seg.B.Y + oy));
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