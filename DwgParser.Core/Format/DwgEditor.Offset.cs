// AI生成
using System;
using System.Collections.Generic;
using DwgParser.Core.Objects;

namespace DwgParser.Core.Format;

public static partial class DwgEditor
{
    /// <summary>
    /// 偏移复制（AutoCAD OFFSET 的「通过点」形态）：源保留不动，追加一枚「过给定点、与原对象等距平行」的
    /// 新帧。直线取「通过点在左法向 n 上的投影」作有符号距离；圆/弧同心改半径（扫角不变，起止角原样）；
    /// 多段线逐段偏移后相邻段求交斜接（凸度原样保留）。
    ///
    /// 侧符号约定：有符号距离沿左法向 n=(-dy,dx)/len 为正 —— 这样「新枚必须过通过点」才成立，
    /// 可直接写成断言。前端 <c>EntityOffset.Offset</c> 用叉积取号，与左法向差一个负号（会把副本
    /// 放到点的反侧），本轮不复用那个约定，已记入未解决项。
    /// </summary>
    private static string? RegisterOffsetEntity(IDwgFile file, DwgVersion target,
        DwgObjectReader.WalkResult walk, OffsetEntityOp op,
        Dictionary<ulong, ShapeExpect> expectedShape, Dictionary<ulong, PolyExpect> expectedPoly,
        Dictionary<ulong, Affine> xform, HashSet<ulong> paramEdited)
    {
        const string noHandle =
            "射程外：R2000 宿主块头链首那枚引用装不下新句柄（同宽改写落空，不交出一枚无人认领的帧）。";

        if (!double.IsFinite(op.Tx) || !double.IsFinite(op.Ty))
            return "射程外：通过点须为有限值。";
        if (target == DwgVersion.AC1015 && file.Version != DwgVersion.AC1015)
            return "射程外：AC1015 目标的合成帧只在「源同为 AC1015」的链首支上实证过（异档源未验）。";
        var e = walk.Entities.Find(x => x.Handle == op.Handle && !x.IsErased);
        if (e is null) return $"射程外：h={op.Handle:X} 不是本图里的存活实体。";
        var rec = walk.Records.Find(x => x.Handle == op.Handle);
        if (rec is null)
            return $"射程外：h={op.Handle:X} 在对象流里没有对应记录（无层与颜色可照抄，写侧也无搬运面）。";
        if (Math.Abs(e.ExtrusionZ - 1.0) > 1e-9)
            return "射程外：该枚的拉伸方向 Z 非 1（OCS 非默认），新帧只按世界系口径写，会改朝向。";
        if (xform.ContainsKey(op.Handle))
            return "射程外：同一句柄在本单内先有几何变换算子，偏移应基于变换前还是变换后的几何未实证，不落盘。";
        if (paramEdited.Contains(op.Handle))
            return "射程外：同一句柄在本单内先有改参算子，偏移与改参的作用次序未实证，不落盘。";

        switch (e.Kind)
        {
            case DwgEntityType.Line:
            {
                double dx = e.End.X - e.Start.X, dy = e.End.Y - e.Start.Y;
                double len = Math.Sqrt(dx * dx + dy * dy);
                if (!double.IsFinite(len) || len < 1e-12)
                    return "射程外：源直线长度退化，偏移无意义。";
                double nx = -dy / len, ny = dx / len;
                double signed = (op.Tx - e.Start.X) * nx + (op.Ty - e.Start.Y) * ny;
                if (!double.IsFinite(signed) || Math.Abs(signed) < 1e-9)
                    return "射程外：通过点落在源直线上（偏移量为 0），不落盘。";
                double ox = signed * nx, oy = signed * ny;
                double sx = e.Start.X + ox, sy = e.Start.Y + oy;
                double ex = e.End.X + ox, ey = e.End.Y + oy;
                ulong lh = SyntheticDrawingBuilder.AppendLine(walk, sx, sy, e.StartZ, ex, ey, e.EndZ,
                    target, rec.LayerHandle, rec.ColorIndex);
                if (lh == 0) return noHandle;
                expectedShape[lh] = new ShapeExpect(DwgEntityType.Line, sx, sy, ex, ey);
                return null;
            }
            case DwgEntityType.Circle:
            case DwgEntityType.Arc:
            {
                double vx = op.Tx - e.Center.X, vy = op.Ty - e.Center.Y;
                double r = Math.Sqrt(vx * vx + vy * vy);
                if (!double.IsFinite(r) || r < 1e-9)
                    return "射程外：通过点落在圆心上，无从定新半径。";
                if (Math.Abs(r - e.Radius) < 1e-9)
                    return "射程外：通过点就在源圆弧上（偏移量为 0），不落盘。";
                ulong ah;
                if (e.Kind == DwgEntityType.Circle)
                {
                    ah = SyntheticDrawingBuilder.AppendCircle(walk, e.Center.X, e.Center.Y,
                        e.Elevation, r, e.Thickness, target, rec.LayerHandle, rec.ColorIndex);
                }
                else
                {
                    ah = SyntheticDrawingBuilder.AppendArc(walk, e.Center.X, e.Center.Y, e.Elevation,
                        r, e.StartAngle, e.EndAngle, e.Thickness, target,
                        rec.LayerHandle, rec.ColorIndex);
                }
                if (ah == 0) return noHandle;
                expectedShape[ah] = new ShapeExpect(e.Kind, e.Center.X, e.Center.Y, r);
                return null;
            }
            case DwgEntityType.LwPolyline:
                return RegisterOffsetPolyline(walk, e, rec, op, target, expectedPoly, noHandle);
            default:
                return $"射程外：偏移只实证 Line/Circle/Arc/LwPolyline（该枚是 {e.Kind}）。";
        }
    }

