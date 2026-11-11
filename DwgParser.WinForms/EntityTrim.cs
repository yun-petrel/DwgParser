// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 修剪（AutoCAD TRIM 的几何部分）：目标对象被若干边界切成若干区间，
/// 用户点在哪一段，就把那一段删掉，其余区间保留为新对象。
///
/// 与 BREAK 的差别只在「切点从哪来」：BREAK 由用户点两个打断点，TRIM 的切点是目标与边界的交点。
/// 因此裁剪区间的那一步与 <see cref="EntityBreak"/> 完全同构——排序参数、去重、按点击参数定位区间、
/// 克隆剩余段。撤销也照 BREAK 的做法：Composite(删源 + 追加剩余段)，一次 Ctrl+Z 回原状。
///
/// 目标覆盖直线/圆/圆弧以及多段线：多段线的修剪按一维坐标 s∈[0,n] 定位，
/// 拆段、定位、建链、成件**直接复用** <see cref="EntityBreak"/> 的多段线能力——
/// BREAK 与 TRIM 对同一条多段线的「删掉一段、把剩下两截留下」本就是同一件事，
/// 只差别在切点是用户点的（BREAK）还是边界交出来的（TRIM）。复用同一套凸度按扫角拆分，
/// 才不会出现「打断出来的弧段是对的、修剪出来的弧段凸度不对」这种分叉。
///
/// 边界一侧做了折线化近似（圆/圆弧 48 等分、椭圆 96 等分、多段线按弦）：求交要覆盖全部边界，
/// 复用 SnapEngine 的「只保留光标附近段」那套过滤在这里不适用，只能自己离散。
/// 交点落在折线顶点之间，误差量级是弦高（r·(1-cos(π/48))，半径 100mm 时约 0.2mm），
/// 对修剪这种「按图面位置删一段」的操作足够；需要精确数值的场景应走夹点/参数编辑。
/// 一条边界线段穿过圆时会命中两侧、得到两个交点，必须一起收（只收第一个会把圆误判成
/// 「无区间可删」——自检用例抓到了这个缺陷）。
/// </summary>
internal static partial class EntityTrim
{
    private const double Eps = 1e-9;

    /// <summary>圆/弧折线化的段数（7.5 度/段），与捕捉层保持同一精度口径。</summary>
    private const int ArcSegments = 48;

    /// <summary>椭圆折线化的段数。</summary>
    private const int EllipseSegments = 96;

    /// <summary>可修剪的目标族。射线/构造线没有端点，修剪无意义，直接排除。</summary>
    public static bool CanTrim(DwgEntity entity) => entity.Kind is
        DwgEntityType.Line or DwgEntityType.Circle or DwgEntityType.Arc
        or DwgEntityType.LwPolyline or DwgEntityType.Polyline2D;

    /// <summary>边界实体能否参与求交（不能的静默跳过，不影响其它边界）。</summary>
    public static bool CanBeBoundary(DwgEntity entity) => entity.Kind is
        DwgEntityType.Line or DwgEntityType.Ray or DwgEntityType.XLine
        or DwgEntityType.Circle or DwgEntityType.Arc
        or DwgEntityType.LwPolyline or DwgEntityType.Polyline2D
        or DwgEntityType.Ellipse;

    /// <summary>
    /// 执行一次修剪。<paramref name="pick"/> 是用户点击的位置（已转世界坐标），
    /// 它会投影到目标上决定删哪一段；投影失败（点离目标太远）时报错而不是瞎删。
    /// </summary>
    public static bool TryTrim(
        DwgEntity target, Vec2 pick, IReadOnlyList<DwgEntity> boundaries,
        out List<DwgEntity> pieces, out string reason)
    {
        pieces = new List<DwgEntity>(2);
        reason = string.Empty;

        if (!CanTrim(target))
        {
            reason = "修剪仅支持直线、圆、圆弧、多段线";
            return false;
        }

        if (target.Kind is DwgEntityType.LwPolyline or DwgEntityType.Polyline2D)
            return TryTrimPolyline(target, pick, boundaries, out pieces, out reason);

        var cuts = new List<double>();
        CollectCutParameters(target, boundaries, cuts);
        if (cuts.Count == 0)
        {
            reason = "该对象与边界没有交点，无法修剪";
            return false;
        }

        cuts.Sort();
        double upper = UpperParameter(target);
        var ordered = new List<double>(cuts.Count);
        foreach (double c in cuts)
        {
            if (c <= Eps || c >= upper - Eps) continue;
            if (ordered.Count > 0 && Math.Abs(ordered[^1] - c) <= Eps * Math.Max(1, upper)) continue;
            ordered.Add(c);
        }
        if (ordered.Count == 0)
        {
            reason = "交点都落在端点，没有可删的区间";
            return false;
        }

        double tc = ProjectParameter(target, pick, out bool onTarget);
        if (!onTarget)
        {
            reason = "点击位置离对象太远";
            return false;
        }
        tc = Math.Clamp(tc, 0, upper);

        // 找出点击点落在哪个区间：区间端点为 ordered 的相邻两项，首尾再接 0 与上限。
        // 循环对象的域是闭合的，所以圆要单独按「绕回」处理，直线/圆弧则是普通开区间。
        double lowerCut = 0, upperCut = upper;
        bool found = false;
        double prev = 0;
        for (int i = 0; i <= ordered.Count; i++)
        {
            double next = i < ordered.Count ? ordered[i] : upper;
            bool inside = target.Kind == DwgEntityType.Circle
                ? InClosedInterval(tc, prev, next, upper)
                : tc >= prev - Eps && tc <= next + Eps;
            if (inside)
            {
                lowerCut = prev;
                upperCut = next;
                found = true;
                break;
            }
            prev = next;
        }

        if (!found)
        {
            reason = "点击位置不在可修剪的区间上";
            return false;
        }

        return target.Kind == DwgEntityType.Circle
            ? BuildCircleRest(target, lowerCut, upperCut, pieces, out reason)
            : BuildLinearRest(target, lowerCut, upperCut, upper, pieces, out reason);
    }

