// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 椭圆的对象捕捉：中心、象限点、椭圆弧的两端点与中点。
/// 象限点取参数角 0 / π/2 / π / 3π/2，即长轴两端与短轴两端——这也是 AutoCAD 的椭圆象限点定义。
/// </summary>
internal static partial class SnapEngine
{
    private static void CollectEllipse(DwgEntity e, double x, double y, double tol, List<SnapHit> outp)
    {
        EllipseGeometry.Axes(e, out double a, out _);
        if (a <= Eps) return;

        Add(outp, e.Center, SnapKind.Center, x, y, tol);

        EllipseGeometry.Range(e, out double s, out double en);
        bool full = EllipseGeometry.IsFull(e);

        for (int q = 0; q < 4; q++)
        {
            double t = q * Math.PI / 2;
            // 椭圆弧上只保留落在扫角内的象限点（与圆弧象限点的判法一致）
            if (!full && !InArc(t, s, en)) continue;
            Add(outp, EllipseGeometry.PointAt(e, t), SnapKind.Quadrant, x, y, tol);
        }

        if (full) return;

        Add(outp, EllipseGeometry.PointAt(e, s), SnapKind.Endpoint, x, y, tol);
        Add(outp, EllipseGeometry.PointAt(e, en), SnapKind.Endpoint, x, y, tol);
        Add(outp, EllipseGeometry.PointAt(e, (s + en) / 2), SnapKind.Midpoint, x, y, tol);
    }
}