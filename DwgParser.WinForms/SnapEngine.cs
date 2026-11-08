// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>对象捕捉类型，对应 AutoCAD 的 END / INT / MID / CEN / QUA / PER / TAN。</summary>
internal enum SnapKind
{
    Endpoint,
    Intersection,
    Midpoint,
    Center,
    Quadrant,
    Perpendicular,
    Tangent
}

/// <summary>一个捕捉候选：世界坐标 + 类型 + 与光标的距离（世界单位）。</summary>
internal readonly record struct SnapHit(Vec2 Point, SnapKind Kind, double Distance);

/// <summary>
/// 对象捕捉引擎（AutoCAD OSNAP 的等价实现）。
/// 端点、交点、中点、圆心、象限点五类只看光标；垂足（PER）与切点（TAN）还依赖上一个取点，
/// 因此仅在调用方给得出参考点时参与（见 SnapEngine.PerpTan.cs）。
/// </summary>
internal static partial class SnapEngine
{
    /// <summary>单次捕捉最多考察的实体数，避免大图逐实体求点导致移动卡顿。</summary>
    private const int MaxScanned = 3000;

    private const double Eps = 1e-9;

    /// <summary>
    /// 优先级顺序对齐 CAD：端点 > 交点 > 中点 > 圆心 > 象限 > 垂足 > 切点。
    /// 垂足/切点排在象限之后，因为它们是「相对参考点」的解，光标附近通常还有更确定的特征点。
    /// </summary>
    private static readonly SnapKind[] Priority =
    {
        SnapKind.Endpoint, SnapKind.Intersection, SnapKind.Midpoint,
        SnapKind.Center, SnapKind.Quadrant,
        SnapKind.Perpendicular, SnapKind.Tangent
    };

    /// <summary>
    /// 在世界坐标 (x, y) 的 tolerance 半径内找优先级最高、距离最近的捕捉点。
    /// 优先级高于距离：端点即使稍远也胜过后出现的象限点（与 AutoCAD 一致）。
    /// </summary>
    /// <param name="reference">上一个取点；为 null 时不产生垂足 / 切点候选。</param>
    public static SnapHit? Find(DwgScene scene, double x, double y, double tolerance, Vec2? reference = null)
    {
        if (tolerance <= 0 || !double.IsFinite(x) || !double.IsFinite(y)) return null;

        var candidates = new List<SnapHit>(32);
        var segments = new List<(Vec2 A, Vec2 B)>(64);
        int scanned = 0;

        foreach (var e in scene.VisibleEntities)
        {
            var b = scene.BoundsOf(e);
            if (!b.IsFinite) continue;
            if (b.DistanceTo(x, y) > tolerance) continue;
            if (++scanned > MaxScanned) break;
            Collect(e, x, y, tolerance, candidates);
            // 垂足 / 切点依赖参考点，没有上一个取点就不参与
            if (reference is { } refPt)
                CollectPerpTan(e, refPt, x, y, tolerance, candidates);
            AppendNearSegments(e, x, y, tolerance, segments);
        }

        // 交点必须落在光标容差内，且两段都已在容差框附近，故两两求交的规模很小
        if (segments.Count >= 2) AddIntersections(segments, x, y, tolerance, candidates);

        if (candidates.Count == 0) return null;

        SnapHit? best = null;
        int bestRank = int.MaxValue;
        foreach (var c in candidates)
        {
            int rank = Array.IndexOf(Priority, c.Kind);
            if (rank < 0) rank = Priority.Length;
            if (best is null || rank < bestRank
                || (rank == bestRank && c.Distance < best.Value.Distance))
            {
                best = c;
                bestRank = rank;
            }
        }
        return best;
    }

