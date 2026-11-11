// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 延伸（AutoCAD EXTEND 的几何部分）：把直线/圆弧「长」到最近的边界上。
///
/// 与 TRIM 是同一套边界求交，方向相反：TRIM 在框架内删掉一段，EXTEND 把端点推到框架外最近的交点。
/// 因此边界折线化直接复用 <see cref="EntityTrim.AppendSegments"/>——两条命令对同一条边界必须
/// 用同一个离散口径（圆/弧 48 等分、椭圆 96 等分、多段线按弦），否则同一个位置会「有时能接上、
/// 有时差一点」，用户只会觉得工具不可靠。
///
/// 延伸哪一端由**点击位置靠哪一头**决定（这是 CAD 的做法，也避免了额外的取点步骤）：
/// 直线按投影参数 t 与 0.5 比较；圆弧按点击角度落在扫角的前半还是后半比较。
///
/// 只在延长线上向前找（s &gt; 0），不回头；圆弧要求延伸量与自身扫角之和小于整圈，
/// 否则「延伸」会变成一个圆，那已经不是同一类对象了，直接拒绝。
/// </summary>
internal static partial class EntityExtend
{
    private const double Eps = 1e-9;

    /// <summary>可延伸的目标族。圆没有端点，射线/构造线无界，一律排除。</summary>
    public static bool CanExtend(DwgEntity entity) => entity.Kind is
        DwgEntityType.Line or DwgEntityType.Arc
        or DwgEntityType.LwPolyline or DwgEntityType.Polyline2D;

    /// <summary>
    /// 延伸结果：<see cref="AtStart"/> 表示改的是起点端（直线起点 / 圆弧起始角），
    /// <see cref="Point"/> 是直线的新端点，<see cref="Angle"/> 是圆弧的新角度（弧度）。
    /// </summary>
    /// <remarks>
    /// 多段线追加三个字段：<see cref="VertexIndex"/> 是待改顶点下标，<see cref="BulgeIndex"/> 是凸度下标
    /// （开放多段线的末段顶点下标比凸度下标大 1，不能混用），<see cref="Bulge"/> 是新凸度，
    /// <see cref="double.NaN"/> 表示该段是直线、凸度不改。
    /// </remarks>
    public readonly record struct Outcome(
        bool AtStart, Vec2 Point, double Angle, double Amount,
        int VertexIndex = -1, int BulgeIndex = -1, double Bulge = double.NaN);

    public static bool TryExtend(
        DwgEntity target, Vec2 pick, IReadOnlyList<DwgEntity> boundaries,
        out Outcome outcome, out string reason)
    {
        outcome = default;
        reason = string.Empty;

        if (!CanExtend(target))
        {
            reason = "延伸仅支持直线、圆弧、多段线";
            return false;
        }

        if (target.Kind is DwgEntityType.LwPolyline or DwgEntityType.Polyline2D)
            return ExtendPolyline(target, pick, boundaries, out outcome, out reason);

        return target.Kind == DwgEntityType.Line
            ? ExtendLine(target, pick, boundaries, out outcome, out reason)
            : ExtendArc(target, pick, boundaries, out outcome, out reason);
    }

    private static bool ExtendLine(
        DwgEntity line, Vec2 pick, IReadOnlyList<DwgEntity> boundaries,
        out Outcome outcome, out string reason)
    {
        outcome = default;
        reason = string.Empty;

        double dx = line.End.X - line.Start.X, dy = line.End.Y - line.Start.Y;
        double len2 = dx * dx + dy * dy;
        if (!double.IsFinite(len2) || len2 <= Eps)
        {
            reason = "直线长度退化，无法延伸";
            return false;
        }

        double t = ((pick.X - line.Start.X) * dx + (pick.Y - line.Start.Y) * dy) / len2;
        bool atStart = t < 0.5;

        var origin = atStart ? line.Start : line.End;
        // 方向向量保持「整条直线」的长度，这样 s 就是以自身长度为单位的延伸倍数，数值尺度稳定
        var dir = atStart ? new Vec2(-dx, -dy) : new Vec2(dx, dy);

        double best = double.MaxValue;
        var segs = new List<(Vec2 A, Vec2 B)>(16);
        foreach (var boundary in boundaries)
        {
            if (ReferenceEquals(boundary, line)) continue;
            if (!EntityTrim.CanBeBoundary(boundary)) continue;

            segs.Clear();
            EntityTrim.AppendSegments(boundary, segs);
            foreach (var (a, b) in segs)
            {
                if (TryLineHit(origin, dir, a, b, out double s) && s < best) best = s;
            }
        }

        if (best == double.MaxValue)
        {
            reason = "沿延伸方向没有找到边界";
            return false;
        }

        var point = new Vec2(origin.X + dir.X * best, origin.Y + dir.Y * best);
        if (!double.IsFinite(point.X) || !double.IsFinite(point.Y))
        {
            reason = "延伸结果坐标非法";
            return false;
        }

        outcome = new Outcome(atStart, point, 0, best);
        return true;
    }

