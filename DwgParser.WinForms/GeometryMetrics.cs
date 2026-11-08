// AI生成
using System.Globalization;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 实体度量结果。面积/周长可能为 null（该实体类型或形态无法判定），
/// 此时 Note 说明原因，不给出虚假数值。
/// </summary>
internal readonly record struct MetricsResult(double? Area, double? Perimeter, string Note);

/// <summary>
/// 面积与周长计算（AutoCAD AREA 选择对象方式的等价子集）。
/// 只对几何闭合的实体给面积：圆、闭合椭圆、闭合多段线、闭合样条、实体填充（SOLID/TRACE）。
/// 椭圆周长与椭圆弧长均为数值近似，会在结果 Note 中明确标注。
/// </summary>
internal static class GeometryMetrics
{
    private const double Eps = 1e-9;

    public static MetricsResult Compute(DwgEntity e)
    {
        switch (e.Kind)
        {
            case DwgEntityType.Circle:
            {
                double r = Math.Abs(e.Radius);
                if (r <= Eps) return new MetricsResult(null, null, "半径为 0");
                return new MetricsResult(Math.PI * r * r, 2 * Math.PI * r, "");
            }

            case DwgEntityType.Ellipse:
            {
                EllipseGeometry.Axes(e, out double a, out double b);
                if (a <= Eps) return new MetricsResult(null, null, "长半轴为 0");

                // 面积 πab 是精确式；周长无初等闭式，只能给近似值并标注
                if (EllipseGeometry.IsFull(e))
                {
                    double area = Math.PI * a * b;
                    double perim = EllipseGeometry.Perimeter(a, b);
                    return new MetricsResult(area, perim, "周长为 Ramanujan 近似");
                }

                // 椭圆弧不做面积（与「非闭合只给周长」一致），弧长按参数角区间折线累加
                EllipseGeometry.Range(e, out double s, out double en);
                return new MetricsResult(null, EllipseGeometry.ArcLength(e, s, en),
                                         "椭圆弧只给周长，按折线近似");
            }

            case DwgEntityType.LwPolyline:
            case DwgEntityType.Polyline2D:
            {
                var pts = e.Points;
                if (pts == null || pts.Count < 3) return new MetricsResult(null, null, "顶点不足 3 个");
                double perim = Perimeter(pts, e.Closed);
                if (!e.Closed) return new MetricsResult(null, perim, "非闭合多段线，只给周长");
                bool hasBulge = e.Bulges.Exists(b => Math.Abs(b) > 1e-6);
                return new MetricsResult(Math.Abs(Shoelace(pts)), perim,
                                         hasBulge ? "含凸度段，面积按弦近似" : "");
            }

            case DwgEntityType.Spline:
            {
                var pts = e.Points;
                if (pts == null || pts.Count < 3) return new MetricsResult(null, null, "顶点不足 3 个");
                double perim = Perimeter(pts, e.Closed);
                if (!e.Closed) return new MetricsResult(null, perim, "非闭合样条，只给周长");
                return new MetricsResult(Math.Abs(Shoelace(pts)), perim, "样条按折线近似");
            }

            case DwgEntityType.Solid:
            case DwgEntityType.Trace:
            {
                var c = e.Corners;
                if (c == null || c.Count < 3) return new MetricsResult(null, null, "角点不足 3 个");
                return new MetricsResult(Math.Abs(Shoelace(c)), Perimeter(c, true), "");
            }

            default:
                return new MetricsResult(null, null, $"{e.Kind} 不支持面积计算");
        }
    }

    /// <summary>鞋带公式（有符号面积），调用方取绝对值。</summary>
    private static double Shoelace(IReadOnlyList<Vec2> pts)
    {
        double sum = 0;
        int n = pts.Count;
        for (int i = 0; i < n; i++)
        {
            var a = pts[i];
            var b = pts[(i + 1) % n];
            sum += a.X * b.Y - b.X * a.Y;
        }
        return sum / 2.0;
    }

    private static double Perimeter(IReadOnlyList<Vec2> pts, bool closed)
    {
        int n = pts.Count;
        if (n < 2) return 0;
        int limit = closed ? n : n - 1;
        double sum = 0;
        for (int i = 0; i < limit; i++)
        {
            var a = pts[i];
            var b = pts[(i + 1) % n];
            double dx = b.X - a.X, dy = b.Y - a.Y;
            sum += Math.Sqrt(dx * dx + dy * dy);
        }
        return sum;
    }

    /// <summary>把结果压成一行；两项都为空时直接返回原因。</summary>
    public static string Format(MetricsResult m)
    {
        if (m.Area is null && m.Perimeter is null) return m.Note;

        var parts = new List<string>(3);
        if (m.Area is { } a)
            parts.Add(string.Format(CultureInfo.InvariantCulture, "面积 = {0:0.####}", a));
        if (m.Perimeter is { } p)
            parts.Add(string.Format(CultureInfo.InvariantCulture, "周长 = {0:0.####}", p));
        if (!string.IsNullOrEmpty(m.Note))
            parts.Add("（" + m.Note + "）");
        return string.Join("   ", parts);
    }
}