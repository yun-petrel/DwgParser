// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 打断对多段线的支持（EntityBreak 的分片）。
///
/// 单对象的打断只要在[0,1]上切一刀，多段线要回答三个额外问题：
/// 打断点在**哪一段**的**哪个比例**上、删掉的那段跨不跨段、以及**弧段的凸度怎么拆**。
///
/// 统一做法：先把多段线拆成「段」序列（段 = 起点/终点/凸度，弧段附带圆心/半径/扫角），
/// 再把两个打断点定位成**沿走向的一维坐标** s ∈ [0, n]（s = 段序号 + 段内比例），
/// 于是「切两段」退化成「在一维坐标上取子区间」，跨段、闭合环绕都用同一段循环处理。
///
/// 凸度拆分：段内子区间的扫角 Δ' = Δ·(t1 - t0)，新凸度 = tan(Δ'/4)。
/// 弧段的凸度本来就等于 tan(Δ/4)，按比例缩扫角即可，不用重算圆心半径——同心拆分。
/// 整段被完整保留时直接沿用原凸度，避免 tan/atan 往返的浮点误差。
///
/// 闭合多段线打断后必然是**一条开放链**（从第二点绕行回到第一点），不是两条。
/// </summary>
internal static partial class EntityBreak
{
    /// <summary>多段线的一段：直线段 IsArc=false，弧段带圆心/半径/扫角（弧度，带符号）。</summary>
    internal readonly record struct BSeg(
        Vec2 A, Vec2 B, double Bulge, bool IsArc, Vec2 C, double R, double Delta);

    /// <summary>多段线的容差：相对整体对角尺度 1e-2（打断点通常来自捕捉，但不能把手点偏差判成错）。</summary>
    internal const double PolyRelTol = 1e-2;

    private static bool BreakPolyline(
        DwgEntity source, Vec2 p1, Vec2 p2, List<DwgEntity> pieces, out string reason)
    {
        reason = string.Empty;

        var segs = BuildSegs(source);
        if (segs is null)
        {
            reason = "多段线数据退化（重合点或凸度非法），无法打断";
            return false;
        }

        int n = segs.Count;
        double tol = Math.Max(DiagonalOf(source) * PolyRelTol, 1e-6);

        if (!TryLocate(segs, p1, tol, out double s1))
        {
            reason = "第一打断点不在多段线上";
            return false;
        }
        if (!TryLocate(segs, p2, tol, out double s2))
        {
            reason = "第二打断点不在多段线上";
            return false;
        }

        if (s2 < s1) (s1, s2) = (s2, s1);
        if (s2 - s1 < Eps)
        {
            reason = "两个打断点重合，没有可删除的部分";
            return false;
        }

        if (source.Closed)
        {
            // 闭合：删掉 s1→s2 之后只剩一条开放链，从 s2 沿走向绕回 s1（坐标 +n 表示绕一圈）
            if (n - (s2 - s1) < Eps)
            {
                reason = "打断后没有剩余部分";
                return false;
            }
            if (!TryBuildChain(segs, s2, s1 + n, out var v, out var b))
            {
                reason = "打断后没有剩余部分";
                return false;
            }
            pieces.Add(MakePiece(source, v, b));
            return true;
        }

        if (s1 > Eps && TryBuildChain(segs, 0, s1, out var hv, out var hb))
            pieces.Add(MakePiece(source, hv, hb));

        if (n - s2 > Eps && TryBuildChain(segs, s2, n, out var tv, out var tb))
            pieces.Add(MakePiece(source, tv, tb));

        if (pieces.Count == 0)
        {
            reason = "打断后没有剩余部分";
            return false;
        }
        return true;
    }

    /// <summary>拆段；返回 null 表示数据本身不支持（点数不足、重合点、凸度非法、弧半径退化）。</summary>
    internal static List<BSeg>? BuildSegs(DwgEntity entity)
    {
        var pts = entity.Points;
        if (pts.Count < 2) return null;

        int count = entity.Closed ? pts.Count : pts.Count - 1;
        if (count <= 0) return null;

        var segs = new List<BSeg>(count);
        for (int i = 0; i < count; i++)
        {
            var a = pts[i];
            var b = pts[(i + 1) % pts.Count];
            double chord = Distance(a, b);
            if (!double.IsFinite(chord) || chord < 1e-12) return null;

            double bulge = i < entity.Bulges.Count ? entity.Bulges[i] : 0.0;
            if (!double.IsFinite(bulge)) return null;

            if (Math.Abs(bulge) <= Eps)
            {
                segs.Add(new BSeg(a, b, 0.0, false, default, 0.0, 0.0));
                continue;
            }

            double delta = 4.0 * Math.Atan(bulge);
            double sinHalf = Math.Abs(Math.Sin(Math.Abs(delta) * 0.5));
            if (sinHalf < 1e-12) return null;

            double radius = chord / (2.0 * sinHalf);
            if (!double.IsFinite(radius) || radius < 1e-9) return null;

            double ux = (b.X - a.X) / chord, uy = (b.Y - a.Y) / chord;
            double h = radius * Math.Cos(Math.Abs(delta) * 0.5) * Math.Sign(bulge);
            var c = new Vec2((a.X + b.X) * 0.5 - uy * h, (a.Y + b.Y) * 0.5 + ux * h);
            if (!double.IsFinite(c.X) || !double.IsFinite(c.Y)) return null;

            segs.Add(new BSeg(a, b, bulge, true, c, radius, delta));
        }
        return segs;
    }

