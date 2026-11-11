// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 多段线偏移的「含圆弧段」实现（EntityOffset 的分片）。
///
/// 直线段占比高的多段线（圆角矩形、型材截面、皮带轮廓）里圆弧段极常见，只支持全直线段
/// 等于把这类图纸排除在外。本分片把「段」抽象成直线/圆弧两种统一处理：
/// 直线段沿左法向平移 signed，圆弧段**圆心不动、半径改为 r - signed·sign(bulge)**
/// （bulge&gt;0 时圆心在左法向侧，往左偏就是往圆心收）。同心弧的扫角不变，
/// 因此凸度可以原样保留——这是能把弧段纳入同一套斜接逻辑的关键。
/// 顶点仍由相邻两段求交得到，只是求交多了「直线×圆」「圆×圆」两种组合。
///
/// 段与凸度严格一一对应（含闭合段），所以遇到重合点导致段数对不上时整条拒绝，
/// 而不是悄悄少一段、让后面的凸度整体错位。
/// </summary>
internal static partial class EntityOffset
{
    /// <summary>偏移运算中的一段：起点/终点 + 凸度 + 由凸度解出的圆心半径（直线段下圆心无效）。</summary>
    private readonly record struct PolySeg(
        Vec2 A, Vec2 B, double Bulge, bool IsArc, Vec2 Center, double Radius);

    /// <summary>凸度大到半径远超弦长时按直线处理：那是数值噪声，不是用户真想要的巨弧。</summary>
    private const double HugeRadiusFactor = 1e7;

    /// <summary>
    /// 拆段。返回 null 表示数据本身不支持偏移（点数不足、重合点、凸度非法、弧半径退化），
    /// 由调用方统一报「暂不支持」，而不是给出半对半错的结果。
    /// </summary>
    private static List<PolySeg>? BuildPolySegs(DwgEntity entity)
    {
        var pts = entity.Points;
        if (pts.Count < 2) return null;

        int edgeCount = entity.Closed ? pts.Count : pts.Count - 1;
        if (edgeCount <= 0) return null;

        var segs = new List<PolySeg>(edgeCount);
        for (int i = 0; i < edgeCount; i++)
        {
            var a = pts[i];
            var b = pts[(i + 1) % pts.Count];
            double chord = Distance(a, b);
            if (!double.IsFinite(chord) || chord < 1e-9) return null; // 重合点：段数会与凸度错位

            double bulge = i < entity.Bulges.Count ? entity.Bulges[i] : 0.0;
            if (!double.IsFinite(bulge)) return null;

            if (Math.Abs(bulge) <= 1e-9)
            {
                segs.Add(new PolySeg(a, b, 0.0, false, default, 0.0));
                continue;
            }

            if (!TryArcOf(a, b, bulge, out var center, out double radius)) return null;
            if (radius > HugeRadiusFactor * chord)
            {
                // 半径大到没有实用意义，按直线段处理（凸度也归零，否则渲染层仍会画巨弧）
                segs.Add(new PolySeg(a, b, 0.0, false, default, 0.0));
                continue;
            }

            segs.Add(new PolySeg(a, b, bulge, true, center, radius));
        }

        return segs;
    }

    /// <summary>
    /// 凸度 → 圆心/半径。扫角 Δ = 4·atan(bulge)，半径 r = 弦长 / (2·|sin(Δ/2)|)，
    /// 圆心在弦中点沿左法向偏移 r·cos(Δ/2)·sign(bulge)——sign 让顺时针弧把圆心放到右侧。
    /// </summary>
    private static bool TryArcOf(Vec2 a, Vec2 b, double bulge, out Vec2 center, out double radius)
    {
        center = default;
        radius = 0;

        double chord = Distance(a, b);
        double delta = 4.0 * Math.Atan(bulge);
        double half = Math.Abs(delta) * 0.5;
        double sinHalf = Math.Abs(Math.Sin(half));
        if (chord < 1e-12 || sinHalf < 1e-12) return false;

        radius = chord / (2.0 * sinHalf);
        if (!double.IsFinite(radius) || radius < 1e-9) return false;

        double ux = (b.X - a.X) / chord, uy = (b.Y - a.Y) / chord;
        double nx = -uy, ny = ux;
        double h = radius * Math.Cos(half) * Math.Sign(bulge);
        center = new Vec2(
            (a.X + b.X) * 0.5 + nx * h,
            (a.Y + b.Y) * 0.5 + ny * h);
        return double.IsFinite(center.X) && double.IsFinite(center.Y);
    }

