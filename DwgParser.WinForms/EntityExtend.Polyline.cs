// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 延伸的多段线目标分支（EXTEND 的 LWPOLYLINE/POLYLINE2D 分支）。
///
/// 多段线没有「一个起点一个终点」这种简单语义，能延伸的只有**两端那一段**：
/// 点击落在第一段或最后一段上，就把这一段的自由端推出去；点在中间段上没有可动的端点，
/// 直接拒绝而不是猜一个方向。闭合多段线整圈都是内部段，同样拒绝。
///
/// 端段是直线：沿段方向作射线找最近边界——与 <see cref="ExtendLine"/> 同一做法。
/// 端段是圆弧：圆心与半径不动，只把扫角往外长到与边界相交——与 <see cref="ExtendArc"/> 同一做法，
/// 凸度随扫角重算（bulge = tan(Δ/4)，符号跟随原弧走向）。这条几何关系必须与
/// <see cref="EntityBreak.BuildSegs"/> 的「Δ = 4·atan(bulge)」严格互逆，
/// 否则延伸一次之后这段弧的圆心就会跳位。
///
/// 走向判定比单条 ARC 多一重：ARC 实体角度恒按逆时针存储，而多段线的凸度可以取负（顺时针弧），
/// 所以延伸方向要乘上 sign(bulge)——首端往「弧走向的反向」长，末端往「弧走向」长。
/// </summary>
internal static partial class EntityExtend
{
    private static bool ExtendPolyline(
        DwgEntity polyline, Vec2 pick, IReadOnlyList<DwgEntity> boundaries,
        out Outcome outcome, out string reason)
    {
        outcome = default;
        reason = string.Empty;

        if (polyline.Closed)
        {
            reason = "闭合多段线没有自由端点，无法延伸";
            return false;
        }

        var segs = EntityBreak.BuildSegs(polyline);
        if (segs is null)
        {
            reason = "多段线数据退化（重合点或凸度非法），无法延伸";
            return false;
        }

        int n = segs.Count;
        double tol = Math.Max(EntityBreak.DiagonalOf(polyline) * EntityBreak.PolyRelTol, 1e-6);
        if (!EntityBreak.TryLocate(segs, pick, tol, out double s))
        {
            reason = "点击位置不在多段线上";
            return false;
        }

        // 只有两端那一段有可动的端点。按「点击落在第几段」判定，而不是按 s 与 0.5 的距离：
        // 段归属是离散事实，用距离判定会让中段靠近端点的位置被判成首/末段，方向就猜错了。
        int segIndex = Math.Clamp((int)Math.Floor(s), 0, n - 1);
        if (n > 1 && segIndex != 0 && segIndex != n - 1)
        {
            reason = "请点击多段线两端的段（首段或末段）再延伸";
            return false;
        }
        bool atStart = n == 1 ? s < 0.5 : segIndex == 0;

        int vertexIndex = atStart ? 0 : polyline.Points.Count - 1;
        int bulgeIndex = atStart ? 0 : polyline.Bulges.Count - 1;
        var seg = atStart ? segs[0] : segs[n - 1];

        return seg.IsArc
            ? ExtendPolylineArc(polyline, seg, atStart, vertexIndex, bulgeIndex, boundaries, out outcome, out reason)
            : ExtendPolylineLine(polyline, seg, atStart, vertexIndex, boundaries, out outcome, out reason);
    }

