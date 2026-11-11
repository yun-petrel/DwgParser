// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.Core.Render;

/// <summary>
/// 线性标注（DIMLINEAR）的字段构建器：两点延伸线原点 + 标注线位置 → 一枚 Dimension 实体。
///
/// 与 <see cref="DimensionRenderer.PlanLinearAligned"/> 成对：那边从 Points[0..2] 与 Measurement
/// 反解延伸线/标注线/箭头，这边按同一口径正向装填。两处口径必须一致，
/// 否则"建出来的标注"与"存盘再读出来的标注"渲染结果会对不上。
///
/// 轴向判定沿用 AutoCAD 手感：标注线位置偏离两点中点的哪一轴更远，就量哪一轴。
/// 若两点在该轴上本来就没有间距（例如把水平标注放在同一 X 的两点之间），
/// 自动退到另一轴；两轴都为零才判失败——退化时不建半成品。
///
/// 标注线定义点取"另一轴的中点"，这样定义点恒落在标注线上，
/// 反解时 Foot 投影得到的标注线长度就等于测量值本身。
/// </summary>
public static class DimensionLinearBuilder
{
    private const double Tol = 1e-9;

    /// <summary>
    /// 构建一枚 Linear 标注。成功返回 true 并给出实体（未设图层/颜色，由调用方按当前图层补）。
    /// <paramref name="horizontal"/> 返回量的是 X 轴间距（水平标注）还是 Y 轴间距（垂直标注）。
    /// </summary>
    public static bool TryBuild(Vec2 origin1, Vec2 origin2, Vec2 dimLinePoint,
        out DwgEntity? entity, out bool horizontal, out string reason)
    {
        entity = null;
        horizontal = true;
        reason = "";

        if (!IsFinite(origin1) || !IsFinite(origin2) || !IsFinite(dimLinePoint))
        {
            reason = "取点坐标不是有限值";
            return false;
        }

        double dx = origin2.X - origin1.X;
        double dy = origin2.Y - origin1.Y;
        if (Math.Abs(dx) < Tol && Math.Abs(dy) < Tol)
        {
            reason = "两点重合，没有可标注的距离";
            return false;
        }

        double midX = (origin1.X + origin2.X) / 2;
        double midY = (origin1.Y + origin2.Y) / 2;

        horizontal = Math.Abs(dimLinePoint.Y - midY) >= Math.Abs(dimLinePoint.X - midX);
        if (horizontal && Math.Abs(dx) < Tol) horizontal = false;   // 该轴无间距 → 退到另一轴
        if (!horizontal && Math.Abs(dy) < Tol) horizontal = true;

        double measurement = horizontal ? Math.Abs(dx) : Math.Abs(dy);
        if (measurement < Tol)
        {
            reason = "两点在标注方向上没有间距";
            return false;
        }

        var definition = horizontal
            ? new Vec2(midX, dimLinePoint.Y)
            : new Vec2(dimLinePoint.X, midY);

        var e = new DwgEntity
        {
            Kind = DwgEntityType.Dimension,
            DimSubtype = "Linear",
            Measurement = measurement,
        };
        e.Points.Add(origin1);
        e.Points.Add(origin2);
        e.Points.Add(definition);
        entity = e;
        return true;
    }

    private static bool IsFinite(Vec2 p) => double.IsFinite(p.X) && double.IsFinite(p.Y);
}