    /// <summary>
    /// 通过点的有符号侧：正值 = 在「沿段左法向」的一侧（左法向定义为 n = (-dy, dx)/len）。
    /// 直线取 (p-A) 在 n 上的投影；圆弧取 (r - 到圆心距离)·sign(bulge)——bulge&gt;0 时圆心在左法向侧，
    /// 圆内即正值。
    /// 符号约定必须两族一致：Arc 与 Line 混排的多段线里，一旦两种符号相反，相邻段就会各偏一侧。
    /// 距离本体用真实最近距离（含扫角判定），否则靠近弧端外侧时侧对、量却偏大。
    /// </summary>
    private static double SignedSideTo(List<PolySeg> segs, Vec2 p)
    {
        double best = double.MaxValue, signed = 0;
        foreach (var s in segs)
        {
            double d, sg;
            if (s.IsArc)
            {
                d = DistanceToArcPoint(s, p);
                sg = (s.Radius - Distance(s.Center, p)) * Math.Sign(s.Bulge);
            }
            else
            {
                double dx = s.B.X - s.A.X, dy = s.B.Y - s.A.Y;
                double len = Math.Sqrt(dx * dx + dy * dy);
                if (!double.IsFinite(len) || len < 1e-12) continue;
                d = DistanceToSegmentPoint(s.A, s.B, p);
                // (p-A) 在左法向 (-dy, dx)/len 上的投影
                sg = ((p.X - s.A.X) * -dy + (p.Y - s.A.Y) * dx) / len;
            }

            if (d < best) { best = d; signed = sg; }
        }
        return signed;
    }

    private static double MinDistanceTo(List<PolySeg> segs, Vec2 p)
    {
        double best = double.MaxValue;
        foreach (var s in segs)
        {
            double d = s.IsArc ? DistanceToArcPoint(s, p) : DistanceToSegmentPoint(s.A, s.B, p);
            if (d < best) best = d;
        }
        return best;
    }

