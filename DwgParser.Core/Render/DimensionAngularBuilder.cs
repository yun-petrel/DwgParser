// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.Core.Render;

/// <summary>
/// 角度标注（DIMANGULAR，三点法）的字段构建器。
///
/// 与 <see cref="DimensionRenderer.PlanAngular"/> 成对：
/// <list type="bullet">
/// <item>Points[0] = 标注弧定义点（尺寸弧半径即该点到顶点的距离）；</item>
/// <item>Points[1] / Points[2] = 两条边上的点（延伸线从这里出发）；</item>
/// <item>Points[3] = 顶点；</item>
/// <item>Measurement = 夹角，单位弧度（DWG 里角度 measurement 的存法）。</item>
/// </list>
///
/// 「选哪一侧的角」由标注弧点落在哪一段决定——解算复用
/// <see cref="DimensionRenderer.AngularSpan"/>，与渲染器同一口径。构建器自己再算一遍，
/// 在跨 0/2π 边界上必然与渲染器漂移，表现为「预览一个角、落点出来另一个角」。
/// </summary>
public static class DimensionAngularBuilder
{
    private const double Tol = 1e-9;

    /// <summary>
    /// 构建一枚角度标注。成功返回 true 并给出实体（未设图层/颜色，由调用方按当前图层补）。
    /// </summary>
    public static bool TryBuild(Vec2 vertex, Vec2 first, Vec2 second, Vec2 arcPoint,
        out DwgEntity? entity, out string reason)
    {
        entity = null;
        reason = "";

        if (!IsFinite(vertex) || !IsFinite(first) || !IsFinite(second) || !IsFinite(arcPoint))
        {
            reason = "取点坐标不是有限值";
            return false;
        }

        if (Dist(vertex, first) <= Tol || Dist(vertex, second) <= Tol)
        {
            reason = "边的端点与顶点重合，没有边长";
            return false;
        }

        if (Dist(vertex, arcPoint) <= Tol)
        {
            reason = "标注弧位置与顶点重合，尺寸弧半径为 0";
            return false;
        }

        var (lo, hi) = DimensionRenderer.AngularSpan(vertex, first, second, arcPoint);
        if (!DimensionRenderer.IsSpanValid(lo, hi))
        {
            reason = "两条边共线，没有可标注的夹角";
            return false;
        }

        var e = new DwgEntity
        {
            Kind = DwgEntityType.Dimension,
            DimSubtype = "Ang3pt",
            Measurement = hi - lo,
        };

        // 顺序与渲染器 PlanAngular 的读法逐一对应，不要调换
        e.Points.Add(arcPoint);
        e.Points.Add(first);
        e.Points.Add(second);
        e.Points.Add(vertex);

        entity = e;
        return true;
    }

    private static double Dist(Vec2 a, Vec2 b)
        => Math.Sqrt((a.X - b.X) * (a.X - b.X) + (a.Y - b.Y) * (a.Y - b.Y));

    private static bool IsFinite(Vec2 p) => double.IsFinite(p.X) && double.IsFinite(p.Y);
}