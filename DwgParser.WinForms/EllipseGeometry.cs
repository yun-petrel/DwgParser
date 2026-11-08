// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 椭圆几何的唯一参数化实现，供捕捉、交点、度量、拾取共用。
/// DWG 椭圆的字段约定（与渲染侧一致）：
///   Center       中心
///   Radius       长轴半长 a
///   WidthFactor  短轴/长轴之比 b/a（缺失或为 0 时按正圆处理）
///   Start        长轴端点相对中心的矢量，其方向角 θ 为长轴方向
///   StartAngle   参数角起点
///   EndAngle     参数角终点（小于起点表示跨 0 逆时针绕行）
///   ExtrusionZ  &lt; 0 时沿 Y 镜像
/// 注意 t 是**参数角**，不是极坐标几何角——椭圆上等参数点与等角度点并不重合，
/// 混用会让象限点与弧端点整体偏掉。
/// </summary>
internal static class EllipseGeometry
{
    public const double Eps = 1e-9;

    /// <summary>取半轴：a 为长轴半长，b = a·|WidthFactor|（比例缺失按正圆处理）。</summary>
    public static void Axes(DwgEntity e, out double a, out double b)
    {
        a = Math.Abs(e.Radius);
        double ratio = Math.Abs(e.WidthFactor);
        b = a * (ratio > Eps ? ratio : 1.0);
    }

    /// <summary>有效参数角区间。差小于 1e-6 视为整椭圆，与渲染侧判定保持一致。</summary>
    public static void Range(DwgEntity e, out double start, out double end)
    {
        start = e.StartAngle;
        end = e.EndAngle;
        if (end < start) end += 2 * Math.PI;
        if (end - start < 1e-6)
        {
            start = 0;
            end = 2 * Math.PI;
        }
    }

    public static bool IsFull(DwgEntity e)
    {
        Range(e, out double s, out double en);
        return en - s >= 2 * Math.PI - 1e-6;
    }

    /// <summary>参数角 t 处的点：P = C + a·cos t·u + b·sin t·v，u 为长轴方向，v 为 u 逆时针转 90°。</summary>
    public static Vec2 PointAt(DwgEntity e, double t)
    {
        Axes(e, out double a, out double b);
        double theta = Math.Atan2(e.Start.Y, e.Start.X);
        double cosT = Math.Cos(theta), sinT = Math.Sin(theta);
        double ct = Math.Cos(t), st = Math.Sin(t);

        double lx = a * ct * cosT - b * st * sinT;
        double ly = a * ct * sinT + b * st * cosT;
        if (e.ExtrusionZ < 0) ly = -ly;

        return new Vec2(e.Center.X + lx, e.Center.Y + ly);
    }

    /// <summary>折线化采样（含首尾点）。段数越密越接近真曲线。</summary>
    public static Vec2[] Samples(DwgEntity e, int segments)
    {
        Range(e, out double start, out double end);
        int n = Math.Max(4, segments);
        var pts = new Vec2[n + 1];
        for (int i = 0; i <= n; i++)
            pts[i] = PointAt(e, start + (end - start) * i / n);
        return pts;
    }

    /// <summary>
    /// 整椭圆周长（Ramanujan 第二近似）。h = ((a−b)/(a+b))²，常见长短轴比下相对误差远优于 1e-4；
    /// a/b 极端悬殊时误差缓慢增大，故调用方须标注为近似值。
    /// </summary>
    public static double Perimeter(double a, double b)
    {
        double d = (a - b) / (a + b);
        double h = d * d;
        return Math.PI * (a + b) * (1 + 3 * h / (10 + Math.Sqrt(4 - 3 * h)));
    }

    /// <summary>参数角区间内的弧长（折线累加）。椭圆弧长无初等闭式，只能数值近似。</summary>
    public static double ArcLength(DwgEntity e, double start, double end, int segments = 192)
    {
        int n = Math.Max(8, segments);
        double prevX = 0, prevY = 0, sum = 0;
        for (int i = 0; i <= n; i++)
        {
            var p = PointAt(e, start + (end - start) * i / n);
            if (i > 0)
            {
                double dx = p.X - prevX, dy = p.Y - prevY;
                sum += Math.Sqrt(dx * dx + dy * dy);
            }
            prevX = p.X;
            prevY = p.Y;
        }
        return sum;
    }
}