    private static double DistanceToSegmentPoint(Vec2 a, Vec2 b, Vec2 p)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        double len2 = dx * dx + dy * dy;
        if (len2 < 1e-24) return Distance(a, p);
        double t = ((p.X - a.X) * dx + (p.Y - a.Y) * dy) / len2;
        t = Math.Clamp(t, 0.0, 1.0);
        return Distance(new Vec2(a.X + dx * t, a.Y + dy * t), p);
    }

    /// <summary>点到圆弧的距离：投影方向落在扫角内取径向差，否则取到两端点的较小距离。</summary>
    private static double DistanceToArcPoint(PolySeg s, Vec2 p)
    {
        double dx = p.X - s.Center.X, dy = p.Y - s.Center.Y;
        double len = Math.Sqrt(dx * dx + dy * dy);
        if (len < 1e-12) return s.Radius;

        if (OnSweep(s, dx / len, dy / len))
            return Math.Abs(len - s.Radius);

        return Math.Min(Distance(p, s.A), Distance(p, s.B));
    }

    /// <summary>单位方向是否落在弧的扫角内（Δ 带符号，逆时针为正）。</summary>
    private static bool OnSweep(PolySeg s, double ux, double uy)
    {
        double delta = 4.0 * Math.Atan(s.Bulge);
        if (Math.Abs(delta) < 1e-12) return false;

        double a0 = Math.Atan2(s.A.Y - s.Center.Y, s.A.X - s.Center.X);
        double a1 = Math.Atan2(uy, ux);
        double t = delta > 0 ? NormalizeAngle(a1 - a0) : NormalizeAngle(a0 - a1);
        return t <= Math.Abs(delta) + 1e-9;
    }

    private static double NormalizeAngle(double a)
    {
        const double twoPi = Math.PI * 2;
        double r = a % twoPi;
        if (r < 0) r += twoPi;
        return r;
    }

    /// <summary>单段偏移。直线平移端点；弧改半径（圆心不动、端点沿径向缩放到新半径）。</summary>
    private static PolySeg? OffsetSegment(PolySeg s, double signed)
    {
        if (!s.IsArc)
        {
            double dx = s.B.X - s.A.X, dy = s.B.Y - s.A.Y;
            double len = Math.Sqrt(dx * dx + dy * dy);
            if (!double.IsFinite(len) || len < 1e-12) return null;
            double ox = -dy / len * signed, oy = dx / len * signed;
            return s with
            {
                A = new Vec2(s.A.X + ox, s.A.Y + oy),
                B = new Vec2(s.B.X + ox, s.B.Y + oy)
            };
        }

        double r2 = s.Radius - signed * Math.Sign(s.Bulge);
        if (!double.IsFinite(r2) || r2 < 1e-9 || Math.Abs(r2) > HugeRadiusFactor * 1e3)
            return null;

        double k = r2 / s.Radius;
        return s with
        {
            A = new Vec2(s.Center.X + (s.A.X - s.Center.X) * k, s.Center.Y + (s.A.Y - s.Center.Y) * k),
            B = new Vec2(s.Center.X + (s.B.X - s.Center.X) * k, s.Center.Y + (s.B.Y - s.Center.Y) * k),
            Radius = r2
        };
    }

    /// <summary>
    /// 两段偏移后的交点：直线×直线、直线×圆、圆×圆三种组合，取离原顶点最近且不夸张的解。
    /// 无解（平行/相离/内含）时返回 null，由调用方退化为前一段端点。
    /// </summary>
    private static Vec2? IntersectSegments(PolySeg s1, PolySeg s2, Vec2 originalVertex)
    {
        var candidates = new List<Vec2>(2);

        if (!s1.IsArc && !s2.IsArc)
        {
            var hit = Intersect((s1.A, s1.B), (s2.A, s2.B));
            if (hit is { } h) candidates.Add(h);
        }
        else if (s1.IsArc && !s2.IsArc)
        {
            AddLineCircle(s2.A, s2.B, s1.Center, s1.Radius, candidates);
        }
        else if (!s1.IsArc && s2.IsArc)
        {
            AddLineCircle(s1.A, s1.B, s2.Center, s2.Radius, candidates);
        }
        else
        {
            AddCircleCircle(s1.Center, s1.Radius, s2.Center, s2.Radius, candidates);
        }

        if (candidates.Count == 0) return null;

        double limit = 1000.0 * (Distance(s1.A, s1.B) + Distance(s2.A, s2.B) + 1.0);
        Vec2? best = null;
        double bestD = double.MaxValue;
        foreach (var c in candidates)
        {
            if (Math.Abs(c.X) > limit || Math.Abs(c.Y) > limit) continue;
            double d = Distance(c, originalVertex);
            if (d < bestD) { bestD = d; best = c; }
        }
        return best;
    }

    /// <summary>直线（无限延长）与圆的交点。</summary>
    private static void AddLineCircle(Vec2 a, Vec2 b, Vec2 center, double radius, List<Vec2> outp)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        double dd = dx * dx + dy * dy;
        if (!double.IsFinite(dd) || dd < 1e-24) return;

        double fx = a.X - center.X, fy = a.Y - center.Y;
        double bb = 2 * (fx * dx + fy * dy);
        double cc = fx * fx + fy * fy - radius * radius;
        double disc = bb * bb - 4 * dd * cc;
        if (!double.IsFinite(disc) || disc < 0) return;

        double root = Math.Sqrt(disc);
        AddLineCirclePoint(a, dx, dy, (-bb - root) / (2 * dd), radius, center, outp);
        if (root > 1e-12)
            AddLineCirclePoint(a, dx, dy, (-bb + root) / (2 * dd), radius, center, outp);
    }

    private static void AddLineCirclePoint(
        Vec2 a, double dx, double dy, double t, double radius, Vec2 center, List<Vec2> outp)
    {
        if (!double.IsFinite(t)) return;
        var p = new Vec2(a.X + dx * t, a.Y + dy * t);
        // 数值校验：交点确实在圆上（避免极端参数下的浮点漂移被当成有效解）
        if (Math.Abs(Distance(p, center) - radius) > Math.Max(radius, 1.0) * 1e-6) return;
        outp.Add(p);
    }

    /// <summary>两圆交点。同心/相离/内含时无解。</summary>
    private static void AddCircleCircle(Vec2 c1, double r1, Vec2 c2, double r2, List<Vec2> outp)
    {
        double dx = c2.X - c1.X, dy = c2.Y - c1.Y;
        double d = Math.Sqrt(dx * dx + dy * dy);
        if (!double.IsFinite(d) || d < 1e-12) return;
        if (d > r1 + r2 + 1e-9 || d < Math.Abs(r1 - r2) - 1e-9) return;

        double a = (d * d + r1 * r1 - r2 * r2) / (2 * d);
        double h2 = r1 * r1 - a * a;
        if (h2 < 0) h2 = 0;
        double h = Math.Sqrt(h2);

        double bx = c1.X + dx * a / d, by = c1.Y + dy * a / d;
        double px = -dy / d, py = dx / d;

        outp.Add(new Vec2(bx + px * h, by + py * h));
        if (h > 1e-12) outp.Add(new Vec2(bx - px * h, by - py * h));
    }

    /// <summary>
    /// 多段线偏移（含圆弧段）。先由通过点确定偏哪一侧，再逐段偏移、相邻段求交斜接，
    /// 凸度原样保留（同心偏移扫角不变）。形状规则与「全直线段」版本完全一致：
    /// 开放线首末顶点取首末段的偏移端点，闭合线首尾两段也求交。
    /// </summary>
    private static DwgEntity? OffsetPolyline(DwgEntity source, Vec2 through)
    {
        var segs = BuildPolySegs(source);
        if (segs is null || segs.Count == 0) return null;

        double signed = SignedSideTo(segs, through);
        if (!double.IsFinite(signed) || Math.Abs(signed) < 1e-9) return null;

        var shifted = new List<PolySeg>(segs.Count);
        foreach (var seg in segs)
        {
            var s = OffsetSegment(seg, signed);
            if (s is null) return null;
            shifted.Add(s.Value);
        }

        var points = new List<Vec2>(shifted.Count + 1);
        if (source.Closed)
        {
            // 顶点 i 是「段 i-1 与段 i」的交点，对应原顶点 i（= segs[i].A）。
            // 若按「段 i 与段 i+1」取，顶点序列会整体错位一格：形状看着对，
            // 但凸度仍按原段序号排列，含弧的闭合多段线会把弧挂到错误的边上。
            for (int i = 0; i < shifted.Count; i++)
            {
                var prev = shifted[(i - 1 + shifted.Count) % shifted.Count];
                points.Add(IntersectSegments(prev, shifted[i], segs[i].A) ?? shifted[i].A);
            }
        }
        else
        {
            points.Add(shifted[0].A);
            for (int i = 0; i + 1 < shifted.Count; i++)
                points.Add(IntersectSegments(shifted[i], shifted[i + 1], segs[i].B) ?? shifted[i].B);
            points.Add(shifted[^1].B);
        }

        if (points.Count < 2) return null;

        var copy = source.Clone();
        copy.Points.Clear();
        copy.Points.AddRange(points);

        // 凸度与段一一对应：开放线是「顶点数-1」，闭合线是「顶点数」。
        // 偏移不改变扫角，故直接沿用原凸度；原数组短了按 0 补齐。
        copy.Bulges.Clear();
        int bulgeCount = source.Closed ? points.Count : points.Count - 1;
        for (int i = 0; i < bulgeCount; i++)
            copy.Bulges.Add(i < segs.Count ? segs[i].Bulge : 0.0);

        return copy;
    }
}