    private static bool ExtendArc(
        DwgEntity arc, Vec2 pick, IReadOnlyList<DwgEntity> boundaries,
        out Outcome outcome, out string reason)
    {
        outcome = default;
        reason = string.Empty;

        double r = Math.Abs(arc.Radius);
        if (!double.IsFinite(r) || r <= Eps)
        {
            reason = "圆弧半径退化，无法延伸";
            return false;
        }

        double sweep = SweepOf(arc);
        if (!double.IsFinite(sweep) || sweep < Eps)
        {
            reason = "圆弧扫角为零，无法延伸";
            return false;
        }

        double angle = Math.Atan2(pick.Y - arc.Center.Y, pick.X - arc.Center.X);
        double offset = Normalize(angle - arc.StartAngle, Math.PI * 2);
        bool atStart = offset <= sweep * 0.5;

        double bestDelta = double.MaxValue, bestAngle = 0;
        var segs = new List<(Vec2 A, Vec2 B)>(16);
        foreach (var boundary in boundaries)
        {
            if (ReferenceEquals(boundary, arc)) continue;
            if (!EntityTrim.CanBeBoundary(boundary)) continue;

            segs.Clear();
            EntityTrim.AppendSegments(boundary, segs);
            foreach (var (a, b) in segs)
            {
                foreach (double theta in CircleSegmentAngles(arc.Center, r, a, b))
                {
                    double delta = atStart
                        ? Normalize(arc.StartAngle - theta, Math.PI * 2)
                        : Normalize(theta - arc.EndAngle, Math.PI * 2);
                    if (delta > Eps && delta < bestDelta)
                    {
                        bestDelta = delta;
                        bestAngle = theta;
                    }
                }
            }
        }

        if (bestDelta == double.MaxValue)
        {
            reason = "沿延伸方向没有找到边界";
            return false;
        }

        if (sweep + bestDelta >= Math.PI * 2 - Eps)
        {
            reason = "延伸会绕成整圆，已拒绝";
            return false;
        }

        outcome = new Outcome(atStart, default, bestAngle, bestDelta);
        return true;
    }

    /// <summary>无限射线（origin + s·dir）与线段的交点参数 s；要求交点在线段上且 s &gt; 0。</summary>
    private static bool TryLineHit(Vec2 origin, Vec2 dir, Vec2 a, Vec2 b, out double s)
    {
        s = 0;

        double qx = b.X - a.X, qy = b.Y - a.Y;
        double det = qx * dir.Y - dir.X * qy;
        double scale = Math.Sqrt((qx * qx + qy * qy) * (dir.X * dir.X + dir.Y * dir.Y));
        if (scale <= Eps || Math.Abs(det) <= Eps * Math.Max(1, scale)) return false;

        double ex = a.X - origin.X, ey = a.Y - origin.Y;
        double u = (dir.X * ey - ex * dir.Y) / det;
        if (u < -1e-9 || u > 1 + 1e-9) return false;

        s = (qx * ey - ex * qy) / det;
        return s > Eps && double.IsFinite(s);
    }

    /// <summary>整圆与线段的交点角度（0..2π，最多两个）。</summary>
    private static IEnumerable<double> CircleSegmentAngles(Vec2 center, double r, Vec2 a, Vec2 b)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        double fx = a.X - center.X, fy = a.Y - center.Y;

        double qa = dx * dx + dy * dy;
        if (qa <= Eps) yield break;

        double qb = 2 * (fx * dx + fy * dy);
        double qc = fx * fx + fy * fy - r * r;
        double disc = qb * qb - 4 * qa * qc;
        if (disc < 0) yield break;

        double root = Math.Sqrt(disc);
        for (int k = 0; k < 2; k++)
        {
            double u = (-qb + (k == 0 ? root : -root)) / (2 * qa);
            if (u < -1e-9 || u > 1 + 1e-9) continue;

            double px = a.X + dx * u, py = a.Y + dy * u;
            yield return Normalize(Math.Atan2(py - center.Y, px - center.X), Math.PI * 2);
        }
    }

    /// <summary>圆弧扫角（逆时针正，0..2π）——与渲染层「end &lt; start 时 +2π」一致。</summary>
    private static double SweepOf(DwgEntity arc)
    {
        double sweep = arc.EndAngle - arc.StartAngle;
        while (sweep <= 0) sweep += Math.PI * 2;
        while (sweep > Math.PI * 2) sweep -= Math.PI * 2;
        return sweep;
    }

    private static double Normalize(double a, double period)
    {
        double r = a % period;
        if (r < 0) r += period;
        return r;
    }
}