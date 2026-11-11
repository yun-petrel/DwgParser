// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 修剪的多段线目标分支（TRIM 的 LWPOLYLINE/POLYLINE2D 分支）。
///
/// 参数域是一维坐标 s∈[0,n]（段序号 + 段内比例），与 BREAK 的多段线分支完全同构：
/// 拆段、定位点击、建子链、成件全部复用 <see cref="EntityBreak"/> 的那几个方法，
/// 这里只多做一件事——**切点从边界交点来**：把每条边界的折线段与多段线各段求交，
/// 得到全局 s，再按「点击点落在哪两个相邻切点之间」定出要删的区间。
///
/// 弧段求交不直接用弦：弦只适合「大致位置」，切点会变成剩余段的端点，端点差半毫米
/// 就会让两段接不上。所以弧段按角度均分成小弦再求交，并把段内比例换算回段参数；
/// 这与边界侧「圆/弧 48 等分」是同一套折线化口径，两边的误差量级一致。
///
/// 闭合多段线与 BREAK 一样处理：删掉一段后只剩一条开放链，从区间终点绕回起点。
/// </summary>
internal static partial class EntityTrim
{
    /// <summary>弧段求交的离散数：每 22.5 度一根弦（比边界的 7.5 度粗，但只用于切点定位）。</summary>
    private const int ArcCrossSubdiv = 16;

    private static bool TryTrimPolyline(
        DwgEntity target, Vec2 pick, IReadOnlyList<DwgEntity> boundaries,
        out List<DwgEntity> pieces, out string reason)
    {
        pieces = new List<DwgEntity>(2);
        reason = string.Empty;

        var segs = EntityBreak.BuildSegs(target);
        if (segs is null)
        {
            reason = "多段线数据退化（重合点或凸度非法），无法修剪";
            return false;
        }

        int n = segs.Count;
        double tol = Math.Max(EntityBreak.DiagonalOf(target) * EntityBreak.PolyRelTol, 1e-6);

        if (!EntityBreak.TryLocate(segs, pick, tol, out double sPick))
        {
            reason = "点击位置不在多段线上";
            return false;
        }

        // 收集切点：边界折线段的每一根弦 × 多段线的每一段（弧段自身再离散一层）
        var cuts = new List<double>();
        var boundarySegs = new List<(Vec2 A, Vec2 B)>(64);
        foreach (var boundary in boundaries)
        {
            // 目标自己不能当自己的边界：否则切点全是自交点，删出来的区间没有意义
            if (ReferenceEquals(boundary, target)) continue;

            boundarySegs.Clear();
            AppendSegments(boundary, boundarySegs);
            if (boundarySegs.Count == 0) continue;

            for (int i = 0; i < n; i++)
            {
                var seg = segs[i];
                foreach (var (ba, bb) in boundarySegs)
                {
                    if (seg.IsArc)
                    {
                        CollectArcCrossCuts(seg, i, ba, bb, cuts);
                    }
                    else if (TryCrossSegment(seg.A, seg.B, ba, bb, out double t))
                    {
                        cuts.Add(i + Math.Clamp(t, 0, 1));
                    }
                }
            }
        }

        if (cuts.Count == 0)
        {
            reason = "该多段线与边界没有交点，无法修剪";
            return false;
        }

        cuts.Sort();
        var ordered = new List<double>(cuts.Count);
        foreach (double c in cuts)
        {
            if (c <= Eps || c >= n - Eps) continue;
            if (ordered.Count > 0 && c - ordered[^1] <= Eps * Math.Max(1, n)) continue;
            ordered.Add(c);
        }

        if (ordered.Count == 0)
        {
            reason = "交点都落在多段线端点上，没有可删的区间";
            return false;
        }

        double lowerCut, upperCut;
        if (target.Closed)
        {
            if (!TryFindClosedInterval(ordered, sPick, n, out lowerCut, out upperCut))
            {
                reason = "点击位置不在可修剪的区间上";
                return false;
            }

            if (n - (upperCut - lowerCut) < Eps)
            {
                reason = "修剪后没有剩余部分";
                return false;
            }

            // 闭合：删掉 lowerCut→upperCut 之后，剩余部分从 upperCut 沿走向绕回 lowerCut
            if (!EntityBreak.TryBuildChain(segs, upperCut, lowerCut + n, out var cv, out var cb))
            {
                reason = "修剪后没有剩余部分";
                return false;
            }
            pieces.Add(EntityBreak.MakePiece(target, cv, cb));
            return true;
        }

        // 开放：由两侧最近的切点界定区间，外侧没有切点就以多段线端点为界
        double lo = 0, hi = n;
        foreach (double c in ordered)
        {
            if (c < sPick - Eps) lo = c;
            else if (c > sPick + Eps) { hi = c; break; }
        }
        lowerCut = lo;
        upperCut = hi;

        if (lowerCut > Eps && EntityBreak.TryBuildChain(segs, 0, lowerCut, out var hv, out var hb))
            pieces.Add(EntityBreak.MakePiece(target, hv, hb));

        if (n - upperCut > Eps && EntityBreak.TryBuildChain(segs, upperCut, n, out var tv, out var tb))
            pieces.Add(EntityBreak.MakePiece(target, tv, tb));

        if (pieces.Count == 0)
        {
            reason = "修剪后没有剩余部分";
            return false;
        }
        return true;
    }