    /// <summary>偏移运算中的一段：端点 + 凸度 + 由凸度解出的圆心半径（直线段 IsArc=false）。</summary>
    private readonly record struct OffsetSeg(double Ax, double Ay, double Bx, double By,
        double Bulge, bool IsArc, double Cx, double Cy, double Radius);

    /// <summary>凸度大到半径远超弦长时按直线处理：那是数值噪声，不是用户真想要的巨弧。</summary>
    private const double OffsetHugeRadiusFactor = 1e7;

    /// <summary>
    /// 拆段：段与凸度严格一一对应（闭合线含末段）。返回 null 表示数据本身不支持偏移
    /// （点数不足、重合点、凸度非法、弧半径退化），由调用方统一拒，而不是给出半对半错的结果。
    /// </summary>
    private static List<OffsetSeg>? BuildOffsetSegs(DwgEntity e)
    {
        int n = e.Points.Count;
        if (n < 2) return null;
        int edgeCount = e.Closed ? n : n - 1;
        if (edgeCount <= 0) return null;

        var segs = new List<OffsetSeg>(edgeCount);
        for (int i = 0; i < edgeCount; i++)
        {
            var a = e.Points[i];
            var b = e.Points[(i + 1) % n];
            double chord = Hypot(b.X - a.X, b.Y - a.Y);
            if (!double.IsFinite(chord) || chord < 1e-9) return null;
            double bulge = i < e.Bulges.Count ? e.Bulges[i] : 0.0;
            if (!double.IsFinite(bulge)) return null;

            if (Math.Abs(bulge) <= 1e-9)
            {
                segs.Add(new OffsetSeg(a.X, a.Y, b.X, b.Y, 0.0, false, 0, 0, 0));
                continue;
            }
            if (!TryArcFromBulge(a.X, a.Y, b.X, b.Y, bulge, out double cx, out double cy,
                    out double r))
                return null;
            if (r > OffsetHugeRadiusFactor * chord)
            {
                segs.Add(new OffsetSeg(a.X, a.Y, b.X, b.Y, 0.0, false, 0, 0, 0));
                continue;
            }
            segs.Add(new OffsetSeg(a.X, a.Y, b.X, b.Y, bulge, true, cx, cy, r));
        }
        return segs;
    }