    /// <summary>定位：返回沿走向的一维坐标 s ∈ [0, n]；超出容差返回 false。</summary>
    internal static bool TryLocate(List<BSeg> segs, Vec2 p, double tol, out double s)
    {
        s = 0;
        int best = -1;
        double bestT = 0, bestDist = double.MaxValue;

        for (int i = 0; i < segs.Count; i++)
        {
            double t = ClosestParam(segs[i], p);
            double d = Distance(PointOn(segs[i], t), p);
            if (d < bestDist)
            {
                bestDist = d;
                best = i;
                bestT = t;
            }
        }

        if (best < 0 || bestDist > tol) return false;
        s = best + bestT;
        return true;
    }

    /// <summary>点在某段上的最近参数（弧段超出扫角时退到较近的端点）。</summary>
    private static double ClosestParam(BSeg seg, Vec2 p)
    {
        if (!seg.IsArc)
        {
            double dx = seg.B.X - seg.A.X, dy = seg.B.Y - seg.A.Y;
            double len2 = dx * dx + dy * dy;
            if (len2 < 1e-24) return 0;
            return Math.Clamp(((p.X - seg.A.X) * dx + (p.Y - seg.A.Y) * dy) / len2, 0, 1);
        }

        double angA = Math.Atan2(seg.A.Y - seg.C.Y, seg.A.X - seg.C.X);
        double theta = Math.Atan2(p.Y - seg.C.Y, p.X - seg.C.X);
        double sweep = Math.Abs(seg.Delta);
        double rel = seg.Delta > 0 ? NormalizeAngle(theta - angA) : NormalizeAngle(angA - theta);
        if (rel <= sweep) return sweep < 1e-12 ? 0 : rel / sweep;

        // 弧外：比较绕到终点与绕到起点哪边更近
        double beyond = rel - sweep;
        double before = Math.PI * 2 - rel;
        return beyond <= before ? 1 : 0;
    }

    private static Vec2 PointAt(List<BSeg> segs, double s)
    {
        int n = segs.Count;
        double basePos = Math.Floor(s + Eps);
        int idx = (int)basePos % n;
        return PointOn(segs[idx], s - basePos);
    }

    private static Vec2 PointOn(BSeg seg, double t)
    {
        if (!seg.IsArc)
            return new Vec2(seg.A.X + (seg.B.X - seg.A.X) * t, seg.A.Y + (seg.B.Y - seg.A.Y) * t);

        double angA = Math.Atan2(seg.A.Y - seg.C.Y, seg.A.X - seg.C.X);
        double ang = angA + seg.Delta * t;
        return new Vec2(seg.C.X + seg.R * Math.Cos(ang), seg.C.Y + seg.R * Math.Sin(ang));
    }

    /// <summary>段内子区间 [t0,t1] 的凸度：整段保留时沿用原值，否则按扫角比例缩。</summary>
    private static double BulgeSpan(BSeg seg, double t0, double t1)
    {
        if (!seg.IsArc) return 0.0;
        if (t0 <= Eps && t1 >= 1 - Eps) return seg.Bulge;
        return Math.Tan(seg.Delta * (t1 - t0) / 4.0);
    }

    /// <summary>取沿走向 [sStart, sEnd] 的子链（sEnd 可大于段数表示绕回起点）。</summary>
    internal static bool TryBuildChain(
        List<BSeg> segs, double sStart, double sEnd, out List<Vec2> verts, out List<double> bulges)
    {
        verts = new List<Vec2>();
        bulges = new List<double>();
        if (sEnd - sStart < Eps) return false;

        int n = segs.Count;
        verts.Add(PointAt(segs, sStart));

        double s = sStart;
        int guard = 2 * n + 4; // 跨段 + 环绕时的循环上限
        while (s < sEnd - Eps && guard-- > 0)
        {
            double basePos = Math.Floor(s + Eps);
            int idx = (int)Math.Round(basePos) % n;
            double t0 = s - basePos;
            double e = Math.Min(basePos + 1.0, sEnd);
            double t1 = e - basePos;

            var seg = segs[idx];
            bulges.Add(BulgeSpan(seg, t0, t1));
            verts.Add(PointOn(seg, t1));
            s = e;
        }

        return verts.Count >= 2;
    }

    internal static DwgEntity MakePiece(DwgEntity source, List<Vec2> verts, List<double> bulges)
    {
        var piece = source.Clone();
        piece.Points.Clear();
        piece.Bulges.Clear();
        piece.Points.AddRange(verts);
        piece.Bulges.AddRange(bulges);
        piece.Closed = false;
        return piece;
    }

    /// <summary>整体对角尺度：容差按对象实际大小定，避免固定像素值在大图/小图上都失真。</summary>
    internal static double DiagonalOf(DwgEntity entity)
    {
        double minX = double.MaxValue, minY = double.MaxValue;
        double maxX = double.MinValue, maxY = double.MinValue;
        foreach (var p in entity.Points)
        {
            if (p.X < minX) minX = p.X;
            if (p.X > maxX) maxX = p.X;
            if (p.Y < minY) minY = p.Y;
            if (p.Y > maxY) maxY = p.Y;
        }
        if (minX > maxX) return 0;
        double dx = maxX - minX, dy = maxY - minY;
        return Math.Sqrt(dx * dx + dy * dy);
    }
}