    /// <summary>参数域上限：直线按 1（归一化），圆弧按扫角，圆按 2π。</summary>
    private static double UpperParameter(DwgEntity target) => target.Kind switch
    {
        DwgEntityType.Line => 1.0,
        DwgEntityType.Arc => SweepOf(target),
        _ => Math.PI * 2
    };

    /// <summary>闭合域上的区间判定：跨 0 的区间（如 5.9 → 0.2）也要算在内。</summary>
    private static bool InClosedInterval(double t, double lo, double hi, double upper)
    {
        if (lo <= hi) return t >= lo - Eps && t <= hi + Eps;
        return t >= lo - Eps || t <= hi + Eps;
    }

    /// <summary>收集目标与全部边界的交点参数（目标自身的参数域）。</summary>
    private static void CollectCutParameters(
        DwgEntity target, IReadOnlyList<DwgEntity> boundaries, List<double> cuts)
    {
        var segs = new List<(Vec2 A, Vec2 B)>(16);
        foreach (var boundary in boundaries)
        {
            if (ReferenceEquals(boundary, target)) continue;
            if (!CanBeBoundary(boundary)) continue;
            segs.Clear();
            AppendSegments(boundary, segs);
            foreach (var (a, b) in segs)
            {
                if (target.Kind == DwgEntityType.Line)
                {
                    if (TryLineSegmentParameter(target, a, b, out double t)) cuts.Add(t);
                }
                else
                {
                    // 一条线段可能同时命中圆的两侧（穿过圆），两个交点都要收：
                    // 只返回第一个会让另一侧的交点丢失，区间判定退化成「整圈」而误判无区间可删。
                    CollectCircleSegmentParameters(target, a, b, cuts);
                }
            }
        }
    }

    /// <summary>
    /// 把边界实体离散成线段；不能离散的族返回空集合。
    /// 供 EXTEND 复用同一套折线化口径（圆/弧 48 等分、椭圆 96 等分、多段线按弦），
    /// 否则两条命令对同一条边界会给出不同的交点，用户会觉得「时对时错」。
    /// </summary>
    internal static void AppendSegments(DwgEntity e, List<(Vec2 A, Vec2 B)> outp)
    {
        switch (e.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
                if (Finite(e.Start) && Finite(e.End)) outp.Add((e.Start, e.End));
                return;

            case DwgEntityType.Circle:
            {
                double r = Math.Abs(e.Radius);
                if (r <= Eps || !Finite(e.Center)) return;
                for (int i = 0; i < ArcSegments; i++)
                {
                    double a0 = 2 * Math.PI * i / ArcSegments;
                    double a1 = 2 * Math.PI * (i + 1) / ArcSegments;
                    outp.Add((PointOn(e.Center, r, a0), PointOn(e.Center, r, a1)));
                }
                return;
            }

            case DwgEntityType.Arc:
            {
                double r = Math.Abs(e.Radius);
                double sweep = SweepOf(e);
                if (r <= Eps || sweep <= Eps || !Finite(e.Center)) return;
                for (int i = 0; i < ArcSegments; i++)
                {
                    double a0 = e.StartAngle + sweep * i / ArcSegments;
                    double a1 = e.StartAngle + sweep * (i + 1) / ArcSegments;
                    outp.Add((PointOn(e.Center, r, a0), PointOn(e.Center, r, a1)));
                }
                return;
            }

            case DwgEntityType.Ellipse:
            {
                if (Math.Abs(e.Radius) <= Eps) return;
                var pts = EllipseGeometry.Samples(e, EllipseSegments);
                for (int i = 0; i + 1 < pts.Length; i++) outp.Add((pts[i], pts[i + 1]));
                return;
            }

            case DwgEntityType.LwPolyline:
            case DwgEntityType.Polyline2D:
            {
                var pts = e.Points;
                if (pts == null || pts.Count < 2) return;
                int n = pts.Count;
                int limit = e.Closed ? n : n - 1;
                for (int i = 0; i < limit; i++)
                {
                    var a = pts[i];
                    var b = pts[(i + 1) % n];
                    if (Finite(a) && Finite(b)) outp.Add((a, b));
                }
                return;
            }
        }
    }

