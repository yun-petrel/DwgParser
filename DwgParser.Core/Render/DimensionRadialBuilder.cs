// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.Core.Render;

/// <summary>
/// 半径 / 直径标注（DIMRADIUS / DIMDIAMETER）的字段构建器。
///
/// 与 <see cref="DimensionRenderer"/> 的两个反解函数成对：
/// <list type="bullet">
/// <item>Radial：Points[0] = 圆心、Points[1] = 圆周上的箭头落点，Measurement = 半径；</item>
/// <item>Diametric：Points[0] / Points[1] = 直径线两端（穿过圆心），Measurement = 直径。</item>
/// </list>
///
/// 尺寸线方向由「取点相对圆心的方向」决定——沿用 AutoCAD 手感：把尺寸线拖到哪个方位，
/// 文字与箭头就落在哪个方位。取点与圆心重合时退到 +X 方向，避免产出一枚方向未定的标注。
///
/// 上游（前端）若标注的是圆弧，应先把这个方向夹到圆弧的实际扫角内再传进来，
/// 否则箭头会落在不存在的弧段上；本构建器不持有弧信息，不能替上游纠正。
/// </summary>
public static class DimensionRadialBuilder
{
    private const double Tol = 1e-9;

    /// <summary>
    /// 构建一枚径向标注。<paramref name="diametric"/> 为 true 时产 DIMDIAMETER，否则 DIMRADIUS。
    /// 成功返回 true 并给出实体（未设图层/颜色，由调用方按当前图层补）。
    /// </summary>
    public static bool TryBuild(Vec2 center, double radius, Vec2 pickPoint, bool diametric,
        out DwgEntity? entity, out string reason)
    {
        entity = null;
        reason = "";

        if (!IsFinite(center) || !IsFinite(pickPoint))
        {
            reason = "取点坐标不是有限值";
            return false;
        }

        if (!double.IsFinite(radius) || radius <= Tol)
        {
            reason = "半径必须为正值";
            return false;
        }

        double dx = pickPoint.X - center.X;
        double dy = pickPoint.Y - center.Y;
        double len = Math.Sqrt(dx * dx + dy * dy);

        // 取点压在圆心上：没有方向可依，用 +X 兜底（AutoCAD 也不拒绝这种取点）
        var dir = len < Tol ? new Vec2(1, 0) : new Vec2(dx / len, dy / len);

        var e = new DwgEntity
        {
            Kind = DwgEntityType.Dimension,
            DimSubtype = diametric ? "Diametric" : "Radial",
            Measurement = diametric ? radius * 2 : radius,
        };

        if (diametric)
        {
            e.Points.Add(new Vec2(center.X - dir.X * radius, center.Y - dir.Y * radius));
            e.Points.Add(new Vec2(center.X + dir.X * radius, center.Y + dir.Y * radius));
        }
        else
        {
            e.Points.Add(center);
            e.Points.Add(new Vec2(center.X + dir.X * radius, center.Y + dir.Y * radius));
        }

        entity = e;
        return true;
    }

    private static bool IsFinite(Vec2 p) => double.IsFinite(p.X) && double.IsFinite(p.Y);
}