    /// <summary>环上定位：找到点击点所在的相邻切点区间（跨 0 处也要覆盖）。</summary>
    private static bool TryFindClosedInterval(
        List<double> ordered, double sPick, int n, out double lowerCut, out double upperCut)
    {
        lowerCut = 0;
        upperCut = n;

        for (int i = 0; i < ordered.Count; i++)
        {
            double lo = ordered[i];
            double hi = i + 1 < ordered.Count ? ordered[i + 1] : ordered[0] + n;

            // 点击点落在最后一段切点之后时要绕回第一段，所以先把它抬进 [lo, hi) 区间
            double probe = sPick < lo - Eps ? sPick + n : sPick;
            if (probe > lo + Eps && probe < hi - Eps)
            {
                lowerCut = lo;
                upperCut = hi;
                return true;
            }
        }

        return false;
    }

    /// <summary>弧段与线段求交：按角度离散成小弦，命中后换算回段内比例。</summary>
    private static void CollectArcCrossCuts(
        EntityBreak.BSeg seg, int index, Vec2 ba, Vec2 bb, List<double> cuts)
    {
        double span = seg.Delta;
        if (Math.Abs(span) < Eps) return;

        Vec2 prev = seg.A;
        for (int k = 1; k <= ArcCrossSubdiv; k++)
        {
            double t1 = (double)k / ArcCrossSubdiv;
            double angle = Math.Atan2(seg.A.Y - seg.C.Y, seg.A.X - seg.C.X) + span * t1;
            var next = new Vec2(seg.C.X + seg.R * Math.Cos(angle), seg.C.Y + seg.R * Math.Sin(angle));

            if (TryCrossSegment(prev, next, ba, bb, out double tt))
            {
                double local = (k - 1 + Math.Clamp(tt, 0, 1)) / ArcCrossSubdiv;
                cuts.Add(index + Math.Clamp(local, 0, 1));
            }

            prev = next;
        }
    }

    /// <summary>两根线段是否相交；返回 a→b 上的归一化参数。</summary>
    private static bool TryCrossSegment(Vec2 a, Vec2 b, Vec2 c, Vec2 d, out double t)
    {
        t = 0;
        double rx = b.X - a.X, ry = b.Y - a.Y;
        double sx = d.X - c.X, sy = d.Y - c.Y;

        double denom = rx * sy - ry * sx;
        if (Math.Abs(denom) <= Eps * Math.Max(1, Math.Abs(rx) + Math.Abs(ry) + Math.Abs(sx) + Math.Abs(sy)))
            return false;

        double ex = c.X - a.X, ey = c.Y - a.Y;
        double tt = (ex * sy - ey * sx) / denom;
        double uu = (ex * ry - ey * rx) / denom;
        if (tt < -Eps || tt > 1 + Eps || uu < -Eps || uu > 1 + Eps) return false;

        t = Math.Clamp(tt, 0, 1);
        return true;
    }
}