    /// <summary>端段是直线：沿段方向射出去找最近边界。</summary>
    private static bool ExtendPolylineLine(
        DwgEntity polyline, EntityBreak.BSeg seg, bool atStart, int vertexIndex,
        IReadOnlyList<DwgEntity> boundaries, out Outcome outcome, out string reason)
    {
        outcome = default;
        reason = string.Empty;

        // 首段的 A 端（Points[0]）向 A→B 的反方向长；末段的 B 端（Points[^1]）向 A→B 方向长
        var origin = atStart ? seg.A : seg.B;
        var dir = atStart
            ? new Vec2(seg.A.X - seg.B.X, seg.A.Y - seg.B.Y)
            : new Vec2(seg.B.X - seg.A.X, seg.B.Y - seg.A.Y);

        double len2 = dir.X * dir.X + dir.Y * dir.Y;
        if (!double.IsFinite(len2) || len2 <= Eps)
        {
            reason = "端段长度退化，无法延伸";
            return false;
        }

        double best = double.MaxValue;
        var segs = new List<(Vec2 A, Vec2 B)>(16);
        foreach (var boundary in boundaries)
        {
            if (ReferenceEquals(boundary, polyline)) continue;
            if (!EntityTrim.CanBeBoundary(boundary)) continue;

            segs.Clear();
            EntityTrim.AppendSegments(boundary, segs);
            foreach (var (a, b) in segs)
                if (TryLineHit(origin, dir, a, b, out double t) && t < best) best = t;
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

        // 直线段延伸不动凸度：BulgeIndex = -1 表示「凸度不改」
        outcome = new Outcome(atStart, point, 0, best, vertexIndex, -1, double.NaN);
        return true;
    }

    /// <summary>端段是圆弧：圆心/半径不动，扫角往外长；凸度按新扫角重算。</summary>
    private static bool ExtendPolylineArc(
        DwgEntity polyline, EntityBreak.BSeg seg, bool atStart, int vertexIndex, int bulgeIndex,
        IReadOnlyList<DwgEntity> boundaries, out Outcome outcome, out string reason)
    {
        outcome = default;
        reason = string.Empty;

        double r = seg.R;
        if (!double.IsFinite(r) || r <= Eps)
        {
            reason = "端段圆弧半径退化，无法延伸";
            return false;
        }

        double sign = Math.Sign(seg.Delta);
        if (sign == 0)
        {
            reason = "端段圆弧扫角为零，无法延伸";
            return false;
        }

        double startAngle = Math.Atan2(seg.A.Y - seg.C.Y, seg.A.X - seg.C.X);
        double endAngle = startAngle + seg.Delta;

        double bestGrow = double.MaxValue, bestAngle = 0;
        var segs = new List<(Vec2 A, Vec2 B)>(16);
        foreach (var boundary in boundaries)
        {
            if (ReferenceEquals(boundary, polyline)) continue;
            if (!EntityTrim.CanBeBoundary(boundary)) continue;

            segs.Clear();
            EntityTrim.AppendSegments(boundary, segs);
            foreach (var (a, b) in segs)
            {
                foreach (double theta in CircleSegmentAngles(seg.C, r, a, b))
                {
                    // 首端沿「弧走向的反向」长，末端沿「弧走向」长 —— 顺时针弧要整体翻符号
                    double grow = atStart
                        ? Normalize(-sign * (theta - startAngle), Math.PI * 2)
                        : Normalize(sign * (theta - endAngle), Math.PI * 2);
                    if (grow > Eps && grow < bestGrow)
                    {
                        bestGrow = grow;
                        bestAngle = theta;
                    }
                }
            }
        }

        if (bestGrow == double.MaxValue)
        {
            reason = "沿延伸方向没有找到边界";
            return false;
        }

        double newSweep = Math.Abs(seg.Delta) + bestGrow;
        if (newSweep >= Math.PI * 2 - Eps)
        {
            reason = "延伸会绕成整圆，已拒绝";
            return false;
        }

        var point = new Vec2(seg.C.X + r * Math.Cos(bestAngle), seg.C.Y + r * Math.Sin(bestAngle));
        if (!double.IsFinite(point.X) || !double.IsFinite(point.Y))
        {
            reason = "延伸结果坐标非法";
            return false;
        }

        // Δ 带符号：新扫角 = sign · (|Δ| + grow)，凸度 = tan(Δ/4)
        double newBulge = Math.Tan(sign * newSweep / 4.0);
        if (!double.IsFinite(newBulge))
        {
            reason = "延伸后凸度非法";
            return false;
        }

        outcome = new Outcome(atStart, point, bestAngle, bestGrow, vertexIndex, bulgeIndex, newBulge);
        return true;
    }
}