    /// <summary>
    /// 凸度 → 圆心/半径：扫角 Δ = 4·atan(bulge)，r = 弦长/(2·|sin(Δ/2)|)，
    /// 圆心在弦中点沿左法向偏移 r·cos(Δ/2)·sign(bulge)（顺时针弧的圆心落在右侧）。
    /// </summary>
    private static bool TryArcFromBulge(double ax, double ay, double bx, double by, double bulge,
        out double cx, out double cy, out double radius)
    {
        cx = 0;
        cy = 0;
        radius = 0;
        double chord = Hypot(bx - ax, by - ay);
        double delta = 4.0 * Math.Atan(bulge);
        double half = Math.Abs(delta) * 0.5;
        double sinHalf = Math.Abs(Math.Sin(half));
        if (chord < 1e-12 || sinHalf < 1e-12) return false;
        radius = chord / (2.0 * sinHalf);
        if (!double.IsFinite(radius) || radius < 1e-9) return false;

        double ux = (bx - ax) / chord, uy = (by - ay) / chord;
        double nx = -uy, ny = ux;
        double h = radius * Math.Cos(half) * Math.Sign(bulge);
        cx = (ax + bx) * 0.5 + nx * h;
        cy = (ay + by) * 0.5 + ny * h;
        return double.IsFinite(cx) && double.IsFinite(cy);
    }

    /// <summary>
    /// 通过点的有符号侧：正值 = 在「沿段左法向」的一侧。直线取 (p−A)·n（n=左法向单位向量）；
    /// 圆弧取 (r − 到圆心距离)·sign(bulge)（bulge&gt;0 时圆心在左法向侧，圆内为正）。
    /// 两族符号必须一致，否则弧段与直线段混排时会各偏一侧。取最近段（真实距离，含扫角判定）。
    /// </summary>
    private static double SignedSideOfSegs(List<OffsetSeg> segs, double px, double py)
    {
        double best = double.MaxValue, signed = 0;
        foreach (var s in segs)
        {
            double d, sg;
            if (s.IsArc)
            {
                d = DistanceToArcOfSeg(s, px, py);
                sg = (s.Radius - Hypot(px - s.Cx, py - s.Cy)) * Math.Sign(s.Bulge);
            }
            else
            {
                double dx = s.Bx - s.Ax, dy = s.By - s.Ay;
                double len = Hypot(dx, dy);
                if (!double.IsFinite(len) || len < 1e-12) continue;
                d = DistanceToSegment(s.Ax, s.Ay, s.Bx, s.By, px, py);
                sg = ((px - s.Ax) * -dy + (py - s.Ay) * dx) / len;
            }
            if (d < best)
            {
                best = d;
                signed = sg;
            }
        }
        return signed;
    }

    /// <summary>单段偏移：直线沿左法向平移；弧改半径（圆心不动、端点沿径向缩放到新半径）。</summary>
    private static OffsetSeg? OffsetSegBy(OffsetSeg s, double signed)
    {
        if (!s.IsArc)
        {
            double dx = s.Bx - s.Ax, dy = s.By - s.Ay;
            double len = Hypot(dx, dy);
            if (!double.IsFinite(len) || len < 1e-12) return null;
            double ox = -dy / len * signed, oy = dx / len * signed;
            return s with { Ax = s.Ax + ox, Ay = s.Ay + oy, Bx = s.Bx + ox, By = s.By + oy };
        }

        double r2 = s.Radius - signed * Math.Sign(s.Bulge);
        if (!double.IsFinite(r2) || r2 < 1e-9 || Math.Abs(r2) > OffsetHugeRadiusFactor * 1e3)
            return null;
        double k = r2 / s.Radius;
        return s with
        {
            Ax = s.Cx + (s.Ax - s.Cx) * k,
            Ay = s.Cy + (s.Ay - s.Cy) * k,
            Bx = s.Cx + (s.Bx - s.Cx) * k,
            By = s.Cy + (s.By - s.Cy) * k,
            Radius = r2,
        };
    }