    /// <summary>直线目标 × 线段：返回目标上的归一化参数（0..1），端点接触也算。</summary>
    private static bool TryLineSegmentParameter(DwgEntity line, Vec2 a, Vec2 b, out double t)
    {
        t = 0;
        double dx = line.End.X - line.Start.X, dy = line.End.Y - line.Start.Y;
        double len2 = dx * dx + dy * dy;
        if (len2 <= Eps) return false;

        double qx = b.X - a.X, qy = b.Y - a.Y;
        double denom = dx * qy - dy * qx;
        if (Math.Abs(denom) <= Eps * Math.Max(1, len2)) return false;

        double ex = a.X - line.Start.X, ey = a.Y - line.Start.Y;
        double tt = (ex * qy - ey * qx) / denom;
        double uu = (ex * dy - ey * dx) / denom;

        const double Lo = -1e-9, Hi = 1 + 1e-9;
        if (tt < Lo || tt > Hi || uu < Lo || uu > Hi) return false;

        t = tt;
        return true;
    }

    /// <summary>
    /// 圆/圆弧目标 × 线段：线段参数代回圆方程解一元二次，得世界交点后转成
    /// 「相对目标起点角」的参数（圆按 2π 归一化，圆弧只保留落在扫角内的解）。
    /// </summary>
    private static void CollectCircleSegmentParameters(
        DwgEntity circle, Vec2 a, Vec2 b, List<double> cuts)
    {
        double r = Math.Abs(circle.Radius);
        if (r <= Eps || !Finite(circle.Center)) return;

        double dx = b.X - a.X, dy = b.Y - a.Y;
        double fx = a.X - circle.Center.X, fy = a.Y - circle.Center.Y;

        double qa = dx * dx + dy * dy;
        if (qa <= Eps) return;
        double qb = 2 * (fx * dx + fy * dy);
        double qc = fx * fx + fy * fy - r * r;

        double disc = qb * qb - 4 * qa * qc;
        if (disc < 0) return;
        double root = Math.Sqrt(disc);

        bool circleFull = circle.Kind == DwgEntityType.Circle;
        double sweep = circleFull ? Math.PI * 2 : SweepOf(circle);

        // 两根都要试：切向接触时两根重合，正好只算一个交点
        for (int k = 0; k < 2; k++)
        {
            double u = (-qb + (k == 0 ? root : -root)) / (2 * qa);
            if (u < -1e-9 || u > 1 + 1e-9) continue;

            double px = a.X + dx * u, py = a.Y + dy * u;
            double ang = Math.Atan2(py - circle.Center.Y, px - circle.Center.X);
            double offset = circleFull
                ? Normalize(ang, Math.PI * 2)
                : Normalize(ang - circle.StartAngle, Math.PI * 2);

            if (circleFull)
            {
                cuts.Add(offset);
                continue;
            }
            if (offset <= sweep + Eps) cuts.Add(offset);
        }
    }

