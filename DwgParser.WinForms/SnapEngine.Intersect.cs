// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

internal static partial class SnapEngine
{
    /// <summary>圆/弧折线化的段数上限（7.5°/段）。</summary>
    private const int ArcSampleCount = 48;

    /// <summary>单个实体最多贡献的段数，防止超大折线把两两求交撑爆。</summary>
    private const int MaxSegmentsPerEntity = 96;

    /// <summary>
    /// 把实体近似为线段，只保留与光标容差框相交的段。
    /// 圆与弧按 48 等分折线化；带凸度（bulge）的多段线按弦近似——
    /// 交点位置会有折线偏差，与框选采用包围盒近似是同一类取舍，已在交付说明中标注。
    /// </summary>
    private static void AppendNearSegments(DwgEntity e, double x, double y, double tol,
                                           List<(Vec2 A, Vec2 B)> outp)
    {
        int start = outp.Count;

        switch (e.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
                PushNear(e.Start, e.End, x, y, tol, outp);
                return;

            case DwgEntityType.Circle:
            {
                double r = Math.Abs(e.Radius);
                if (r <= Eps) return;
                for (int i = 0; i < ArcSampleCount; i++)
                {
                    double a0 = 2 * Math.PI * i / ArcSampleCount;
                    double a1 = 2 * Math.PI * (i + 1) / ArcSampleCount;
                    PushNear(PointOn(e.Center, r, a0), PointOn(e.Center, r, a1), x, y, tol, outp);
                    if (outp.Count - start >= MaxSegmentsPerEntity) return;
                }
                return;
            }

            case DwgEntityType.Arc:
            {
                double r = Math.Abs(e.Radius);
                if (r <= Eps) return;
                double sweep = SweepCCW(e.StartAngle, e.EndAngle);
                for (int i = 0; i < ArcSampleCount; i++)
                {
                    double a0 = e.StartAngle + sweep * i / ArcSampleCount;
                    double a1 = e.StartAngle + sweep * (i + 1) / ArcSampleCount;
                    PushNear(PointOn(e.Center, r, a0), PointOn(e.Center, r, a1), x, y, tol, outp);
                    if (outp.Count - start >= MaxSegmentsPerEntity) return;
                }
                return;
            }

            case DwgEntityType.Ellipse:
            {
                // 椭圆折线化后参与两两求交：96 段与圆的 48 段同级精度，且受 MaxSegmentsPerEntity 上限保护
                if (Math.Abs(e.Radius) <= Eps) return;
                var epts = EllipseGeometry.Samples(e, Math.Min(MaxSegmentsPerEntity, 96));
                for (int i = 0; i + 1 < epts.Length; i++)
                {
                    PushNear(epts[i], epts[i + 1], x, y, tol, outp);
                    if (outp.Count - start >= MaxSegmentsPerEntity) return;
                }
                return;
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
                if (pts == null || pts.Count < 2) return;
                int n = pts.Count;
                int limit = e.Closed ? n : n - 1;
                for (int i = 0; i < limit; i++)
                {
                    PushNear(pts[i], pts[(i + 1) % n], x, y, tol, outp);
                    if (outp.Count - start >= MaxSegmentsPerEntity) return;
                }
                return;
            }

            case DwgEntityType.Solid:
            case DwgEntityType.Trace:
            {
                var corners = e.Corners;
                if (corners == null || corners.Count < 2) return;
                int n = corners.Count;
                for (int i = 0; i < n; i++)
                {
                    PushNear(corners[i], corners[(i + 1) % n], x, y, tol, outp);
                    if (outp.Count - start >= MaxSegmentsPerEntity) return;
                }
                return;
            }
        }
    }

    private static void PushNear(Vec2 a, Vec2 b, double x, double y, double tol,
                                 List<(Vec2 A, Vec2 B)> outp)
    {
        if (!double.IsFinite(a.X) || !double.IsFinite(a.Y)) return;
        if (!double.IsFinite(b.X) || !double.IsFinite(b.Y)) return;
        if (!SegNearBox(a, b, x, y, tol)) return;
        outp.Add((a, b));
    }

    /// <summary>段的包围盒外扩 tol 后是否覆盖光标；不覆盖的段不可能产生容差内交点。</summary>
    private static bool SegNearBox(Vec2 a, Vec2 b, double x, double y, double tol)
    {
        double minX = Math.Min(a.X, b.X) - tol, maxX = Math.Max(a.X, b.X) + tol;
        double minY = Math.Min(a.Y, b.Y) - tol, maxY = Math.Max(a.Y, b.Y) + tol;
        return x >= minX && x <= maxX && y >= minY && y <= maxY;
    }

    private static void AddIntersections(List<(Vec2 A, Vec2 B)> segs, double x, double y, double tol,
                                         List<SnapHit> outp)
    {
        int n = segs.Count;
        for (int i = 0; i < n; i++)
        {
            for (int j = i + 1; j < n; j++)
            {
                if (!TryIntersect(segs[i], segs[j], out var p)) continue;
                double d = Math.Sqrt((p.X - x) * (p.X - x) + (p.Y - y) * (p.Y - y));
                if (d > tol) continue;
                outp.Add(new SnapHit(p, SnapKind.Intersection, d));
            }
        }
    }

    /// <summary>
    /// 二维线段求交（叉积参数法）。端点接触（t/u 恰为 0 或 1）也算命中，
    /// 与 AutoCAD 的 INT 捕捉一致；平行与共线重叠不产生交点。
    /// </summary>
    private static bool TryIntersect((Vec2 A, Vec2 B) s, (Vec2 A, Vec2 B) t, out Vec2 p)
    {
        p = default;

        double rx = s.B.X - s.A.X, ry = s.B.Y - s.A.Y;
        double qx = t.B.X - t.A.X, qy = t.B.Y - t.A.Y;

        double denom = rx * qy - ry * qx;
        if (Math.Abs(denom) <= Eps) return false;

        double dx = t.A.X - s.A.X, dy = t.A.Y - s.A.Y;
        double tt = (dx * qy - dy * qx) / denom;
        double uu = (dx * ry - dy * rx) / denom;

        const double Lo = -1e-9, Hi = 1 + 1e-9;
        if (tt < Lo || tt > Hi || uu < Lo || uu > Hi) return false;

        p = new Vec2(s.A.X + tt * rx, s.A.Y + tt * ry);
        return true;
    }
}