    /// <summary>
    /// 相邻两段偏移后的交点：线×线、线×圆、圆×圆三种组合，取离原顶点最近且不夸张的解。
    /// 无解（平行/相离/内含）返回 null，由调用方退化为前一段端点。
    /// </summary>
    private static (double X, double Y)? IntersectOffsetSegs(OffsetSeg s1, OffsetSeg s2,
        double vx, double vy)
    {
        var cand = new List<(double X, double Y)>(2);
        if (!s1.IsArc && !s2.IsArc)
        {
            var hit = IntersectLines(s1.Ax, s1.Ay, s1.Bx, s1.By, s2.Ax, s2.Ay, s2.Bx, s2.By);
            if (hit is { } h) cand.Add(h);
        }
        else if (s1.IsArc && !s2.IsArc)
        {
            AddLineCircleHits(s2.Ax, s2.Ay, s2.Bx, s2.By, s1.Cx, s1.Cy, s1.Radius, cand);
        }
        else if (!s1.IsArc && s2.IsArc)
        {
            AddLineCircleHits(s1.Ax, s1.Ay, s1.Bx, s1.By, s2.Cx, s2.Cy, s2.Radius, cand);
        }
        else
        {
            AddCircleCircleHits(s1.Cx, s1.Cy, s1.Radius, s2.Cx, s2.Cy, s2.Radius, cand);
        }

        if (cand.Count == 0) return null;
        double limit = 1000.0 * (Hypot(s1.Bx - s1.Ax, s1.By - s1.Ay)
                                 + Hypot(s2.Bx - s2.Ax, s2.By - s2.Ay) + 1.0);
        (double X, double Y)? best = null;
        double bestD = double.MaxValue;
        foreach (var c in cand)
        {
            if (Math.Abs(c.X) > limit || Math.Abs(c.Y) > limit) continue;
            double d = Hypot(c.X - vx, c.Y - vy);
            if (d < bestD)
            {
                bestD = d;
                best = c;
            }
        }
        return best;
    }

    /// <summary>两条线所在直线的交点（含延长线）；平行时返回 null。</summary>
    private static (double X, double Y)? IntersectLines(double x1, double y1, double x2, double y2,
        double x3, double y3, double x4, double y4)
    {
        double den = (x1 - x2) * (y3 - y4) - (y1 - y2) * (x3 - x4);
        if (!double.IsFinite(den) || Math.Abs(den) < 1e-12) return null;
        double a = (x1 * y2 - y1 * x2) * (x3 - x4) - (x1 - x2) * (x3 * y4 - y3 * x4);
        double b = (x1 * y2 - y1 * x2) * (y3 - y4) - (y1 - y2) * (x3 * y4 - y3 * x4);
        double px = a / den, py = b / den;
        if (!double.IsFinite(px) || !double.IsFinite(py)) return null;
        return (px, py);
    }

    /// <summary>直线（无限延长）与圆的交点。</summary>
    private static void AddLineCircleHits(double ax, double ay, double bx, double by,
        double cx, double cy, double r, List<(double X, double Y)> outp)
    {
        double dx = bx - ax, dy = by - ay;
        double dd = dx * dx + dy * dy;
        if (!double.IsFinite(dd) || dd < 1e-24) return;
        double fx = ax - cx, fy = ay - cy;
        double bq = 2 * (fx * dx + fy * dy);
        double cq = fx * fx + fy * fy - r * r;
        double disc = bq * bq - 4 * dd * cq;
        if (!double.IsFinite(disc) || disc < 0) return;
        double root = Math.Sqrt(disc);
        AddLineCirclePoint(ax, ay, dx, dy, (-bq - root) / (2 * dd), cx, cy, r, outp);
        if (root > 1e-12)
            AddLineCirclePoint(ax, ay, dx, dy, (-bq + root) / (2 * dd), cx, cy, r, outp);
    }

