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

        return TryBuildAxis(origin1, origin2, dimLinePoint, horizontal, out entity, out reason);
    }

    /// <summary>
    /// 按<b>指定轴向</b>构建一枚 Linear 标注。串标注（DIMBASELINE / DIMCONTINUE）必须让整串共用
    /// 同一根轴——每段各自判轴会让尺寸线中途拐弯，图面立刻不可读。轴向由调用方给定，
    /// 本方法不再自行翻转；该轴没有间距时直接判失败，不偷偷改轴。
    /// </summary>
    public static bool TryBuildAxis(Vec2 origin1, Vec2 origin2, Vec2 dimLinePoint, bool horizontal,
        out DwgEntity? entity, out string reason)
    {
        entity = null;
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

        double measurement = horizontal ? Math.Abs(dx) : Math.Abs(dy);
        if (measurement < Tol)
        {
            reason = "两点在标注方向上没有间距";
            return false;
        }

        double midX = (origin1.X + origin2.X) / 2;
        double midY = (origin1.Y + origin2.Y) / 2;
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

    /// <summary>
    /// 构建一枚 Aligned（对齐）标注。与 Linear 的差别只有一处：标注线方向不是坐标轴，
    /// 而是两点连线本身，测量值就是两点的真实距离（斜向也如实量）。
    ///
    /// 装填口径与 <see cref="DimensionRenderer.PlanLinearAligned"/>(useRotation:false) 成对：
    /// 那边在 Measurement/span = 1 时把 dir 取成单位连线方向，再投影两点求标注线长度；
    /// 所以这里把 Measurement 写成 span，定义点取「标注线位置沿垂直方向投到中点过线」的那点，
    /// 使定义点恒落在标注线上、投影长度恰好等于 span——存盘再读出来渲染结果不会跑偏。
    /// </summary>
    public static bool TryBuildAligned(Vec2 origin1, Vec2 origin2, Vec2 dimLinePoint,
        out DwgEntity? entity, out string reason)
    {
        entity = null;
        reason = "";

        if (!IsFinite(origin1) || !IsFinite(origin2) || !IsFinite(dimLinePoint))
        {
            reason = "取点坐标不是有限值";
            return false;
        }

        double dx = origin2.X - origin1.X;
        double dy = origin2.Y - origin1.Y;
        double span = Math.Sqrt(dx * dx + dy * dy);
        if (span < Tol)
        {
            reason = "两点重合，没有可标注的距离";
            return false;
        }

        // 标注线平行两点连线；它在垂直方向上的偏移由取点决定（拖多远就偏多远）
        var dir = new Vec2(dx / span, dy / span);
        var perp = new Vec2(-dir.Y, dir.X);
        var mid = new Vec2((origin1.X + origin2.X) / 2, (origin1.Y + origin2.Y) / 2);
        double offset = (dimLinePoint.X - mid.X) * perp.X + (dimLinePoint.Y - mid.Y) * perp.Y;
        if (!double.IsFinite(offset))
        {
            reason = "标注线位置无法确定";
            return false;
        }

        var definition = new Vec2(mid.X + perp.X * offset, mid.Y + perp.Y * offset);

        var e = new DwgEntity
        {
            Kind = DwgEntityType.Dimension,
            DimSubtype = "Aligned",
            Measurement = span,
        };
        e.Points.Add(origin1);
        e.Points.Add(origin2);
        e.Points.Add(definition);
        entity = e;
        return true;
    }

    private static bool IsFinite(Vec2 p) => double.IsFinite(p.X) && double.IsFinite(p.Y);
}