    private static void Collect(DwgEntity e, double x, double y, double tol, List<SnapHit> outp)
    {
        switch (e.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
            {
                Add(outp, e.Start, SnapKind.Endpoint, x, y, tol);
                Add(outp, e.End, SnapKind.Endpoint, x, y, tol);
                Add(outp, Mid(e.Start, e.End), SnapKind.Midpoint, x, y, tol);
                break;
            }

            case DwgEntityType.Circle:
            {
                double r = Math.Abs(e.Radius);
                if (r <= Eps) break;
                Add(outp, e.Center, SnapKind.Center, x, y, tol);
                for (int q = 0; q < 4; q++)
                {
                    double a = q * Math.PI / 2;
                    Add(outp, new Vec2(e.Center.X + r * Math.Cos(a), e.Center.Y + r * Math.Sin(a)),
                        SnapKind.Quadrant, x, y, tol);
                }
                break;
            }

            case DwgEntityType.Ellipse:
                CollectEllipse(e, x, y, tol, outp);
                break;

            case DwgEntityType.Arc:
            {
                double r = Math.Abs(e.Radius);
                if (r <= Eps) break;
                double a0 = e.StartAngle, a1 = e.EndAngle;
                Add(outp, e.Center, SnapKind.Center, x, y, tol);
                Add(outp, PointOn(e.Center, r, a0), SnapKind.Endpoint, x, y, tol);
                Add(outp, PointOn(e.Center, r, a1), SnapKind.Endpoint, x, y, tol);
                Add(outp, PointOn(e.Center, r, a0 + SweepCCW(a0, a1) / 2), SnapKind.Midpoint, x, y, tol);
                for (int q = 0; q < 4; q++)
                {
                    double a = q * Math.PI / 2;
                    if (!InArc(a, a0, a1)) continue;
                    Add(outp, PointOn(e.Center, r, a), SnapKind.Quadrant, x, y, tol);
                }
                break;
            }

            case DwgEntityType.LwPolyline:
            case DwgEntityType.Polyline2D:
            case DwgEntityType.Spline:
            case DwgEntityType.MLine:
            case DwgEntityType.Leader:
            case DwgEntityType.MLeader:
            case DwgEntityType.PointSequence:
            {
                var pts = e.Points;
                if (pts == null || pts.Count == 0) break;
                int n = pts.Count;
                for (int i = 0; i < n; i++)
                {
                    Add(outp, pts[i], SnapKind.Endpoint, x, y, tol);
                    if (i + 1 >= n) break;
                    double bulge = i < e.Bulges.Count ? e.Bulges[i] : 0;
                    // bulge=0 才是直线段；带凸度的段中点是弧中点，交由此处的近似会偏，故跳过
                    if (Math.Abs(bulge) <= 1e-6)
                        Add(outp, Mid(pts[i], pts[i + 1]), SnapKind.Midpoint, x, y, tol);
                }
                if (e.Closed && n > 2 && Math.Abs(e.Bulges.Count) == 0)
                    Add(outp, Mid(pts[n - 1], pts[0]), SnapKind.Midpoint, x, y, tol);
                break;
            }

            case DwgEntityType.Solid:
            case DwgEntityType.Trace:
            {
                var corners = e.Corners;
                if (corners == null) break;
                foreach (var c in corners) Add(outp, c, SnapKind.Endpoint, x, y, tol);
                break;
            }

            case DwgEntityType.Point:
                Add(outp, e.Start, SnapKind.Endpoint, x, y, tol);
                break;
        }
    }

    private static void Add(List<SnapHit> outp, Vec2 p, SnapKind kind, double x, double y, double tol)
    {
        if (!double.IsFinite(p.X) || !double.IsFinite(p.Y)) return;
        double d = Math.Sqrt((p.X - x) * (p.X - x) + (p.Y - y) * (p.Y - y));
        if (d > tol) return;
        outp.Add(new SnapHit(p, kind, d));
    }

    private static Vec2 Mid(Vec2 a, Vec2 b) => new((a.X + b.X) / 2, (a.Y + b.Y) / 2);

    private static Vec2 PointOn(Vec2 c, double r, double a) => new(c.X + r * Math.Cos(a), c.Y + r * Math.Sin(a));

    /// <summary>从 a0 逆时针到 a1 的扫角，落在 [0, 2π]。</summary>
    private static double SweepCCW(double a0, double a1)
    {
        double sweep = a1 - a0;
        while (sweep <= 0) sweep += 2 * Math.PI;
        while (sweep > 2 * Math.PI) sweep -= 2 * Math.PI;
        return sweep;
    }

    private static bool InArc(double a, double a0, double a1)
    {
        double sweep = SweepCCW(a0, a1);
        double rel = a - a0;
        while (rel < 0) rel += 2 * Math.PI;
        while (rel > 2 * Math.PI) rel -= 2 * Math.PI;
        return rel <= sweep + 1e-9;
    }
}