    /// <summary>取 p = a + d·t 作候选点，并校验它确实落在圆上（防极端参数下的浮点漂移冒充解）。</summary>
    private static void AddLineCirclePoint(double ax, double ay, double dx, double dy, double t,
        double cx, double cy, double r, List<(double X, double Y)> outp)
    {
        if (!double.IsFinite(t)) return;
        double px = ax + dx * t, py = ay + dy * t;
        if (Math.Abs(Hypot(px - cx, py - cy) - r) > Math.Max(r, 1.0) * 1e-6) return;
        outp.Add((px, py));
    }

    /// <summary>直线（无限延长）与圆的交点。</summary>
    private static void AddCircleCircleHits(double x1, double y1, double r1,
        double x2, double y2, double r2, List<(double X, double Y)> outp)
    {
        double dx = x2 - x1, dy = y2 - y1;
        double d = Hypot(dx, dy);
        if (!double.IsFinite(d) || d < 1e-12) return;
        if (d > r1 + r2 + 1e-9 || d < Math.Abs(r1 - r2) - 1e-9) return;
        double a = (d * d + r1 * r1 - r2 * r2) / (2 * d);
        double h2 = r1 * r1 - a * a;
        if (h2 < 0) h2 = 0;
        double h = Math.Sqrt(h2);
        double bx = x1 + dx * a / d, by = y1 + dy * a / d;
        double px = -dy / d, py = dx / d;
        outp.Add((bx + px * h, by + py * h));
        if (h > 1e-12) outp.Add((bx - px * h, by - py * h));
    }

    /// <summary>多段线偏移：拆段 → 定侧 → 逐段偏移 → 相邻段求交斜接 → 顶点表 + 凸度（扫角不变）。</summary>
    private static string? RegisterOffsetPolyline(DwgObjectReader.WalkResult walk, DwgEntity e,
        DwgObjectRecord rec, OffsetEntityOp op, DwgVersion target,
        Dictionary<ulong, PolyExpect> expectedPoly, string noHandle)
    {
        var segs = BuildOffsetSegs(e);
        if (segs is null || segs.Count == 0)
            return "射程外：多段线拆段失败（重合点/凸度非法/弧半径退化），偏移结果不可信，不落盘。";

        double signed = SignedSideOfSegs(segs, op.Tx, op.Ty);
        if (!double.IsFinite(signed) || Math.Abs(signed) < 1e-9)
            return "射程外：通过点落在源多段线上（偏移量为 0），不落盘。";

        var shifted = new List<OffsetSeg>(segs.Count);
        foreach (var s in segs)
        {
            var o = OffsetSegBy(s, signed);
            if (o is null)
                return "射程外：某段偏移后退化（半径为负或超限），偏移结果不可信，不落盘。";
            shifted.Add(o.Value);
        }

        int n = shifted.Count;
        var xs = new double[e.Closed ? n : n + 1];
        var ys = new double[xs.Length];
        if (e.Closed)
        {
            // 顶点 i = 「段 i-1 与段 i」的交点（对应原顶点 i）。按「段 i 与段 i+1」取会让顶点整体错位
            // 一格：形状看着对，但凸度仍按原段序号排列，含弧的闭合多段线会把弧挂到错误的边上。
            for (int i = 0; i < n; i++)
            {
                var prev = shifted[(i - 1 + n) % n];
                var hit = IntersectOffsetSegs(prev, shifted[i], e.Points[i].X, e.Points[i].Y);
                xs[i] = hit?.X ?? shifted[i].Ax;
                ys[i] = hit?.Y ?? shifted[i].Ay;
            }
        }
        else
        {
            xs[0] = shifted[0].Ax;
            ys[0] = shifted[0].Ay;
            for (int i = 0; i + 1 < n; i++)
            {
                var hit = IntersectOffsetSegs(shifted[i], shifted[i + 1],
                    e.Points[i + 1].X, e.Points[i + 1].Y);
                xs[i + 1] = hit?.X ?? shifted[i].Bx;
                ys[i + 1] = hit?.Y ?? shifted[i].By;
            }
            xs[n] = shifted[n - 1].Bx;
            ys[n] = shifted[n - 1].By;
        }

        // 凸度与段一一对应（开放线 = 顶点数-1，闭合线 = 顶点数）；偏移不改变扫角，故沿用原凸度。
        int bulgeCount = e.Closed ? xs.Length : xs.Length - 1;
        double[]? bulges = null;
        bool anyBulge = false;
        var tmp = new double[bulgeCount];
        for (int i = 0; i < bulgeCount; i++)
        {
            tmp[i] = i < segs.Count ? segs[i].Bulge : 0.0;
            if (Math.Abs(tmp[i]) > 1e-12) anyBulge = true;
        }
        if (anyBulge) bulges = tmp;

        var poly = BuildSyntheticPolyline(e, xs, ys, bulges);
        ulong nh = SyntheticDrawingBuilder.AppendPolylineFrame(walk, poly, target,
            rec.LayerHandle, rec.ColorIndex);
        if (nh == 0) return noHandle;
        expectedPoly[nh] = new PolyExpect(xs.Length, xs[0], ys[0], e.Closed, Bulges: bulges);
        return null;
    }

