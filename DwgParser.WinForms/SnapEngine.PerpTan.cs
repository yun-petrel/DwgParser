// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 垂足（PER）与切点（TAN）捕捉。
/// 这两类是「依赖参考点」的捕捉：AutoCAD 里没捕获到第一点时 PER / TAN 无从谈起，
/// 因此调用方不提供参考点时这里一律不产候选。
/// </summary>
internal static partial class SnapEngine
{
    /// <summary>按实体类型分派垂足/切点收集。只覆盖几何上定义清晰的类型，不猜。</summary>
    private static void CollectPerpTan(DwgEntity e, Vec2 refPt,
        double x, double y, double tol, List<SnapHit> outp)
    {
        switch (e.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
                PerpOnSegment(refPt, e.Start, e.End, x, y, tol, outp);
                break;

            case DwgEntityType.Circle:
            {
                double r = Math.Abs(e.Radius);
                if (r <= Eps) break;
                PerpOnCircle(e.Center, r, refPt, x, y, tol, outp);
                TangentToCircle(e.Center, r, refPt, x, y, tol, outp);
                break;
            }

            case DwgEntityType.Arc:
            {
                double r = Math.Abs(e.Radius);
                if (r <= Eps) break;
                PerpOnCircleArc(e.Center, r, e.StartAngle, e.EndAngle, refPt, x, y, tol, outp);
                TangentToCircleArc(e.Center, r, e.StartAngle, e.EndAngle, refPt, x, y, tol, outp);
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
                // 逐段求垂足：带凸度的段按弦近似（与拾取、交点捕捉同一档次，已在文档中标注）
                for (int i = 0; i + 1 < n; i++)
                    PerpOnSegment(refPt, pts[i], pts[i + 1], x, y, tol, outp);
                if (e.Closed && n > 2)
                    PerpOnSegment(refPt, pts[n - 1], pts[0], x, y, tol, outp);
                break;
            }
        }
    }

    /// <summary>过 refPt 向线段 AB 作垂足。垂足必须落在线段内，不延伸到延长线（宁缺不错）。</summary>
    private static void PerpOnSegment(Vec2 refPt, Vec2 a, Vec2 b,
        double x, double y, double tol, List<SnapHit> outp)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        double len2 = dx * dx + dy * dy;
        if (len2 <= Eps) return;

        double t = ((refPt.X - a.X) * dx + (refPt.Y - a.Y) * dy) / len2;
        if (t < 0 || t > 1) return;

        Add(outp, new Vec2(a.X + t * dx, a.Y + t * dy), SnapKind.Perpendicular, x, y, tol);
    }

    /// <summary>
    /// 圆上的垂足 = 参考点沿半径方向投影到圆周。
    /// 该点处切线垂直于半径，故与 PAR 的「径向最近点」同解，但语义上是垂足。
    /// </summary>
    private static void PerpOnCircle(Vec2 c, double r, Vec2 refPt,
        double x, double y, double tol, List<SnapHit> outp)
    {
        double dx = refPt.X - c.X, dy = refPt.Y - c.Y;
        double d = Math.Sqrt(dx * dx + dy * dy);
        if (d <= Eps) return; // 参考点与圆心重合，径向不确定

        Add(outp, new Vec2(c.X + r * dx / d, c.Y + r * dy / d), SnapKind.Perpendicular, x, y, tol);
    }

    /// <summary>弧上的垂足：同圆算法，但投影角必须落在弧的扫角范围内。</summary>
    private static void PerpOnCircleArc(Vec2 c, double r, double a0, double a1, Vec2 refPt,
        double x, double y, double tol, List<SnapHit> outp)
    {
        double dx = refPt.X - c.X, dy = refPt.Y - c.Y;
        double d = Math.Sqrt(dx * dx + dy * dy);
        if (d <= Eps) return;

        double ang = Math.Atan2(dy, dx);
        if (!InArc(ang, a0, a1)) return;

        Add(outp, new Vec2(c.X + r * dx / d, c.Y + r * dy / d), SnapKind.Perpendicular, x, y, tol);
    }

    /// <summary>
    /// 过参考点向圆作切线。alpha ± acos(r/d) 给出两个切点，
    /// 两个都产出，由容差与距离决定光标落在哪一侧。
    /// </summary>
    private static void TangentToCircle(Vec2 c, double r, Vec2 refPt,
        double x, double y, double tol, List<SnapHit> outp)
    {
        double dx = refPt.X - c.X, dy = refPt.Y - c.Y;
        double d = Math.Sqrt(dx * dx + dy * dy);
        if (d <= r + Eps) return; // 参考点在圆内或圆上，无切线

        double alpha = Math.Atan2(dy, dx);
        double beta = Math.Acos(Math.Clamp(r / d, -1.0, 1.0));

        Add(outp, PointOn(c, r, alpha + beta), SnapKind.Tangent, x, y, tol);
        Add(outp, PointOn(c, r, alpha - beta), SnapKind.Tangent, x, y, tol);
    }

    /// <summary>弧上的切点：两个解都要落在弧的扫角范围内才产出。</summary>
    private static void TangentToCircleArc(Vec2 c, double r, double a0, double a1, Vec2 refPt,
        double x, double y, double tol, List<SnapHit> outp)
    {
        double dx = refPt.X - c.X, dy = refPt.Y - c.Y;
        double d = Math.Sqrt(dx * dx + dy * dy);
        if (d <= r + Eps) return;

        double alpha = Math.Atan2(dy, dx);
        double beta = Math.Acos(Math.Clamp(r / d, -1.0, 1.0));

        double ang1 = alpha + beta;
        double ang2 = alpha - beta;
        if (InArc(ang1, a0, a1)) Add(outp, PointOn(c, r, ang1), SnapKind.Tangent, x, y, tol);
        if (InArc(ang2, a0, a1)) Add(outp, PointOn(c, r, ang2), SnapKind.Tangent, x, y, tol);
    }
}