    /// <summary>点击点投影到目标参数域；离得太远（超自身尺寸的 5% 且绝对 1e-6）视为未点中。</summary>
    private static double ProjectParameter(DwgEntity target, Vec2 pick, out bool onTarget)
    {
        onTarget = false;

        if (target.Kind == DwgEntityType.Line)
        {
            double dx = target.End.X - target.Start.X, dy = target.End.Y - target.Start.Y;
            double len2 = dx * dx + dy * dy;
            if (len2 <= Eps) return 0;

            double t = ((pick.X - target.Start.X) * dx + (pick.Y - target.Start.Y) * dy) / len2;
            double px = target.Start.X + dx * t, py = target.Start.Y + dy * t;
            double len = Math.Sqrt(len2);
            double tol = Math.Max(len * 0.05, 1e-6);
            if (Math.Abs(t - Math.Clamp(t, 0, 1)) * len > tol) return 0;

            double off = Math.Sqrt((pick.X - px) * (pick.X - px) + (pick.Y - py) * (pick.Y - py));
            onTarget = off <= tol;
            return Math.Clamp(t, 0, 1);
        }

        // 圆/圆弧：先看径向偏差，再取角度偏移
        double r = Math.Abs(target.Radius);
        if (r <= Eps) return 0;

        double dist = Distance(target.Center, pick);
        double radial = Math.Max(r * 0.05, 1e-6);
        if (Math.Abs(dist - r) > radial)
        {
            // 点在圆内（例如圆心附近）时径向偏差会很大，但方向仍有意义；
            // 只有在圆心极近处（角度不稳定）才判定未点中。
            if (dist < r * 0.05) return 0;
        }

        double angle = Math.Atan2(pick.Y - target.Center.Y, pick.X - target.Center.X);
        if (target.Kind == DwgEntityType.Circle)
        {
            onTarget = true;
            return Normalize(angle, Math.PI * 2);
        }

        double sweep = SweepOf(target);
        double offset = Normalize(angle - target.StartAngle, Math.PI * 2);
        onTarget = offset <= sweep + Eps;
        return Math.Clamp(offset, 0, sweep);
    }

    /// <summary>直线/圆弧：删掉 [lower, upper] 之间的部分，保留首尾两段。</summary>
    private static bool BuildLinearRest(
        DwgEntity target, double lower, double upper, double domain,
        List<DwgEntity> pieces, out string reason)
    {
        reason = string.Empty;

        if (lower > Eps)
        {
            var head = target.Clone();
            ApplyRange(head, 0, lower);
            if (MeasureOf(head) > Eps) pieces.Add(head);
        }
        if (domain - upper > Eps)
        {
            var tail = target.Clone();
            ApplyRange(tail, upper, domain);
            if (MeasureOf(tail) > Eps) pieces.Add(tail);
        }

        if (pieces.Count == 0)
        {
            reason = "修剪后没有剩余部分";
            return false;
        }
        return true;
    }

    /// <summary>圆：删掉一段后只剩一段弧，首尾在删除区间的两端相接。</summary>
    private static bool BuildCircleRest(
        DwgEntity circle, double lower, double upper,
        List<DwgEntity> pieces, out string reason)
    {
        reason = string.Empty;
        double twoPi = Math.PI * 2;

        double removed = upper - lower;
        if (removed <= Eps) removed += twoPi;
        if (removed >= twoPi - Eps)
        {
            reason = "修剪后没有剩余部分";
            return false;
        }

        var arc = circle.Clone();
        arc.Kind = DwgEntityType.Arc;
        arc.StartAngle = upper;
        arc.EndAngle = upper + (twoPi - removed);
        pieces.Add(arc);
        return true;
    }

    /// <summary>把克隆体限制到 [from, to] 参数区间（直线改端点、圆弧改起止角）。</summary>
    private static void ApplyRange(DwgEntity e, double from, double to)
    {
        if (e.Kind == DwgEntityType.Line)
        {
            double dx = e.End.X - e.Start.X, dy = e.End.Y - e.Start.Y;
            var origin = e.Start;
            e.Start = new Vec2(origin.X + dx * from, origin.Y + dy * from);
            e.End = new Vec2(origin.X + dx * to, origin.Y + dy * to);
            return;
        }

        double start = e.StartAngle;
        e.StartAngle = start + from;
        e.EndAngle = start + to;
    }

    /// <summary>段长（直线）或弧长（圆弧），只用于过滤退化段。</summary>
    private static double MeasureOf(DwgEntity e) => e.Kind == DwgEntityType.Line
        ? Distance(e.Start, e.End)
        : Math.Abs(e.Radius) * Math.Abs(e.EndAngle - e.StartAngle);

    /// <summary>圆弧扫角（逆时针正，0..2π）——与渲染层「end &lt; start 时 +2π」一致。</summary>
    private static double SweepOf(DwgEntity arc)
    {
        double sweep = arc.EndAngle - arc.StartAngle;
        while (sweep <= 0) sweep += Math.PI * 2;
        while (sweep > Math.PI * 2) sweep -= Math.PI * 2;
        return sweep;
    }

    private static Vec2 PointOn(Vec2 center, double radius, double angle)
        => new(center.X + radius * Math.Cos(angle), center.Y + radius * Math.Sin(angle));

    private static double Normalize(double a, double period)
    {
        double r = a % period;
        if (r < 0) r += period;
        return r;
    }

    private static bool Finite(Vec2 p) => double.IsFinite(p.X) && double.IsFinite(p.Y);

    private static double Distance(Vec2 a, Vec2 b)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        return Math.Sqrt(dx * dx + dy * dy);
    }
}