    /// <summary>点到线段的距离（端点截断）。</summary>
    private static double DistanceToSegment(double ax, double ay, double bx, double by,
        double px, double py)
    {
        double dx = bx - ax, dy = by - ay;
        double len2 = dx * dx + dy * dy;
        if (len2 < 1e-24) return Hypot(px - ax, py - ay);
        double t = ((px - ax) * dx + (py - ay) * dy) / len2;
        if (t < 0) t = 0;
        if (t > 1) t = 1;
        return Hypot(px - (ax + dx * t), py - (ay + dy * t));
    }

    /// <summary>点到圆弧的距离：投影方向落在扫角内取径向差，否则取到两端点的较小距离。</summary>
    private static double DistanceToArcOfSeg(OffsetSeg s, double px, double py)
    {
        double dx = px - s.Cx, dy = py - s.Cy;
        double len = Hypot(dx, dy);
        if (len < 1e-12) return s.Radius;
        if (OnArcSweep(s, dx / len, dy / len)) return Math.Abs(len - s.Radius);
        return Math.Min(Hypot(px - s.Ax, py - s.Ay), Hypot(px - s.Bx, py - s.By));
    }

    /// <summary>单位方向是否落在弧的扫角内（Δ = 4·atan(bulge)，逆时针为正）。</summary>
    private static bool OnArcSweep(OffsetSeg s, double ux, double uy)
    {
        double delta = 4.0 * Math.Atan(s.Bulge);
        if (Math.Abs(delta) < 1e-12) return false;
        double a0 = Math.Atan2(s.Ay - s.Cy, s.Ax - s.Cx);
        double a1 = Math.Atan2(uy, ux);
        double t = delta > 0 ? NormalizeAngle2(a1 - a0) : NormalizeAngle2(a0 - a1);
        return t <= Math.Abs(delta) + 1e-9;
    }

    private static double NormalizeAngle2(double a)
    {
        const double twoPi = Math.PI * 2;
        double r = a % twoPi;
        if (r < 0) r += twoPi;
        return r;
    }

    private static double Hypot(double dx, double dy) => Math.Sqrt(dx * dx + dy * dy);
}