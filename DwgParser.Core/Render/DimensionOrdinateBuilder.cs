// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.Core.Render;

/// <summary>
/// 坐标标注（DIMORDINATE）的字段构建器：基准点 + 被标点 + 引线端点 → 一枚 Dimension 实体。
///
/// 与 <see cref="DimensionRenderer.PlanOrdinate"/> 成对：那边原样把 Points[0]→Points[1] 画成
/// 「基准线」、Points[1]→Points[2] 画成「引线」，文字取 Measurement。因此这里必须保证
/// 基准点与被标点在被测量轴上共线，否则渲染出来是一条斜线，不是坐标标注该有的样子。
///
/// 轴向沿用 AutoCAD 手感：引线相对被标点偏水平，就量 Y 坐标；偏竖直，就量 X 坐标。
/// 用户点选的基准点只提供「另一轴上的位置」，被测量轴上的分量按引线轴向归一化——
/// 这样基准线恒沿测量轴，长度正好等于量值。
///
/// 量值带符号（被标点减基准点），与图上方向一致；两者在该轴重合（量值为 0）视为退化，
/// 引线端点与被标点重合（定不出轴向）同样拒收——退化时不建半成品。
/// </summary>
public static class DimensionOrdinateBuilder
{
    private const double Tol = 1e-9;

    /// <summary>
    /// 构建一枚 Ordinate 标注。成功返回 true 并给出实体（未设图层/颜色，由调用方按当前图层补）。
    /// <paramref name="measureY"/> 返回量的是 Y 坐标（引线偏水平）还是 X 坐标（引线偏竖直）。
    /// </summary>
    public static bool TryBuild(Vec2 basePoint, Vec2 feature, Vec2 leaderPoint,
        out DwgEntity? entity, out bool measureY, out string reason)
    {
        entity = null;
        measureY = true;
        reason = "";

        if (!IsFinite(basePoint) || !IsFinite(feature) || !IsFinite(leaderPoint))
        {
            reason = "取点坐标不是有限值";
            return false;
        }

        double leadDx = leaderPoint.X - feature.X;
        double leadDy = leaderPoint.Y - feature.Y;
        if (Math.Abs(leadDx) < Tol && Math.Abs(leadDy) < Tol)
        {
            reason = "引线端点与被标点重合，定不出标注方向";
            return false;
        }

        measureY = Math.Abs(leadDx) >= Math.Abs(leadDy);

        // 基准点只在「另一轴」上起作用：被测量轴上的分量改取被标点，使基准线沿测量轴
        var origin = measureY
            ? new Vec2(feature.X, basePoint.Y)
            : new Vec2(basePoint.X, feature.Y);

        double measurement = measureY
            ? feature.Y - basePoint.Y
            : feature.X - basePoint.X;
        if (!double.IsFinite(measurement))
        {
            reason = "基准点与被标点的坐标差无法确定";
            return false;
        }
        if (Math.Abs(measurement) < Tol)
        {
            reason = measureY
                ? "基准点与被标点在 Y 坐标上重合，没有可标注的坐标差"
                : "基准点与被标点在 X 坐标上重合，没有可标注的坐标差";
            return false;
        }

        var e = new DwgEntity
        {
            Kind = DwgEntityType.Dimension,
            DimSubtype = "Ordinate",
            Measurement = measurement,
        };
        e.Points.Add(origin);
        e.Points.Add(feature);
        e.Points.Add(leaderPoint);
        entity = e;
        return true;
    }

    private static bool IsFinite(Vec2 p) => double.IsFinite(p.X) && double.IsFinite(p.Y);
}